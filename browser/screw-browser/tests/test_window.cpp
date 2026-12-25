// GUI test: the real BrowserApp/BrowserWindow (tabs, address bar, shortcuts, bookmarks, history, private mode) on the offscreen platform.
#include <QApplication>
#include <QDir>
#include <QStandardPaths>
#include <QtTest>

#include "app.h"
#include "browserwindow.h"
#include "http_server.h"
#include "webview.h"

using namespace screwb;

class WindowTest : public QObject {
  Q_OBJECT
  BrowserApp* app_ = nullptr;
  HttpServer http_;
  QString shots_ = qEnvironmentVariable("SCREWB_SHOTS");

  void shot(QWidget* w, const QString& name) {
    if (shots_.isEmpty()) return;
    QDir().mkpath(shots_);
    QTest::qWait(400);
    w->grab().save(shots_ + "/" + name + ".png");
  }
  void waitLoaded(BrowserWindow* w) {
    QTRY_VERIFY_WITH_TIMEOUT(w->currentView() && !w->currentView()->page()->isLoading(), 30000);
  }
  void key(QWidget* w, Qt::Key k, Qt::KeyboardModifiers m = {}) { QTest::keyClick(w, k, m); }

 private slots:
  void initTestCase() {
    QStandardPaths::setTestModeEnabled(true);
    QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).removeRecursively();
    QDir(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)).removeRecursively();
    app_ = new BrowserApp(this);
    QVERIFY(app_->settings()->set("theme", "light"));
  }

  void opensWithHomePageAndTabs() {
    BrowserWindow* w = app_->newWindow(false);
    w->show();
    QVERIFY(QTest::qWaitForWindowExposed(w));
    QCOMPARE(w->tabCount(), 1);
    QTRY_VERIFY_WITH_TIMEOUT(w->currentView()->url().host() == "home", 20000);
    waitLoaded(w);
    QTRY_COMPARE_WITH_TIMEOUT(w->currentView()->title(), QString("New tab"), 10000);
    shot(w, "01-home-light");
    w->activateWindow();
    QTRY_VERIFY(w->isActiveWindow());
    key(w, Qt::Key_T, Qt::ControlModifier);
    QCOMPARE(w->tabCount(), 2);
    key(w, Qt::Key_W, Qt::ControlModifier);
    QCOMPARE(w->tabCount(), 1);
    w->createTab(QUrl("kry://news"), true);  // background tab
    QCOMPARE(w->tabCount(), 2);
    QCOMPARE(w->currentView()->url().host(), QString("home"));
    w->close();
  }

  void browsingHistoryBookmarksFind() {
    BrowserWindow* w = app_->newWindow(false, QUrl(http_.url("/page")));
    w->show();
    QVERIFY(QTest::qWaitForWindowExposed(w));
    w->activateWindow();
    QTRY_COMPARE_WITH_TIMEOUT(w->currentView()->title(), QString("Plain site"), 20000);
    waitLoaded(w);
    QTRY_VERIFY_WITH_TIMEOUT(!app_->db()->history("", 5).isEmpty(), 10000);   // recorded in the normal window
    QCOMPARE(app_->db()->history("", 5).first().title, QString("Plain site"));
    // bookmark toggle
    const QUrl u = w->currentView()->url();
    key(w, Qt::Key_D, Qt::ControlModifier);
    QVERIFY(app_->db()->isBookmarked(u));
    key(w, Qt::Key_D, Qt::ControlModifier);
    QVERIFY(!app_->db()->isBookmarked(u));
    key(w, Qt::Key_D, Qt::ControlModifier);
    QVERIFY(app_->db()->isBookmarked(u));
    // find in page
    key(w, Qt::Key_F, Qt::ControlModifier);
    auto* fb = w->findChild<FindBar*>();
    QVERIFY(fb && fb->isVisible());
    QTest::keyClicks(fb->edit(), "needle");
    shot(w, "02-website-find");
    key(fb->edit(), Qt::Key_Escape);
    QTRY_VERIFY(!fb->isVisible());
    // zoom
    const double z0 = w->currentView()->zoomFactor();
    key(w, Qt::Key_Plus, Qt::ControlModifier);
    QVERIFY(w->currentView()->zoomFactor() > z0);
    key(w, Qt::Key_0, Qt::ControlModifier);
    QCOMPARE(w->currentView()->zoomFactor(), 1.0);
    // address bar: typing a search sends a search request, an internal name opens the internal page
    w->navigate("kry:history");
    QTRY_COMPARE_WITH_TIMEOUT(w->currentView()->url().host(), QString("history"), 20000);
    w->navigate("some words to search");
    QTRY_VERIFY_WITH_TIMEOUT(w->currentView()->page()->requestedUrl().host() == "duckduckgo.com", 10000);
    // close tab then reopen it
    w->createTab(QUrl(http_.url("/page?second")), false);
    QTRY_COMPARE_WITH_TIMEOUT(w->currentView()->title(), QString("Plain site"), 20000);
    key(w, Qt::Key_W, Qt::ControlModifier);
    QCOMPARE(w->tabCount(), 1);
    key(w, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(w->tabCount(), 2);
    QTRY_COMPARE_WITH_TIMEOUT(w->currentView()->url().query(), QString("second"), 10000);
    // F11 hides the chrome
    key(w, Qt::Key_F11);
    QTRY_VERIFY(w->isFullScreen());
    key(w, Qt::Key_F11);
    QTRY_VERIFY(!w->isFullScreen());
    w->close();
  }

  void privateWindowLeavesNoTraceAndIsolatesProfile() {
    const int before = app_->db()->history("", 100).size();
    BrowserWindow* p = app_->newWindow(true, QUrl(http_.url("/page?private")));
    p->show();
    QVERIFY(QTest::qWaitForWindowExposed(p));
    QVERIFY(p->isPrivate());
    QVERIFY(p->profile()->isOffTheRecord());
    QVERIFY(p->profile() != app_->profile());
    QVERIFY(!app_->profile()->isOffTheRecord());
    QTRY_COMPARE_WITH_TIMEOUT(p->currentView()->title(), QString("Plain site"), 20000);
    waitLoaded(p);
    QTest::qWait(500);
    QCOMPARE(app_->db()->history("", 100).size(), before);  // nothing recorded
    QVERIFY(p->windowTitle().contains("Private"));
    shot(p, "03-private");
    // internal pages work in private windows too
    p->navigate("kry://about");
    QTRY_COMPARE_WITH_TIMEOUT(p->currentView()->url().host(), QString("about"), 20000);
    p->close();
  }

  void themeSwitchRestylesTheWindow() {
    BrowserWindow* w = app_->newWindow(false);
    w->show();
    QVERIFY(QTest::qWaitForWindowExposed(w));
    waitLoaded(w);
    const QColor light = w->palette().color(QPalette::Window);
    QVERIFY(app_->settings()->set("theme", "dark"));
    QTRY_VERIFY(w->palette().color(QPalette::Window) != light);
    QVERIFY(w->palette().color(QPalette::Window).lightness() < 80);
    w->navigate("kry://settings");
    QTRY_COMPARE_WITH_TIMEOUT(w->currentView()->url().host(), QString("settings"), 20000);
    waitLoaded(w);
    shot(w, "04-settings-dark");
    w->navigate("kry://home");
    waitLoaded(w);
    shot(w, "05-home-dark");
    QVERIFY(app_->settings()->set("theme", "light"));
    w->close();
  }

  // Every internal page renders in both themes (screenshots only when SCREWB_SHOTS is set).
  void internalPagesRenderInBothThemes() {
    BrowserWindow* w = app_->newWindow(false);
    w->show();
    QVERIFY(QTest::qWaitForWindowExposed(w));
    for (const char* theme : {"light", "dark"}) {
      QVERIFY(app_->settings()->set("theme", theme));
      for (const char* page : {"home", "history", "news", "bookmarks", "downloads", "settings", "about"}) {
        w->navigate(QString("kry://") + page);
        QTRY_COMPARE_WITH_TIMEOUT(w->currentView()->url().host(), QString(page), 20000);
        waitLoaded(w);
        shot(w, QString("page-%1-%2").arg(page, theme));
      }
    }
    QVERIFY(app_->settings()->set("theme", "light"));
    w->close();
  }

  void externalUrlsOpenInRunningBrowser() {
    const int n = app_->windows().size();
    app_->openUrls({http_.url("/page?external")});
    QTest::qWait(300);
    BrowserWindow* target = nullptr;
    for (auto& w : app_->windows()) if (w && !w->isPrivate() && w->currentView() && w->currentView()->url().query() == "external") target = w;
    QVERIFY(target);
    Q_UNUSED(n);
    target->close();
  }
};

int main(int argc, char** argv) {
  KrySchemeHandler::registerScheme();
  QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
  QApplication app(argc, argv);
  WindowTest t;
  return QTest::qExec(&t, argc, argv);
}
#include "test_window.moc"
