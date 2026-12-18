#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "screw/explorer/file_operations.h"
#include "test_framework.h"

using namespace screw::explorer;
namespace fs = std::filesystem;

namespace {
fs::path makeTempDir(const char* tag) {
  const auto dir = fs::temp_directory_path() / (std::string("screw-test-ops-") + tag + "-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}
void write(const fs::path& p, const std::string& content) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << content;
}
std::string read(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}
}  // namespace

SCREW_TEST(copy_filesAndDirectories_preserveContentModeAndLinks) {
  const auto dir = makeTempDir("copy");
  write(dir / "src/tree/a.txt", "alpha");
  write(dir / "src/tree/sub/b.bin", std::string(3 * 1024 * 1024 + 7, 'q'));  // spans several chunks
  ::chmod((dir / "src/tree/a.txt").c_str(), 04751);  // setuid must NOT survive
  fs::create_symlink("a.txt", dir / "src/tree/link");
  fs::create_directories(dir / "dest");
  std::uint64_t lastBytes = 0;
  OperationOptions o;
  o.progress = [&](const Progress& p) { lastBytes = p.bytesDone; };
  const auto r = copyItems({(dir / "src/tree").string()}, (dir / "dest").string(), o);
  CHECK(r.ok());
  CHECK_EQ(read(dir / "dest/tree/a.txt"), std::string("alpha"));
  CHECK_EQ(read(dir / "dest/tree/sub/b.bin").size(), static_cast<std::size_t>(3 * 1024 * 1024 + 7));
  CHECK(fs::is_symlink(dir / "dest/tree/link"));
  CHECK_EQ(fs::read_symlink(dir / "dest/tree/link").string(), std::string("a.txt"));  // copied as a link
  struct stat st {};
  CHECK(::stat((dir / "dest/tree/a.txt").c_str(), &st) == 0);
  CHECK_EQ(static_cast<unsigned>(st.st_mode & 07777), 0751U);
  CHECK(fs::exists(dir / "src/tree/a.txt"));  // source untouched
  CHECK_EQ(lastBytes, static_cast<std::uint64_t>(5 + 3 * 1024 * 1024 + 7));
  for (const auto& e : fs::recursive_directory_iterator(dir / "dest")) {  // no temp files left behind
    CHECK(e.path().filename().string().rfind(".screw-", 0) != 0);
  }
  fs::remove_all(dir);
}

SCREW_TEST(copy_conflictPolicies) {
  const auto dir = makeTempDir("conf");
  write(dir / "in/f.txt", "new");
  write(dir / "out/f.txt", "old");
  const std::vector<std::string> src{(dir / "in/f.txt").string()};
  const std::string dest = (dir / "out").string();
  OperationOptions o;
  o.conflict = ConflictPolicy::Fail;
  auto r = copyItems(src, dest, o);
  CHECK(!r.ok());
  CHECK_EQ(read(dir / "out/f.txt"), std::string("old"));
  o.conflict = ConflictPolicy::Skip;
  r = copyItems(src, dest, o);
  CHECK(r.ok());
  CHECK_EQ(r.itemsSkipped, static_cast<std::uint64_t>(1));
  CHECK_EQ(read(dir / "out/f.txt"), std::string("old"));
  o.conflict = ConflictPolicy::KeepBoth;
  r = copyItems(src, dest, o);
  CHECK(r.ok());
  CHECK_EQ(read(dir / "out/f (copy).txt"), std::string("new"));
  r = copyItems(src, dest, o);
  CHECK_EQ(read(dir / "out/f (copy 2).txt"), std::string("new"));
  o.conflict = ConflictPolicy::Overwrite;
  r = copyItems(src, dest, o);
  CHECK(r.ok());
  CHECK_EQ(read(dir / "out/f.txt"), std::string("new"));
  fs::remove_all(dir);
}

SCREW_TEST(copy_failPolicyChangesNothingWhenAnyTopLevelConflicts) {
  const auto dir = makeTempDir("atomic");
  write(dir / "in/a", "1");
  write(dir / "in/b", "2");
  write(dir / "out/b", "existing");
  const auto r = copyItems({(dir / "in/a").string(), (dir / "in/b").string()}, (dir / "out").string());
  CHECK(!r.ok());
  CHECK(!fs::exists(dir / "out/a"));  // refused up front: not even the first item was copied
  fs::remove_all(dir);
}

SCREW_TEST(copy_directoryMergeAndTypeMismatch) {
  const auto dir = makeTempDir("merge");
  write(dir / "in/d/new.txt", "n");
  write(dir / "in/d/same.txt", "from-src");
  write(dir / "out/d/same.txt", "from-dest");
  write(dir / "out/d/keep.txt", "k");
  OperationOptions o;
  o.conflict = ConflictPolicy::Overwrite;
  CHECK(copyItems({(dir / "in/d").string()}, (dir / "out").string(), o).ok());
  CHECK_EQ(read(dir / "out/d/same.txt"), std::string("from-src"));
  CHECK_EQ(read(dir / "out/d/keep.txt"), std::string("k"));
  CHECK_EQ(read(dir / "out/d/new.txt"), std::string("n"));
  // a file must never replace a directory
  write(dir / "in2/x", "file");
  fs::create_directories(dir / "out2/x");
  write(dir / "out2/x/inner", "i");
  const auto r = copyItems({(dir / "in2/x").string()}, (dir / "out2").string(), o);
  CHECK(!r.ok());
  CHECK(fs::is_directory(dir / "out2/x"));
  CHECK(fs::exists(dir / "out2/x/inner"));
  fs::remove_all(dir);
}

SCREW_TEST(copy_refusesIntoItselfRootAndKernelFs) {
  const auto dir = makeTempDir("self");
  write(dir / "d/f", "x");
  CHECK(!copyItems({(dir / "d").string()}, (dir / "d").string()).ok());
  fs::create_directories(dir / "d/inner");
  CHECK(!copyItems({(dir / "d").string()}, (dir / "d/inner").string()).ok());
  CHECK(!fs::exists(dir / "d/inner/d"));
  fs::create_directory_symlink(dir / "d", dir / "alias");  // reached through a symlink
  CHECK(!copyItems({(dir / "d").string()}, (dir / "alias/inner").string()).ok());
  CHECK(!copyItems({"/"}, dir.string()).ok());
  CHECK(!copyItems({"/proc/self/status"}, dir.string()).ok());
  CHECK(!copyItems({(dir / "d/f").string()}, "/proc").ok());
  CHECK(!copyItems({}, dir.string()).ok());
  CHECK(!copyItems({"relative"}, dir.string()).ok());
  fs::remove_all(dir);
}

SCREW_TEST(copy_cancelLeavesNoPartialFile) {
  const auto dir = makeTempDir("cancel");
  write(dir / "in/big", std::string(8 * 1024 * 1024, 'z'));
  fs::create_directories(dir / "out");
  std::atomic<bool> cancel{false};
  OperationOptions o;
  o.cancel = &cancel;
  o.progress = [&](const Progress&) { cancel = true; };  // cancel after the first MiB
  const auto r = copyItems({(dir / "in/big").string()}, (dir / "out").string(), o);
  CHECK(r.cancelled);
  CHECK(!r.ok());
  CHECK(fs::is_empty(dir / "out"));  // neither the final name nor a temp file
  CHECK(fs::exists(dir / "in/big"));
  fs::remove_all(dir);
}

SCREW_TEST(move_sameFilesystemRenames_andProtectsSources) {
  const auto dir = makeTempDir("move");
  write(dir / "a/f", "data");
  fs::create_directories(dir / "b");
  const auto r = moveItems({(dir / "a/f").string()}, (dir / "b").string());
  CHECK(r.ok());
  CHECK(!fs::exists(dir / "a/f"));
  CHECK_EQ(read(dir / "b/f"), std::string("data"));
  CHECK(!moveItems({"/usr"}, dir.string()).ok());
  CHECK(!moveItems({"/etc/hostname"}, "/proc").ok());
  fs::remove_all(dir);
}

SCREW_TEST(rename_validatesAndNeverOverwrites) {
  const auto dir = makeTempDir("ren");
  write(dir / "one", "1");
  write(dir / "two", "2");
  CHECK(!renameItem((dir / "one").string(), "two").ok());
  CHECK_EQ(read(dir / "two"), std::string("2"));
  CHECK(!renameItem((dir / "one").string(), "../escape").ok());
  CHECK(!renameItem((dir / "one").string(), "").ok());
  CHECK(!renameItem((dir / "one").string(), "..").ok());
  CHECK(!renameItem((dir / "one").string(), std::string(300, 'x')).ok());
  CHECK(renameItem((dir / "one").string(), "uno").ok());
  CHECK(fs::exists(dir / "uno"));
  CHECK(!renameItem("/usr", "usr2").ok());
  fs::remove_all(dir);
}

SCREW_TEST(makeDirectory_validatesAndRefusesExisting) {
  const auto dir = makeTempDir("mk");
  CHECK(makeDirectory(dir.string(), "new").ok());
  CHECK(fs::is_directory(dir / "new"));
  CHECK(!makeDirectory(dir.string(), "new").ok());
  CHECK(!makeDirectory(dir.string(), "a/b").ok());
  CHECK(!makeDirectory((dir / "missing").string(), "x").ok());
  fs::remove_all(dir);
}

SCREW_TEST(trash_writesTrashInfoAndHandlesNameClashes) {
  const auto dir = makeTempDir("trash");
  write(dir / "data/note.txt", "first");
  OperationOptions o;
  o.trashRoot = (dir / "Trash").string();
  CHECK(trashItems({(dir / "data/note.txt").string()}, o).ok());
  CHECK(!fs::exists(dir / "data/note.txt"));
  CHECK_EQ(read(dir / "Trash/files/note.txt"), std::string("first"));
  const std::string info = read(dir / "Trash/info/note.txt.trashinfo");
  CHECK(info.find("[Trash Info]") == 0);
  CHECK(info.find("Path=" + (dir / "data/note.txt").string()) != std::string::npos);
  CHECK(info.find("DeletionDate=") != std::string::npos);
  write(dir / "data/note.txt", "second");
  CHECK(trashItems({(dir / "data/note.txt").string()}, o).ok());
  CHECK_EQ(read(dir / "Trash/files/note.txt"), std::string("first"));  // not clobbered
  CHECK_EQ(read(dir / "Trash/files/note.txt.2"), std::string("second"));
  // spaces are percent-encoded per the spec
  write(dir / "data/a b.txt", "s");
  CHECK(trashItems({(dir / "data/a b.txt").string()}, o).ok());
  CHECK(read(dir / "Trash/info/a b.txt.trashinfo").find("a%20b.txt") != std::string::npos);
  // the trash cannot be trashed into itself, and protected paths are refused
  CHECK(!trashItems({(dir / "Trash/files").string()}, o).ok());
  CHECK(!trashItems({"/usr"}, o).ok());
  fs::remove_all(dir);
}

SCREW_TEST(delete_recursiveDoesNotFollowSymlinks) {
  const auto dir = makeTempDir("del");
  write(dir / "victim/inner/f", "x");
  write(dir / "precious/keep.txt", "keep");
  fs::create_directory_symlink(dir / "precious", dir / "victim/inner/link");
  const auto r = deletePermanently({(dir / "victim").string()});
  CHECK(r.ok());
  CHECK(!fs::exists(dir / "victim"));
  CHECK_EQ(read(dir / "precious/keep.txt"), std::string("keep"));  // the link was removed, not followed
  fs::remove_all(dir);
}

SCREW_TEST(delete_refusesProtectedPathsAndValidatesAllBeforeDeleting) {
  const auto dir = makeTempDir("delp");
  write(dir / "ok/f", "x");
  CHECK(!deletePermanently({"/"}).ok());
  CHECK(!deletePermanently({"/usr"}).ok());
  CHECK(!deletePermanently({"/home"}).ok());
  CHECK(!deletePermanently({"/proc/self"}).ok());
  CHECK(!deletePermanently({"relative"}).ok());
  CHECK(!deletePermanently({}).ok());
  CHECK(!deletePermanently({(dir / "ok").string(), "/etc"}).ok());
  CHECK(fs::exists(dir / "ok/f"));  // one bad path => nothing deleted
  CHECK(protectionReason("/").size() > 0);
  CHECK(protectionReason((dir / "ok").string()).empty());
  const char* home = std::getenv("HOME");
  if (home != nullptr && home[0] == '/' && std::string(home) != "/") {
    CHECK(!protectionReason(home).empty());
    CHECK(!protectionReason(fs::path(home).parent_path().string()).empty());
  }
  fs::remove_all(dir);
}

SCREW_TEST(delete_permissionErrorsAreReportedAsNobody) {
  if (::geteuid() != 0) return;
  const auto dir = makeTempDir("delperm");
  fs::permissions(dir, fs::perms::all);
  write(dir / "locked/f", "x");  // root-owned directory: nobody may not remove entries from it
  fs::permissions(dir / "locked", fs::perms::owner_all | fs::perms::others_read | fs::perms::others_exec);
  const pid_t pid = ::fork();
  if (pid == 0) {
    if (::setuid(65534) != 0) ::_exit(10);
    const auto r = deletePermanently({(dir / "locked").string()});
    ::_exit(!r.ok() && !r.errors.empty() ? 0 : 11);
  }
  int st = 0;
  ::waitpid(pid, &st, 0);
  CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
  CHECK(fs::exists(dir / "locked/f"));
  fs::remove_all(dir);
}

SCREW_TEST(move_acrossFilesystems_copiesThenRemovesOnlyWhenComplete) {
  struct stat a {}, b {};
  if (::stat("/dev/shm", &b) != 0 || ::stat(fs::temp_directory_path().c_str(), &a) != 0 || a.st_dev == b.st_dev ||
      ::access("/dev/shm", W_OK) != 0) {
    return;  // no second filesystem available here; see docs/INTEGRATION_TESTS.md
  }
  const auto src = makeTempDir("xdev");
  write(src / "tree/a.txt", "alpha");
  write(src / "tree/sub/b.txt", "beta");
  const fs::path dest = fs::path("/dev/shm") / ("screw-xdev-" + std::to_string(::getpid()));
  fs::remove_all(dest);
  fs::create_directories(dest);
  auto r = moveItems({(src / "tree").string()}, dest.string());
  CHECK(r.ok());
  CHECK(!fs::exists(src / "tree"));
  CHECK_EQ(read(dest / "tree/sub/b.txt"), std::string("beta"));
  // Partial copy: nested file-vs-directory mismatch is an error, so the source must NOT be deleted.
  write(src / "t2/x", "1");
  write(src / "t2/y", "2");
  fs::create_directories(dest / "t2/x");
  OperationOptions o;
  o.conflict = ConflictPolicy::Overwrite;
  r = moveItems({(src / "t2").string()}, dest.string(), o);
  CHECK(!r.ok());
  CHECK(fs::exists(src / "t2/x"));
  CHECK(fs::exists(src / "t2/y"));
  CHECK_EQ(read(dest / "t2/y"), std::string("2"));
  fs::remove_all(dest);
  fs::remove_all(src);
}
