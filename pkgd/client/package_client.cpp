#include "package_client.h"

#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace screw::pkg {

static const char* kSvc = "org.screwos.PackageManager";
static const char* kPath = "/org/screwos/PackageManager";
static const char* kIface = "org.screwos.PackageManager1";

PackageClient::PackageClient(QDBusConnection bus, QObject* parent) : QObject(parent), bus_(std::move(bus)) {
  bus_.connect(kSvc, kPath, kIface, "Progress", this, SLOT(onProgress(QString, QString, double, QString)));
  bus_.connect(kSvc, kPath, kIface, "Log", this, SLOT(onLog(QString, QString)));
  bus_.connect(kSvc, kPath, kIface, "Finished", this, SLOT(onFinished(QString, bool, QString)));
}

void PackageClient::start(const Plan& plan) {
  if (!plan.ok() || plan.hash.isEmpty()) {
    emit rejected("Refused", plan.refusal.isEmpty() ? "Nothing to do." : plan.refusal);
    return;
  }
  call("Start", {opName(plan.op), plan.targets, plan.hash});
}

void PackageClient::refresh() { call("Refresh", {}); }

void PackageClient::call(const QString& method, const QVariantList& args) {
  if (busy()) {
    emit rejected("Busy", "Another package operation is already running.");
    return;
  }
  if (!bus_.isConnected()) {
    emit rejected("Unavailable", "The system bus is not available.");
    return;
  }
  QDBusMessage m = QDBusMessage::createMethodCall(kSvc, kPath, kIface, method);
  m.setArguments(args);
  m.setInteractiveAuthorizationAllowed(true);
  pending_ = true;
  // The reply arrives only after the administrator answered the password dialog: allow plenty of time.
  auto* w = new QDBusPendingCallWatcher(bus_.asyncCall(m, 15 * 60 * 1000), this);
  connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
    w->deleteLater();
    pending_ = false;
    QDBusPendingReply<QString> r = *w;
    if (r.isError()) {
      QString name = r.error().name();
      name = name.startsWith("org.screwos.PackageManager1.Error.") ? name.section('.', -1) : QStringLiteral("Unavailable");
      QString text = r.error().message();
      if (name == "Unavailable") text = "The package service is not available: " + text;
      emit rejected(name, text);
      return;
    }
    if (currentOp_.isEmpty()) currentOp_ = r.value();  // may already have been cleared by a very fast Finished
    emit started(r.value());
  });
}

void PackageClient::onProgress(const QString& id, const QString& phase, double pct, const QString& msg) {
  if (currentOp_.isEmpty() && pending_) currentOp_ = id;  // signal can beat the method reply
  if (id == currentOp_) emit progress(id, phase, pct, msg);
}

void PackageClient::onLog(const QString& id, const QString& line) {
  if (id == currentOp_) emit log(id, line);
}

void PackageClient::onFinished(const QString& id, bool ok, const QString& msg) {
  if (id != currentOp_) return;
  currentOp_.clear();
  emit finished(id, ok, msg);
}

}  // namespace screw::pkg
