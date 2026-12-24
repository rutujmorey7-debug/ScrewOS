#pragma once
#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QSqlDatabase>
#include <QString>
#include <QUrl>

namespace screwb {

struct HistoryEntry { qint64 id; QString url; QString title; qint64 ts; };
struct TopSite { QString url; QString title; int visits; };
struct Bookmark { qint64 id; QString url; QString title; qint64 created; };
struct DownloadRow { qint64 id; QString url; QString path; QString name; qint64 total; qint64 received; QString state; qint64 ts; };

/// SQLite store for history, bookmarks, favicons and downloads. Main-thread only. All statements are parameterised.
class Database {
 public:
  /// `path` empty -> ~/.local/share/screw-browser/browser.db. ":memory:" is allowed (tests).
  explicit Database(const QString& path = QString());
  ~Database();
  bool isOpen() const { return open_; }

  // history
  void addVisit(const QUrl& url, const QString& title, qint64 ts = 0);
  void updateTitle(const QUrl& url, const QString& title);
  QList<HistoryEntry> history(const QString& query, int limit) const;  // newest first; query matches title or URL
  bool deleteHistory(qint64 id);
  void clearHistory();
  QList<TopSite> topSites(int limit) const;
  QStringList suggest(const QString& prefix, int limit) const;  // "url\ttitle" lines from bookmarks + history

  // bookmarks
  bool addBookmark(const QUrl& url, const QString& title);
  bool removeBookmark(qint64 id);
  bool removeBookmarkByUrl(const QUrl& url);
  bool isBookmarked(const QUrl& url) const;
  QList<Bookmark> bookmarks() const;

  // favicons (PNG per host)
  void setFavicon(const QString& host, const QByteArray& png);
  QByteArray favicon(const QString& host) const;

  // downloads
  qint64 addDownload(const QUrl& url, const QString& path, const QString& name, qint64 total);
  void updateDownload(qint64 id, qint64 received, qint64 total, const QString& state);
  QList<DownloadRow> downloads() const;
  DownloadRow download(qint64 id) const;
  void removeDownload(qint64 id);
  void clearFinishedDownloads();

 private:
  bool exec(const QString& sql) const;
  QString conn_;
  bool open_ = false;
};

}  // namespace screwb
