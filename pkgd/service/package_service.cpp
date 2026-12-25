#include "package_service.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>

#include "service_adaptor.h"

namespace screw::pkg {

// ---------------------------------------------------------------- polkit

void PolkitAuthorizer::check(const QString& busName, const QString& actionId, std::function<void(bool, QString)> done) {
  QDBusArgument subject;
  subject.beginStructure();
  subject << QStringLiteral("system-bus-name");
  subject.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QDBusVariant>());
  subject.beginMapEntry();
  subject << QStringLiteral("name") << QDBusVariant(busName);
  subject.endMapEntry();
  subject.endMap();
  subject.endStructure();

  QDBusArgument details;
  details.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QString>());
  details.endMap();

  QDBusMessage m = QDBusMessage::createMethodCall(service_, path_, "org.freedesktop.PolicyKit1.Authority", "CheckAuthorization");
  // flags 1 = AllowUserInteraction: polkit may ask its agent to show the password dialog.
  m << QVariant::fromValue(subject) << actionId << QVariant::fromValue(details) << 1u << QString();
  auto* w = new QDBusPendingCallWatcher(bus_.asyncCall(m, 10 * 60 * 1000));
  QObject::connect(w, &QDBusPendingCallWatcher::finished, w, [w, done] {
    w->deleteLater();
    const QDBusMessage r = w->reply();
    if (r.type() == QDBusMessage::ErrorMessage || r.arguments().isEmpty()) {
      done(false, "Authorisation service unavailable: " + r.errorMessage());
      return;
    }
    const QDBusArgument a = r.arguments().at(0).value<QDBusArgument>();
    bool authorized = false, challenge = false;
    a.beginStructure();
    a >> authorized >> challenge;
    a.beginMap();
    while (!a.atEnd()) {
      a.beginMapEntry();
      QString k, v;
      a >> k >> v;
      a.endMapEntry();
    }
    a.endMap();
    a.endStructure();
    done(authorized, authorized ? QString() : QStringLiteral("Administrator authentication was not completed."));
  });
}

// ---------------------------------------------------------------- command lines

AptCommand buildCommand(const ServiceConfig& cfg, Op op, const Plan& plan, bool refresh) {
  AptCommand c;
  c.program = cfg.aptGet;
  c.env = {"PATH=/usr/sbin:/usr/bin:/sbin:/bin", "LANG=C.UTF-8", "LC_ALL=C.UTF-8", "HOME=/root", "DEBIAN_FRONTEND=noninteractive", "DEBCONF_NONINTERACTIVE_SEEN=true",
           "APT_LISTCHANGES_FRONTEND=none", "NEEDRESTART_SUSPEND=1", "UCF_FORCE_CONFFOLD=1"};
  // Signature / integrity checks are always on: explicit, so a changed apt.conf.d cannot silently turn them off.
  c.args = {"-y", "-q", "-o", "APT::Status-Fd=1", "-o", "Dpkg::Use-Pty=0", "-o", "APT::Get::AllowUnauthenticated=false",
            "-o", "Acquire::AllowInsecureRepositories=false", "-o", "Acquire::AllowDowngradeToInsecureRepositories=false",
            "-o", "Acquire::AllowWeakRepositories=false", "-o", "Dpkg::Options::=--force-confdef", "-o", "Dpkg::Options::=--force-confold"};
  c.args += cfg.extraAptArgs;
  if (refresh) {
    c.args << "update";
    return c;
  }
  auto versionOf = [&](const QString& n) {
    for (const PlanItem& i : plan.installs)
      if (i.name == n) return i.version;
    for (const PlanItem& i : plan.upgrades)
      if (i.name == n) return i.version;
    return QString();
  };
  switch (op) {
    case Op::Install:
    case Op::Upgrade:
      c.args << "install";
      if (op == Op::Upgrade) c.args << "--only-upgrade";
      c.args << "--";
      for (const QString& t : plan.targets) c.args << t + "=" + versionOf(t);  // exactly the version the user confirmed
      break;
    case Op::Remove:
      c.args << "remove" << "--";
      c.args += plan.targets;
      break;
    case Op::UpgradeAll:
      c.args << "upgrade";
      break;
  }
  return c;
}

StatusLine parseStatusLine(const QString& line) {
  StatusLine s;
  const QStringList p = line.split(':');
  if (p.size() < 4) return s;
  bool ok = false;
  const double pct = p[2].trimmed().toDouble(&ok);
  const QString msg = p.mid(3).join(':').trimmed();
  if (p[0] == "dlstatus" && ok) {
    s.kind = StatusLine::Download;
    s.subject = p[1];
    s.percent = pct;
    s.message = msg;
  } else if (p[0] == "pmstatus" && ok) {
    s.kind = StatusLine::Install;
    s.subject = p[1];
    s.percent = pct;
    s.message = msg;
  } else if (p[0] == "pmerror") {
    s.kind = StatusLine::Error;
    s.subject = p[1];
    s.percent = ok ? pct : 0;
    s.message = msg;
  } else if (p[0] == "pmconffile") {
    s.kind = StatusLine::ConfFile;
    s.subject = p[1];
    s.message = msg;
  }
  return s;
}

// ---------------------------------------------------------------- service

PackageService::PackageService(QDBusConnection bus, Authorizer* authorizer, ServiceConfig cfg, QObject* parent)
    : QObject(parent), bus_(std::move(bus)), auth_(authorizer), cfg_(std::move(cfg)) {
  cfg_.catalog.buildAppList = false;
  new PackageManagerAdaptor(this);
  idle_.setSingleShot(true);
  connect(&idle_, &QTimer::timeout, this, [this] {
    if (!busy_) QCoreApplication::quit();
  });
  rearmIdle();
}

PackageService::~PackageService() = default;

bool PackageService::registerOnBus(QString* error) {
  if (!bus_.registerObject(kObjectPath, this, QDBusConnection::ExportAdaptors)) {
    if (error) *error = bus_.lastError().message();
    return false;
  }
  if (!bus_.registerService(kServiceName)) {
    if (error) *error = bus_.lastError().message();
    return false;
  }
  return true;
}

void PackageService::rearmIdle() {
  if (cfg_.idleExitMs > 0) idle_.start(cfg_.idleExitMs);
}

void PackageService::audit(const QString& line) {
  if (cfg_.logPath.isEmpty()) return;
  QDir().mkpath(QFileInfo(cfg_.logPath).absolutePath());
  QFile f(cfg_.logPath);
  if (!f.open(QIODevice::Append | QIODevice::Text)) return;
  f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup);
  QString clean = line;
  clean.replace('\n', ' ').replace('\r', ' ');
  f.write((QDateTime::currentDateTimeUtc().toString(Qt::ISODate) + " " + clean + "\n").toUtf8());
}

void PackageService::fail(const QDBusMessage& msg, const QString& errorName, const QString& text) {
  audit("denied " + errorName + ": " + text);
  bus_.send(msg.createErrorReply("org.screwos.PackageManager1.Error." + errorName, text));
  rearmIdle();
}

void PackageService::authorizeThenRun(const QDBusMessage& msg, std::function<void(const QString&)> run) {
  const QString sender = msg.service();
  if (sender.isEmpty() || !auth_) {
    fail(msg, "NotAuthorized", "The caller could not be identified.");
    return;
  }
  if (busy_) {
    fail(msg, "Busy", "Another package operation is already running.");
    return;
  }
  idle_.stop();
  auth_->check(sender, kPolkitAction, [this, msg, sender, run](bool ok, const QString& err) {
    if (!ok) {
      fail(msg, "NotAuthorized", err.isEmpty() ? "Not authorised." : err);
      return;
    }
    if (busy_) {  // someone else won the race while the password dialog was open
      fail(msg, "Busy", "Another package operation is already running.");
      return;
    }
    QString who = sender;
    if (auto* iface = bus_.interface()) {
      const QDBusReply<uint> uid = iface->serviceUid(sender);
      if (uid.isValid()) who = "uid=" + QString::number(uid.value());
    }
    run(who);
  });
}

void PackageService::start(const QString& opText, const QStringList& targets, const QString& planHash, const QDBusMessage& msg) {
  msg.setDelayedReply(true);
  Op op;
  static const QRegularExpression hashRe("^[0-9a-f]{64}$");
  if (!opFromName(opText, &op)) return fail(msg, "InvalidArgument", "Unknown operation.");
  if (!hashRe.match(planHash).hasMatch()) return fail(msg, "InvalidArgument", "Missing plan identifier.");
  if (op == Op::UpgradeAll ? !targets.isEmpty() : (targets.isEmpty() || targets.size() > 20)) return fail(msg, "InvalidArgument", "Invalid package list.");
  for (const QString& t : targets)
    if (!validPackageName(t)) return fail(msg, "InvalidArgument", "Invalid package name.");

  authorizeThenRun(msg, [this, msg, op, targets, planHash](const QString& who) {
    // The service decides for itself what the operation means, from its own view of the package database.
    AptCatalog catalog(cfg_.catalog);
    if (!catalog.open()) return fail(msg, "Failed", catalog.error());
    const Plan plan = catalog.plan(op, targets);
    if (!plan.ok()) return fail(msg, "Refused", plan.refusal);
    if (plan.hash != planHash) return fail(msg, "PlanMismatch", "The package lists changed since you reviewed this. Review the changes again.");
    opId_ = QString::number(nextId_++);
    busy_ = true;
    audit(QString("%1 start op=%2 id=%3 targets=%4 installs=%5 removes=%6").arg(who, opName(op), opId_, targets.join(','), QString::number(plan.installs.size() + plan.upgrades.size()), QString::number(plan.removes.size())));
    bus_.send(msg.createReply(opId_));
    runCommand(buildCommand(cfg_, op, plan, false), opName(op) + " " + targets.join(' '));
  });
}

void PackageService::refresh(const QDBusMessage& msg) {
  msg.setDelayedReply(true);
  authorizeThenRun(msg, [this, msg](const QString& who) {
    opId_ = QString::number(nextId_++);
    busy_ = true;
    audit(QString("%1 start op=refresh id=%2").arg(who, opId_));
    bus_.send(msg.createReply(opId_));
    runCommand(buildCommand(cfg_, Op::Install, Plan(), true), "refresh package lists");
  });
}

void PackageService::runCommand(const AptCommand& cmd, const QString& description) {
  description_ = description;
  lastError_.clear();
  buf_.clear();
  proc_ = std::make_unique<QProcess>();
  proc_->setProgram(cmd.program);
  proc_->setArguments(cmd.args);
  proc_->setEnvironment(cmd.env);
  proc_->setProcessChannelMode(QProcess::SeparateChannels);
  connect(proc_.get(), &QProcess::readyReadStandardOutput, this, &PackageService::onStdout);
  connect(proc_.get(), &QProcess::readyReadStandardError, this, [this] {
    const QString t = QString::fromUtf8(proc_->readAllStandardError());
    for (const QString& l : t.split('\n', Qt::SkipEmptyParts)) {
      emit logLine(opId_, l);
      if (l.startsWith("E:")) lastError_ = l.mid(2).trimmed();
    }
  });
  connect(proc_.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
    if (e == QProcess::FailedToStart) {
      lastError_ = "apt-get could not be started.";
      onFinished(127, QProcess::CrashExit);
    }
  });
  connect(proc_.get(), &QProcess::finished, this, &PackageService::onFinished);
  emit progress(opId_, "start", 0, "Starting");
  proc_->start();
}

void PackageService::onStdout() {
  buf_ += proc_->readAllStandardOutput();
  int nl;
  while ((nl = buf_.indexOf('\n')) >= 0) {
    const QString line = QString::fromUtf8(buf_.left(nl)).trimmed();
    buf_.remove(0, nl + 1);
    if (line.isEmpty()) continue;
    const StatusLine st = parseStatusLine(line);
    switch (st.kind) {
      case StatusLine::Download: emit progress(opId_, "download", st.percent, st.message); break;
      case StatusLine::Install: emit progress(opId_, "install", st.percent, st.message); break;
      case StatusLine::Error: lastError_ = st.message; emit logLine(opId_, "error: " + st.message); break;
      case StatusLine::ConfFile: emit logLine(opId_, "kept existing configuration: " + st.subject); break;
      case StatusLine::None: emit logLine(opId_, line); break;
    }
  }
}

void PackageService::onFinished(int code, QProcess::ExitStatus st) {
  if (!busy_) return;
  if (proc_) onStdout();
  const bool ok = st == QProcess::NormalExit && code == 0;
  const QString id = opId_;
  QString message = ok ? "Done." : (lastError_.isEmpty() ? QString("apt-get failed (exit code %1).").arg(code) : lastError_);
  audit(QString("finish id=%1 ok=%2 code=%3 %4").arg(id, ok ? "yes" : "no", QString::number(code), description_));
  busy_ = false;
  opId_.clear();
  if (proc_) proc_.release()->deleteLater();
  emit progress(id, "done", 100, ok ? "Done" : "Failed");
  emit finished(id, ok, message);
  rearmIdle();
}

}  // namespace screw::pkg
