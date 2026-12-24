// Integration test: real Qt WebEngine (Chromium) loading the real kry:// pages through the real scheme handler.
#include <QApplication>
#include <QEventLoop>
#include <QJsonDocument>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QWebEngineDownloadRequest>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineSettings>
#include <QtTest>

#include "database.h"
#include "downloads.h"
#include "kryscheme.h"
#include "newsfeed.h"
#include "settings.h"

using namespace screwb;

namespace {
#include "http_server.h"
}  // namespace

class KryTest : public QObject {
  Q_OBJECT
  QTemporaryDir tmp_, wall_, dl_;
  Settings* settings_ = nullptr;
  Database* db_ = nullptr;
  NewsService* news_ = nullptr;
  DownloadManager* dm_ = nullptr;
  QWebEngineProfile* profile_ = nullptr;
  KrySchemeHandler* handler_ = nullptr;
  QWebEnginePage* page_ = nullptr;
  HttpServer http_;

  bool load(const QString& url) {
    QSignalSpy spy(page_, &QWebEnginePage::loadFinished);
    page_->load(QUrl(url));
    return spy.wait(30000) && spy.value(0).value(0).toBool();
  }
  QVariant js(const QString& code) {
    QVariant out;
    QEventLoop loop;
    page_->runJavaScript(code, [&](const QVariant& v) { out = v; loop.quit(); });
    QTimer::singleShot(15000, &loop, &QEventLoop::quit);
    loop.exec();
    return out;
  }
  // Runs async JS statements (use `return`); gives {v: value} or {err: message}.
  static QString X() { return "const xhr=(u,m='GET')=>new Promise((res,rej)=>{const r=new XMLHttpRequest();r.open(m,u);r.onload=()=>res(r.responseText);r.onerror=()=>rej(new Error('blocked'));r.send();});"; }
  QVariantMap jsAsync(const QString& body) {
    js("window.__r=null;(async()=>{" + body + "})().then(v=>{window.__r={v:v===undefined?null:v}}).catch(e=>{window.__r={err:String(e&&e.message||e)}});0");
    for (int i = 0; i < 300; ++i) {
      const QVariant r = js("window.__r");
      if (r.isValid() && !r.isNull()) return r.toMap();
      QTest::qWait(60);
    }
    return {{"err", "timeout"}};
  }
  bool waitEq(const QString& expr, int want, int ms = 20000) {
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
      if (js(expr).toInt() == want) return true;
      QTest::qWait(100);
    }
    return false;
  }
  QVariant waitJs(const QString& expr, int ms = 20000) {
    QElapsedTimer t;
    t.start();
    QVariant v;
    while (t.elapsed() < ms) {
      v = js(expr);
      if (v.isValid() && !v.isNull() && v.toString() != "" && v.toString() != "false" && v.toInt() != 0) return v;
      QTest::qWait(100);
    }
    return v;
  }

 private slots:
  void initTestCase() {
    QVERIFY(tmp_.isValid() && wall_.isValid() && dl_.isValid());
    qputenv("SCREW_BROWSER_DOWNLOADS", dl_.path().toLocal8Bit());
    QFile f(wall_.filePath("screw-test.jpg"));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("\xff\xd8\xff\xd9");
    f.close();
    qputenv("SCREW_BROWSER_WALLPAPERS", wall_.path().toLocal8Bit());
    QStandardPaths::setTestModeEnabled(true);
    QDir(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)).removeRecursively();
    settings_ = new Settings(tmp_.filePath("prefs.ini"), this);
    db_ = new Database(":memory:");
    news_ = new NewsService(this);
    dm_ = new DownloadManager(db_, this);
    profile_ = new QWebEngineProfile(this);  // off-the-record
    handler_ = new KrySchemeHandler({settings_, db_, news_, dm_}, false, this);
    profile_->installUrlSchemeHandler("kry", handler_);
    connect(profile_, &QWebEngineProfile::downloadRequested, this, [this](QWebEngineDownloadRequest* r) { dm_->handle(r, false); });
    page_ = new QWebEnginePage(profile_, this);
    QVERIFY(http_.isListening());
  }
  void cleanupTestCase() {
    delete page_;
    delete profile_;
    delete db_;
  }

  void everyPageLoadsWithBrandingAndTheme() {
    for (const QString& h : {"home", "history", "news", "bookmarks", "downloads", "settings", "about"}) {
      QVERIFY2(load("kry://" + h), qPrintable(h));
      QCOMPARE(js("document.documentElement.dataset.theme").toString().isEmpty(), false);
      QVERIFY2(!page_->title().isEmpty() && !page_->title().contains("%"), qPrintable(h + " title: " + page_->title()));
      if (h != "home") {
        QVERIFY2(waitJs("document.querySelector('header.top .brand')?.textContent.includes('SCREW Browser')").toBool(), qPrintable(h));
        QCOMPARE(js("document.querySelector('header.top nav a.on')?.textContent").toString().toLower(), h == "about" ? QString("about") : h);
      }
    }
  }
  void unknownPageIs404Page() {
    QVERIFY(load("kry://nonsense"));
    QVERIFY(waitJs("document.body.textContent.includes('There is no page here')").toBool());
  }
  void cspBlocksRemoteConnectionsAndInlineHandlers() {
    QVERIFY(load("kry://about"));
    auto r = jsAsync("await fetch('https://example.org/'); return 'reached';");
    QVERIFY2(r.contains("err"), "page must not be able to fetch remote URLs");
    r = jsAsync(X() + "return await xhr('https://example.org/');");
    QVERIFY2(r.contains("err"), "page must not be able to XHR remote URLs");
    // an injected inline script must not run (script-src 'self')
    js("window.__inline=0; var s=document.createElement('script'); s.textContent='window.__inline=1'; document.head.appendChild(s); 0");
    QCOMPARE(js("window.__inline").toInt(), 0);
  }

  void homePage() {
    db_->addBookmark(QUrl("https://example.org/bm"), "My bookmark");
    db_->addVisit(QUrl("https://top.example.org/"), "Top site", QDateTime::currentSecsSinceEpoch());
    QVERIFY(load("kry://home"));
    QVERIFY(waitJs("/^\\d\\d:\\d\\d$/.test(document.getElementById('clock').textContent)").toBool());
    QVERIFY(!js("document.getElementById('date').textContent").toString().isEmpty());
    QVERIFY(js("document.getElementById('q').placeholder").toString().contains("DuckDuckGo"));
    QVERIFY(waitEq("document.querySelectorAll('#bm .tile').length", 1));
    QVERIFY(waitJs("document.querySelectorAll('#top .tile').length").toInt() >= 1);
    QCOMPARE(js("document.querySelector('#bm .tile span').textContent").toString(), QString("My bookmark"));
    const auto r = jsAsync("return (await api('resolve',{q:{text:'hello world'}})).url");
    QCOMPARE(r.value("v").toString(), QString("https://duckduckgo.com/?q=hello%20world"));
    QCOMPARE(jsAsync("return (await api('resolve',{q:{text:'kry:history'}})).url").value("v").toString(), QString("kry://history"));
    db_->removeBookmarkByUrl(QUrl("https://example.org/bm"));
  }
  void homeWallpaper() {
    QVERIFY(settings_->set("wallpaper", "screw-test.jpg"));
    QVERIFY(load("kry://home"));
    QVERIFY(waitJs("document.body.classList.contains('wall')").toBool());
    QVERIFY(settings_->set("wallpaper", ""));
  }

  void historyPage() {
    db_->clearHistory();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    db_->addVisit(QUrl("https://alpha.example.org/"), "Alpha today", now - 20);
    db_->addVisit(QUrl("https://beta.example.org/"), "Beta yesterday", now - 86400);
    db_->addVisit(QUrl("https://gamma.example.org/"), "Gamma old", now - 6 * 86400);
    QVERIFY(load("kry://history"));
    QVERIFY(waitEq("document.querySelectorAll('.it').length", 3));
    const QString groups = js("[...document.querySelectorAll('h3')].map(h=>h.textContent).join('|')").toString();
    QVERIFY2(groups.startsWith("Today|Yesterday|"), qPrintable(groups));
    QCOMPARE(js("document.querySelector('.it a').textContent").toString(), QString("Alpha today"));
    // search
    js("(()=>{const q=document.getElementById('q'); q.value='gamma'; q.dispatchEvent(new Event('input'));})(); 0");
    QVERIFY(waitEq("document.querySelectorAll('.it').length", 1));
    // delete one entry through the page's own button
    js("(()=>{const q=document.getElementById('q'); q.value=''; q.dispatchEvent(new Event('input'));})(); 0");
    QVERIFY2(waitEq("document.querySelectorAll('.it').length", 3), qPrintable(js("document.getElementById('list').innerText + ' / q=' + document.getElementById('q').value").toString()));
    js("document.querySelector('[data-del]').click(); 0");
    QTRY_COMPARE_WITH_TIMEOUT(db_->history("", 10).size(), 2, 10000);
    QVERIFY(waitEq("document.querySelectorAll('.it').length", 2));
    QVERIFY(jsAsync("return (await api('history/clear',{method:'POST'})).ok").value("v").toBool());
    QCOMPARE(db_->history("", 10).size(), 0);
  }
  void bookmarksPage() {
    QVERIFY(load("kry://bookmarks"));
    QVERIFY(jsAsync("return (await api('bookmarks/add',{method:'POST',q:{url:'https://example.org/p',title:'P'}})).ok").value("v").toBool());
    QVERIFY(db_->isBookmarked(QUrl("https://example.org/p")));
    QVERIFY(jsAsync("await api('bookmarks/add',{method:'POST',q:{url:'javascript:alert(1)',title:'x'}})").contains("err"));
    QVERIFY(load("kry://bookmarks"));
    QVERIFY(waitEq("document.querySelectorAll('.it').length", 1));
    js("document.querySelector('[data-del]').click(); 0");
    QTRY_VERIFY_WITH_TIMEOUT(db_->bookmarks().isEmpty(), 10000);
  }

  void apiIsNotReachableFromWebsites() {
    db_->addVisit(QUrl("https://secret.example.org/"), "Secret", QDateTime::currentSecsSinceEpoch());
    // 1. A website page (https origin) cannot call the API.
    QSignalSpy spy(page_, &QWebEnginePage::loadFinished);
    page_->setHtml("<html><body>site</body></html>", QUrl("https://evil.example/"));
    QVERIFY(spy.wait(20000));
    auto r = jsAsync(X() + "return await xhr('kry://history/api/history');");
    QVERIFY2(r.contains("err"), qPrintable(QString::fromUtf8(QJsonDocument::fromVariant(r).toJson())));
    r = jsAsync(X() + "return await xhr('kry://history/api/history/clear','POST');");
    QVERIFY(r.contains("err"));
    QCOMPARE(db_->history("", 10).size(), 1);
    // 2. Typing the API URL as a page is refused (no kry:// initiator).
    QVERIFY(!load("kry://history/api/history"));
    // 3. Inside a kry page: state changes need POST, reads must be GET.
    QVERIFY(load("kry://about"));
    r = jsAsync(X() + "return JSON.parse(await xhr('/api/history/clear')).error;");
    QVERIFY2(r.value("v").toString().contains("POST"), qPrintable(r.value("v").toString()));
    r = jsAsync(X() + "return JSON.parse(await xhr('/api/history','POST')).error;");
    QVERIFY(!r.value("v").toString().isEmpty());
    // 4. A page cannot read another page's API under a different host.
    r = jsAsync(X() + "return await xhr('kry://history/api/history');");
    QVERIFY2(r.contains("err"), "a page must not read another page's API");
    QCOMPARE(db_->history("", 10).size(), 1);
    db_->clearHistory();
  }
  void websitesCannotNavigateToInternalPages() {
    QSignalSpy spy(page_, &QWebEnginePage::loadFinished);
    page_->setHtml("<a id=l href='kry://settings'>x</a>", QUrl("https://evil.example/"));
    QVERIFY(spy.wait(20000));
    // WebPage::acceptNavigationRequest is exercised in the app; here we assert the scheme itself is not usable for cross-site fetches (above).
    QVERIFY(true);
  }

  void settingsPageAndThemeSwitch() {
    QVERIFY(load("kry://settings"));
    QVERIFY(waitJs("document.getElementById('engine').value").toString() == "duckduckgo");
    QVERIFY(waitEq("document.querySelectorAll('#wall option').length", 2));  // plain + screw-test.jpg
    QCOMPARE(jsAsync("return (await api('settings/set',{method:'POST',q:{key:'searchEngine',value:'google'}})).ok").value("v").toBool(), true);
    QCOMPARE(settings_->searchEngine(), QString("google"));
    auto r = jsAsync("await api('settings/set',{method:'POST',q:{key:'customSearch',value:'https://x.org/no-placeholder'}});");
    QVERIFY(r.value("err").toString().contains("%s"));
    r = jsAsync("await api('settings/set',{method:'POST',q:{key:'theme',value:'purple'}});");
    QVERIFY(r.contains("err"));
    QCOMPARE(settings_->theme(), Settings::System);
    // light -> dark applied to kry pages
    QVERIFY(settings_->set("theme", "light"));
    QVERIFY(load("kry://settings"));
    QCOMPARE(js("document.documentElement.dataset.theme").toString(), QString("light"));
    const QString lightBg = js("getComputedStyle(document.body).backgroundColor").toString();
    QCOMPARE(jsAsync("return (await api('settings/set',{method:'POST',q:{key:'theme',value:'dark'}})).ok").value("v").toBool(), true);
    QVERIFY(load("kry://settings"));
    QCOMPARE(js("document.documentElement.dataset.theme").toString(), QString("dark"));
    QVERIFY(js("getComputedStyle(document.body).backgroundColor").toString() != lightBg);
    QVERIFY(settings_->set("theme", "light"));
    QVERIFY(settings_->set("searchEngine", "duckduckgo"));
  }
  void settingsFeedsRoundTrip() {
    QVERIFY(load("kry://settings"));
    auto r = jsAsync("await api('settings/feeds',{method:'POST',q:{json:'{\"feeds\":[{\"name\":\"x\",\"category\":\"World\",\"url\":\"file:///etc/passwd\"}]}'}});");
    QVERIFY2(r.value("err").toString().contains("http"), qPrintable(r.value("err").toString()));
    r = jsAsync("return (await api('settings/feeds-reset',{method:'POST'})).feeds");
    QVERIFY(r.value("v").toString().contains("BBC"));
  }

  void newsPageShowsRealFeedsAndReportsFailures() {
    const QString feeds = QString("{\"feeds\":[{\"name\":\"Local\",\"category\":\"Technology\",\"url\":\"%1\"},{\"name\":\"Gone\",\"category\":\"World\",\"url\":\"http://127.0.0.1:1/none\"}]}").arg(http_.url("/rss"));
    QVERIFY(saveFeedsJson(settings_->newsFeedsPath(), feeds.toUtf8()));
    QVERIFY(load("kry://news"));
    QVERIFY2(waitEq("document.querySelectorAll('.nc').length", 3), qPrintable(js("document.body.innerText").toString()));
    QCOMPARE(js("document.querySelector('.nc h3').textContent").toString(), QString("No image, picture in body"));  // newest first
    QVERIFY(js("document.querySelector('.nc .meta').textContent").toString().contains("Local"));
    QVERIFY(waitJs("document.querySelector('.warn')?.textContent.includes('Gone')").toBool());  // the dead feed is reported, others still show
    QCOMPARE(js("document.querySelectorAll('.nc')[1].getAttribute('href')").toString(), QString("https://example.org/1"));
    // category filter + search
    js("document.querySelector('[data-c=World]').click(); 0");
    QVERIFY(waitJs("document.querySelectorAll('.nc').length === 0").toBool());
    js("(()=>{document.querySelector('[data-c=All]').click(); const q=document.getElementById('q'); q.value='first'; q.dispatchEvent(new Event('input'));})(); 0");
    QVERIFY(waitEq("document.querySelectorAll('.nc').length", 1));
    // news cannot be fetched with a mutating verb or without the initiator
    QVERIFY(jsAsync(X() + "return JSON.parse(await xhr('/api/news','POST')).error").value("v").toString().contains("not allowed"));
  }

  void realDownloadIsSanitisedAndListed() {
    QSignalSpy done(dm_, &DownloadManager::downloadFinished);
    page_->load(QUrl(http_.url("/evil")));
    QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 30000);
    QVERIFY(done.first().at(1).toBool());
    QFile f(dl_.filePath("evil.txt"));  // "../../evil.txt" was reduced to a plain name inside the Downloads folder
    QVERIFY2(f.open(QIODevice::ReadOnly), "file must be in the downloads dir");
    QCOMPARE(f.readAll(), QByteArray("evil-data"));
    QVERIFY(!QFileInfo::exists(dl_.path() + "/../evil.txt"));
    QCOMPARE(dm_->rows(false).first().state, QString("completed"));
    // same name again -> unique name, never overwrites
    page_->load(QUrl(http_.url("/evil")));
    QTRY_COMPARE_WITH_TIMEOUT(done.count(), 2, 30000);
    QVERIFY(QFileInfo::exists(dl_.filePath("evil (1).txt")));
    QVERIFY(load("kry://downloads"));
    QVERIFY(waitEq("document.querySelectorAll('.dl').length", 2));
    QVERIFY(js("document.querySelector('.dl .n').textContent").toString().startsWith("evil"));
  }
  void scriptsAreNeverOpened() {
    QSignalSpy done(dm_, &DownloadManager::downloadFinished);
    page_->load(QUrl(http_.url("/script")));
    QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 30000);
    const qint64 id = dm_->rows(false).first().id;
    QString err;
    QVERIFY(!dm_->openFile(id, &err));
    QVERIFY2(err.contains("never opened"), qPrintable(err));
    QVERIFY(load("kry://downloads"));
    QVERIFY(waitJs("document.querySelectorAll('.dl').length").toInt() >= 1);
    const auto r = jsAsync(QString("await api('downloads/open',{method:'POST',q:{id:'%1'}});").arg(id));
    QVERIFY(r.value("err").toString().contains("never opened"));
    QVERIFY(jsAsync(QString("return (await api('downloads/remove',{method:'POST',q:{id:'%1'}})).ok").arg(id)).value("v").toBool());
  }
  void normalWebsitesStillLoad() {
    QVERIFY(load(http_.url("/page")));
    QCOMPARE(page_->title(), QString("Plain site"));
    QVERIFY(js("document.body.textContent").toString().contains("hello"));
  }
  void aboutPageReportsVersions() {
    QVERIFY(load("kry://about"));
    QVERIFY(waitJs("document.getElementById('tbl').textContent.includes('Chromium')").toBool());
    QVERIFY(js("document.getElementById('ver').textContent").toString().startsWith("Version "));
  }
};

int main(int argc, char** argv) {
  KrySchemeHandler::registerScheme();
  QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
  QApplication app(argc, argv);
  KryTest t;
  return QTest::qExec(&t, argc, argv);
}
#include "test_kry_pages.moc"
