#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <set>

#include "screw/explorer/disk_usage.h"
#include "screw/explorer/file_search.h"
#include "test_framework.h"

using namespace screw::explorer;
namespace fs = std::filesystem;

namespace {
fs::path makeTempDir(const char* tag) {
  const auto dir = fs::temp_directory_path() / (std::string("screw-test-su-") + tag + "-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}
void write(const fs::path& p, const std::string& content) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << content;
}
std::set<std::string> relPaths(const std::vector<SearchHit>& hits, const fs::path& root) {
  std::set<std::string> out;
  for (const auto& h : hits) out.insert(fs::path(h.path).lexically_relative(root).string());
  return out;
}
const std::atomic<bool> kNoCancel{false};
}  // namespace

SCREW_TEST(globMatch_basics) {
  CHECK(globMatch("*.txt", "notes.TXT"));
  CHECK(globMatch("f?le", "file"));
  CHECK(!globMatch("f?le", "fle"));
  CHECK(globMatch("[a-c]x", "bx"));
  CHECK(!globMatch("[a-c]x", "dx"));
  CHECK(globMatch("[!a-c]x", "dx"));
  CHECK(globMatch("a\\*b", "a*b"));
  CHECK(!globMatch("a\\*b", "axb"));
  CHECK(globMatch("*", ""));
  CHECK(!globMatch("?", ""));
  CHECK(globMatch("[", "["));       // malformed set is literal
  CHECK(!globMatch("abc", "abcd"));
}

SCREW_TEST(globMatch_noExponentialBlowup) {
  const std::string name(5000, 'a');
  CHECK(!globMatch("*a*a*a*a*a*a*a*a*a*a*b", name));  // would take forever with naive backtracking
}

SCREW_TEST(searchFiles_substringAndGlob_caseInsensitive) {
  const auto dir = makeTempDir("find");
  write(dir / "a/Report.TXT", "x");
  write(dir / "a/b/report-final.md", "x");
  write(dir / "c/other.txt", "x");
  write(dir / ".hidden/report.txt", "x");
  SearchOptions o;
  o.root = dir.string();
  o.query = "report";
  std::vector<SearchHit> hits;
  SearchSummary s;
  CHECK(searchFiles(o, kNoCancel, hits, s).isOk());
  CHECK(relPaths(hits, dir) == (std::set<std::string>{"a/Report.TXT", "a/b/report-final.md"}));  // hidden skipped
  o.includeHidden = true;
  CHECK(searchFiles(o, kNoCancel, hits, s).isOk());
  CHECK_EQ(hits.size(), static_cast<std::size_t>(3));
  o.includeHidden = false;
  o.query = "*.txt";
  CHECK(searchFiles(o, kNoCancel, hits, s).isOk());
  CHECK(relPaths(hits, dir) == (std::set<std::string>{"a/Report.TXT", "c/other.txt"}));
  fs::remove_all(dir);
}

SCREW_TEST(searchFiles_doesNotFollowSymlinkLoops) {
  const auto dir = makeTempDir("loop");
  write(dir / "d/target.txt", "x");
  fs::create_directory_symlink(dir, dir / "d/loop");  // points back to the root
  SearchOptions o;
  o.root = dir.string();
  o.query = "target";
  std::vector<SearchHit> hits;
  SearchSummary s;
  CHECK(searchFiles(o, kNoCancel, hits, s).isOk());
  CHECK_EQ(hits.size(), static_cast<std::size_t>(1));
  o.query = "loop";
  CHECK(searchFiles(o, kNoCancel, hits, s).isOk());
  CHECK_EQ(hits.size(), static_cast<std::size_t>(1));  // the link itself is reported...
  if (!hits.empty()) CHECK(hits[0].type == screw::core::FileType::Symlink);  // ...as a link
  fs::remove_all(dir);
}

SCREW_TEST(searchFiles_limitsCancelAndValidation) {
  const auto dir = makeTempDir("lim");
  for (int i = 0; i < 20; ++i) write(dir / ("m" + std::to_string(i)), "x");
  SearchOptions o;
  o.root = dir.string();
  o.query = "m";
  o.maxResults = 5;
  std::vector<SearchHit> hits;
  SearchSummary s;
  CHECK(searchFiles(o, kNoCancel, hits, s).isOk());
  CHECK_EQ(hits.size(), static_cast<std::size_t>(5));
  CHECK(s.truncated);
  std::atomic<bool> cancelled{true};
  o.maxResults = 100;
  CHECK(searchFiles(o, cancelled, hits, s).isOk());
  CHECK(s.cancelled);
  CHECK(hits.empty());
  o.query = "";
  CHECK(!searchFiles(o, kNoCancel, hits, s).isOk());
  o.query = "m";
  o.root = "relative";
  CHECK(!searchFiles(o, kNoCancel, hits, s).isOk());
  o.root = (dir / "m1").string();  // a file
  CHECK(!searchFiles(o, kNoCancel, hits, s).isOk());
  fs::remove_all(dir);
}

SCREW_TEST(searchFiles_refusesProcUnlessAsked) {
  if (!fs::exists("/proc/self")) return;
  SearchOptions o;
  o.root = "/proc";
  o.query = "status";
  std::vector<SearchHit> hits;
  SearchSummary s;
  CHECK(!searchFiles(o, kNoCancel, hits, s).isOk());
}

SCREW_TEST(searchFiles_reportsUnreadableDirectoriesAsNobody) {
  if (::geteuid() != 0) return;
  const auto dir = makeTempDir("deny");
  fs::permissions(dir, fs::perms::all);
  write(dir / "open/needle.txt", "x");
  write(dir / "locked/needle.txt", "x");
  fs::permissions(dir / "open", fs::perms::all);
  fs::permissions(dir / "locked", fs::perms::owner_all);
  const pid_t pid = ::fork();
  if (pid == 0) {
    if (::setuid(65534) != 0) ::_exit(10);
    SearchOptions o;
    o.root = dir.string();
    o.query = "needle";
    std::vector<SearchHit> hits;
    SearchSummary s;
    if (!searchFiles(o, kNoCancel, hits, s).isOk()) ::_exit(11);
    ::_exit(hits.size() == 1 && s.skippedUnreadable == 1 ? 0 : 12);
  }
  int st = 0;
  ::waitpid(pid, &st, 0);
  CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
  fs::remove_all(dir);
}

SCREW_TEST(measureUsage_countsHardLinksOnce_andSeparatesApparentFromAllocated) {
  const auto dir = makeTempDir("du");
  write(dir / "big/a.bin", std::string(100000, 'x'));
  fs::create_hard_link(dir / "big/a.bin", dir / "big/a-link.bin");
  write(dir / "small/b.txt", "hi");
  fs::create_symlink(dir / "big/a.bin", dir / "small/sym");
  // sparse file: huge apparent size, almost no allocated blocks
  {
    std::ofstream f(dir / "sparse.img", std::ios::binary);
    f.seekp(10 * 1024 * 1024 - 1);
    f.put('x');
  }
  UsageReport r;
  UsageOptions o;
  o.root = dir.string();
  CHECK(measureUsage(o, kNoCancel, r).isOk());
  CHECK_EQ(r.hardLinkDuplicates, static_cast<std::uint64_t>(1));
  CHECK_EQ(r.symlinkCount, static_cast<std::uint64_t>(1));
  CHECK_EQ(r.fileCount, static_cast<std::uint64_t>(4));  // a.bin, a-link.bin (dup), b.txt, sparse.img
  // apparent: 100000 once + 2 + 10 MiB + symlink target length
  const std::uint64_t symlinkLen = (dir / "big/a.bin").string().size();
  CHECK_EQ(r.total.apparentBytes, static_cast<std::uint64_t>(100000 + 2 + 10 * 1024 * 1024) + symlinkLen);
  CHECK(r.total.allocatedBytes >= 100000);
  CHECK(r.total.allocatedBytes < r.total.apparentBytes);  // the sparse file is not fully allocated
  CHECK(!r.children.empty());
  if (!r.children.empty()) CHECK_EQ(r.children[0].path, (dir / "big").string());
  for (std::size_t i = 1; i < r.children.size(); ++i) {
    CHECK(r.children[i - 1].allocatedBytes >= r.children[i].allocatedBytes);
  }
  fs::remove_all(dir);
}

SCREW_TEST(measureUsage_validationAndSingleFile) {
  UsageReport r;
  UsageOptions o;
  o.root = "relative";
  CHECK(!measureUsage(o, kNoCancel, r).isOk());
  o.root = "/does/not/exist";
  CHECK(!measureUsage(o, kNoCancel, r).isOk());
  if (fs::exists("/proc/self")) {
    o.root = "/proc";
    CHECK(!measureUsage(o, kNoCancel, r).isOk());
    o.root = "/proc/self/status";
    CHECK(!measureUsage(o, kNoCancel, r).isOk());
  }
  const auto dir = makeTempDir("one");
  write(dir / "f", std::string(5000, 'x'));
  o.root = (dir / "f").string();
  CHECK(measureUsage(o, kNoCancel, r).isOk());
  CHECK_EQ(r.total.apparentBytes, static_cast<std::uint64_t>(5000));
  CHECK_EQ(r.fileCount, static_cast<std::uint64_t>(1));
  std::atomic<bool> cancelled{true};
  o.root = dir.string();
  CHECK(measureUsage(o, cancelled, r).isOk());
  CHECK(r.cancelled);
  fs::remove_all(dir);
}
