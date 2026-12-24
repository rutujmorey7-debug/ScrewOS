#include "newsfeed.h"

#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimeZone>
#include <QXmlStreamReader>
#include <algorithm>
#include <memory>

namespace screwb {

namespace {
QString decodeEntities(QString s) {
  static const QRegularExpression num(QStringLiteral("&#(x?)([0-9A-Fa-f]+);"));
  QString out;
  int last = 0;
  for (auto it = num.globalMatch(s); it.hasNext();) {
    const auto m = it.next();
    bool ok = false;
    const uint cp = m.captured(2).toUInt(&ok, m.captured(1).isEmpty() ? 10 : 16);
    out += s.mid(last, m.capturedStart() - last);
    if (ok && cp > 0 && cp < 0x110000 && !(cp >= 0xD800 && cp < 0xE000)) out += QString::fromUcs4(reinterpret_cast<const char32_t*>(&cp), 1);
    last = m.capturedEnd();
  }
  out += s.mid(last);
  out.replace("&nbsp;", " ").replace("&lt;", "<").replace("&gt;", ">").replace("&quot;", "\"").replace("&apos;", "'").replace("&amp;", "&");
  return out;
}
QString firstImg(const QString& html) {
  static const QRegularExpression re(QStringLiteral("<img[^>]+src=[\"']([^\"']+)[\"']"), QRegularExpression::CaseInsensitiveOption);
  const auto m = re.match(html);
  return m.hasMatch() ? decodeEntities(m.captured(1)) : QString();
}
QString safeLink(const QString& s) {
  const QUrl u(s.trimmed(), QUrl::StrictMode);
  return (u.isValid() && (u.scheme() == "http" || u.scheme() == "https") && !u.host().isEmpty()) ? u.toString() : QString();
}
QString safeImage(const QString& s) {
  const QUrl u(s.trimmed(), QUrl::StrictMode);
  return (u.isValid() && u.scheme() == "https" && !u.host().isEmpty()) ? u.toString() : QString();
}
QDateTime parseDate(const QString& s) {
  const QString t = s.trimmed();
  if (t.isEmpty()) return {};
  QDateTime d = QDateTime::fromString(t, Qt::RFC2822Date);
  if (!d.isValid()) d = QDateTime::fromString(t, Qt::ISODate);
  if (!d.isValid()) {  // RFC 822 with a day-less or zone-name form, e.g. "01 Dec 2026 10:00:00 GMT"
    static const QRegularExpression re(QStringLiteral("(\\d{1,2}) (\\w{3}) (\\d{4}) (\\d{2}):(\\d{2})(?::(\\d{2}))?"));
    const auto m = re.match(t);
    if (m.hasMatch())
      d = QDateTime(QLocale::c().toDate(m.captured(1) + " " + m.captured(2) + " " + m.captured(3), "d MMM yyyy"),
                    QTime(m.captured(4).toInt(), m.captured(5).toInt(), m.captured(6).toInt()), QTimeZone::utc());
  }
  return d.isValid() ? d.toUTC() : QDateTime();
}
}  // namespace

QString stripHtml(const QString& html, int maxLen) {
  QString out;
  out.reserve(html.size());
  bool inTag = false;
  for (QChar c : html) {
    if (c == '<') { inTag = true; out += ' '; }
    else if (c == '>' && inTag) inTag = false;
    else if (!inTag) out += c;
  }
  out = decodeEntities(out).simplified();
  if (out.size() > maxLen) out = out.left(maxLen - 1).trimmed() + QStringLiteral("…");
  return out;
}

QList<NewsItem> parseFeed(const QByteArray& xml, const QString& sourceName, const QString& category, int maxItems, QString* error) {
  QList<NewsItem> items;
  QXmlStreamReader r(xml);
  NewsItem cur;
  bool inItem = false, atom = false;
  QString contentHtml;
  auto finish = [&] {
    cur.link = safeLink(cur.link);
    cur.title = stripHtml(cur.title, 200);
    if (!cur.title.isEmpty() && !cur.link.isEmpty() && items.size() < maxItems) {
      if (cur.image.isEmpty()) cur.image = firstImg(contentHtml);
      cur.image = safeImage(cur.image);
      cur.source = sourceName;
      cur.category = category;
      items.append(cur);
    }
    cur = NewsItem();
    contentHtml.clear();
  };
  while (!r.atEnd()) {
    r.readNext();
    if (r.isStartElement()) {
      const QString n = r.name().toString();
      if (n == "feed") atom = true;
      if (n == "item" || n == "entry") { inItem = true; cur = NewsItem(); contentHtml.clear(); continue; }
      if (!inItem) continue;
      const QString ns = r.namespaceUri().toString();
      const auto attrs = r.attributes();
      if (n == "title" && !ns.contains("media")) cur.title = r.readElementText();
      else if (n == "link") {
        if (atom) {
          const QString rel = attrs.value("rel").toString();
          if (rel.isEmpty() || rel == "alternate") cur.link = attrs.value("href").toString();
          r.skipCurrentElement();
        } else cur.link = r.readElementText();
      } else if (n == "description" || n == "summary") {
        const QString t = r.readElementText();
        if (contentHtml.isEmpty()) contentHtml = t;
        cur.description = stripHtml(t);
      } else if (n == "encoded" || (n == "content" && !ns.contains("media"))) {
        const QString t = r.readElementText();
        contentHtml = t;
        if (cur.description.isEmpty()) cur.description = stripHtml(t);
      } else if (n == "pubDate" || n == "published" || n == "date" || n == "updated") {
        const QDateTime d = parseDate(r.readElementText());
        if (d.isValid() && (!cur.published.isValid() || n != "updated")) cur.published = d;
      } else if (n == "thumbnail" && cur.image.isEmpty()) cur.image = attrs.value("url").toString();
      else if (n == "content" && ns.contains("media") && cur.image.isEmpty() && (attrs.value("medium").toString() == "image" || attrs.value("type").toString().startsWith("image")))
        cur.image = attrs.value("url").toString();
      else if (n == "enclosure" && attrs.value("type").toString().startsWith("image") && cur.image.isEmpty()) cur.image = attrs.value("url").toString();
    } else if (r.isEndElement()) {
      const QString n = r.name().toString();
      if (n == "item" || n == "entry") { inItem = false; finish(); }
    }
  }
  if (r.hasError() && items.isEmpty()) {
    if (error) *error = r.errorString();
    return {};
  }
  if (items.isEmpty() && error) *error = QStringLiteral("no articles in feed");
  return items;
}

QList<FeedSource> defaultFeeds() {
  auto f = [](const char* n, const char* c, const char* u) { return FeedSource{n, c, QUrl(QString::fromLatin1(u))}; };
  return {
      f("BBC Technology", "Technology", "https://feeds.bbci.co.uk/news/technology/rss.xml"),
      f("Ars Technica", "Technology", "https://feeds.arstechnica.com/arstechnica/index"),
      f("BBC Science & Environment", "Science", "https://feeds.bbci.co.uk/news/science_and_environment/rss.xml"),
      f("NASA", "Science", "https://www.nasa.gov/feed/"),
      f("BBC Business", "Business", "https://feeds.bbci.co.uk/news/business/rss.xml"),
      f("BBC World", "World", "https://feeds.bbci.co.uk/news/world/rss.xml"),
      f("Al Jazeera", "World", "https://www.aljazeera.com/xml/rss/all.xml"),
      f("Rock Paper Shotgun", "Gaming", "https://www.rockpapershotgun.com/feed"),
      f("Eurogamer", "Gaming", "https://www.eurogamer.net/feed"),
  };
}

QByteArray feedsToJson(const QList<FeedSource>& feeds) {
  QJsonArray a;
  for (const auto& s : feeds) a.append(QJsonObject{{"name", s.name}, {"category", s.category}, {"url", s.url.toString()}});
  return QJsonDocument(QJsonObject{{"feeds", a}}).toJson(QJsonDocument::Indented);
}

QList<FeedSource> parseFeedsJson(const QByteArray& json, QString* error) {
  QJsonParseError pe;
  const auto doc = QJsonDocument::fromJson(json, &pe);
  auto fail = [&](const QString& m) {
    if (error) *error = m;
    return QList<FeedSource>();
  };
  if (pe.error != QJsonParseError::NoError) return fail("invalid JSON: " + pe.errorString());
  const QJsonArray arr = doc.isArray() ? doc.array() : doc.object().value("feeds").toArray();
  if (arr.isEmpty() || arr.size() > 60) return fail("expected 1 to 60 feeds in {\"feeds\": [...]}");
  QList<FeedSource> out;
  for (const auto& v : arr) {
    const QJsonObject o = v.toObject();
    FeedSource s{o.value("name").toString().trimmed(), o.value("category").toString().trimmed(), QUrl(o.value("url").toString().trimmed(), QUrl::StrictMode)};
    if (s.name.isEmpty() || s.category.isEmpty() || s.name.size() > 80 || s.category.size() > 40) return fail("every feed needs a name and a category");
    if (!s.url.isValid() || (s.url.scheme() != "http" && s.url.scheme() != "https") || s.url.host().isEmpty()) return fail("feed '" + s.name + "' needs an http(s) url");
    out.append(s);
  }
  return out;
}

QList<FeedSource> loadFeeds(const QString& path, QString* error) {
  QFile f(path);
  if (!f.exists()) {
    saveFeedsJson(path, feedsToJson(defaultFeeds()), nullptr);
    return defaultFeeds();
  }
  if (!f.open(QIODevice::ReadOnly)) {
    if (error) *error = f.errorString();
    return defaultFeeds();
  }
  QString e;
  const auto feeds = parseFeedsJson(f.readAll(), &e);
  if (feeds.isEmpty()) {
    if (error) *error = "news-feeds.json: " + e;
    return defaultFeeds();
  }
  return feeds;
}

bool saveFeedsJson(const QString& path, const QByteArray& json, QString* error) {
  QString e;
  const auto feeds = parseFeedsJson(json, &e);
  if (feeds.isEmpty()) {
    if (error) *error = e;
    return false;
  }
  QDir().mkpath(QFileInfo(path).absolutePath());
  QSaveFile f(path);
  if (!f.open(QIODevice::WriteOnly)) {
    if (error) *error = f.errorString();
    return false;
  }
  f.write(feedsToJson(feeds));
  return f.commit();
}

NewsService::NewsService(QObject* parent) : QObject(parent), nam_(new QNetworkAccessManager(this)) {}

void NewsService::fetch(const QList<FeedSource>& feeds, bool force, std::function<void(const Result&)> done) {
  QByteArray key = feedsToJson(feeds);
  if (!force && key == cacheKey_ && cache_.fetched.isValid() && cache_.fetched.secsTo(QDateTime::currentDateTimeUtc()) < cacheSecs_) {
    done(cache_);
    return;
  }
  struct Pending { int left; Result res; std::function<void(const Result&)> done; QPointer<NewsService> self; QByteArray key; };
  auto p = std::make_shared<Pending>();
  p->left = feeds.size();
  p->done = std::move(done);
  p->self = this;
  p->key = key;
  if (feeds.isEmpty()) {
    p->res.fetched = QDateTime::currentDateTimeUtc();
    p->done(p->res);
    return;
  }
  for (const FeedSource& src : feeds) {
    QNetworkRequest req(src.url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(12000);
    req.setHeader(QNetworkRequest::UserAgentHeader, "SCREW-Browser-News/1.0");
    req.setRawHeader("Accept", "application/rss+xml, application/atom+xml, application/xml;q=0.9, text/xml;q=0.8");
    QNetworkReply* reply = nam_->get(req);
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply] {
      if (reply->bytesAvailable() > 4 * 1024 * 1024) reply->abort();  // refuse oversized feeds
    });
    QObject::connect(reply, &QNetworkReply::finished, this, [p, reply, src] {
      reply->deleteLater();
      if (reply->error() != QNetworkReply::NoError) {
        p->res.errors << src.name + ": " + reply->errorString();
      } else {
        QString e;
        const auto items = parseFeed(reply->read(4 * 1024 * 1024), src.name, src.category, 30, &e);
        if (items.isEmpty()) p->res.errors << src.name + ": " + e;
        p->res.items += items;
      }
      if (--p->left == 0) {
        std::stable_sort(p->res.items.begin(), p->res.items.end(), [](const NewsItem& a, const NewsItem& b) { return a.published > b.published; });
        p->res.fetched = QDateTime::currentDateTimeUtc();
        if (p->self && !p->res.items.isEmpty()) {
          p->self->cache_ = p->res;
          p->self->cacheKey_ = p->key;
        }
        p->done(p->res);
      }
    });
  }
}

}  // namespace screwb
