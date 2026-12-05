#include "settings_storage.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <algorithm>

namespace screw::settings::storage {

qint64 dirSize(const QString& path, int maxEntries, bool* truncated) {
  qint64 total = 0;
  int n = 0;
  if (truncated != nullptr) *truncated = false;
  QDirIterator it(path, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
  while (it.hasNext()) {
    it.next();
    if (++n > maxEntries) {
      if (truncated != nullptr) *truncated = true;
      break;
    }
    const QFileInfo fi = it.fileInfo();
    if (fi.isFile()) total += fi.size();
  }
  return total;
}

qint64 cleanContents(const QString& dir, const QString& allowedRoot, QString* error) {
  auto fail = [&](const QString& m) {
    if (error != nullptr) *error = m;
    return qint64(-1);
  };
  const QFileInfo di(dir);
  if (!di.isDir() || di.isSymLink()) return fail("Not a folder: " + dir);
  const QString canon = di.canonicalFilePath();
  const QString root = QFileInfo(allowedRoot).canonicalFilePath();
  if (canon.isEmpty() || root.isEmpty() || canon == root || !canon.startsWith(root + "/")) return fail("Refusing to clean outside the allowed location");
  qint64 freed = 0;
  const auto entries = QDir(canon).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name);
  for (const QFileInfo& e : entries) {
    if (e.isSymLink() || e.isFile()) {
      freed += e.isSymLink() ? 0 : e.size();
      if (!QFile::remove(e.absoluteFilePath())) return fail("Could not remove " + e.fileName());
    } else if (e.isDir()) {
      freed += dirSize(e.absoluteFilePath());
      if (!QDir(e.absoluteFilePath()).removeRecursively()) return fail("Could not remove " + e.fileName());
    }
  }
  return freed;
}

LargeFileScan::LargeFileScan(QObject* parent) : QObject(parent) {
  timer_.setInterval(0);
  connect(&timer_, &QTimer::timeout, this, [this] { tick(); });
}

void LargeFileScan::cancel() {
  timer_.stop();
  pending_.clear();
  head_ = 0;
}

void LargeFileScan::start(const QString& root, qint64 minBytes, int maxResults, int maxDirs) {
  cancel();
  results_.clear();
  hitLimit_ = false;
  minBytes_ = minBytes;
  maxResults_ = maxResults;
  dirsLeft_ = maxDirs;
  if (QFileInfo(root).isDir()) pending_.push_back(root);
  timer_.start();
}

void LargeFileScan::tick() {
  for (int d = 0; d < 6 && head_ < pending_.size() && dirsLeft_ > 0; ++d) {
    const QString path = pending_[head_++];
    --dirsLeft_;
    const auto entries = QDir(path).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::NoSymLinks, QDir::NoSort);
    int looked = 0;
    for (const QFileInfo& e : entries) {
      if (++looked > 5000) break;
      if (e.isDir()) pending_.push_back(e.absoluteFilePath());
      else if (e.isFile() && e.size() >= minBytes_) results_.push_back({e.absoluteFilePath(), e.size()});
    }
    std::sort(results_.begin(), results_.end(), [](const LargeFile& a, const LargeFile& b) { return a.size > b.size; });
    while (results_.size() > maxResults_) results_.removeLast();
  }
  if (head_ >= pending_.size() || dirsLeft_ <= 0) {
    hitLimit_ = head_ < pending_.size();
    timer_.stop();
    pending_.clear();
    head_ = 0;
    emit finished();
  }
}

}  // namespace screw::settings::storage
