#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>

#include "screw/appfs/screw_appfs.h"
#include "test_framework.h"

using namespace screw::appfs;
using screw::packaging::Package;
namespace fs = std::filesystem;

namespace {

std::string manifestJson(const std::string& id, const std::string& version, const std::vector<std::string>& perms, int quotaMb = 64,
                         bool persistent = true) {
  std::string p;
  for (std::size_t i = 0; i < perms.size(); ++i) p += (i ? ", \"" : "\"") + perms[i] + "\"";
  return "{\"id\":\"" + id + "\",\"name\":\"Test App\",\"version\":\"" + version +
         "\",\"author\":\"tests\",\"description\":\"d\",\"entry\":\"bin/app\",\"permissions\":[" + p +
         "],\"storage\":{\"persistent\":" + (persistent ? "true" : "false") + ",\"quota\":" + std::to_string(quotaMb) + "}}";
}

const char* kScript = "#!/bin/sh\necho \"$SCREW_APP_ID|$(pwd -P)|$1\" > \"$SCREW_APP_DATA/out.txt\"\nexit 7\n";

Package makeApp(const std::string& id, const std::string& version, const std::vector<std::string>& perms = {"storage"},
                int quotaMb = 64, bool persistent = true, const std::string& script = kScript) {
  Package p;
  const std::string m = manifestJson(id, version, perms, quotaMb, persistent);
  auto parsed = screw::packaging::parseManifest(m);
  CHECK(parsed.ok());
  p.manifest = *parsed.manifest;
  p.files.push_back({"manifest.json", m, false});
  p.files.push_back({"bin/app", script, true});
  p.files.push_back({"resources/readme.txt", "version " + version, false});
  return p;
}

struct Env {
  fs::path base, root, desktop;
  Options options;
  explicit Env(const char* tag) {
    base = fs::temp_directory_path() / (std::string("screw-test-appfs-") + tag + "-" + std::to_string(::getpid()));
    fs::remove_all(base);
    fs::create_directories(base);
    root = base / "pf";
    desktop = base / "desktop";
    options.root = root.string();
    options.desktopDir = desktop.string();
    options.launcherCommand = "/usr/bin/screw-appfs";
  }
  ~Env() { fs::remove_all(base); }
  ScrewAppFS open() const {
    ScrewAppFS fs2(options);
    const auto s = fs2.initialize();
    CHECK(s.isOk());
    return fs2;
  }
};

const std::vector<std::string> kStorage = {"storage"};
InstallOptions granted(std::vector<std::string> g = {"storage"}) {
  InstallOptions o;
  o.grantedPermissions = std::move(g);
  return o;
}
bool contains(const std::string& hay, const std::string& needle) { return hay.find(needle) != std::string::npos; }
bool anyContains(const std::vector<std::string>& v, const std::string& needle) {
  return std::any_of(v.begin(), v.end(), [&](const std::string& s) { return contains(s, needle); });
}
std::string slurp(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}
void spit(const fs::path& p, const std::string& content) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << content;
}
std::size_t countEntries(const fs::path& dir) {
  std::size_t n = 0;
  if (fs::exists(dir)) {
    for (const auto& e : fs::directory_iterator(dir)) {
      (void)e;
      ++n;
    }
  }
  return n;
}
unsigned modeOf(const fs::path& p) {
  struct stat st {};
  CHECK(::stat(p.c_str(), &st) == 0);
  return static_cast<unsigned>(st.st_mode & 0777);
}
bool noLeftovers(const Env& e) {
  return countEntries(e.root / "runtime/journal") == 0 && countEntries(e.root / "runtime/staging") == 0;
}

}  // namespace

SCREW_TEST(appfs_initializeCreatesPrivateLayoutAndIsIdempotent) {
  Env e("init");
  auto a = e.open();
  for (const char* d : {"apps", "data", "config", "cache", "shared", "registry", "logs", "runtime/journal", "runtime/staging",
                        "recovery/packages", "recovery/backups", "system/index"}) {
    CHECK(fs::is_directory(e.root / d));
    CHECK_EQ(modeOf(e.root / d), 0700U);
  }
  CHECK(fs::exists(e.root / "system/fs.json"));
  CHECK(a.install_app(makeApp("com.t.one", "1.0.0"), granted()).ok());
  auto b = e.open();  // second initialize must not disturb installed apps
  CHECK(b.app_exists("com.t.one"));
  CHECK(b.recovery_report().actions.empty());
  // Calls before initialize() fail cleanly instead of touching the disk.
  ScrewAppFS cold(e.options);
  CHECK(!cold.install_app(makeApp("com.t.two", "1.0.0")).ok());
  CHECK(!fs::exists(e.root / "apps/com.t.two"));
}

SCREW_TEST(appfs_initializeRefusesSymlinkedFolders) {
  Env e("initlink");
  fs::create_directories(e.root);
  fs::create_directories(e.base / "elsewhere");
  fs::create_symlink(e.base / "elsewhere", e.root / "apps");
  ScrewAppFS a(e.options);
  const auto s = a.initialize();
  CHECK(!s.isOk());
  CHECK(contains(s.message(), "not a real directory"));
  CHECK_EQ(countEntries(e.base / "elsewhere"), static_cast<std::size_t>(0));
}

SCREW_TEST(appfs_installCreatesSpecLayoutRecordsAndStoredPackage) {
  Env e("install");
  auto a = e.open();
  auto r = a.install_app(makeApp("com.t.notes", "1.2.0"), granted());
  CHECK(r.ok());
  CHECK_EQ(r.value.manifest.version, std::string("1.2.0"));
  CHECK(r.value.hasPermission("storage"));
  for (const char* d : {"bin", "resources", "modules", "assets"}) CHECK(fs::is_directory(e.root / "apps/com.t.notes" / d));
  CHECK(fs::exists(e.root / "apps/com.t.notes/manifest.json"));
  for (const char* d : {"documents", "database", "saved", "user-settings", "state"}) {
    CHECK(fs::is_directory(e.root / "data/com.t.notes" / d));
  }
  CHECK(fs::is_directory(e.root / "config/com.t.notes"));
  CHECK(fs::is_directory(e.root / "cache/com.t.notes"));
  CHECK(fs::exists(e.root / "registry/com.t.notes.json"));
  CHECK(fs::exists(e.root / "system/index/com.t.notes.json"));
  CHECK(fs::exists(e.root / "recovery/packages/com.t.notes/1.2.0.screwapp"));
  CHECK(noLeftovers(e));
  CHECK((modeOf(e.root / "apps/com.t.notes/bin/app") & 0100U) != 0);
  CHECK(fs::exists(e.desktop / "screw-com.t.notes.desktop"));
  const std::string desktop = slurp(e.desktop / "screw-com.t.notes.desktop");
  CHECK(contains(desktop, "Exec=\"/usr/bin/screw-appfs\" launch com.t.notes"));

  CHECK(a.app_exists("com.t.notes"));
  CHECK(!a.app_exists("com.t.other"));
  CHECK(!a.app_exists("../etc"));
  auto list = a.list_installed_apps();
  CHECK(list.ok());
  CHECK_EQ(list.value.size(), static_cast<std::size_t>(1));
  CHECK(a.get_app_data_path("com.t.notes").value == (e.root / "data/com.t.notes").string());
  CHECK(!a.get_app_data_path("com.t.nothing").ok());
  auto usage = a.get_storage_usage("com.t.notes");
  CHECK(usage.ok());
  CHECK(usage.value.appBytes > 0);
  CHECK_EQ(usage.value.quotaBytes, 64ULL * 1024 * 1024);
  CHECK(a.verify_app_integrity("com.t.notes").value.ok);
  // The log records what happened.
  CHECK(contains(slurp(e.root / "logs/appfs.log"), "install com.t.notes 1.2.0"));
}

SCREW_TEST(appfs_installRejectsBadInputWithoutChangingAnything) {
  Env e("reject");
  auto a = e.open();
  CHECK(a.install_app(makeApp("com.t.a", "2.0.0"), granted()).ok());
  const std::string registryBefore = slurp(e.root / "registry/com.t.a.json");

  auto again = a.install_app(makeApp("com.t.a", "2.0.0"), granted());
  CHECK(!again.ok());
  CHECK(contains(again.error(), "already installed"));
  auto down = a.update_app(makeApp("com.t.a", "1.0.0"), granted());
  CHECK(!down.ok());
  CHECK(contains(down.error(), "downgrade"));
  auto same = a.update_app(makeApp("com.t.a", "2.0.0"), granted());
  CHECK(!same.ok());
  CHECK(a.update_app(makeApp("com.t.a", "2.0.0"), [] { auto o = granted(); o.allowSameVersion = true; return o; }()).ok());
  auto notInstalled = a.update_app(makeApp("com.t.b", "1.0.0"), granted());
  CHECK(!notInstalled.ok());
  auto notRequested = a.install_app(makeApp("com.t.c", "1.0.0"), granted({"storage", "camera"}));
  CHECK(!notRequested.ok());
  CHECK(!a.app_exists("com.t.c"));

  Package evil = makeApp("com.t.d", "1.0.0");
  evil.files.push_back({"../../escape.txt", "x", false});
  CHECK(!a.install_app(evil, granted()).ok());
  Package noEntry = makeApp("com.t.e", "1.0.0");
  noEntry.files.erase(noEntry.files.begin() + 1);
  CHECK(!a.install_app(noEntry, granted()).ok());
  CHECK(!fs::exists(e.base / "escape.txt"));
  CHECK(!a.install_app("/nonexistent/file.screwapp").ok());
  CHECK(!a.app_exists("com.t.d"));
  CHECK(noLeftovers(e));
  CHECK(!fs::exists(e.root / "apps/com.t.d"));
  CHECK(!fs::exists(e.root / "data/com.t.d"));
  CHECK(fs::exists(e.root / "registry/com.t.a.json"));
  CHECK(slurp(e.root / "registry/com.t.a.json") != "");
  (void)registryBefore;
}

SCREW_TEST(appfs_installFromPackageFile) {
  Env e("fromfile");
  auto a = e.open();
  Package p = makeApp("com.t.file", "1.0.0");
  std::string bytes;
  CHECK(screw::packaging::encodePackage(p, bytes).isOk());
  spit(e.base / "app.screwapp", bytes);
  CHECK(a.install_app((e.base / "app.screwapp").string(), granted()).ok());
  CHECK(a.app_exists("com.t.file"));
  bytes[bytes.size() / 2] ^= 0x55;  // corrupt
  spit(e.base / "bad.screwapp", bytes);
  CHECK(!a.install_app((e.base / "bad.screwapp").string(), granted()).ok());
}

SCREW_TEST(appfs_updateKeepsDataBacksUpAndNeverWidensPermissions) {
  Env e("update");
  auto a = e.open();
  CHECK(a.install_app(makeApp("com.t.up", "1.0.0", {"storage", "network"}), granted({"storage"})).ok());
  CHECK(a.write_app_file("com.t.up", Area::Data, "documents/note.txt", "precious").isOk());
  auto r = a.update_app(makeApp("com.t.up", "1.1.0", {"storage", "network", "audio"}), {});
  CHECK(r.ok());
  CHECK_EQ(r.value.manifest.version, std::string("1.1.0"));
  CHECK(r.value.hasPermission("storage"));
  CHECK(!r.value.hasPermission("network"));  // was never granted
  CHECK(!r.value.hasPermission("audio"));    // new permissions need explicit consent
  CHECK_EQ(a.read_app_file("com.t.up", Area::Data, "documents/note.txt").value, std::string("precious"));
  auto backups = a.list_backups("com.t.up");
  CHECK(backups.ok());
  CHECK_EQ(backups.value.size(), static_cast<std::size_t>(1));
  CHECK_EQ(backups.value[0].version, std::string("1.0.0"));
  CHECK(a.verify_app_integrity("com.t.up").value.ok);
  CHECK(noLeftovers(e));
  CHECK(fs::exists(e.root / "recovery/packages/com.t.up/1.0.0.screwapp"));
  CHECK(fs::exists(e.root / "recovery/packages/com.t.up/1.1.0.screwapp"));
}

SCREW_TEST(appfs_uninstallKeepOrDeleteData) {
  Env e("uninstall");
  auto a = e.open();
  CHECK(a.install_app(makeApp("com.t.k", "1.0.0"), granted()).ok());
  CHECK(a.write_app_file("com.t.k", Area::Data, "saved/game.sav", "level 9").isOk());
  CHECK(a.write_app_file("com.t.k", Area::Cache, "tmp.bin", "junk").isOk());
  CHECK(a.uninstall_app("com.t.k", {}).isOk());  // keep data (default)
  CHECK(!a.app_exists("com.t.k"));
  CHECK(!fs::exists(e.root / "apps/com.t.k"));
  CHECK(!fs::exists(e.root / "registry/com.t.k.json"));
  CHECK(!fs::exists(e.root / "system/index/com.t.k.json"));
  CHECK(!fs::exists(e.root / "recovery/packages/com.t.k"));
  CHECK(!fs::exists(e.root / "cache/com.t.k"));
  CHECK(!fs::exists(e.desktop / "screw-com.t.k.desktop"));
  CHECK_EQ(slurp(e.root / "data/com.t.k/saved/game.sav"), std::string("level 9"));
  CHECK(noLeftovers(e));
  // Reinstalling finds the old data.
  CHECK(a.install_app(makeApp("com.t.k", "1.0.0"), granted()).ok());
  CHECK_EQ(a.read_app_file("com.t.k", Area::Data, "saved/game.sav").value, std::string("level 9"));
  UninstallOptions wipe;
  wipe.deleteData = true;
  CHECK(a.uninstall_app("com.t.k", wipe).isOk());
  CHECK(!fs::exists(e.root / "data/com.t.k"));
  CHECK(!fs::exists(e.root / "config/com.t.k"));
  CHECK(!a.uninstall_app("com.t.k", {}).isOk());  // not installed any more
  // An app that declares persistent=false never leaves data behind.
  CHECK(a.install_app(makeApp("com.t.tmp", "1.0.0", kStorage, 8, false), granted()).ok());
  CHECK(a.write_app_file("com.t.tmp", Area::Data, "x.txt", "x").isOk());
  CHECK(a.uninstall_app("com.t.tmp", {}).isOk());
  CHECK(!fs::exists(e.root / "data/com.t.tmp"));
}

SCREW_TEST(appfs_systemAppsAreProtected) {
  Env e("system");
  auto a = e.open();
  InstallOptions o = granted();
  o.system = true;
  CHECK(a.install_app(makeApp("com.screwos.files", "1.0.0"), o).ok());
  auto s = a.uninstall_app("com.screwos.files", {});
  CHECK(!s.isOk());
  CHECK(contains(s.message(), "system app"));
  CHECK(a.app_exists("com.screwos.files"));
  CHECK(a.get_app_info("com.screwos.files").value.system);
  // Updates keep the flag even if the caller forgets it.
  CHECK(a.update_app(makeApp("com.screwos.files", "1.1.0"), granted()).value.system);
  UninstallOptions force;
  force.allowSystem = true;
  CHECK(a.uninstall_app("com.screwos.files", force).isOk());
  CHECK(!a.app_exists("com.screwos.files"));
}

SCREW_TEST(appfs_fileApiEnforcesPermissionAndReadOnlyApps) {
  Env e("perm");
  auto a = e.open();
  CHECK(a.install_app(makeApp("com.t.noperm", "1.0.0", {"storage"}), granted({})).ok());  // requested, not granted
  auto r = a.read_app_file("com.t.noperm", Area::Data, "x");
  CHECK(!r.ok());
  CHECK(contains(r.error(), "storage"));
  CHECK(!a.write_app_file("com.t.noperm", Area::Data, "x", "y").isOk());
  CHECK(!a.write_app_file("com.t.noperm", Area::Config, "x", "y").isOk());
  CHECK(!a.write_app_file("com.t.noperm", Area::Cache, "x", "y").isOk());
  CHECK(a.read_app_file("com.t.noperm", Area::Apps, "resources/readme.txt").ok());  // own files: no permission needed

  CHECK(a.install_app(makeApp("com.t.ok", "1.0.0"), granted()).ok());
  CHECK(a.write_app_file("com.t.ok", Area::Data, "documents/a.txt", "A").isOk());
  CHECK(!a.write_app_file("com.t.ok", Area::Apps, "bin/app", "evil").isOk());          // installed files are read-only
  CHECK(!a.write_app_file("com.t.ok", Area::Apps, "resources/new.txt", "evil").isOk());
  CHECK(!a.delete_app_file("com.t.ok", Area::Apps, "manifest.json").isOk());
  // One app cannot reach another through the API: ids are validated and areas are per app.
  CHECK(!a.read_app_file("com.t.ok", Area::Data, "../com.t.noperm/x").ok());
  CHECK(!a.read_app_file("../com.t.noperm", Area::Data, "x").ok());
  CHECK(a.verify_app_integrity("com.t.ok").value.ok);
}

SCREW_TEST(appfs_fileApiBlocksTraversalAndSymlinkEscapes) {
  Env e("escape");
  auto a = e.open();
  CHECK(a.install_app(makeApp("com.t.esc", "1.0.0"), granted()).ok());
  spit(e.base / "outside/secret.txt", "TOP SECRET");
  for (const char* bad : {"../x", "../../etc/passwd", "/etc/passwd", "a/../../x", "", "."}) {
    CHECK(!a.read_app_file("com.t.esc", Area::Data, bad).ok());
    CHECK(!a.write_app_file("com.t.esc", Area::Data, bad, "x").isOk());
    CHECK(!a.delete_app_file("com.t.esc", Area::Data, bad, true).isOk());
  }
  fs::create_symlink(e.base / "outside", e.root / "data/com.t.esc/documents/link");
  CHECK(!a.read_app_file("com.t.esc", Area::Data, "documents/link/secret.txt").ok());
  CHECK(!a.write_app_file("com.t.esc", Area::Data, "documents/link/new.txt", "x").isOk());
  CHECK(!a.delete_app_file("com.t.esc", Area::Data, "documents/link/secret.txt").isOk());
  CHECK(!fs::exists(e.base / "outside/new.txt"));
  CHECK_EQ(slurp(e.base / "outside/secret.txt"), std::string("TOP SECRET"));
  // The app's own storage folder replaced by a link to somewhere else is not followed either.
  fs::remove_all(e.root / "config/com.t.esc");
  fs::create_symlink(e.base / "outside", e.root / "config/com.t.esc");
  CHECK(!a.read_app_file("com.t.esc", Area::Config, "secret.txt").ok());
  CHECK(!a.write_app_file("com.t.esc", Area::Config, "new.txt", "x").isOk());
  CHECK(!fs::exists(e.base / "outside/new.txt"));
}

SCREW_TEST(appfs_quotaCountsDataConfigAndCacheAndFreesOnOverwrite) {
  Env e("quota");
  auto a = e.open();
  CHECK(a.install_app(makeApp("com.t.q", "1.0.0", kStorage, 1), granted()).ok());  // 1 MiB
  const std::string big(600 * 1024, 'x');
  CHECK(a.write_app_file("com.t.q", Area::Data, "documents/one.bin", big).isOk());
  auto over = a.write_app_file("com.t.q", Area::Cache, "two.bin", big);
  CHECK(!over.isOk());  // 600 KiB + 600 KiB > 1 MiB, across different areas
  CHECK(contains(over.message(), "quota"));
  CHECK(!fs::exists(e.root / "cache/com.t.q/two.bin"));
  CHECK(a.write_app_file("com.t.q", Area::Data, "documents/one.bin", std::string(900 * 1024, 'y')).isOk());  // replaces, not adds
  CHECK(!a.write_app_file("com.t.q", Area::Config, "c.bin", std::string(200 * 1024, 'z')).isOk());
  CHECK(a.delete_app_file("com.t.q", Area::Data, "documents/one.bin").isOk());
  CHECK(a.write_app_file("com.t.q", Area::Config, "c.bin", std::string(200 * 1024, 'z')).isOk());
  auto usage = a.get_storage_usage("com.t.q");
  CHECK(usage.value.usedBytes() <= usage.value.quotaBytes);
  CHECK_EQ(usage.value.configBytes, static_cast<std::uint64_t>(200 * 1024));
}

SCREW_TEST(appfs_fileApiMoveListDeleteAndDeveloperHandle) {
  Env e("fileapi");
  auto a = e.open();
  CHECK(a.install_app(makeApp("com.t.dev", "1.0.0"), granted()).ok());
  AppStorage storage = a.for_app("com.t.dev");
  CHECK(storage.write(Area::Data, "documents/a.txt", "A").isOk());
  CHECK(storage.write(Area::Data, "documents/b.txt", "B").isOk());
  auto names = a.list_app_files("com.t.dev", Area::Data, "documents");
  CHECK(names.ok());
  CHECK_EQ(names.value.size(), static_cast<std::size_t>(2));
  CHECK(a.move_app_file("com.t.dev", Area::Data, "documents/a.txt", "saved/deep/a2.txt").isOk());
  CHECK_EQ(storage.read(Area::Data, "saved/deep/a2.txt").value, std::string("A"));
  CHECK(!a.move_app_file("com.t.dev", Area::Data, "documents/b.txt", "saved/deep/a2.txt").isOk());  // no silent overwrite
  CHECK(a.move_app_file("com.t.dev", Area::Data, "documents/b.txt", "saved/deep/a2.txt", true).isOk());
  CHECK_EQ(storage.read(Area::Data, "saved/deep/a2.txt").value, std::string("B"));
  CHECK(!a.write_app_file("com.t.dev", Area::Data, "saved/deep/a2.txt", "C", false).isOk());
  CHECK(!storage.remove(Area::Data, "saved").isOk());          // non-empty directory needs recursive
  CHECK(storage.remove(Area::Data, "saved", true).isOk());
  CHECK(storage.data_path().ok() && storage.config_path().ok() && storage.cache_path().ok());
  CHECK(storage.usage().ok());
  // Storage can be removed per part and recreated.
  CHECK(a.remove_app_storage("com.t.dev", kPartCache).isOk());
  CHECK(!fs::exists(e.root / "cache/com.t.dev"));
  CHECK(a.create_app_storage("com.t.dev").isOk());
  CHECK(fs::is_directory(e.root / "cache/com.t.dev"));
  CHECK(!a.create_app_storage("com.t.missing").isOk());
}

SCREW_TEST(appfs_integrityDetectsAndRepairFixesDamage) {
  Env e("repair");
  auto a = e.open();
  CHECK(a.install_app(makeApp("com.t.r", "1.0.0"), granted()).ok());
  CHECK(a.write_app_file("com.t.r", Area::Data, "documents/keep.txt", "mine").isOk());
  CHECK(a.verify_app_integrity("com.t.r").value.ok);

  spit(e.root / "apps/com.t.r/resources/readme.txt", "tampered");
  fs::remove(e.root / "apps/com.t.r/bin/app");
  spit(e.root / "apps/com.t.r/bin/extra.sh", "evil");
  fs::create_symlink("/etc/passwd", e.root / "apps/com.t.r/assets/pw");
  fs::remove_all(e.root / "apps/com.t.r/modules");
  fs::remove_all(e.root / "cache/com.t.r");
  auto bad = a.verify_app_integrity("com.t.r");
  CHECK(bad.ok());
  CHECK(!bad.value.ok);
  CHECK(anyContains(bad.value.problems, "modified file: resources/readme.txt"));
  CHECK(anyContains(bad.value.problems, "missing file: bin/app"));
  CHECK(anyContains(bad.value.problems, "unexpected file: bin/extra.sh"));
  CHECK(anyContains(bad.value.problems, "assets/pw"));
  CHECK(anyContains(bad.value.problems, "folder 'modules' is missing"));
  CHECK(anyContains(bad.value.problems, "cache storage folder is missing"));
  CHECK(!a.launch_app("com.t.r", [] { LaunchOptions o; o.allowRunAsRoot = true; return o; }()).ok());  // refuses damaged entry

  auto fixed = a.repair_app("com.t.r");
  CHECK(fixed.ok());
  CHECK(fixed.value.fullyRepaired());
  CHECK(fixed.value.actions.size() >= 5);
  CHECK(a.verify_app_integrity("com.t.r").value.ok);
  CHECK_EQ(slurp(e.root / "apps/com.t.r/resources/readme.txt"), std::string("version 1.0.0"));
  CHECK(!fs::exists(e.root / "apps/com.t.r/bin/extra.sh"));
  CHECK(!fs::is_symlink(e.root / "apps/com.t.r/assets/pw"));
  CHECK_EQ(a.read_app_file("com.t.r", Area::Data, "documents/keep.txt").value, std::string("mine"));  // user data untouched

  // If the stored original is damaged too, repair says so instead of pretending.
  spit(e.root / "apps/com.t.r/resources/readme.txt", "tampered again");
  std::string pkg = slurp(e.root / "recovery/packages/com.t.r/1.0.0.screwapp");
  pkg[pkg.size() / 2] ^= 1;
  spit(e.root / "recovery/packages/com.t.r/1.0.0.screwapp", pkg);
  auto hopeless = a.repair_app("com.t.r");
  CHECK(hopeless.ok());
  CHECK(!hopeless.value.fullyRepaired());
  CHECK(anyContains(hopeless.value.unrepaired, "damaged"));
  CHECK(!a.verify_app_integrity("com.t.r").value.ok);
}

SCREW_TEST(appfs_backupAndRestoreRoundTrip) {
  Env e("backup");
  auto a = e.open();
  CHECK(a.install_app(makeApp("com.t.b", "1.0.0"), granted()).ok());
  CHECK(a.write_app_file("com.t.b", Area::Data, "documents/doc.txt", "original").isOk());
  CHECK(a.write_app_file("com.t.b", Area::Config, "settings.json", "{\"a\":1}").isOk());
  auto b = a.backup_app("com.t.b", true);
  CHECK(b.ok());
  CHECK(b.value.includesData);
  CHECK(fs::exists(b.value.path));
  CHECK_EQ(modeOf(b.value.path), 0600U);

  CHECK(a.write_app_file("com.t.b", Area::Data, "documents/doc.txt", "changed").isOk());
  CHECK(a.write_app_file("com.t.b", Area::Data, "documents/new.txt", "added later").isOk());
  spit(e.root / "apps/com.t.b/resources/readme.txt", "tampered");
  auto r = a.restore_app("com.t.b", b.value.name);
  CHECK(r.ok());
  CHECK_EQ(a.read_app_file("com.t.b", Area::Data, "documents/doc.txt").value, std::string("original"));
  CHECK(!a.read_app_file("com.t.b", Area::Data, "documents/new.txt").ok());
  CHECK_EQ(a.read_app_file("com.t.b", Area::Config, "settings.json").value, std::string("{\"a\":1}"));
  CHECK(a.verify_app_integrity("com.t.b").value.ok);
  CHECK(noLeftovers(e));

  // App-only restore leaves current data alone.
  CHECK(a.write_app_file("com.t.b", Area::Data, "documents/doc.txt", "latest").isOk());
  RestoreOptions appOnly;
  appOnly.restoreData = false;
  CHECK(a.restore_app("com.t.b", b.value.name, appOnly).ok());
  CHECK_EQ(a.read_app_file("com.t.b", Area::Data, "documents/doc.txt").value, std::string("latest"));

  // A removed app comes back from its backup, data included.
  UninstallOptions wipe;
  wipe.deleteData = true;
  CHECK(a.uninstall_app("com.t.b", wipe).isOk());
  CHECK(a.restore_app("com.t.b", b.value.name).ok());
  CHECK(a.app_exists("com.t.b"));
  CHECK_EQ(a.read_app_file("com.t.b", Area::Data, "documents/doc.txt").value, std::string("original"));
  CHECK(a.verify_app_integrity("com.t.b").value.ok);
  CHECK(fs::exists(e.desktop / "screw-com.t.b.desktop"));
  CHECK(a.repair_app("com.t.b").value.fullyRepaired());  // rebuilt stored package works for repair

  auto list = a.list_backups("com.t.b");
  CHECK(list.ok());
  CHECK(list.value.size() >= 2);  // the original plus the safety backups taken before each restore
  CHECK(a.delete_backup("com.t.b", b.value.name).isOk());
  CHECK(!fs::exists(b.value.path));
  CHECK(!a.delete_backup("com.t.b", "../../registry/com.t.b.json").isOk());
  CHECK(!a.delete_backup("com.t.b", "nope.screwbak").isOk());
}

SCREW_TEST(appfs_restoreRejectsTamperedOrForeignBackups) {
  Env e("badbackup");
  auto a = e.open();
  CHECK(a.install_app(makeApp("com.t.x", "1.0.0"), granted()).ok());
  CHECK(a.install_app(makeApp("com.t.y", "1.0.0"), granted()).ok());
  auto bx = a.backup_app("com.t.x", true);
  CHECK(bx.ok());
  std::string bytes = slurp(bx.value.path);
  bytes[bytes.size() / 3] ^= 0x20;
  spit(bx.value.path, bytes);
  const std::string before = slurp(e.root / "registry/com.t.x.json");
  auto bad = a.restore_app("com.t.x", bx.value.name);
  CHECK(!bad.ok());
  CHECK(contains(bad.error(), "damaged"));
  CHECK_EQ(slurp(e.root / "registry/com.t.x.json"), before);
  CHECK(noLeftovers(e));
  // A backup of x placed under y's name is refused.
  auto by = a.backup_app("com.t.y", false);
  CHECK(by.ok());
  fs::copy_file(by.value.path, e.root / "recovery/backups/com.t.x" / by.value.name);
  CHECK(!a.restore_app("com.t.x", by.value.name).ok());
  CHECK(!a.restore_app("com.t.x", "../../../etc/passwd").ok());
}

SCREW_TEST(appfs_backupRespectsSizeLimit) {
  Env e("backuplimit");
  e.options.backupLimits.maxTotalBytes = 100 * 1024;
  auto a = e.open();
  CHECK(a.install_app(makeApp("com.t.big", "1.0.0"), granted()).ok());
  CHECK(a.write_app_file("com.t.big", Area::Data, "documents/huge.bin", std::string(300 * 1024, 'x')).isOk());
  auto b = a.backup_app("com.t.big", true);
  CHECK(!b.ok());
  CHECK(contains(b.error(), "too large"));
  CHECK(a.backup_app("com.t.big", false).ok());  // app files alone fit
  CHECK_EQ(countEntries(e.root / "recovery/backups/com.t.big"), static_cast<std::size_t>(1));
}

// ---- crash recovery -------------------------------------------------------------------------

SCREW_TEST(appfs_crashDuringFreshInstallLeavesNothingOrEverything) {
  const std::vector<std::pair<std::string, bool>> points = {
      {"install:staged", false}, {"install:swapped", false}, {"install:committed", true},
      {"install:registry", true}, {"install:index", true}};
  for (const auto& [point, completes] : points) {
    Env e("crashinstall");
    std::string crashAt = point;
    e.options.faultHook = [&](const std::string& p) { return p == crashAt; };
    {
      ScrewAppFS a(e.options);
      CHECK(a.initialize().isOk());
      CHECK(!a.install_app(makeApp("com.t.crash", "1.0.0"), granted()).ok());  // "crashed"
    }
    Options clean = e.options;
    clean.faultHook = nullptr;
    ScrewAppFS b(clean);
    CHECK(b.initialize().isOk());
    CHECK(!b.recovery_report().actions.empty());
    CHECK(noLeftovers(e));
    if (completes) {
      CHECK(b.app_exists("com.t.crash"));
      CHECK(b.verify_app_integrity("com.t.crash").value.ok);
      CHECK(b.get_app_info("com.t.crash").ok());
      CHECK(fs::exists(e.desktop / "screw-com.t.crash.desktop"));
    } else {
      CHECK(!b.app_exists("com.t.crash"));
      CHECK(!fs::exists(e.root / "apps/com.t.crash"));
      CHECK(!fs::exists(e.root / "data/com.t.crash"));
      CHECK(!fs::exists(e.root / "config/com.t.crash"));
      CHECK(!fs::exists(e.root / "cache/com.t.crash"));
      CHECK(!fs::exists(e.root / "registry/com.t.crash.json"));
      CHECK(!fs::exists(e.root / "system/index/com.t.crash.json"));
      CHECK(!fs::exists(e.root / "recovery/packages/com.t.crash"));
      // And the install can simply be run again.
      CHECK(b.install_app(makeApp("com.t.crash", "1.0.0"), granted()).ok());
    }
  }
}

SCREW_TEST(appfs_crashDuringUpdateRestoresOldVersionOrFinishesNew) {
  const std::vector<std::pair<std::string, bool>> points = {{"update:staged", false},   {"update:moved-old", false},
                                                           {"update:swapped", false},  {"update:committed", true},
                                                           {"update:registry", true}, {"update:index", true}};
  for (const auto& [point, completes] : points) {
    Env e("crashupdate");
    std::string crashAt;
    e.options.faultHook = [&](const std::string& p) { return p == crashAt; };
    {
      ScrewAppFS a(e.options);
      CHECK(a.initialize().isOk());
      CHECK(a.install_app(makeApp("com.t.upd", "1.0.0"), granted()).ok());
      CHECK(a.write_app_file("com.t.upd", Area::Data, "documents/d.txt", "data").isOk());
      crashAt = point;
      CHECK(!a.update_app(makeApp("com.t.upd", "2.0.0"), granted()).ok());
    }
    Options clean = e.options;
    clean.faultHook = nullptr;
    ScrewAppFS b(clean);
    CHECK(b.initialize().isOk());
    CHECK(noLeftovers(e));
    auto info = b.get_app_info("com.t.upd");
    CHECK(info.ok());
    CHECK_EQ(info.value.manifest.version, std::string(completes ? "2.0.0" : "1.0.0"));
    CHECK(b.verify_app_integrity("com.t.upd").value.ok);
    CHECK_EQ(b.read_app_file("com.t.upd", Area::Data, "documents/d.txt").value, std::string("data"));
    CHECK_EQ(fs::exists(e.root / "recovery/packages/com.t.upd/2.0.0.screwapp"), completes);
    CHECK_EQ(slurp(e.root / "apps/com.t.upd/resources/readme.txt"), std::string(completes ? "version 2.0.0" : "version 1.0.0"));
  }
}

SCREW_TEST(appfs_crashDuringUninstallAlwaysFinishes) {
  for (const char* point : {"uninstall:started", "uninstall:registry-removed", "uninstall:apps-removed"}) {
    Env e("crashuninst");
    std::string crashAt;
    e.options.faultHook = [&](const std::string& p) { return p == crashAt; };
    {
      ScrewAppFS a(e.options);
      CHECK(a.initialize().isOk());
      CHECK(a.install_app(makeApp("com.t.gone", "1.0.0"), granted()).ok());
      CHECK(a.write_app_file("com.t.gone", Area::Data, "documents/d.txt", "keepme").isOk());
      crashAt = point;
      CHECK(!a.uninstall_app("com.t.gone", {}).isOk());
    }
    Options clean = e.options;
    clean.faultHook = nullptr;
    ScrewAppFS b(clean);
    CHECK(b.initialize().isOk());
    CHECK(!b.app_exists("com.t.gone"));
    CHECK(!fs::exists(e.root / "apps/com.t.gone"));
    CHECK(!fs::exists(e.root / "system/index/com.t.gone.json"));
    CHECK(!fs::exists(e.root / "cache/com.t.gone"));
    CHECK_EQ(slurp(e.root / "data/com.t.gone/documents/d.txt"), std::string("keepme"));  // keep-data choice survives a crash
    CHECK(noLeftovers(e));
  }
}

SCREW_TEST(appfs_crashDuringRestoreRollsBack) {
  for (const char* point : {"restore:staged", "restore:moved-old", "restore:swapped"}) {
    Env e("crashrestore");
    std::string crashAt;
    e.options.faultHook = [&](const std::string& p) { return p == crashAt; };
    std::string backupName;
    {
      ScrewAppFS a(e.options);
      CHECK(a.initialize().isOk());
      CHECK(a.install_app(makeApp("com.t.rs", "1.0.0"), granted()).ok());
      CHECK(a.write_app_file("com.t.rs", Area::Data, "documents/d.txt", "old").isOk());
      backupName = a.backup_app("com.t.rs", true).value.name;
      CHECK(a.write_app_file("com.t.rs", Area::Data, "documents/d.txt", "current").isOk());
      crashAt = point;
      CHECK(!a.restore_app("com.t.rs", backupName).ok());
    }
    Options clean = e.options;
    clean.faultHook = nullptr;
    ScrewAppFS b(clean);
    CHECK(b.initialize().isOk());
    CHECK_EQ(b.read_app_file("com.t.rs", Area::Data, "documents/d.txt").value, std::string("current"));  // nothing half-restored
    CHECK(b.verify_app_integrity("com.t.rs").value.ok);
    CHECK(noLeftovers(e));
  }
}

SCREW_TEST(appfs_recoveryDoesNotTrustCorruptOrMaliciousJournals) {
  Env e("journal");
  auto a = e.open();
  spit(e.base / "victim/keep.txt", "keep");
  spit(e.root / "runtime/journal/garbage.json", "{not json");
  const std::string evil =
      "{\"op\":\"install\",\"state\":\"staged\",\"op_id\":\"evil\",\"id\":\"com.t.a\",\"old_version\":\"\",\"new_version\":\"1.0.0\","
      "\"package_path\":\"\",\"package_is_new\":false,\"created_storage\":[\"data\"],\"staging_root\":\"runtime/staging/evil\","
      "\"old_registry\":null,\"old_index\":null,\"swaps\":[{\"final\":\"../../victim\",\"staging\":\"runtime/staging/evil/x\","
      "\"backup\":\"runtime/staging/evil/y\",\"had_old\":true}]}";
  spit(e.root / "runtime/journal/evil.json", evil);
  const std::string traversal =
      "{\"op\":\"install\",\"state\":\"committed\",\"op_id\":\"t2\",\"id\":\"..\",\"old_version\":\"\",\"new_version\":\"1.0.0\","
      "\"package_path\":\"\",\"package_is_new\":false,\"created_storage\":[],\"staging_root\":\"runtime/staging/t2\","
      "\"old_registry\":null,\"old_index\":null,\"swaps\":[]}";
  spit(e.root / "runtime/journal/t2.json", traversal);
  auto b = e.open();
  CHECK(anyContains(b.recovery_report().actions, "garbage.json"));
  CHECK(anyContains(b.recovery_report().actions, "evil.json"));
  CHECK(anyContains(b.recovery_report().actions, "t2.json"));
  CHECK(fs::exists(e.root / "runtime/journal/evil.json.bad"));
  CHECK(!fs::exists(e.root / "runtime/journal/evil.json"));
  CHECK_EQ(slurp(e.base / "victim/keep.txt"), std::string("keep"));
}

SCREW_TEST(appfs_recoveryRemovesOrphanedStaging) {
  Env e("orphan");
  auto a = e.open();
  spit(e.root / "runtime/staging/old-op/apps/bin/app", "x");
  auto b = e.open();
  CHECK(anyContains(b.recovery_report().actions, "orphaned staging"));
  CHECK(!fs::exists(e.root / "runtime/staging/old-op"));
}

// ---- launching ------------------------------------------------------------------------------

SCREW_TEST(appfs_launchRunsEntryWithEnvironmentAndDataDirectory) {
  Env e("launch");
  auto a = e.open();
  CHECK(a.install_app(makeApp("com.t.run", "1.0.0"), granted()).ok());
  auto refused = a.launch_app("com.t.run", {});
  if (::geteuid() == 0) {
    CHECK(!refused.ok());  // root is refused by default
    CHECK(contains(refused.error(), "root"));
  }
  LaunchOptions o;
  o.allowRunAsRoot = true;
  o.wait = true;
  o.args = {"hello world"};
  auto r = a.launch_app("com.t.run", o);
  CHECK(r.ok());
  CHECK(r.value.exited);
  CHECK_EQ(r.value.exitCode, 7);
  CHECK(r.value.pid > 0);
  const std::string out = slurp(e.root / "data/com.t.run/out.txt");
  CHECK_EQ(out, "com.t.run|" + fs::canonical(e.root / "data/com.t.run").string() + "|hello world\n");
  CHECK(!a.launch_app("com.t.missing", o).ok());
  CHECK(contains(slurp(e.root / "logs/appfs.log"), "launch com.t.run"));
}

SCREW_TEST(appfs_launchRefusesTamperedEntryAndReportsExecFailure) {
  Env e("launchbad");
  auto a = e.open();
  LaunchOptions o;
  o.allowRunAsRoot = true;
  o.wait = true;
  CHECK(a.install_app(makeApp("com.t.t", "1.0.0"), granted()).ok());
  spit(e.root / "apps/com.t.t/bin/app", "#!/bin/sh\necho owned\n");
  ::chmod((e.root / "apps/com.t.t/bin/app").c_str(), 0700);
  auto r = a.launch_app("com.t.t", o);
  CHECK(!r.ok());
  CHECK(contains(r.error(), "modified"));
  CHECK(!fs::exists(e.root / "data/com.t.t/out.txt"));
  // An entry whose interpreter does not exist: the error comes back instead of a silent "success".
  CHECK(a.install_app(makeApp("com.t.nointerp", "1.0.0", kStorage, 8, true, "#!/nonexistent/interp\n"), granted()).ok());
  auto r2 = a.launch_app("com.t.nointerp", o);
  CHECK(!r2.ok());
  CHECK(contains(r2.error(), "cannot start"));
}

// ---- Explorer integration ---------------------------------------------------------------------

#include "screw/appfs/protection.h"
#include "screw/explorer/file_operations.h"

SCREW_TEST(appfs_protectionGuardsStructureButNotUserContents) {
  Env e("protect");
  auto a = e.open();
  CHECK(a.install_app(makeApp("com.t.p", "1.0.0"), granted()).ok());
  const std::string r = e.root.string();
  auto reason = [&](const std::string& p) { return program_files_protection_reason(r, p); };
  CHECK(!reason(r).empty());
  CHECK(!reason(r + "/apps").empty());
  CHECK(!reason(r + "/apps/com.t.p").empty());
  CHECK(!reason(r + "/apps/com.t.p/bin/app").empty());
  CHECK(!reason(r + "/registry/com.t.p.json").empty());
  CHECK(!reason(r + "/system/index/com.t.p.json").empty());
  CHECK(!reason(r + "/recovery/backups").empty());
  CHECK(!reason(r + "/runtime/lock").empty());
  CHECK(!reason(r + "/logs/appfs.log").empty());
  CHECK(!reason(r + "/data/com.t.p").empty());     // the app's folder: uninstall instead
  CHECK(!reason(r + "/cache/com.t.p").empty());
  CHECK(reason(r + "/data/com.t.p/documents/a.txt").empty());  // the user's own files stay editable
  CHECK(reason(r + "/config/com.t.p/settings.json").empty());
  CHECK(reason(r + "/shared/thing").empty());
  CHECK(!reason(e.base.string()).empty());          // a parent would take the whole tree
  CHECK(reason("/usr/share").empty());              // unrelated paths are not this module's business
  CHECK(reason("relative/path").empty());
  fs::create_symlink(e.root / "apps", e.base / "sneaky");
  CHECK(!reason((e.base / "sneaky/com.t.p").string()).empty());  // links into the tree are protected too
}

SCREW_TEST(appfs_explorerRefusesToDeleteProtectedPathsOnceHooked) {
  Env e("hook");
  auto a = e.open();
  CHECK(a.install_app(makeApp("com.t.h", "1.0.0"), granted()).ok());
  const std::string root = e.root.string();
  screw::explorer::setExtraProtection([root](const std::string& p) { return program_files_protection_reason(root, p); });
  const std::string appDir = (e.root / "apps/com.t.h").string();
  CHECK(!screw::explorer::protectionReason(appDir).empty());
  auto del = screw::explorer::deletePermanently({appDir});
  CHECK(!del.errors.empty());
  CHECK(fs::exists(e.root / "apps/com.t.h/bin/app"));
  CHECK(a.write_app_file("com.t.h", Area::Data, "documents/x.txt", "x").isOk());
  auto ok = screw::explorer::deletePermanently({(e.root / "data/com.t.h/documents/x.txt").string()});
  CHECK(ok.errors.empty());
  CHECK(!fs::exists(e.root / "data/com.t.h/documents/x.txt"));
  screw::explorer::setExtraProtection({});
}
