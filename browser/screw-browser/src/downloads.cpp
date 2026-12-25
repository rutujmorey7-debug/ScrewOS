#include "downloads.h"

#include <QDesktopServices>
#include <algorithm>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

namespace screwb {

DownloadManager::DownloadManager(Database* db, QObject* parent) : QObject(parent), db_(db) {}

QString DownloadManager::downloadDir() {
  const QByteArray e = qgetenv("SCREW_BROWSER_DOWNLOADS");
  QString d = e.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) : QString::fromLocal8Bit(e);
  if (d.isEmpty()) d = QDir::homePath() + "/Downloads";
  QDir().mkpath(d);
  return QFileInfo(d).absoluteFilePath();
}

QString DownloadManager::sanitizeName(const QString& suggested) {
  QString n = QFileInfo(QString(suggested).replace('\\', '/')).fileName();  // drop any directory part, either separator
  n.replace(QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f:*?\"<>|]")), "_");
  n = n.trimmed();
  while (n.startsWith('.')) n.remove(0, 1);  // no hidden files, no ".."
  if (n.isEmpty()) n = "download";
  if (n.toUtf8().size() > 200) n = n.left(120) + n.mid(n.lastIndexOf('.') >= 0 ? n.lastIndexOf('.') : n.size()).left(20);
  return n;
}

QString DownloadManager::uniqueName(const QString& dir, const QString& name) {
  if (!QFileInfo::exists(dir + "/" + name)) return name;
  const QFileInfo fi(name);
  const QString base = fi.completeBaseName(), ext = fi.suffix().isEmpty() ? QString() : "." + fi.suffix();
  for (int i = 1; i < 10000; ++i) {
    const QString c = QString("%1 (%2)%3").arg(base).arg(i).arg(ext);
    if (!QFileInfo::exists(dir + "/" + c)) return c;
  }
  return name;
}

bool DownloadManager::isRiskyType(const QString& fileName) {
  static const QStringList ext{"sh", "bash", "run", "bin", "appimage", "desktop", "deb", "rpm", "exe", "msi", "bat", "cmd", "com", "scr", "jar",
                               "py", "pl", "rb", "js", "vbs", "ps1", "apk", "so", "service", "timer", "pkg", "dmg", "snap", "flatpakref"};
  return ext.contains(QFileInfo(fileName).suffix().toLower());
}

void DownloadManager::handle(QWebEngineDownloadRequest* req, bool isPrivate) {
  const QString dir = downloadDir();
  const QString name = uniqueName(dir, sanitizeName(req->downloadFileName()));
  req->setDownloadDirectory(dir);
  req->setDownloadFileName(name);
  const QString path = dir + "/" + name;
  const qint64 id = isPrivate ? nextPrivateId_-- : db_->addDownload(req->url(), path, name, req->totalBytes());
  if (isPrivate) privateRows_.prepend({id, req->url().toString(), path, name, req->totalBytes(), 0, "active", QDateTime::currentSecsSinceEpoch()});
  live_.insert(id, {req, isPrivate});
  auto update = [this, id, req, isPrivate, name] {
    if (!req) return;
    QString state = "active";
    switch (req->state()) {
      case QWebEngineDownloadRequest::DownloadCompleted: state = "completed"; break;
      case QWebEngineDownloadRequest::DownloadCancelled: state = "cancelled"; break;
      case QWebEngineDownloadRequest::DownloadInterrupted: state = "interrupted"; break;
      default: break;
    }
    if (isPrivate) {
      for (auto& r : privateRows_)
        if (r.id == id) { r.received = req->receivedBytes(); r.total = req->totalBytes(); r.state = state; }
    } else {
      db_->updateDownload(id, req->receivedBytes(), req->totalBytes(), state);
    }
    emit changed();
    if (state != "active") {
      live_.remove(id);
      emit downloadFinished(name, state == "completed");
    }
  };
  connect(req, &QWebEngineDownloadRequest::receivedBytesChanged, this, update);
  connect(req, &QWebEngineDownloadRequest::totalBytesChanged, this, update);
  connect(req, &QWebEngineDownloadRequest::stateChanged, this, update);
  req->accept();
  emit downloadStarted(name);
  emit changed();
}

QList<DownloadRow> DownloadManager::rows(bool includePrivate) const {
  QList<DownloadRow> out = includePrivate ? privateRows_ : QList<DownloadRow>();
  out += db_->downloads();
  return out;
}

DownloadRow DownloadManager::find(qint64 id) const {
  if (id < 0) {
    for (const auto& r : privateRows_)
      if (r.id == id) return r;
    return {-1, {}, {}, {}, 0, 0, {}, 0};
  }
  return db_->download(id);
}

bool DownloadManager::cancel(qint64 id) {
  const auto it = live_.constFind(id);
  if (it == live_.constEnd() || !it->req) return false;
  it->req->cancel();
  return true;
}

static bool insideDownloads(const QString& path) {
  const QString canon = QFileInfo(path).canonicalFilePath();
  const QString dir = QFileInfo(DownloadManager::downloadDir()).canonicalFilePath();
  return !canon.isEmpty() && !dir.isEmpty() && canon.startsWith(dir + "/");
}

bool DownloadManager::openFile(qint64 id, QString* error) {
  const DownloadRow r = find(id);
  auto fail = [&](const char* m) { if (error) *error = m; return false; };
  if (r.id == -1 || r.state != "completed") return fail("download is not finished");
  if (!insideDownloads(r.path)) return fail("file is no longer in the Downloads folder");
  if (isRiskyType(r.name)) return fail("programs and scripts are never opened from the browser; use 'Show in folder'");
  return QDesktopServices::openUrl(QUrl::fromLocalFile(r.path)) || fail("no application is set up to open this file");
}

bool DownloadManager::showFolder(qint64 id, QString* error) {
  const DownloadRow r = find(id);
  if (r.id == -1 || !insideDownloads(r.path)) { if (error) *error = "file is no longer in the Downloads folder"; return false; }
  return QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(r.path).absolutePath()));
}

bool DownloadManager::remove(qint64 id) {
  if (live_.contains(id)) return false;
  if (id < 0) {
    for (int i = 0; i < privateRows_.size(); ++i)
      if (privateRows_[i].id == id) { privateRows_.removeAt(i); emit changed(); return true; }
    return false;
  }
  db_->removeDownload(id);
  emit changed();
  return true;
}

void DownloadManager::clearFinished() {
  db_->clearFinishedDownloads();
  privateRows_.erase(std::remove_if(privateRows_.begin(), privateRows_.end(), [](const DownloadRow& r) { return r.state != "active"; }), privateRows_.end());
  emit changed();
}

int DownloadManager::activeCount() const { return live_.size(); }

}  // namespace screwb
