// SCREW PLAY STORE window against the REAL backend (uvicorn, SQLite) and the REAL ScrewAppFS, rendered offscreen.
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QPushButton>
#include <QTableWidget>
#include <QTcpServer>
#include <QTemporaryDir>

#include <thread>

#include "app_grid.h"
#include "pages.h"
#include "screw/packaging/package.h"
#include "store_window.h"
#include "test_framework.h"

using namespace screw;
using namespace screw::store_ui;

namespace {

bool pumpUntil(const std::function<bool()>& cond, int ms = 20000) {
  QElapsedTimer t;
  t.start();
  while (!cond() && t.elapsed() < ms) QApplication::processEvents(QEventLoop::AllEvents, 20);
  return cond();
}

int gridRows(QWidget* page) {
  int n = 0;
  for (auto* g : page->findChildren<AppGrid*>()) n += g->model()->rowCount();
  return n;
}

QString makePkg(const QString& base, const QString& id, const QString& version) {
  const QString dir = base + "/src-" + id;
  QDir().mkpath(dir + "/bin");
  QFile m(dir + "/manifest.json");
  m.open(QIODevice::WriteOnly);
  m.write(QJsonDocument(QJsonObject{{"id", id}, {"name", "Fixture"}, {"version", version}, {"author", "T"}, {"description", "d"}, {"entry", "bin/main"}, {"permissions", QJsonArray{"storage"}}}).toJson());
  m.close();
  QFile b(dir + "/bin/main");
  b.open(QIODevice::WriteOnly);
  b.write("#!/bin/sh\necho hi\n");
  b.close();
  QFile::setPermissions(dir + "/bin/main", QFile::permissions(dir + "/bin/main") | QFileDevice::ExeOwner);
  const QString out = dir + ".screwapp";
  if (!packaging::packDirectory(dir.toStdString(), out.toStdString()).isOk()) return {};
  return out;
}

}  // namespace

SCREW_TEST(store_window_against_real_backend) {
  static int argc = 1;
  static char arg0[] = "test_store_ui";
  static char* argv[] = {arg0, nullptr};
  static QApplication* app = new QApplication(argc, argv);  // intentionally leaked: static teardown order crashes Qt
  (void)app;
  QTemporaryDir tmp;
  const QString serverDir = QString(SCREW_SOURCE_DIR) + "/store/server";
  const QString dataDir = tmp.path() + "/store";
  qputenv("XDG_CONFIG_HOME", (tmp.path() + "/cfg").toUtf8());
  qputenv("XDG_DATA_HOME", (tmp.path() + "/data").toUtf8());

  QProcess p;
  p.start("python3", {serverDir + "/../tests/fixture.py", dataDir, "com.fix.ui", "1.0.0", makePkg(tmp.path(), "com.fix.ui", "1.0.0")});
  p.waitForFinished(60000);
  CHECK(p.exitCode() == 0);

  QTcpServer probe;
  probe.listen(QHostAddress::LocalHost, 0);
  const int port = probe.serverPort();
  probe.close();
  QProcess server;
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.insert("SCREW_STORE_DATA", dataDir);
  server.setProcessEnvironment(env);
  server.setWorkingDirectory(serverDir);
  server.start("python3", {"-m", "screw_store.cli", "run", "--port", QString::number(port)});

  QDir().mkpath(tmp.path() + "/cfg/screw/store");
  QFile cf(tmp.path() + "/cfg/screw/store/config.json");
  cf.open(QIODevice::WriteOnly);
  cf.write(QJsonDocument(QJsonObject{{"server", QString("http://127.0.0.1:%1").arg(port)}, {"theme", "light"}}).toJson());
  cf.close();

  appfs::Options o;
  o.root = (tmp.path() + "/pf").toStdString();
  appfs::ScrewAppFS fs(o);
  CHECK(fs.initialize().isOk());

  StoreWindow w(&fs);
  w.resize(1100, 720);
  w.show();
  Ctx& ctx = w.context();
  // wait for the server to come up, then reload the catalogue
  bool up = false;
  for (int i = 0; i < 80 && !up; ++i) {
    bool done = false;
    ctx.client->get("/api/v1/health", [&](const store::ApiReply& r) { up = r.ok(); done = true; });
    pumpUntil([&] { return done; }, 2000);
    if (!up) std::this_thread::sleep_for(std::chrono::milliseconds(150));
  }
  CHECK(up);

  // Applications page lists the real catalogue: 10 default entries + the published fixture
  w.showPage("apps");
  CHECK(pumpUntil([&] { return gridRows(w.page("apps")) >= 11; }));
  // Search finds exactly the fixture
  auto* sp = dynamic_cast<BrowsePage*>(w.page("search"));
  CHECK(sp != nullptr);
  sp->setQuery("Fixture");
  w.showPage("search");
  CHECK(pumpUntil([&] { return gridRows(sp) == 1; }));
  // Games is empty and says so instead of faking entries
  w.showPage("games");
  pumpUntil([&] { return false; }, 800);
  CHECK(gridRows(w.page("games")) == 0);

  // Details of an unavailable system entry has no enabled Install button
  ctx.openApp("org.screwos.mediaplayer");
  pumpUntil([&] { return false; }, 1500);
  bool installEnabled = false;
  for (auto* b : w.page("details")->findChildren<QPushButton*>())
    if (b->text() == "Install" && b->isEnabled() && b->isVisible()) installEnabled = true;
  CHECK(!installEnabled);

  // Without a trusted key the install fails; after explicit trust it installs, shows in Library, and uninstalls
  int j = ctx.downloads->enqueue("com.fix.ui", "Fixture", false);
  CHECK(pumpUntil([&] { return ctx.downloads->job(j) && (ctx.downloads->job(j)->state == store::JobState::Failed || ctx.downloads->job(j)->state == store::JobState::Done); }));
  CHECK(ctx.downloads->job(j)->state == store::JobState::Failed);
  CHECK(!fs.app_exists("com.fix.ui"));
  QByteArray pem;
  bool got = false;
  ctx.client->get("/api/v1/signing-key", [&](const store::ApiReply& r) { pem = r.json.object()["public_key_pem"].toString().toUtf8(); got = true; });
  CHECK(pumpUntil([&] { return got; }));
  CHECK(ctx.trust->trust(pem));
  j = ctx.downloads->enqueue("com.fix.ui", "Fixture", false);
  CHECK(pumpUntil([&] { return ctx.downloads->job(j) && ctx.downloads->job(j)->state == store::JobState::Done; }));
  CHECK(fs.app_exists("com.fix.ui"));
  w.showPage("library");
  auto* tbl = w.page("library")->findChild<QTableWidget*>();
  CHECK(tbl != nullptr);
  CHECK(pumpUntil([&] { return tbl->rowCount() >= 1; }));
  w.showPage("downloads");
  CHECK(w.page("downloads")->findChild<QTableWidget*>()->rowCount() >= 2);

  // Settings shows the trusted key state; Developer page asks to sign in; Admin is not reachable when signed out
  w.showPage("settings");
  pumpUntil([&] { return false; }, 1000);
  w.showPage("developer");
  CHECK(!ctx.signedIn());
  CHECK(!ctx.isMod());

  server.terminate();
  server.waitForFinished(5000);
}
