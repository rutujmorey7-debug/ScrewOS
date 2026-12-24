#include "kryscheme.h"

#include <QBuffer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QUrlQuery>
#include <QWebEngineUrlScheme>
#include <QtWebEngineCore/qtwebenginecoreglobal.h>

#include "theme.h"
#include "urlutil.h"

#ifndef SCREW_BROWSER_VERSION
#define SCREW_BROWSER_VERSION "0.1.0"
#endif

namespace screwb {

bool resolvedDark(const Settings* s) {
  switch (s->theme()) {
    case Settings::Light: return false;
    case Settings::Dark: return true;
    default: return Theme::systemIsDark();
  }
}

void KrySchemeHandler::registerScheme() {
  QWebEngineUrlScheme scheme(QByteArrayLiteral("kry"));
  scheme.setSyntax(QWebEngineUrlScheme::Syntax::Host);
  scheme.setFlags(QWebEngineUrlScheme::SecureScheme | QWebEngineUrlScheme::CorsEnabled);
  QWebEngineUrlScheme::registerScheme(scheme);
}

KrySchemeHandler::KrySchemeHandler(Services s, bool isPrivate, QObject* parent) : QWebEngineUrlSchemeHandler(parent), s_(s), private_(isPrivate) {}

namespace {
void replyBytes(QWebEngineUrlRequestJob* job, const QByteArray& type, const QByteArray& data) {
  auto* buf = new QBuffer(job);
  buf->setData(data);
  buf->open(QIODevice::ReadOnly);
  job->reply(type, buf);
}
void replyJson(QWebEngineUrlRequestJob* job, const QJsonObject& o) { replyBytes(job, "application/json", QJsonDocument(o).toJson(QJsonDocument::Compact)); }
void replyError(QWebEngineUrlRequestJob* job, const QString& m) { replyJson(job, {{"error", m}}); }
QString pageTitle(const QString& page) {
  static const QHash<QString, QString> t{{"home", "New tab"}, {"history", "History"}, {"news", "News"}, {"bookmarks", "Bookmarks"},
                                         {"downloads", "Downloads"}, {"settings", "Settings"}, {"about", "About SCREW Browser"}, {"notfound", "Page not found"}};
  return t.value(page, "SCREW Browser");
}
QByteArray readRes(const QString& path) {
  QFile f(path);
  return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
}  // namespace

void KrySchemeHandler::requestStarted(QWebEngineUrlRequestJob* job) {
  const QUrl url = job->requestUrl();
  const QString path = url.path();
  if (path.startsWith("/api/") || path.startsWith("/api")) {
    serveApi(job);
    return;
  }
  if (job->requestMethod() != "GET") {
    job->fail(QWebEngineUrlRequestJob::RequestDenied);
    return;
  }
  if (path.startsWith("/_/")) {
    serveAsset(job, path.mid(3));
    return;
  }
  if (internalHosts().contains(url.host()) && (path.isEmpty() || path == "/"))
    servePage(job, url.host());
  else
    servePage(job, "notfound");
}

void KrySchemeHandler::servePage(QWebEngineUrlRequestJob* job, const QString& page) {
  QByteArray html = readRes(":/res/page.tmpl");
  const QByteArray body = readRes(":/pages/" + page + ".body.html");
  if (html.isEmpty() || body.isEmpty()) {
    job->fail(QWebEngineUrlRequestJob::UrlNotFound);
    return;
  }
  const bool dark = resolvedDark(s_.settings);
  html.replace("%THEME%", dark ? "dark" : "light");
  html.replace("%TITLE%", pageTitle(page).toHtmlEscaped().toUtf8() + (private_ ? " (Private)" : ""));
  html.replace("%VARS%", Theme::cssVars(dark ? Theme::dark() : Theme::light()).toUtf8());
  html.replace("%PAGE%", page.toUtf8());
  html.replace("%BODY%", body);
  replyBytes(job, "text/html", html);
}

void KrySchemeHandler::serveAsset(QWebEngineUrlRequestJob* job, const QString& name) {
  static const QRegularExpression ok(QStringLiteral("^[a-z0-9-]+\\.(css|js|svg)$"));
  if (!ok.match(name).hasMatch()) {
    job->fail(QWebEngineUrlRequestJob::UrlNotFound);
    return;
  }
  QByteArray data = readRes(":/res/" + name);
  if (data.isEmpty()) data = readRes(":/pages/" + name);
  if (data.isEmpty()) {
    job->fail(QWebEngineUrlRequestJob::UrlNotFound);
    return;
  }
  const QByteArray type = name.endsWith(".css") ? "text/css" : name.endsWith(".js") ? "text/javascript" : "image/svg+xml";
  replyBytes(job, type, data);
}

void KrySchemeHandler::serveApi(QWebEngineUrlRequestJob* job) {
  const QUrl url = job->requestUrl();
  const QUrl init = job->initiator();
  if (init.scheme() != "kry" || init.host() != url.host() || !internalHosts().contains(url.host()) ) {
    job->fail(QWebEngineUrlRequestJob::RequestDenied);
    return;
  }
  const QString ep = url.path().mid(5);  // after "/api/"
  const bool post = job->requestMethod() == "POST";
  const QUrlQuery q(url);
  // URLSearchParams encodes a space as '+'; a literal plus arrives as %2B.
  auto arg = [&](const char* k) { return QUrl::fromPercentEncoding(q.queryItemValue(k, QUrl::FullyEncoded).replace('+', "%20").toUtf8()); };
  static const QStringList mutating{"history/delete", "history/clear", "bookmarks/add", "bookmarks/delete", "downloads/cancel", "downloads/open",
                                    "downloads/folder", "downloads/remove", "downloads/clear", "settings/set", "settings/feeds", "settings/feeds-reset",
                                    "settings/default-browser"};
  if (mutating.contains(ep) != post) {
    replyError(job, post ? "POST is not allowed here" : "this action needs POST");
    return;
  }
  Settings* st = s_.settings;
  Database* db = s_.db;

  if (ep == "config") {
    replyJson(job, {{"engine", st->searchEngine()}, {"homepage", st->homepage()}, {"theme", resolvedDark(st) ? "dark" : "light"},
                    {"wallpaper", st->wallpaper()}, {"reduceMotion", st->reduceMotion()}, {"private", private_}});
  } else if (ep == "resolve") {
    const auto c = classify(arg("text"), st->searchTemplate());
    replyJson(job, {{"url", c.url.toString(QUrl::FullyEncoded)}, {"kind", c.kind == Classified::Internal ? "internal" : c.kind == Classified::Website ? "website" : "search"}});
  } else if (ep == "history") {
    QJsonArray a;
    for (const auto& h : db->history(arg("q"), arg("limit").toInt() > 0 ? arg("limit").toInt() : 500)) a.append(QJsonObject{{"id", h.id}, {"url", h.url}, {"title", h.title}, {"ts", h.ts}});
    replyJson(job, {{"items", a}});
  } else if (ep == "history/delete") {
    replyJson(job, {{"ok", db->deleteHistory(arg("id").toLongLong())}});
  } else if (ep == "history/clear") {
    db->clearHistory();
    replyJson(job, {{"ok", true}});
  } else if (ep == "top") {
    QJsonArray a;
    for (const auto& t : db->topSites(arg("limit").toInt() > 0 ? arg("limit").toInt() : 12)) a.append(QJsonObject{{"url", t.url}, {"title", t.title}, {"visits", t.visits}});
    replyJson(job, {{"items", a}});
  } else if (ep == "bookmarks") {
    QJsonArray a;
    for (const auto& b : db->bookmarks()) a.append(QJsonObject{{"id", b.id}, {"url", b.url}, {"title", b.title}, {"created", b.created}});
    replyJson(job, {{"items", a}});
  } else if (ep == "bookmarks/add") {
    const QUrl u(arg("url"), QUrl::StrictMode);
    if (!isWebUrl(u)) replyError(job, "only http(s) pages can be bookmarked");
    else replyJson(job, {{"ok", db->addBookmark(u, arg("title"))}});
  } else if (ep == "bookmarks/delete") {
    replyJson(job, {{"ok", db->removeBookmark(arg("id").toLongLong())}});
  } else if (ep == "downloads") {
    QJsonArray a;
    for (const auto& d : s_.downloads->rows(private_))
      a.append(QJsonObject{{"id", d.id}, {"url", d.url}, {"name", d.name}, {"total", d.total}, {"received", d.received}, {"state", d.state}, {"ts", d.ts}});
    replyJson(job, {{"items", a}});
  } else if (ep.startsWith("downloads/")) {
    const qint64 id = arg("id").toLongLong();
    QString err;
    bool ok = true;
    if (ep == "downloads/cancel") ok = s_.downloads->cancel(id);
    else if (ep == "downloads/open") ok = s_.downloads->openFile(id, &err);
    else if (ep == "downloads/folder") ok = s_.downloads->showFolder(id, &err);
    else if (ep == "downloads/remove") ok = s_.downloads->remove(id);
    else if (ep == "downloads/clear") s_.downloads->clearFinished();
    if (!ok) replyError(job, err.isEmpty() ? "action not possible" : err);
    else replyJson(job, {{"ok", true}});
  } else if (ep == "news") {
    QString ferr;
    const auto feeds = loadFeeds(st->newsFeedsPath(), &ferr);
    QPointer<QWebEngineUrlRequestJob> jp(job);
    s_.news->fetch(feeds, arg("refresh") == "1", [jp, ferr](const NewsService::Result& r) {
      if (!jp) return;
      QJsonArray a;
      for (const auto& n : r.items)
        a.append(QJsonObject{{"title", n.title}, {"description", n.description}, {"link", n.link}, {"image", n.image}, {"source", n.source},
                             {"category", n.category}, {"published", n.published.isValid() ? n.published.toString(Qt::ISODate) : QString()}});
      QJsonArray errs;
      for (const auto& e : r.errors) errs.append(e);
      if (!ferr.isEmpty()) errs.prepend(ferr);
      replyJson(jp, {{"items", a}, {"errors", errs}, {"fetched", r.fetched.toString(Qt::ISODate)}});
    });
  } else if (ep == "settings") {
    QString ferr;
    const auto feeds = loadFeeds(st->newsFeedsPath(), &ferr);
    QJsonArray w;
    for (const auto& n : Settings::availableWallpapers()) w.append(n);
    replyJson(job, {{"engine", st->searchEngine()}, {"customSearch", st->customSearchTemplate()}, {"theme", Settings::themeName(st->theme())}, {"homepage", st->homepage()},
                    {"wallpaper", st->wallpaper()}, {"wallpapers", w}, {"reduceMotion", st->reduceMotion()}, {"feeds", QString::fromUtf8(feedsToJson(feeds))},
                    {"feedsError", ferr}});
  } else if (ep == "settings/set") {
    QString err;
    if (st->set(arg("key"), arg("value"), &err)) replyJson(job, {{"ok", true}});
    else replyError(job, err);
  } else if (ep == "settings/feeds") {
    QString err;
    if (saveFeedsJson(st->newsFeedsPath(), arg("json").toUtf8(), &err)) replyJson(job, {{"ok", true}});
    else replyError(job, err);
  } else if (ep == "settings/feeds-reset") {
    saveFeedsJson(st->newsFeedsPath(), feedsToJson(defaultFeeds()), nullptr);
    replyJson(job, {{"ok", true}, {"feeds", QString::fromUtf8(feedsToJson(defaultFeeds()))}});
  } else if (ep == "settings/default-browser") {
    // Fixed command and arguments: nothing from the page is passed to the shell.
    const bool started = QProcess::startDetached("xdg-settings", {"set", "default-web-browser", "org.screwos.browser.desktop"});
    if (started) replyJson(job, {{"ok", true}, {"message", "Requested. Links from other apps now open in SCREW Browser."}});
    else replyError(job, "xdg-settings is not available on this system");
  } else if (ep == "favicon") {
    static const QRegularExpression hostRe(QStringLiteral("^[A-Za-z0-9.-]{1,253}$"));
    const QString h = arg("host");
    const QByteArray png = hostRe.match(h).hasMatch() ? db->favicon(h) : QByteArray();
    if (png.isEmpty()) job->fail(QWebEngineUrlRequestJob::UrlNotFound);
    else replyBytes(job, "image/png", png);
  } else if (ep == "wallpaper") {
    const QString n = arg("name");
    if (!Settings::availableWallpapers().contains(n)) {
      job->fail(QWebEngineUrlRequestJob::UrlNotFound);
      return;
    }
    QFile f(Settings::wallpaperDir() + "/" + n);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 24 * 1024 * 1024) job->fail(QWebEngineUrlRequestJob::UrlNotFound);
    else replyBytes(job, n.endsWith(".png") ? "image/png" : "image/jpeg", f.readAll());
  } else if (ep == "about") {
    replyJson(job, {{"version", SCREW_BROWSER_VERSION}, {"qt", QString::fromLatin1(qVersion())}, {"chromium", QString::fromLatin1(qWebEngineChromiumVersion())},
                    {"private", private_}, {"engine", st->searchEngine()}, {"dataDir", QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)}});
  } else {
    replyError(job, "unknown API call");
  }
}

}  // namespace screwb
