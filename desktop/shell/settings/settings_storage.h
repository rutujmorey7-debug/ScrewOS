#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>
#include <utility>
#include <vector>

namespace screw::settings::storage {

/// Total size of the files below `path` (symlinks are not followed). Stops after `maxEntries` entries and sets `truncated`.
qint64 dirSize(const QString& path, int maxEntries = 200000, bool* truncated = nullptr);

/// Deletes everything *inside* `dir` (not `dir` itself). Safety rules: `dir` must be a real directory located strictly
/// below `allowedRoot` (so the home folder or "/" can never be passed by mistake), and symlinks are removed as links, never
/// followed. Returns the bytes freed, or -1 with `error` set.
qint64 cleanContents(const QString& dir, const QString& allowedRoot, QString* error = nullptr);

struct LargeFile {
  QString path;
  qint64 size = 0;
};

/// Finds the biggest files under a folder in small slices on the UI thread (bounded folders; symlinks not followed).
class LargeFileScan : public QObject {
  Q_OBJECT
 public:
  explicit LargeFileScan(QObject* parent = nullptr);
  void start(const QString& root, qint64 minBytes = 50LL * 1024 * 1024, int maxResults = 15, int maxDirs = 20000);
  void cancel();
  bool running() const noexcept { return timer_.isActive(); }
  bool hitLimit() const noexcept { return hitLimit_; }
  const QList<LargeFile>& results() const noexcept { return results_; }

 signals:
  void finished();

 private:
  void tick();
  std::vector<QString> pending_;
  size_t head_ = 0;
  qint64 minBytes_ = 0;
  int maxResults_ = 15, dirsLeft_ = 0;
  bool hitLimit_ = false;
  QList<LargeFile> results_;
  QTimer timer_;
};

}  // namespace screw::settings::storage
