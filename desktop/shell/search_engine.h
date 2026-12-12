#pragma once

#include <QDir>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <utility>
#include <vector>

namespace screw::shell {

/// One search hit. `id` is what activating it means: an application id (Apps, Settings), a fixed command id such as
/// "cmd:shutdown" (Commands), or an absolute path (Files, Recent). Typed text is only ever matched against these lists;
/// it is never interpreted or executed.
struct SearchResult {
  enum class Category { App, Setting, Command, File, Recent };
  Category category = Category::App;
  QString title;
  QString subtitle;
  QString id;
  int score = 0;
  bool isDir = false;
};

QString categoryName(SearchResult::Category c);

namespace search {

struct AppEntry {
  QString id, name;
};

/// 100 exact, 80 name starts with query, 60 a word starts with it, 40 contains it, 0 no match (case-insensitive).
int matchScore(const QString& text, const QString& query);

/// Installed apps, settings pages and fixed system commands that match. Sorted: category order, then score, then title.
QList<SearchResult> searchStatic(const QString& query, const std::vector<AppEntry>& apps);

/// Recently used files from a freedesktop `recently-used.xbel` file (only files that still exist).
QList<SearchResult> searchRecent(const QString& query, const QString& xbelPath, int limit = 5);
/// The newest recently-used files that still exist, newest first (no query).
QList<SearchResult> listRecent(const QString& xbelPath, int limit = 6);

}  // namespace search

/// Incremental file-name search under some roots. Runs on the UI thread in small time slices (a few directories per
/// tick) so the desktop stays responsive, with hard limits on depth, directories visited and results. It skips hidden
/// entries and does not follow symlinks. Starting a new search cancels the previous one.
class FileSearch : public QObject {
  Q_OBJECT
 public:
  explicit FileSearch(QObject* parent = nullptr);
  void start(const QString& query, const QStringList& roots, int maxResults = 8, int maxDepth = 5, int maxDirs = 3000);
  void cancel();
  bool running() const noexcept { return timer_.isActive(); }

 signals:
  void found(const QList<SearchResult>& newResults);  ///< Batches as they are found.
  void finished();

 private:
  void tick();
  QString query_;
  std::vector<std::pair<QString, int>> pending_;  ///< Directories still to visit (path, depth); used as a queue.
  size_t head_ = 0;
  int found_ = 0, maxResults_ = 8, maxDepth_ = 5, dirsLeft_ = 0;
  QTimer timer_;
};

}  // namespace screw::shell
