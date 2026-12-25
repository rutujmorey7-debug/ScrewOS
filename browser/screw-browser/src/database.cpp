#include "database.h"

#include <QDir>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QUuid>

#include "urlutil.h"

namespace screwb {

Database::Database(const QString& pathIn) {
  QString path = pathIn;
  if (path.isEmpty()) {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    path = dir + "/browser.db";
  }
  conn_ = "screwb-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
  QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", conn_);
  db.setDatabaseName(path);
  open_ = db.open();
  if (!open_) return;
  exec("PRAGMA journal_mode=WAL");
  exec("PRAGMA synchronous=NORMAL");
  exec("CREATE TABLE IF NOT EXISTS history(id INTEGER PRIMARY KEY, url TEXT NOT NULL, title TEXT NOT NULL DEFAULT '', ts INTEGER NOT NULL)");
  exec("CREATE INDEX IF NOT EXISTS history_ts ON history(ts)");
  exec("CREATE INDEX IF NOT EXISTS history_url ON history(url)");
  exec("CREATE TABLE IF NOT EXISTS bookmarks(id INTEGER PRIMARY KEY, url TEXT NOT NULL UNIQUE, title TEXT NOT NULL DEFAULT '', created INTEGER NOT NULL)");
  exec("CREATE TABLE IF NOT EXISTS favicons(host TEXT PRIMARY KEY, png BLOB NOT NULL, updated INTEGER NOT NULL)");
  exec("CREATE TABLE IF NOT EXISTS downloads(id INTEGER PRIMARY KEY, url TEXT NOT NULL, path TEXT NOT NULL, name TEXT NOT NULL, total INTEGER NOT NULL DEFAULT 0, received INTEGER NOT NULL DEFAULT 0, state TEXT NOT NULL, ts INTEGER NOT NULL)");
  // A previous run that was killed mid-download left these "active".
  exec("UPDATE downloads SET state='interrupted' WHERE state='active'");
}

Database::~Database() {
  { QSqlDatabase::database(conn_, false).close(); }
  QSqlDatabase::removeDatabase(conn_);
}

bool Database::exec(const QString& sql) const {
  QSqlQuery q(QSqlDatabase::database(conn_, false));
  return q.exec(sql);
}

#define Q(var, sql)                                          \
  QSqlQuery var(QSqlDatabase::database(conn_, false));       \
  var.prepare(sql)

void Database::addVisit(const QUrl& url, const QString& title, qint64 ts) {
  if (!open_ || !isWebUrl(url)) return;
  if (ts == 0) ts = QDateTime::currentSecsSinceEpoch();
  const QString u = url.toString(QUrl::RemoveFragment);
  {  // reload / redirect bounce within 5 s of the same page: one entry
    Q(last, "SELECT id, url, ts FROM history ORDER BY id DESC LIMIT 1");
    if (last.exec() && last.next() && last.value(1).toString() == u && ts - last.value(2).toLongLong() < 5) return;
  }
  Q(q, "INSERT INTO history(url,title,ts) VALUES(?,?,?)");
  q.addBindValue(u);
  q.addBindValue(title.left(300));
  q.addBindValue(ts);
  q.exec();
}

void Database::updateTitle(const QUrl& url, const QString& title) {
  if (!open_ || !isWebUrl(url) || title.isEmpty()) return;
  Q(q, "UPDATE history SET title=? WHERE id=(SELECT id FROM history WHERE url=? ORDER BY id DESC LIMIT 1)");
  q.addBindValue(title.left(300));
  q.addBindValue(url.toString(QUrl::RemoveFragment));
  q.exec();
}

static QString likeEscape(const QString& s) {
  QString o = s;
  o.replace('\\', "\\\\").replace('%', "\\%").replace('_', "\\_");
  return "%" + o + "%";
}

QList<HistoryEntry> Database::history(const QString& query, int limit) const {
  QList<HistoryEntry> out;
  if (!open_) return out;
  Q(q, "SELECT id,url,title,ts FROM history WHERE (:q='' OR title LIKE :like ESCAPE '\\' OR url LIKE :like ESCAPE '\\') ORDER BY ts DESC, id DESC LIMIT :lim");
  q.bindValue(":q", query.trimmed());
  q.bindValue(":like", likeEscape(query.trimmed()));
  q.bindValue(":lim", qBound(1, limit, 5000));
  if (q.exec())
    while (q.next()) out.append({q.value(0).toLongLong(), q.value(1).toString(), q.value(2).toString(), q.value(3).toLongLong()});
  return out;
}

bool Database::deleteHistory(qint64 id) {
  if (!open_) return false;
  Q(q, "DELETE FROM history WHERE id=?");
  q.addBindValue(id);
  return q.exec() && q.numRowsAffected() > 0;
}
void Database::clearHistory() { if (open_) { exec("DELETE FROM history"); exec("DELETE FROM favicons"); } }

QList<TopSite> Database::topSites(int limit) const {
  QList<TopSite> out;
  if (!open_) return out;
  Q(q, "SELECT url, MAX(title), COUNT(*) c FROM history WHERE ts > ? GROUP BY url ORDER BY c DESC, MAX(id) DESC LIMIT ?");
  q.addBindValue(QDateTime::currentSecsSinceEpoch() - 90 * 86400);
  q.addBindValue(qBound(1, limit, 50));
  if (q.exec())
    while (q.next()) out.append({q.value(0).toString(), q.value(1).toString(), q.value(2).toInt()});
  return out;
}

QStringList Database::suggest(const QString& prefix, int limit) const {
  QStringList out;
  const QString p = prefix.trimmed();
  if (!open_ || p.size() < 2) return out;
  Q(q, "SELECT url, title FROM (SELECT url, title, 0 r FROM bookmarks WHERE url LIKE :like ESCAPE '\\' OR title LIKE :like ESCAPE '\\' "
       "UNION ALL SELECT url, MAX(title), 1 FROM history WHERE url LIKE :like ESCAPE '\\' OR title LIKE :like ESCAPE '\\' GROUP BY url) "
       "GROUP BY url ORDER BY MIN(r), url LIMIT :lim");
  q.bindValue(":like", likeEscape(p));
  q.bindValue(":lim", qBound(1, limit, 20));
  if (q.exec())
    while (q.next()) out << q.value(0).toString() + "\t" + q.value(1).toString();
  return out;
}

bool Database::addBookmark(const QUrl& url, const QString& title) {
  if (!open_ || !isWebUrl(url)) return false;
  Q(q, "INSERT OR IGNORE INTO bookmarks(url,title,created) VALUES(?,?,?)");
  q.addBindValue(url.toString(QUrl::RemoveFragment));
  q.addBindValue(title.left(300).isEmpty() ? url.host() : title.left(300));
  q.addBindValue(QDateTime::currentSecsSinceEpoch());
  return q.exec();
}
bool Database::removeBookmark(qint64 id) {
  if (!open_) return false;
  Q(q, "DELETE FROM bookmarks WHERE id=?");
  q.addBindValue(id);
  return q.exec() && q.numRowsAffected() > 0;
}
bool Database::removeBookmarkByUrl(const QUrl& url) {
  if (!open_) return false;
  Q(q, "DELETE FROM bookmarks WHERE url=?");
  q.addBindValue(url.toString(QUrl::RemoveFragment));
  return q.exec() && q.numRowsAffected() > 0;
}
bool Database::isBookmarked(const QUrl& url) const {
  if (!open_) return false;
  Q(q, "SELECT 1 FROM bookmarks WHERE url=?");
  q.addBindValue(url.toString(QUrl::RemoveFragment));
  return q.exec() && q.next();
}
QList<Bookmark> Database::bookmarks() const {
  QList<Bookmark> out;
  if (!open_) return out;
  Q(q, "SELECT id,url,title,created FROM bookmarks ORDER BY id DESC");
  if (q.exec())
    while (q.next()) out.append({q.value(0).toLongLong(), q.value(1).toString(), q.value(2).toString(), q.value(3).toLongLong()});
  return out;
}

void Database::setFavicon(const QString& host, const QByteArray& png) {
  if (!open_ || host.isEmpty() || png.isEmpty() || png.size() > 64 * 1024) return;
  Q(q, "INSERT OR REPLACE INTO favicons(host,png,updated) VALUES(?,?,?)");
  q.addBindValue(host.toLower());
  q.addBindValue(png);
  q.addBindValue(QDateTime::currentSecsSinceEpoch());
  q.exec();
}
QByteArray Database::favicon(const QString& host) const {
  if (!open_) return {};
  Q(q, "SELECT png FROM favicons WHERE host=?");
  q.addBindValue(host.toLower());
  return q.exec() && q.next() ? q.value(0).toByteArray() : QByteArray();
}

qint64 Database::addDownload(const QUrl& url, const QString& path, const QString& name, qint64 total) {
  if (!open_) return -1;
  Q(q, "INSERT INTO downloads(url,path,name,total,received,state,ts) VALUES(?,?,?,?,0,'active',?)");
  q.addBindValue(url.toString());
  q.addBindValue(path);
  q.addBindValue(name);
  q.addBindValue(total);
  q.addBindValue(QDateTime::currentSecsSinceEpoch());
  return q.exec() ? q.lastInsertId().toLongLong() : -1;
}
void Database::updateDownload(qint64 id, qint64 received, qint64 total, const QString& state) {
  if (!open_) return;
  Q(q, "UPDATE downloads SET received=?, total=?, state=? WHERE id=?");
  q.addBindValue(received);
  q.addBindValue(total);
  q.addBindValue(state);
  q.addBindValue(id);
  q.exec();
}
static DownloadRow rowOf(const QSqlQuery& q) {
  return {q.value(0).toLongLong(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString(), q.value(4).toLongLong(),
          q.value(5).toLongLong(), q.value(6).toString(), q.value(7).toLongLong()};
}
QList<DownloadRow> Database::downloads() const {
  QList<DownloadRow> out;
  if (!open_) return out;
  Q(q, "SELECT id,url,path,name,total,received,state,ts FROM downloads ORDER BY id DESC LIMIT 500");
  if (q.exec())
    while (q.next()) out.append(rowOf(q));
  return out;
}
DownloadRow Database::download(qint64 id) const {
  DownloadRow r{-1, {}, {}, {}, 0, 0, {}, 0};
  if (!open_) return r;
  Q(q, "SELECT id,url,path,name,total,received,state,ts FROM downloads WHERE id=?");
  q.addBindValue(id);
  if (q.exec() && q.next()) r = rowOf(q);
  return r;
}
void Database::removeDownload(qint64 id) {
  if (!open_) return;
  Q(q, "DELETE FROM downloads WHERE id=?");
  q.addBindValue(id);
  q.exec();
}
void Database::clearFinishedDownloads() { if (open_) exec("DELETE FROM downloads WHERE state != 'active'"); }

}  // namespace screwb
