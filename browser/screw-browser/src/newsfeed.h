#pragma once
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <functional>

namespace screwb {

struct FeedSource { QString name; QString category; QUrl url; };
struct NewsItem {
  QString title, description, link, image, source, category;
  QDateTime published;
};

/// Parses RSS 2.0, RSS 1.0 (RDF) and Atom. Only http(s) article links and https images are kept; HTML is stripped from descriptions.
QList<NewsItem> parseFeed(const QByteArray& xml, const QString& sourceName, const QString& category, int maxItems = 30, QString* error = nullptr);
QString stripHtml(const QString& html, int maxLen = 280);

/// Feed list stored as JSON: {"feeds":[{"name":..,"category":..,"url":..}]}. Written with defaults when missing.
QList<FeedSource> defaultFeeds();
QList<FeedSource> loadFeeds(const QString& path, QString* error = nullptr);
QList<FeedSource> parseFeedsJson(const QByteArray& json, QString* error = nullptr);
bool saveFeedsJson(const QString& path, const QByteArray& json, QString* error = nullptr);
QByteArray feedsToJson(const QList<FeedSource>& feeds);

/// Downloads all configured feeds in parallel. A feed that fails (offline, bad XML, too large, timeout) is reported in `errors` and
/// never blocks the others. Results are cached in memory for a few minutes.
class NewsService : public QObject {
  Q_OBJECT
 public:
  explicit NewsService(QObject* parent = nullptr);
  struct Result { QList<NewsItem> items; QStringList errors; QDateTime fetched; };
  void fetch(const QList<FeedSource>& feeds, bool force, std::function<void(const Result&)> done);
  void setCacheSeconds(int s) { cacheSecs_ = s; }
  void setNetwork(QNetworkAccessManager* n) { nam_ = n; }

 private:
  QNetworkAccessManager* nam_;
  int cacheSecs_ = 600;
  Result cache_;
  QByteArray cacheKey_;
};

}  // namespace screwb
