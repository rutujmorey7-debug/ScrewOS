// End-to-end tests of the SCREW PLAY STORE client core against the REAL backend (uvicorn subprocess, SQLite, real signing)
// and the REAL ScrewAppFS: trust, signed download, verification failures, install, update, rollback, uninstall, dependencies, resume.
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <unistd.h>
#include <QFile>
#include <QJsonArray>
#include <QNetworkReply>
#include <QJsonObject>
#include <QProcess>
#include <QTcpServer>
#include <QTemporaryDir>

#include <thread>

#include "download_manager.h"
#include "installer.h"
#include "screw/packaging/package.h"
#include "signature.h"
#include "store_client.h"
#include "test_framework.h"

using namespace screw;
using namespace screw::store;

namespace {

bool pumpUntil(const std::function<bool()>& cond, int ms = 20000) {
  QElapsedTimer t;
  t.start();
  while (!cond() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  return cond();
}

struct Env {
  QTemporaryDir tmp;
  QString serverDir = QString(SCREW_SOURCE_DIR) + "/store/server";
  QString dataDir, root, cfg;
  QProcess server;
  int port = 0;
  std::unique_ptr<appfs::ScrewAppFS> fs;
  std::unique_ptr<TrustStore> trust;
  std::unique_ptr<Installer> inst;
  std::unique_ptr<StoreClient> client;
  std::unique_ptr<DownloadManager> dm;

  QString makePkg(const QString& id, const QString& version, const QString& payload = "echo hi") {
    const QString dir = tmp.path() + "/src-" + id + "-" + version;
    QDir().mkpath(dir + "/bin");
    QDir().mkpath(dir + "/resources");
    QFile m(dir + "/manifest.json");
    m.open(QIODevice::WriteOnly);
    m.write(QJsonDocument(QJsonObject{{"id", id}, {"name", "Fix " + id}, {"version", version}, {"author", "T"}, {"description", "d"}, {"entry", "bin/main"}, {"icon", "resources/icon.png"},
                                      {"permissions", QJsonArray{"storage"}}}).toJson());
    m.close();
    QFile b(dir + "/bin/main");
    b.open(QIODevice::WriteOnly);
    b.write("#!/bin/sh\n" + payload.toUtf8() + "\n");
    b.close();
    QFile::setPermissions(dir + "/bin/main", QFile::permissions(dir + "/bin/main") | QFileDevice::ExeOwner);
    QFile i(dir + "/resources/icon.png");
    i.open(QIODevice::WriteOnly);
    i.write("\x89PNG\r\n\x1a\n");
    i.close();
    const QString out = dir + ".screwapp";
    const auto st = packaging::packDirectory(dir.toStdString(), out.toStdString());
    if (!st.isOk()) qWarning("pack: %s", st.message().c_str());
    return out;
  }

  bool publish(const QString& id, const QString& version, const QStringList& extra = {}, const QString& payload = "echo hi") {
    QProcess p;
    p.start("python3", QStringList{serverDir + "/../tests/fixture.py", dataDir, id, version, makePkg(id, version, payload)} + extra);
    p.waitForFinished(60000);
    if (p.exitCode() != 0) qWarning("fixture: %s", qPrintable(p.readAllStandardError() + p.readAllStandardOutput()));
    return p.exitCode() == 0;
  }

  bool start() {
    dataDir = tmp.path() + "/store";
    root = tmp.path() + "/pf";
    cfg = tmp.path() + "/cfg";
    // create the DB and signing key by publishing the first fixture package before the server starts
    if (!publish("com.fix.base", "1.0.0")) return false;
    QTcpServer probe;
    probe.listen(QHostAddress::LocalHost, 0);
    port = probe.serverPort();
    probe.close();
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("SCREW_STORE_DATA", dataDir);
    server.setProcessEnvironment(env);
    server.setWorkingDirectory(serverDir);
    server.start("python3", {"-m", "screw_store.cli", "run", "--port", QString::number(port)});
    client = std::make_unique<StoreClient>();
    QString why;
    if (!client->setServer(QUrl(QString("http://127.0.0.1:%1").arg(port)), &why)) return false;
    bool up = false;
    for (int i = 0; i < 100 && !up; ++i) {
      bool done = false;
      client->get("/api/v1/health", [&](const ApiReply& r) { up = r.ok(); done = true; });
      pumpUntil([&] { return done; }, 2000);
      if (!up) std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    appfs::Options o;
    o.root = root.toStdString();
    fs = std::make_unique<appfs::ScrewAppFS>(o);
    if (!fs->initialize().isOk()) return false;
    trust = std::make_unique<TrustStore>(tmp.path() + "/sys-keys", cfg + "/keys");
    inst = std::make_unique<Installer>(fs.get(), trust.get());
    dm = std::make_unique<DownloadManager>(client.get(), inst.get(), cfg + "/store");
    return up;
  }

  QByteArray storeKey() {
    QByteArray pem;
    bool done = false;
    client->get("/api/v1/signing-key", [&](const ApiReply& r) { pem = r.json.object()["public_key_pem"].toString().toUtf8(); done = true; });
    pumpUntil([&] { return done; });
    return pem;
  }

  const Job* run(const QString& id, bool update = false) {
    const int j = dm->enqueue(id, id, update);
    pumpUntil([&] {
      const Job* x = dm->job(j);
      return x && (x->state == JobState::Done || x->state == JobState::Failed || x->state == JobState::Canceled);
    });
    return dm->job(j);
  }
  ~Env() {
    server.terminate();
    if (!server.waitForFinished(3000)) server.kill();
  }
};

}  // namespace

SCREW_TEST(store_end_to_end) {
  static int argc = 1;
  static char name[] = "test_store_core";
  static char* argv[] = {name, nullptr};
  static QCoreApplication app(argc, argv);
  Env e;
  CHECK(e.start());
  CHECK(e.client->setServer(QUrl("http://example.com")) == false);  // plain http to a non-loopback host is refused
  CHECK(e.client->setServer(QUrl("ftp://example.com")) == false);
  CHECK(e.client->setServer(QUrl(QString("http://127.0.0.1:%1").arg(e.port))));
  e.dm->setSystemApps({"org.screwos.settings"});
  CHECK(e.publish("com.fix.base", "1.0.0") == false);  // duplicate version is refused by the store: versions are immutable

  // Catalogue is real: the unpublished entries cannot be installed.
  const Job* na = e.run("org.screwos.mediaplayer");
  CHECK(na->state == JobState::Failed);
  CHECK(na->error.contains("Not built yet"));

  // No trusted key -> the download is verified and REFUSED; nothing is installed.
  const Job* untrusted = e.run("com.fix.base");
  CHECK(untrusted->state == JobState::Failed);
  CHECK(untrusted->error.contains("trusted store key"));
  CHECK(!e.fs->app_exists("com.fix.base"));
  CHECK(!QFile::exists(untrusted->packagePath));  // failed package is deleted

  // A key that is not the store's: signature mismatch.
  QProcess ssl;
  ssl.start("sh", {"-c", "openssl genpkey -algorithm ED25519 | openssl pkey -pubout"});
  ssl.waitForFinished();
  const QByteArray otherPub = ssl.readAllStandardOutput();
  CHECK(!otherPub.isEmpty());
  CHECK(e.trust->trust(otherPub));
  const Job* wrong = e.run("com.fix.base");
  CHECK(wrong->state == JobState::Failed);
  CHECK(wrong->error.contains("signature does not match"));
  CHECK(!e.fs->app_exists("com.fix.base"));

  // Explicitly trust the store key (the UI shows the fingerprint first), then install for real.
  const QByteArray key = e.storeKey();
  CHECK(keyFingerprint(key).startsWith("SHA256:"));
  CHECK(!e.trust->isTrusted(key));
  CHECK(e.trust->trust(key));
  CHECK(e.trust->isTrusted(key));
  const Job* ok = e.run("com.fix.base");
  CHECK(ok->state == JobState::Done);
  CHECK(e.fs->app_exists("com.fix.base"));
  CHECK(e.inst->installedVersion("com.fix.base") == "1.0.0");
  CHECK(QFile::exists(ok->packagePath + ".meta.json"));   // kept for offline reinstall
  // already installed -> second install is a clear error, not a duplicate
  CHECK(e.run("com.fix.base")->state == JobState::Failed);

  // Real launch of the installed app (as the current non-root user, by appfs).
  appfs::LaunchOptions lo;
  lo.wait = true;
  const auto launched = e.fs->launch_app("com.fix.base", lo);
  CHECK(launched.ok() || getuid() == 0);
  if (launched.ok()) CHECK(launched.value.exitCode == 0);

  // Update 1.0.0 -> 1.1.0 with update check + changelog from the server.
  CHECK(e.publish("com.fix.base", "1.1.0"));
  QJsonObject upd;
  bool done = false;
  e.client->send("POST", "/api/v1/updates/check", {{"installed", QJsonArray{QJsonObject{{"app_id", "com.fix.base"}, {"version", "1.0.0"}}}}}, [&](const ApiReply& r) { upd = r.json.object(); done = true; });
  pumpUntil([&] { return done; });
  CHECK(upd["updates"].toArray().size() == 1);
  CHECK(upd["updates"].toArray()[0].toObject()["latest"].toString() == "1.1.0");
  CHECK(e.run("com.fix.base", true)->state == JobState::Done);
  CHECK(e.inst->installedVersion("com.fix.base") == "1.1.0");

  // Rollback to the backup made before the update.
  const OpResult rb = e.inst->rollback("com.fix.base");
  CHECK(rb.ok);
  CHECK(e.inst->installedVersion("com.fix.base") == "1.0.0");

  // Uninstall.
  CHECK(e.inst->uninstall("com.fix.base", true).ok);
  CHECK(!e.fs->app_exists("com.fix.base"));

  // Tampered package on the server: checksum mismatch, nothing installed, bad file removed.
  CHECK(e.publish("com.fix.bad", "1.0.0", {"--tamper"}));
  const Job* bad = e.run("com.fix.bad");
  CHECK(bad->state == JobState::Failed);
  CHECK(bad->error.contains("checksum mismatch") || bad->error.contains("corrupted"));
  CHECK(!e.fs->app_exists("com.fix.bad"));

  // Dependency resolution: app depends on base (not installed now) -> base is installed first.
  CHECK(e.publish("com.fix.app", "1.0.0", {"--dep=com.fix.base:1.0.0"}));
  const Job* dep = e.run("com.fix.app");
  CHECK(dep->state == JobState::Done);
  CHECK(e.fs->app_exists("com.fix.base"));
  CHECK(e.fs->app_exists("com.fix.app"));

  // Missing dependency that the catalogue does not have -> understandable failure, nothing installed.
  CHECK(e.publish("com.fix.orphan", "1.0.0", {"--dep=com.fix.nothere:1.0.0"}));
  const Job* orphan = e.run("com.fix.orphan");
  CHECK(orphan->state == JobState::Failed);
  CHECK(!e.fs->app_exists("com.fix.orphan"));
  CHECK(!e.fs->app_exists("com.fix.nothere"));

  // Resume: a half-downloaded .part file continues with an HTTP Range request and still verifies.
  CHECK(e.publish("com.fix.big", "1.0.0", {}, QString("echo ") + QString(300000, 'x')));
  QByteArray full;
  bool d2 = false;
  e.client->get("/api/v1/apps/com.fix.big/versions/1.0.0/meta", [&](const ApiReply&) { d2 = true; });
  pumpUntil([&] { return d2; });
  QNetworkReply* rep = e.client->network()->get(e.client->request("/api/v1/apps/com.fix.big/versions/1.0.0/download"));
  pumpUntil([&] { return rep->isFinished(); });
  full = rep->readAll();
  rep->deleteLater();
  CHECK(full.size() > 100000);
  QDir().mkpath(e.dm->packagesDir());
  QFile part(e.dm->packagesDir() + "/com.fix.big-1.0.0.screwapp.part");
  part.open(QIODevice::WriteOnly);
  part.write(full.left(full.size() / 2));
  part.close();
  const Job* resumed = e.run("com.fix.big");
  CHECK(resumed->state == JobState::Done);
  CHECK(e.fs->app_exists("com.fix.big"));

  // Offline reinstall from the kept package + signature sidecar (no network involved).
  CHECK(e.inst->uninstall("com.fix.big", true).ok);
  QFile side(e.dm->packagesDir() + "/com.fix.big-1.0.0.screwapp.meta.json");
  CHECK(side.open(QIODevice::ReadOnly));
  const PackageMeta meta = PackageMeta::fromJson(QJsonDocument::fromJson(side.readAll()).object());
  e.client->setServer(QUrl("http://127.0.0.1:1"));  // unreachable on purpose
  CHECK(e.inst->install(e.dm->packagesDir() + "/com.fix.big-1.0.0.screwapp", meta).ok);
  CHECK(e.fs->app_exists("com.fix.big"));
  // ...but a modified offline file is refused.
  CHECK(e.inst->uninstall("com.fix.big", true).ok);
  QFile pk(e.dm->packagesDir() + "/com.fix.big-1.0.0.screwapp");
  pk.open(QIODevice::Append);
  pk.write("x");
  pk.close();
  CHECK(!e.inst->install(pk.fileName(), meta).ok);
  CHECK(!e.fs->app_exists("com.fix.big"));

  // History persists across restarts.
  DownloadManager again(e.client.get(), e.inst.get(), e.cfg + "/store");
  CHECK(again.jobs().size() >= 8);
}
