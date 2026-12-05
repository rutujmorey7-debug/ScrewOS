#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "settings/settings_catalog.h"
#include "settings/settings_storage.h"
#include "settings/settings_sysinfo.h"
#include "test_framework.h"

using namespace screw::settings;

namespace {
void ensureApp() {
  static int argc = 1;
  static char name[] = "test_settings_logic";
  static char* argv[] = {name, nullptr};
  static QCoreApplication* a = new QCoreApplication(argc, argv);
  (void)a;
}
void write(const QString& path, const QByteArray& data) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile f(path);
  f.open(QIODevice::WriteOnly);
  f.write(data);
}
Catalog sample() {
  Catalog c;
  c.add({"system.notifications", "System", "Notifications", "Pop-ups", {"alerts"}, {{"Do not disturb", {"focus", "quiet"}}}, nullptr});
  c.add({"system.storage", "System", "Storage", "Disk usage", {"disk"}, {{"Temporary files", {"cleanup"}}}, nullptr});
  c.add({"personalization.colors", "Personalization", "Colors", "Theme colours", {}, {{"Accent colour", {}}, {"Dark mode", {"night"}}}, nullptr});
  return c;
}
}  // namespace

SCREW_TEST(search_finds_pages_settings_and_keywords) {
  ensureApp();
  const Catalog c = sample();
  auto hits = searchCatalog(c, "storage");
  CHECK(!hits.isEmpty());
  CHECK(hits[0].pageId == "system.storage");
  hits = searchCatalog(c, "do not disturb");
  CHECK(!hits.isEmpty() && hits[0].kind == SearchHit::Kind::Setting && hits[0].pageId == "system.notifications");
  CHECK(hits[0].settingTitle == "Do not disturb");
  hits = searchCatalog(c, "quiet");  // keyword only
  CHECK(!hits.isEmpty() && hits[0].settingTitle == "Do not disturb");
  hits = searchCatalog(c, "personalization");  // category
  CHECK(!hits.isEmpty() && hits[0].kind == SearchHit::Kind::Category && hits[0].pageId == "personalization.colors");
  CHECK(searchCatalog(c, "zzzqqq").isEmpty());
  CHECK(searchCatalog(c, "   ").isEmpty());
  CHECK(searchCatalog(c, "o", 2).size() <= 2);
}

SCREW_TEST(catalog_groups_pages_in_order) {
  const Catalog c = sample();
  CHECK(c.categories() == QStringList({"System", "Personalization"}));
  CHECK_EQ(c.pagesIn("System").size(), 2u);
  CHECK(c.find("nope") == nullptr);
  CHECK(c.find("system.storage") != nullptr);
}

SCREW_TEST(navigation_history_behaves_like_a_browser) {
  NavigationHistory h;
  CHECK(!h.canBack() && !h.canForward() && h.current().isEmpty());
  h.visit("a");
  h.visit("a");  // same page again is ignored
  h.visit("b");
  h.visit("c");
  CHECK_EQ(h.size(), 3);
  CHECK(h.back() == "b");
  CHECK(h.back() == "a");
  CHECK(!h.canBack() && h.back().isEmpty());
  CHECK(h.forward() == "b");
  h.visit("d");  // drops "c"
  CHECK(!h.canForward());
  CHECK(h.current() == "d");
  CHECK_EQ(h.size(), 3);
}

SCREW_TEST(sysinfo_reads_fake_proc_and_etc) {
  QTemporaryDir t;
  const QString p = t.path() + "/proc", e = t.path() + "/etc";
  write(e + "/os-release", "NAME=\"X\"\nPRETTY_NAME=\"SCREW OS Test 1\"\nVERSION_ID=\"9.1\"\n");
  write(p + "/sys/kernel/osrelease", "6.1.0-test\n");
  write(p + "/cpuinfo", "processor\t: 0\nmodel name\t: Fake CPU 3000\nprocessor\t: 1\nmodel name\t: Fake CPU 3000\n");
  write(p + "/meminfo", "MemTotal:        8000000 kB\nMemFree: 1 kB\nMemAvailable:    3000000 kB\n");
  write(p + "/uptime", "93784.50 1234.0\n");
  CHECK(sysinfo::prettyOsName(e) == "SCREW OS Test 1");
  CHECK(sysinfo::osVersionId(e) == "9.1");
  CHECK(sysinfo::kernelRelease(p) == "6.1.0-test");
  CHECK(sysinfo::cpuModel(p) == "Fake CPU 3000");
  CHECK_EQ(sysinfo::cpuThreads(p), 2);
  CHECK_EQ(sysinfo::memTotalKb(p), 8000000);
  CHECK_EQ(sysinfo::memAvailableKb(p), 3000000);
  CHECK(sysinfo::uptimeSeconds(p) > 93784.0);
  // Missing sources give empty/zero, never invented values.
  CHECK(sysinfo::prettyOsName(t.path() + "/none").isEmpty());
  CHECK_EQ(sysinfo::memTotalKb(t.path() + "/none"), 0);
  CHECK(sysinfo::cpuModel(t.path() + "/none").isEmpty());
}

SCREW_TEST(sysinfo_formatting) {
  CHECK(sysinfo::formatBytes(0) == "0 B");
  CHECK(sysinfo::formatBytes(1536) == "1.5 KB");
  CHECK(sysinfo::formatBytes(3LL * 1024 * 1024 * 1024) == "3.0 GB");
  CHECK(sysinfo::formatDuration(30).size() > 0);
  CHECK(sysinfo::formatDuration(93784).contains("day"));
  CHECK(!sysinfo::currentUser().login.isEmpty());
}

SCREW_TEST(storage_dirsize_and_clean_are_safe) {
  ensureApp();
  QTemporaryDir t;
  const QString home = t.path();
  const QString cache = home + "/cache";
  write(cache + "/a.bin", QByteArray(1000, 'a'));
  write(cache + "/sub/b.bin", QByteArray(500, 'b'));
  write(home + "/keep/precious.txt", "keep");
  CHECK_EQ(storage::dirSize(cache), 1500);
  // A symlink inside the cache pointing outside is removed as a link; its target survives.
  CHECK(QFile::link(home + "/keep", cache + "/link"));
  QString err;
  CHECK_EQ(storage::cleanContents(cache, home, &err), 1500);
  CHECK(err.isEmpty());
  CHECK(QDir(cache).isEmpty());
  CHECK(QFile::exists(home + "/keep/precious.txt"));
  CHECK(QDir(cache).exists());  // the folder itself stays
  // Refuses the allowed root itself, paths outside it, and non-directories.
  CHECK_EQ(storage::cleanContents(home, home, &err), -1);
  CHECK(!err.isEmpty());
  QTemporaryDir other;
  write(other.path() + "/x", "x");
  CHECK_EQ(storage::cleanContents(other.path(), home, &err), -1);
  CHECK(QFile::exists(other.path() + "/x"));
  CHECK_EQ(storage::cleanContents(home + "/keep/precious.txt", home, &err), -1);
  CHECK_EQ(storage::cleanContents(home + "/does-not-exist", home, &err), -1);
  // ".." cannot escape the root.
  CHECK_EQ(storage::cleanContents(home + "/keep/../../", home, &err), -1);
  CHECK(QFile::exists(home + "/keep/precious.txt"));
}

SCREW_TEST(storage_large_file_scan_finds_big_files_only) {
  ensureApp();
  QTemporaryDir t;
  write(t.path() + "/big/a.bin", QByteArray(300000, 'a'));
  write(t.path() + "/small.bin", QByteArray(10, 'b'));
  write(t.path() + "/mid/c.bin", QByteArray(200000, 'c'));
  storage::LargeFileScan scan;
  bool done = false;
  QObject::connect(&scan, &storage::LargeFileScan::finished, [&] { done = true; });
  scan.start(t.path(), 100000, 10);
  for (int i = 0; i < 2000 && !done; ++i) QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
  CHECK(done);
  CHECK_EQ(scan.results().size(), 2);
  CHECK_EQ(scan.results()[0].size, 300000);  // biggest first
  CHECK(scan.results()[1].path.endsWith("c.bin"));
}

