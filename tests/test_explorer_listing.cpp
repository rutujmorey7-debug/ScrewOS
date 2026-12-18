#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>

#include "screw/core/permissions.h"
#include "screw/explorer/directory_listing.h"
#include "screw/explorer/permission_report.h"
#include "test_framework.h"

using namespace screw::explorer;
namespace fs = std::filesystem;

namespace {
fs::path makeTempDir(const char* tag) {
  const auto dir = fs::temp_directory_path() / (std::string("screw-test-exp-") + tag + "-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}
void write(const fs::path& p, const std::string& content) { std::ofstream(p) << content; }
std::vector<std::string> names(const Listing& l) {
  std::vector<std::string> out;
  for (const auto& e : l.entries) out.push_back(e.name);
  return out;
}
}  // namespace

SCREW_TEST(listDirectory_sortsNaturallyDirectoriesFirst_hidesDotfiles) {
  const auto dir = makeTempDir("sort");
  write(dir / "file10.txt", "x");
  write(dir / "file2.txt", "x");
  write(dir / ".hidden", "x");
  fs::create_directory(dir / "zdir");
  Listing l;
  CHECK(listDirectory(dir.string(), {}, l).isOk());
  CHECK(names(l) == (std::vector<std::string>{"zdir", "file2.txt", "file10.txt"}));
  ListOptions all;
  all.showHidden = true;
  CHECK(listDirectory(dir.string(), all, l).isOk());
  CHECK_EQ(l.entries.size(), static_cast<std::size_t>(4));
  fs::remove_all(dir);
}

SCREW_TEST(listDirectory_sortBySizeDescending) {
  const auto dir = makeTempDir("size");
  write(dir / "small", "1");
  write(dir / "big", std::string(1000, 'x'));
  ListOptions o;
  o.sortKey = SortKey::Size;
  o.ascending = false;
  Listing l;
  CHECK(listDirectory(dir.string(), o, l).isOk());
  CHECK_EQ(l.entries[0].name, std::string("big"));
  CHECK_EQ(l.entries[0].sizeBytes, static_cast<std::uint64_t>(1000));
  CHECK(l.entries[0].sizeIsMeaningful);
  fs::remove_all(dir);
}

SCREW_TEST(listDirectory_symlinksAreNotFollowed_brokenAndDirDetected) {
  const auto dir = makeTempDir("link");
  fs::create_directory(dir / "real");
  fs::create_directory_symlink(dir / "real", dir / "tolink");
  fs::create_symlink(dir / "missing", dir / "broken");
  Listing l;
  CHECK(listDirectory(dir.string(), {}, l).isOk());
  const FileEntry* toDir = nullptr;
  const FileEntry* broken = nullptr;
  for (const auto& e : l.entries) {
    if (e.name == "tolink") toDir = &e;
    if (e.name == "broken") broken = &e;
  }
  CHECK(toDir != nullptr);
  CHECK(broken != nullptr);
  if (toDir && broken) {
    CHECK(toDir->type == screw::core::FileType::Symlink);
    CHECK(toDir->symlinkToDirectory);
    CHECK(toDir->isEnterable());
    CHECK(broken->symlinkBroken);
    CHECK(!broken->isEnterable());
  }
  fs::remove_all(dir);
}

SCREW_TEST(listDirectory_errorsAndTruncation) {
  Listing l;
  CHECK(!listDirectory("/definitely/not/here", {}, l).isOk());
  const auto dir = makeTempDir("trunc");
  write(dir / "a", "x");
  CHECK(!listDirectory((dir / "a").string(), {}, l).isOk());  // a file, not a directory
  for (int i = 0; i < 10; ++i) write(dir / ("f" + std::to_string(i)), "x");
  ListOptions o;
  o.maxEntries = 3;
  CHECK(listDirectory(dir.string(), o, l).isOk());
  CHECK(l.truncated);
  CHECK_EQ(l.entries.size(), static_cast<std::size_t>(3));
  fs::remove_all(dir);
}

SCREW_TEST(listDirectory_procIsFlaggedVirtual_sizesNotMeaningful) {
  Listing l;
  if (!fs::exists("/proc/self")) return;
  CHECK(listDirectory("/proc/self", {}, l).isOk());
  CHECK(l.virtualFilesystem);
  for (const auto& e : l.entries) CHECK(!e.sizeIsMeaningful);
}

SCREW_TEST(listDirectory_unreadableDirectoryFailsAsNobody) {
  if (::geteuid() != 0) return;
  const auto dir = makeTempDir("perm");
  fs::permissions(dir, fs::perms::all);
  fs::create_directory(dir / "locked");
  fs::permissions(dir / "locked", fs::perms::owner_all);
  const pid_t pid = ::fork();
  if (pid == 0) {
    if (::setuid(65534) != 0) ::_exit(10);
    Listing l;
    ::_exit(listDirectory((dir / "locked").string(), {}, l).isOk() ? 11 : 0);
  }
  int st = 0;
  ::waitpid(pid, &st, 0);
  CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
  fs::remove_all(dir);
}

SCREW_TEST(formatSize_units) {
  CHECK_EQ(formatSize(0), std::string("0 B"));
  CHECK_EQ(formatSize(512), std::string("512 B"));
  CHECK_EQ(formatSize(1536), std::string("1.5 KiB"));
  CHECK_EQ(formatSize(1024ULL * 1024 * 1024), std::string("1.0 GiB"));
}

SCREW_TEST(permissionReport_flagsDangerousModes) {
  const auto dir = makeTempDir("report");
  const auto f = dir / "w";
  write(f, "x");
  auto warningsFor = [&](mode_t mode, bool& canWrite) {
    ::chmod(f.c_str(), mode);
    screw::core::FileInfo info;
    CHECK(screw::core::inspectPath(f.string(), info).isOk());
    const auto r = describePermissions(info);
    canWrite = r.youCanWrite;
    return r.warnings;
  };
  bool w = false;
  const auto worldWritable = warningsFor(0666, w);
  CHECK(!worldWritable.empty());
  CHECK(worldWritable[0].find("World-writable") != std::string::npos);
  CHECK(w);
  const auto setuid = warningsFor(04755, w);
  bool found = false;
  for (const auto& x : setuid) found = found || x.find("Setuid") != std::string::npos;
  CHECK(found);
  CHECK(warningsFor(0644, w).empty());
  CHECK_EQ(describePermissionBits(6, false), std::string("read, write"));
  CHECK_EQ(describePermissionBits(0, false), std::string("no access"));
  CHECK_EQ(describePermissionBits(5, true), std::string("list, enter"));
  fs::remove_all(dir);
}
