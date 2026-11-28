#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <fstream>

#include "screw/appfs/safe_fs.h"
#include "test_framework.h"

using namespace screw::appfs;
namespace fs = std::filesystem;

namespace {
struct Fixture {
  fs::path base;
  fs::path root;
  SafeRoot safe;
  explicit Fixture(const char* tag) {
    base = fs::temp_directory_path() / (std::string("screw-test-safe-") + tag + "-" + std::to_string(::getpid()));
    fs::remove_all(base);
    root = base / "root";
    fs::create_directories(root);
    fs::create_directories(base / "outside");
    std::ofstream(base / "outside/secret.txt") << "TOP SECRET";
    CHECK(SafeRoot::open(root.string(), safe).isOk());
  }
  ~Fixture() { fs::remove_all(base); }
};
std::string readBack(const SafeRoot& r, const std::string& p) {
  std::string out;
  CHECK(r.readFile(p, 1 << 20, out).isOk());
  return out;
}
}  // namespace

SCREW_TEST(safeRoot_writeReadCreatesFoldersAtomically) {
  Fixture f("rw");
  CHECK(f.safe.writeFile("a/b/c.txt", "hello", {}).isOk());
  CHECK_EQ(readBack(f.safe, "a/b/c.txt"), std::string("hello"));
  CHECK(f.safe.writeFile("a/b/c.txt", "world", {}).isOk());  // overwrite default
  CHECK_EQ(readBack(f.safe, "a/b/c.txt"), std::string("world"));
  SafeRoot::WriteOptions noOverwrite;
  noOverwrite.overwrite = false;
  CHECK(!f.safe.writeFile("a/b/c.txt", "nope", noOverwrite).isOk());
  CHECK_EQ(readBack(f.safe, "a/b/c.txt"), std::string("world"));
  struct stat st {};
  CHECK(::stat((f.root / "a/b/c.txt").c_str(), &st) == 0);
  CHECK_EQ(static_cast<unsigned>(st.st_mode & 0777), 0600U);
  for (const auto& e : fs::recursive_directory_iterator(f.root)) {  // no temp files remain
    CHECK(e.path().filename().string().rfind(".screwtmp", 0) != 0);
  }
  std::string out;
  CHECK(!f.safe.readFile("missing.txt", 100, out).isOk());
  CHECK(!f.safe.readFile("a/b/c.txt", 3, out).isOk());  // larger than the limit
  CHECK(!f.safe.readFile("a", 100, out).isOk());         // a directory
}

SCREW_TEST(safeRoot_rejectsTraversalPaths) {
  Fixture f("trav");
  std::string out;
  for (const char* evil : {"../outside/secret.txt", "a/../../outside/secret.txt", "/etc/passwd", "", ".", "..", "a//b", "a/./b", "x/"}) {
    CHECK(!f.safe.readFile(evil, 100, out).isOk());
    CHECK(!f.safe.writeFile(evil, "x", {}).isOk());
    CHECK(!f.safe.remove(evil, true).isOk());
    CHECK(!f.safe.rename(evil, "ok", true).isOk());
    CHECK(!f.safe.rename("ok", evil, true).isOk());
    CHECK(!f.safe.exists(evil));
  }
  CHECK(fs::exists(f.base / "outside/secret.txt"));
  CHECK(!fs::exists(f.base / "escaped"));
}

SCREW_TEST(safeRoot_symlinkEscapesAreRefused) {
  Fixture f("link");
  // The app (running as the user) can create symlinks in its own folder; the API must not follow them.
  fs::create_directory_symlink(f.base / "outside", f.root / "evil-dir");
  fs::create_symlink(f.base / "outside/secret.txt", f.root / "evil-file");
  std::string out;
  CHECK(!f.safe.readFile("evil-file", 100, out).isOk());
  CHECK(!f.safe.readFile("evil-dir/secret.txt", 100, out).isOk());
  CHECK(!f.safe.writeFile("evil-dir/new.txt", "pwn", {}).isOk());
  CHECK(!f.safe.writeFile("evil-file", "pwn", {}).isOk());  // would clobber the secret through the link
  CHECK(!f.safe.makeDirectories("evil-dir/sub").isOk());
  CHECK(!f.safe.rename("evil-dir/secret.txt", "stolen.txt", true).isOk());
  { std::vector<std::string> ignored; CHECK(!f.safe.list("evil-dir", ignored).isOk()); }
  CHECK(!fs::exists(f.base / "outside/new.txt"));
  CHECK(!fs::exists(f.root / "stolen.txt"));
  { std::ifstream in(f.base / "outside/secret.txt"); std::string s; std::getline(in, s); CHECK_EQ(s, std::string("TOP SECRET")); }
  // Deleting a link removes the link, never its target.
  CHECK(f.safe.remove("evil-dir", true).isOk());
  CHECK(f.safe.remove("evil-file", false).isOk());
  CHECK(fs::exists(f.base / "outside/secret.txt"));
  CHECK(!fs::exists(f.root / "evil-dir"));
  // A symlink as the root itself is refused.
  fs::create_directory_symlink(f.base / "outside", f.base / "rootlink");
  SafeRoot viaLink;
  CHECK(!SafeRoot::open((f.base / "rootlink").string(), viaLink).isOk());
}

SCREW_TEST(safeRoot_renameRemoveListAndSizes) {
  Fixture f("ops");
  CHECK(f.safe.writeFile("d/one.txt", "1", {}).isOk());
  CHECK(f.safe.writeFile("d/two.txt", "22", {}).isOk());
  CHECK(f.safe.writeFile("top.txt", "333", {}).isOk());
  std::uint64_t bytes = 0, files = 0;
  CHECK(f.safe.totalSize("", bytes, &files).isOk());
  CHECK_EQ(bytes, static_cast<std::uint64_t>(6));
  CHECK_EQ(files, static_cast<std::uint64_t>(3));
  CHECK(f.safe.totalSize("", bytes, &files).isOk());  // repeated scans of the root must give the same answer
  CHECK_EQ(bytes, static_cast<std::uint64_t>(6));
  CHECK_EQ(f.safe.fileSize("top.txt"), static_cast<std::uint64_t>(3));
  CHECK(f.safe.rename("d/one.txt", "moved/deep/one.txt", false).isOk());
  CHECK(!f.safe.rename("d/two.txt", "top.txt", false).isOk());   // exists
  CHECK(f.safe.rename("d/two.txt", "top.txt", true).isOk());     // explicit overwrite
  CHECK_EQ(readBack(f.safe, "top.txt"), std::string("22"));
  CHECK(!f.safe.rename("moved", "top.txt", true).isOk());        // folder over file refused
  std::vector<std::string> names;
  CHECK(f.safe.list("", names).isOk());
  std::sort(names.begin(), names.end());
  std::string joined;
  for (const auto& n : names) joined += n + ",";
  CHECK_EQ(joined, std::string("d,moved,top.txt,"));
  CHECK(!f.safe.remove("moved", false).isOk());                  // non-empty, not recursive
  CHECK(f.safe.remove("moved", true).isOk());
  CHECK(!f.safe.exists("moved"));
  CHECK(f.safe.makeDirectories("x/y").isOk());
  CHECK(f.safe.makeDirectories("x/y").isOk());                   // idempotent
  CHECK(!f.safe.makeDirectories("top.txt").isOk());              // exists as file
}

namespace {
std::string limit100(void*, std::uint64_t previous, std::uint64_t incoming) {
  return incoming - 0 > 100 + previous ? "quota exceeded" : "";
}
}  // namespace

SCREW_TEST(safeRoot_sizeCheckCanVetoAWriteBeforeAnythingChanges) {
  Fixture f("quota");
  CHECK(f.safe.writeFile("f", std::string(50, 'a'), {}, limit100, nullptr).isOk());
  CHECK(!f.safe.writeFile("f", std::string(500, 'b'), {}, limit100, nullptr).isOk());
  CHECK_EQ(readBack(f.safe, "f"), std::string(50, 'a'));  // untouched
  CHECK(!f.safe.exists("g"));
  CHECK(!f.safe.writeFile("g/h", std::string(500, 'b'), {}, limit100, nullptr).isOk());
  CHECK(!fs::exists(f.root / "g/h"));
}

SCREW_TEST(removeTree_refusesDangerousTargetsAndMountPoints) {
  CHECK(!removeTree("/").isOk());
  CHECK(!removeTree("").isOk());
  CHECK(!removeTree("relative/path").isOk());
  CHECK(!removeTree("/tmp/..").isOk());
  const auto base = fs::temp_directory_path() / ("screw-test-rt-" + std::to_string(::getpid()));
  fs::remove_all(base);
  fs::create_directories(base / "victim/inner");
  fs::create_directories(base / "precious");
  std::ofstream(base / "precious/keep") << "k";
  fs::create_directory_symlink(base / "precious", base / "victim/inner/link");
  CHECK(removeTree((base / "victim").string()).isOk());
  CHECK(!fs::exists(base / "victim"));
  CHECK(fs::exists(base / "precious/keep"));
  CHECK(removeTree((base / "victim").string()).isOk());  // already gone: fine
  fs::remove_all(base);
}
