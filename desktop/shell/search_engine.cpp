#include "search_engine.h"

#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>

namespace screw::shell {

QString categoryName(SearchResult::Category c) {
  switch (c) {
    case SearchResult::Category::App: return "Apps";
    case SearchResult::Category::Setting: return "Settings";
    case SearchResult::Category::Command: return "Commands";
    case SearchResult::Category::File: return "Files";
    case SearchResult::Category::Recent: return "Recent";
  }
  return {};
}

namespace search {

int matchScore(const QString& text, const QString& query) {
  const QString q = query.trimmed();
  if (q.isEmpty()) return 0;
  if (text.compare(q, Qt::CaseInsensitive) == 0) return 100;
  if (text.startsWith(q, Qt::CaseInsensitive)) return 80;
  for (const QString& w : text.split(QRegularExpression("[\\s._-]+"), Qt::SkipEmptyParts)) {
    if (w.startsWith(q, Qt::CaseInsensitive)) return 60;
  }
  return text.contains(q, Qt::CaseInsensitive) ? 40 : 0;
}

namespace {
struct Fixed {
  const char* id;
  const char* title;
  const char* subtitle;
  const char* keywords;
};
const Fixed kSettings[] = {
    {"org.screwos.appearance", "Appearance", "Theme, wallpaper, desktop look", "theme wallpaper background dark light colour color desktop icons taskbar"},
    {"org.screwos.applications", "Applications", "Installed apps and pinning", "apps install uninstall pin pinned"},
    {"org.screwos.settings", "Control Center", "All settings", "settings control panel preferences options"},
    {"org.screwos.sysinfo", "System information", "Hardware, memory, disks", "about cpu memory ram disk hardware version"},
};
const Fixed kCommands[] = {
    {"cmd:shutdown", "Shut down", "Power off this computer", "power off turn off poweroff"},
    {"cmd:restart", "Restart", "Reboot this computer", "reboot power"},
    {"cmd:exit", "Exit desktop", "Close the SCREW desktop session", "quit logout log out sign out"},
    {"cmd:showdesktop", "Show desktop", "Minimize or restore all windows", "minimize windows"},
    {"cmd:darkmode", "Toggle dark mode", "Switch between light and dark", "theme night"},
    {"cmd:dnd", "Toggle Do not disturb", "Silence notification pop-ups", "notifications mute quiet"},
    {"cmd:quicksettings", "Quick settings", "Wi-Fi, volume, brightness, battery saver", "wifi wi-fi network volume sound brightness airplane battery"},
    {"cmd:notifications", "Notification center", "Open notifications", "alerts messages"},
    {"cmd:clipboard", "Clipboard history", "Recent copied text", "copy paste"},
};

int scoreFixed(const Fixed& f, const QString& q) {
  int s = std::max(matchScore(f.title, q), matchScore(f.subtitle, q) / 2);
  for (const QString& k : QString(f.keywords).split(' ', Qt::SkipEmptyParts)) s = std::max(s, matchScore(k, q) / 2);
  return s;
}
}  // namespace

QList<SearchResult> searchStatic(const QString& query, const std::vector<AppEntry>& apps) {
  QList<SearchResult> out;
  const QString q = query.trimmed();
  if (q.isEmpty()) return out;
  for (const AppEntry& a : apps) {
    int s = std::max(matchScore(a.name, q), matchScore(a.id, q) / 2);
    if (s > 0) out.push_back({SearchResult::Category::App, a.name, "App", a.id, s, false});
  }
  for (const Fixed& f : kSettings) {
    const int s = scoreFixed(f, q);
    if (s > 0) out.push_back({SearchResult::Category::Setting, f.title, f.subtitle, f.id, s, false});
  }
  for (const Fixed& f : kCommands) {
    const int s = scoreFixed(f, q);
    if (s > 0) out.push_back({SearchResult::Category::Command, f.title, f.subtitle, f.id, s, false});
  }
  std::stable_sort(out.begin(), out.end(), [](const SearchResult& a, const SearchResult& b) {
    if (a.category != b.category) return a.category < b.category;
    if (a.score != b.score) return a.score > b.score;
    return a.title.toLower() < b.title.toLower();
  });
  return out;
}

QList<SearchResult> searchRecent(const QString& query, const QString& xbelPath, int limit) {
  QList<SearchResult> out;
  QFile f(xbelPath);
  if (query.trimmed().isEmpty() || !f.open(QIODevice::ReadOnly)) return out;
  const QString xml = QString::fromUtf8(f.read(2 * 1024 * 1024));  // bounded read
  static const QRegularExpression re("<bookmark\\s+href=\"([^\"]+)\"");
  auto it = re.globalMatch(xml);
  QStringList seen;
  QList<SearchResult> all;
  while (it.hasNext()) {
    const QUrl url(it.next().captured(1).replace("&amp;", "&"));
    if (!url.isLocalFile()) continue;
    const QString path = url.toLocalFile();
    const QFileInfo fi(path);
    if (!fi.exists() || seen.contains(path)) continue;
    seen << path;
    const int s = matchScore(fi.fileName(), query);
    if (s > 0) all.push_back({SearchResult::Category::Recent, fi.fileName(), fi.absolutePath(), path, s, fi.isDir()});
  }
  std::reverse(all.begin(), all.end());  // xbel lists oldest first
  std::stable_sort(all.begin(), all.end(), [](const SearchResult& a, const SearchResult& b) { return a.score > b.score; });
  for (const auto& r : all) {
    if (out.size() >= limit) break;
    out.push_back(r);
  }
  return out;
}

QList<SearchResult> listRecent(const QString& xbelPath, int limit) {
  QList<SearchResult> out;
  QFile f(xbelPath);
  if (!f.open(QIODevice::ReadOnly)) return out;
  const QString xml = QString::fromUtf8(f.read(2 * 1024 * 1024));
  static const QRegularExpression re("<bookmark\\s+href=\"([^\"]+)\"");
  QStringList paths;
  for (auto it = re.globalMatch(xml); it.hasNext();) {
    const QUrl url(it.next().captured(1).replace("&amp;", "&"));
    if (url.isLocalFile() && !paths.contains(url.toLocalFile())) paths << url.toLocalFile();
  }
  for (auto it = paths.crbegin(); it != paths.crend() && out.size() < limit; ++it) {
    const QFileInfo fi(*it);
    if (fi.exists()) out.push_back({SearchResult::Category::Recent, fi.fileName(), fi.absolutePath(), *it, 1, fi.isDir()});
  }
  return out;
}

}  // namespace search

FileSearch::FileSearch(QObject* parent) : QObject(parent) {
  timer_.setInterval(0);
  connect(&timer_, &QTimer::timeout, this, [this] { tick(); });
}

void FileSearch::cancel() {
  timer_.stop();
  pending_.clear();
  head_ = 0;
}

void FileSearch::start(const QString& query, const QStringList& roots, int maxResults, int maxDepth, int maxDirs) {
  cancel();
  query_ = query.trimmed();
  if (query_.isEmpty()) {
    emit finished();
    return;
  }
  found_ = 0;
  maxResults_ = maxResults;
  maxDepth_ = maxDepth;
  dirsLeft_ = maxDirs;
  for (const QString& r : roots) {
    if (QFileInfo(r).isDir()) pending_.push_back({r, 0});
  }
  timer_.start();
}

void FileSearch::tick() {
  QList<SearchResult> batch;
  for (int d = 0; d < 4 && head_ < pending_.size() && dirsLeft_ > 0 && found_ < maxResults_; ++d) {
    const auto [path, depth] = pending_[head_++];
    --dirsLeft_;
    const QDir dir(path);
    const auto entries = dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
    int looked = 0;
    for (const QFileInfo& e : entries) {
      if (++looked > 2000) break;  // a single huge directory must not stall the UI
      const QString name = e.fileName();
      if (name.startsWith('.')) continue;
      if (e.isDir() && depth < maxDepth_) pending_.push_back({e.absoluteFilePath(), depth + 1});
      const int s = search::matchScore(name, query_);
      if (s > 0 && found_ < maxResults_) {
        ++found_;
        batch.push_back({e.isDir() ? SearchResult::Category::File : SearchResult::Category::File, name, e.absolutePath(), e.absoluteFilePath(), s, e.isDir()});
      }
    }
  }
  if (!batch.isEmpty()) emit found(batch);
  if (head_ >= pending_.size() || dirsLeft_ <= 0 || found_ >= maxResults_) {
    timer_.stop();
    pending_.clear();
    head_ = 0;
    emit finished();
  }
}

}  // namespace screw::shell
