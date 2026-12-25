// Service, client and polkit-marshalling tests on a private D-Bus session bus (run via dbus-run-session).
// apt-get is replaced by a recording script; nothing here changes the machine's packages.
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QDBusArgument>
#include <QtTest>
#include <unistd.h>

#include "package_client.h"
#include "package_service.h"

using namespace screw::pkg;

class StubAuth : public Authorizer {
 public:
  bool allow = true;
  QStringList seen;
  int calls = 0;
  void check(const QString& bus, const QString& action, std::function<void(bool, QString)> done) override {
    ++calls;
    seen << bus + "|" + action;
    QTimer::singleShot(0, [=] { done(allow, allow ? QString() : QStringLiteral("denied by test")); });
  }
};

// A fake org.freedesktop.PolicyKit1.Authority that records what it was asked.
class FakeAuthority : public QDBusVirtualObject {
 public:
  QString subjectKind, subjectName, action;
  uint flags = 99;
  bool answer = true;
  bool handleMessage(const QDBusMessage& m, const QDBusConnection& c) override {
    if (m.member() != "CheckAuthorization") return false;
    const QDBusArgument s = m.arguments().at(0).value<QDBusArgument>();
    s.beginStructure();
    s >> subjectKind;
    s.beginMap();
    while (!s.atEnd()) {
      s.beginMapEntry();
      QString k;
      QDBusVariant v;
      s >> k >> v;
      if (k == "name") subjectName = v.variant().toString();
      s.endMapEntry();
    }
    s.endMap();
    s.endStructure();
    action = m.arguments().at(1).toString();
    flags = m.arguments().at(3).toUInt();
    QDBusMessage r = m.createReply();
    QDBusArgument out;
    out.beginStructure();
    out << answer << false;
    out.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QString>());
    out.endMap();
    out.endStructure();
    r << QVariant::fromValue(out);
    c.send(r);
    return true;
  }
  QString introspect(const QString&) const override { return {}; }
};

static QString writeScript(const QString& dir, const QString& name, const QString& body) {
  const QString p = dir + "/" + name;
  QFile f(p);
  f.open(QIODevice::WriteOnly);
  f.write(("#!/bin/sh\n" + body + "\n").toUtf8());
  f.close();
  f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
  return p;
}

class PkgServiceTest : public QObject {
  Q_OBJECT
  QTemporaryDir tmp_;
  QString candidate_;
  Plan plan_;

  ServiceConfig cfg(const QString& script) {
    ServiceConfig c;
    c.aptGet = script;
    c.logPath = tmp_.filePath("pkgd.log");
    c.idleExitMs = 0;
    return c;
  }

 private slots:
  void initTestCase() {
    QVERIFY2(QDBusConnection::sessionBus().isConnected(), "run under dbus-run-session");
    AptCatalog cat;
    QVERIFY(cat.open());
    Query q;
    q.notInstalledOnly = true;
    q.limit = 300;
    for (const AppInfo& a : cat.search(q)) {
      const Plan p = cat.plan(Op::Install, {a.package});
      if (p.ok()) {
        candidate_ = a.package;
        plan_ = p;
        break;
      }
    }
  }

  void commandLineIsFixedAndSafe() {
    Plan p;
    p.op = Op::Install;
    p.targets = {"gimp", "vlc"};
    p.installs = {{"gimp", "2.10", "", 0, 0}, {"vlc", "3.0", "", 0, 0}, {"dep", "1", "", 0, 0}};
    const AptCommand c = buildCommand({}, Op::Install, p, false);
    QCOMPARE(c.program, QString("/usr/bin/apt-get"));
    QVERIFY(c.args.contains("-y"));
    QVERIFY(c.args.contains("APT::Get::AllowUnauthenticated=false"));
    QVERIFY(c.args.contains("Acquire::AllowInsecureRepositories=false"));
    for (const QString& a : c.args) {
      QVERIFY(!a.contains("allow-unauthenticated"));
      QVERIFY(!a.contains("force-yes"));
      QVERIFY(!a.contains("AllowUnauthenticated=true"));
    }
    const int i = static_cast<int>(c.args.indexOf("install"));
    QVERIFY(i > 0);
    QCOMPARE(c.args.mid(i), QStringList({"install", "--", "gimp=2.10", "vlc=3.0"}));
    QVERIFY(c.env.contains("DEBIAN_FRONTEND=noninteractive"));
    QVERIFY(c.env.join(' ').contains("PATH=/usr/sbin:/usr/bin:/sbin:/bin"));
    for (const QString& e : c.env) QVERIFY(!e.startsWith("LD_") && !e.startsWith("APT_CONFIG"));

    Plan r;
    r.op = Op::Remove;
    r.targets = {"gimp"};
    QCOMPARE(buildCommand({}, Op::Remove, r, false).args.mid(-1).last(), QString("gimp"));
    QVERIFY(buildCommand({}, Op::Remove, r, false).args.contains("remove"));
    QVERIFY(buildCommand({}, Op::UpgradeAll, Plan(), false).args.contains("upgrade"));
    QVERIFY(buildCommand({}, Op::Install, Plan(), true).args.last() == "update");
    p.op = Op::Upgrade;
    QVERIFY(buildCommand({}, Op::Upgrade, p, false).args.contains("--only-upgrade"));
  }

  void statusLines() {
    StatusLine s = parseStatusLine("dlstatus:1:42.5:Retrieving file 1 of 3");
    QCOMPARE(s.kind, StatusLine::Download);
    QCOMPARE(s.percent, 42.5);
    s = parseStatusLine("pmstatus:gimp:60.0000:Unpacking gimp (2.10) ...");
    QCOMPARE(s.kind, StatusLine::Install);
    QCOMPARE(s.subject, QString("gimp"));
    QCOMPARE(s.message, QString("Unpacking gimp (2.10) ..."));
    QCOMPARE(parseStatusLine("pmerror:gimp:0:boom: with colon").message, QString("boom: with colon"));
    QCOMPARE(parseStatusLine("Reading package lists...").kind, StatusLine::None);
    QCOMPARE(parseStatusLine("dlstatus:x:notanumber:y").kind, StatusLine::None);
    QCOMPARE(parseStatusLine("").kind, StatusLine::None);
  }

  void polkitAuthorizerMarshalling() {
    QDBusConnection srv = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "fakepk");
    FakeAuthority fa;
    QVERIFY(srv.registerService("test.fake.PolicyKit"));
    QVERIFY(srv.registerVirtualObject("/auth", &fa, QDBusConnection::SubPath));
    QDBusConnection cli = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "pkclient");
    PolkitAuthorizer pa(cli, "test.fake.PolicyKit", "/auth");
    for (bool answer : {true, false}) {
      fa.answer = answer;
      QSignalSpy spy(this, &QObject::objectNameChanged);
      bool got = false, ok = !answer;
      QString err;
      pa.check(":1.77", kPolkitAction, [&](bool a, QString e) { got = true; ok = a; err = e; });
      QTRY_VERIFY_WITH_TIMEOUT(got, 5000);
      QCOMPARE(ok, answer);
      QCOMPARE(fa.subjectKind, QString("system-bus-name"));
      QCOMPARE(fa.subjectName, QString(":1.77"));
      QCOMPARE(fa.action, QString("org.screwos.packagemanager.modify"));
      QCOMPARE(fa.flags, 1u);
      QCOMPARE(err.isEmpty(), answer);
    }
    // authority absent -> denied, never authorised
    PolkitAuthorizer missing(cli, "test.nobody.Here", "/x");
    bool got = false, ok = true;
    missing.check(":1.1", kPolkitAction, [&](bool a, QString) { got = true; ok = a; });
    QTRY_VERIFY_WITH_TIMEOUT(got, 5000);
    QVERIFY(!ok);
    QDBusConnection::disconnectFromBus("fakepk");
    QDBusConnection::disconnectFromBus("pkclient");
  }

  void endToEnd() {
    if (candidate_.isEmpty()) QSKIP("no installable candidate in the package lists");
    const QString argvFile = tmp_.filePath("argv.txt");
    const QString script = writeScript(tmp_.path(), "fake-apt.sh",
        QString("echo \"$@\" > %1\necho dlstatus:1:50.0:Retrieving\necho pmstatus:x:100.0:Installing x\nexit 0").arg(argvFile));
    QDBusConnection srvBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "svc");
    StubAuth auth;
    PackageService svc(srvBus, &auth, cfg(script));
    QString err;
    QVERIFY2(svc.registerOnBus(&err), qPrintable(err));
    QDBusConnection cliBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "cli");
    PackageClient cl(cliBus);

    QSignalSpy rej(&cl, &PackageClient::rejected), started(&cl, &PackageClient::started), fin(&cl, &PackageClient::finished), prog(&cl, &PackageClient::progress);

    // 1. administrator denies -> nothing runs
    auth.allow = false;
    cl.start(plan_);
    QTRY_COMPARE_WITH_TIMEOUT(rej.size(), 1, 10000);
    QCOMPARE(rej.last().at(0).toString(), QString("NotAuthorized"));
    QVERIFY(!QFile::exists(argvFile));
    QCOMPARE(auth.seen.last().section('|', 1), QString("org.screwos.packagemanager.modify"));
    QVERIFY(auth.seen.last().startsWith(":1."));

    // 2. wrong plan hash -> refused after auth, nothing runs
    auth.allow = true;
    Plan bad = plan_;
    bad.hash = QString(64, 'a');
    cl.start(bad);
    QTRY_COMPARE_WITH_TIMEOUT(rej.size(), 2, 10000);
    QCOMPARE(rej.last().at(0).toString(), QString("PlanMismatch"));
    QVERIFY(!QFile::exists(argvFile));

    // 3. a plan for a different package than the hash was made for -> mismatch
    Plan swapped = plan_;
    swapped.targets = {"bash"};
    cl.start(swapped);
    QTRY_COMPARE_WITH_TIMEOUT(rej.size(), 3, 10000);
    QVERIFY(rej.last().at(0).toString() == "Refused" || rej.last().at(0).toString() == "PlanMismatch");
    QVERIFY(!QFile::exists(argvFile));

    // 4. the reviewed plan runs with the exact pinned version
    cl.start(plan_);
    QTRY_COMPARE_WITH_TIMEOUT(fin.size(), 1, 20000);
    QVERIFY(fin.last().at(1).toBool());
    QCOMPARE(started.size(), 1);
    QVERIFY(prog.size() >= 2);
    bool sawDl = false, sawInst = false;
    for (const auto& p : prog) {
      if (p.at(1).toString() == "download") sawDl = true;
      if (p.at(1).toString() == "install") sawInst = true;
    }
    QVERIFY(sawDl && sawInst);
    QFile f(argvFile);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QString argv = QString::fromUtf8(f.readAll());
    QVERIFY(argv.contains("install -- " + candidate_ + "="));
    QVERIFY(argv.contains("AllowUnauthenticated=false"));
    QVERIFY(!svc.currentOperation().size());

    // audit log has caller + result, one line per event
    QFile log(tmp_.filePath("pkgd.log"));
    QVERIFY(log.open(QIODevice::ReadOnly));
    const QString lg = QString::fromUtf8(log.readAll());
    QVERIFY(lg.contains("start op=install"));
    QVERIFY(lg.contains("finish id=") && lg.contains("ok=yes"));
    QVERIFY(lg.contains("denied NotAuthorized"));
    QDBusConnection::disconnectFromBus("cli");
    QDBusConnection::disconnectFromBus("svc");
  }

  void failureIsReported() {
    if (candidate_.isEmpty()) QSKIP("no installable candidate");
    const QString script = writeScript(tmp_.path(), "fail-apt.sh", "echo 'E: Unable to locate package' >&2\nexit 100");
    QDBusConnection srvBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "svc2");
    StubAuth auth;
    PackageService svc(srvBus, &auth, cfg(script));
    QVERIFY(svc.registerOnBus());
    QDBusConnection cliBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "cli2");
    PackageClient cl(cliBus);
    QSignalSpy fin(&cl, &PackageClient::finished);
    cl.start(plan_);
    QTRY_COMPARE_WITH_TIMEOUT(fin.size(), 1, 20000);
    QVERIFY(!fin.last().at(1).toBool());
    QVERIFY(fin.last().at(2).toString().contains("Unable to locate package"));
    QDBusConnection::disconnectFromBus("cli2");
    QDBusConnection::disconnectFromBus("svc2");
  }

  void onlyOneOperationAtATime() {
    if (candidate_.isEmpty()) QSKIP("no installable candidate");
    const QString script = writeScript(tmp_.path(), "slow-apt.sh", "sleep 2\nexit 0");
    QDBusConnection srvBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "svc3");
    StubAuth auth;
    PackageService svc(srvBus, &auth, cfg(script));
    QVERIFY(svc.registerOnBus());
    QDBusConnection c1 = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "cli3a");
    QDBusConnection c2 = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "cli3b");
    PackageClient a(c1), b(c2);
    QSignalSpy started(&a, &PackageClient::started), rej(&b, &PackageClient::rejected), fin(&a, &PackageClient::finished);
    a.start(plan_);
    QTRY_COMPARE_WITH_TIMEOUT(started.size(), 1, 10000);
    b.start(plan_);
    QTRY_COMPARE_WITH_TIMEOUT(rej.size(), 1, 10000);
    QCOMPARE(rej.last().at(0).toString(), QString("Busy"));
    QVERIFY(a.busy());
    a.refresh();  // the busy client refuses locally too
    QTRY_COMPARE_WITH_TIMEOUT(fin.size(), 1, 20000);
    QVERIFY(!a.busy());
    QDBusConnection::disconnectFromBus("cli3a");
    QDBusConnection::disconnectFromBus("cli3b");
    QDBusConnection::disconnectFromBus("svc3");
  }


  // Opt-in (SCREW_PKGD_REAL_APT=1, root only, changes packages!): installs then removes "hello" with the real apt-get.
  void realApt() {
    if (qEnvironmentVariable("SCREW_PKGD_REAL_APT") != "1" || geteuid() != 0) QSKIP("set SCREW_PKGD_REAL_APT=1 as root to run against real apt-get");
    QDBusConnection srvBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "svc5");
    StubAuth auth;
    ServiceConfig c;
    c.logPath = tmp_.filePath("real.log");
    c.idleExitMs = 0;
    PackageService svc(srvBus, &auth, c);
    QVERIFY(svc.registerOnBus());
    QDBusConnection cb = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "cli5");
    PackageClient cl(cb);
    AptCatalog cat;
    QVERIFY(cat.open());
    QSignalSpy fin(&cl, &PackageClient::finished), rej(&cl, &PackageClient::rejected), prog(&cl, &PackageClient::progress);
    const Plan inst = cat.plan(Op::Install, {"hello"});
    QVERIFY2(inst.ok(), qPrintable(inst.refusal));
    cl.start(inst);
    QTRY_COMPARE_WITH_TIMEOUT(fin.size(), 1, 300000);
    QVERIFY2(fin.last().at(1).toBool(), qPrintable(fin.last().at(2).toString()));
    qInfo() << "install progress events:" << prog.size();
    AptCatalog after;
    QVERIFY(after.open());
    QVERIFY(after.info("hello").installed);
    const Plan rm = after.plan(Op::Remove, {"hello"});
    QVERIFY2(rm.ok(), qPrintable(rm.refusal));
    cl.start(rm);
    QTRY_COMPARE_WITH_TIMEOUT(fin.size(), 2, 300000);
    QVERIFY2(fin.last().at(1).toBool(), qPrintable(fin.last().at(2).toString()));
    AptCatalog gone;
    QVERIFY(gone.open());
    QVERIFY(!gone.info("hello").installed);
    QDBusConnection::disconnectFromBus("cli5");
    QDBusConnection::disconnectFromBus("svc5");
  }

  void invalidArgumentsRejectedBeforeAuth() {
    const QString script = writeScript(tmp_.path(), "noop.sh", "exit 0");
    QDBusConnection srvBus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "svc4");
    StubAuth auth;
    PackageService svc(srvBus, &auth, cfg(script));
    QVERIFY(svc.registerOnBus());
    QDBusConnection c = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "cli4");
    struct Case { QString op; QStringList t; QString hash; };
    const QString good(64, 'a');
    const QList<Case> cases{{"format-disk", {"gimp"}, good}, {"install", {"--yes"}, good}, {"install", {"a; rm -rf /"}, good}, {"install", {}, good},
                            {"install", {"gimp"}, "short"}, {"install", {"gimp"}, QString(64, 'Z')}, {"upgrade-all", {"gimp"}, good}};
    for (const Case& k : cases) {
      QDBusMessage m = QDBusMessage::createMethodCall(kServiceName, kObjectPath, kInterface, "Start");
      m << k.op << k.t << k.hash;
      const QDBusMessage r = c.call(m, QDBus::BlockWithGui, 10000);
      QCOMPARE(r.type(), QDBusMessage::ErrorMessage);
      QVERIFY2(r.errorName() == "org.screwos.PackageManager1.Error.InvalidArgument", qPrintable(k.op + " " + r.errorName() + r.errorMessage()));
    }
    QCOMPARE(auth.calls, 0);  // never even asked polkit
    QDBusConnection::disconnectFromBus("cli4");
    QDBusConnection::disconnectFromBus("svc4");
  }
};

QTEST_MAIN(PkgServiceTest)
#include "test_pkg_service.moc"
