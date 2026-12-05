#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <chrono>
#include <functional>
#include <thread>

#include "search_engine.h"
#include "test_framework.h"

using namespace screw::shell;

namespace {
void ensureApp() {
  static int argc = 1;
  static char name[] = "test_search_engine";
  static char* argv[] = {name, nullptr};
  static QCoreApplication* a = new QCoreApplication(argc, argv);
  (void)a;
}
bool waitFor(const std::function<bool()>& pred, int ms = 5000) {
  ensureApp();
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    if (pred()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return pred();
}
void touch(const QString& path) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile f(path);
  f.open(QIODevice::WriteOnly);
  f.write("x");
}
const std::vector<search::AppEntry> kApps = {{"org.screwos.paint", "Paint"}, {"org.screwos.notepad", "Notepad"}, {"org.screwos.calculator", "Calculator"}};
}  // namespace

SCREW_TEST(match_score_ranks_exact_prefix_word_substring) {
  CHECK_EQ(search::matchScore("Paint", "paint"), 100);
  CHECK_EQ(search::matchScore("Paint", "pai"), 80);
  CHECK_EQ(search::matchScore("Task Manager", "man"), 60);
  CHECK_EQ(search::matchScore("Notepad", "tep"), 40);
  CHECK_EQ(search::matchScore("Notepad", "zzz"), 0);
  CHECK_EQ(search::matchScore("Notepad", "   "), 0);
}

SCREW_TEST(static_search_groups_and_orders_categories) {
  const auto r = search::searchStatic("dark", kApps);
  bool command = false;
  for (const auto& x : r) command |= x.id == "cmd:darkmode";
  CHECK(command);
  const auto p = search::searchStatic("pai", kApps);
  CHECK(!p.isEmpty() && p.first().id == "org.screwos.paint" && p.first().category == SearchResult::Category::App);
  const auto w = search::searchStatic("wifi", kApps);  // found through keywords
  bool quick = false;
  for (const auto& x : w) quick |= x.id == "cmd:quicksettings";
  CHECK(quick);
  const auto s = search::searchStatic("wallpaper", kApps);
  CHECK(!s.isEmpty() && s.first().id == "org.screwos.appearance");
  CHECK(search::searchStatic("", kApps).isEmpty());
}

SCREW_TEST(typed_text_is_never_a_command) {
  // A shell-looking query matches nothing and in particular never produces a runnable entry.
  const auto r = search::searchStatic("rm -rf /; poweroff", kApps);
  for (const auto& x : r) CHECK(x.id.startsWith("cmd:") || x.id.startsWith("org.screwos."));
  const auto r2 = search::searchStatic("$(reboot)", kApps);
  CHECK(r2.isEmpty());
}

SCREW_TEST(recent_files_from_xbel) {
  QTemporaryDir dir;
  touch(dir.path() + "/report final.txt");
  touch(dir.path() + "/other.png");
  QFile x(dir.path() + "/recent.xbel");
  x.open(QIODevice::WriteOnly);
  x.write(("<?xml version=\"1.0\"?><xbel>"
           "<bookmark href=\"file://" + dir.path() + "/report%20final.txt\"></bookmark>"
           "<bookmark href=\"file://" + dir.path() + "/other.png\"></bookmark>"
           "<bookmark href=\"file://" + dir.path() + "/deleted.txt\"></bookmark>"
           "<bookmark href=\"https://example.com/report\"></bookmark></xbel>").toUtf8());
  x.close();
  const auto r = search::searchRecent("report", dir.path() + "/recent.xbel");
  CHECK_EQ(r.size(), 1);
  CHECK(r[0].title == "report final.txt");
  CHECK(r[0].category == SearchResult::Category::Recent);
  CHECK(search::searchRecent("deleted", dir.path() + "/recent.xbel").isEmpty());  // missing files are skipped
  CHECK(search::searchRecent("report", dir.path() + "/nope.xbel").isEmpty());
}

SCREW_TEST(file_search_finds_by_name_skips_hidden_and_respects_limits) {
  QTemporaryDir dir;
  touch(dir.path() + "/docs/budget-2026.txt");
  touch(dir.path() + "/docs/deep/er/budget-old.txt");
  touch(dir.path() + "/.hidden/budget-secret.txt");
  touch(dir.path() + "/a/b/c/d/e/f/g/budget-too-deep.txt");
  ensureApp();
  FileSearch fs;
  QList<SearchResult> all;
  bool done = false;
  QObject::connect(&fs, &FileSearch::found, [&](const QList<SearchResult>& b) { all += b; });
  QObject::connect(&fs, &FileSearch::finished, [&] { done = true; });
  fs.start("budget", {dir.path()});
  CHECK(waitFor([&] { return done; }));
  QStringList names;
  for (const auto& r : all) names << r.title;
  CHECK(names.contains("budget-2026.txt"));
  CHECK(names.contains("budget-old.txt"));
  CHECK(!names.contains("budget-secret.txt"));      // hidden directories are not searched
  CHECK(!names.contains("budget-too-deep.txt"));    // depth limit
  // Result cap.
  for (int i = 0; i < 30; ++i) touch(dir.path() + QString("/many/file-%1.dat").arg(i));
  all.clear();
  done = false;
  fs.start("file-", {dir.path()}, 5);
  CHECK(waitFor([&] { return done; }));
  CHECK_EQ(all.size(), 5);
  // Cancel stops quietly.
  fs.start("budget", {dir.path()});
  fs.cancel();
  CHECK(!fs.running());
}
