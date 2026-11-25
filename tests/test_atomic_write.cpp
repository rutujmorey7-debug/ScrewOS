#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>

#include "screw/core/atomic_write.h"
#include "screw/core/file_utils.h"
#include "test_framework.h"

using namespace screw::core;
namespace fs = std::filesystem;

namespace {

fs::path makeTempDir() {
  const auto dir = fs::temp_directory_path() / ("screw-test-atomic-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  ::chmod(dir.c_str(), 0777);  // so a dropped-privilege child can use it
  return dir;
}

void write(const fs::path& p, const std::string& text) {
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  out << text;
}

std::size_t leftovers(const fs::path& dir) {
  std::size_t n = 0;
  for (const auto& e : fs::directory_iterator(dir)) {
    if (e.path().filename().string().rfind(".screw-tmp-", 0) == 0) ++n;
  }
  return n;
}

unsigned modeOf(const fs::path& p) {
  struct stat st {};
  return ::stat(p.c_str(), &st) == 0 ? (static_cast<unsigned>(st.st_mode) & 07777U) : 99999U;
}

/// Runs `fn` in a child process with the identity of "nobody"; returns the child's exit code.
template <typename Fn>
int runAsNobody(Fn fn) {
  const pid_t pid = ::fork();
  if (pid == 0) {
    if (::setgid(65534) != 0 || ::setuid(65534) != 0) _exit(100);
    _exit(fn());
  }
  int status = 0;
  ::waitpid(pid, &status, 0);
  return WIFEXITED(status) ? WEXITSTATUS(status) : 101;
}

}  // namespace

SCREW_TEST(atomicWrite_createsNewFileWithDefaultsAndRequestedMode) {
  const fs::path dir = makeTempDir();
  CHECK(atomicWriteFile((dir / "new.txt").string(), "hello").isOk());
  CHECK_EQ(screw::core::readTextFile((dir / "new.txt").string()).value_or("?"), std::string("hello"));
  CHECK_EQ(modeOf(dir / "new.txt"), 0644U);

  AtomicWriteOptions options;
  options.mode = 04750;
  CHECK(atomicWriteFile((dir / "special.txt").string(), "x", options).isOk());
  CHECK_EQ(modeOf(dir / "special.txt"), 04750U);  // setuid survives (mode is applied after chown)
  CHECK_EQ(leftovers(dir), static_cast<std::size_t>(0));
  fs::remove_all(dir);
}

SCREW_TEST(atomicWrite_replacesContentAndKeepsModeAndOwner) {
  const fs::path dir = makeTempDir();
  const fs::path file = dir / "conf";
  write(file, "old content that is longer");
  CHECK(::chmod(file.c_str(), 0640) == 0);
  CHECK(::chown(file.c_str(), 12345, 23456) == 0);  // needs root, which the sandbox has
  struct stat before {};
  CHECK(::stat(file.c_str(), &before) == 0);

  CHECK(atomicWriteFile(file.string(), "new").isOk());
  CHECK_EQ(readTextFile(file.string()).value_or("?"), std::string("new"));
  struct stat after {};
  CHECK(::stat(file.c_str(), &after) == 0);
  CHECK_EQ(static_cast<unsigned>(after.st_mode) & 07777U, 0640U);
  CHECK_EQ(after.st_uid, 12345U);
  CHECK_EQ(after.st_gid, 23456U);
  CHECK(after.st_ino != before.st_ino);  // really a replace via rename
  CHECK_EQ(leftovers(dir), static_cast<std::size_t>(0));
  fs::remove_all(dir);
}

SCREW_TEST(atomicWrite_handlesBinaryEmptyAndLargeContent) {
  const fs::path dir = makeTempDir();
  const std::string binary("a\0b\xff\r\n\0", 7);
  CHECK(atomicWriteFile((dir / "bin").string(), binary).isOk());
  CHECK(readTextFile((dir / "bin").string()).value_or("?") == binary);

  CHECK(atomicWriteFile((dir / "bin").string(), "").isOk());
  CHECK_EQ(readTextFile((dir / "bin").string()).value_or("?").size(), static_cast<std::size_t>(0));

  const std::string big(5 * 1024 * 1024 + 17, 'z');
  CHECK(atomicWriteFile((dir / "big").string(), big).isOk());
  CHECK(readTextFile((dir / "big").string(), 10U << 20).value_or("?") == big);
  fs::remove_all(dir);
}

SCREW_TEST(atomicWrite_refusesSymlinksDirectoriesAndHardLinks) {
  const fs::path dir = makeTempDir();
  write(dir / "target", "precious");

  fs::create_symlink(dir / "target", dir / "link");
  const Status viaLink = atomicWriteFile((dir / "link").string(), "evil");
  CHECK(!viaLink.isOk());
  CHECK(viaLink.message().find("symbolic link") != std::string::npos);
  CHECK_EQ(readTextFile((dir / "target").string()).value_or("?"), std::string("precious"));

  fs::create_symlink(dir / "does-not-exist", dir / "dangling");
  CHECK(!atomicWriteFile((dir / "dangling").string(), "evil").isOk());
  CHECK(!fs::exists(dir / "does-not-exist"));

  fs::create_directory(dir / "adir");
  CHECK(!atomicWriteFile((dir / "adir").string(), "x").isOk());

  fs::create_hard_link(dir / "target", dir / "second-name");
  const Status hard = atomicWriteFile((dir / "target").string(), "x");
  CHECK(!hard.isOk());
  CHECK(hard.message().find("hard links") != std::string::npos);
  CHECK_EQ(readTextFile((dir / "second-name").string()).value_or("?"), std::string("precious"));
  CHECK_EQ(leftovers(dir), static_cast<std::size_t>(0));
  fs::remove_all(dir);
}

SCREW_TEST(atomicWrite_refusesVirtualFilesystemsAndBadInput) {
  CHECK(!atomicWriteFile("/proc/sys/kernel/hostname", "x").isOk());
  CHECK(!atomicWriteFile("", "x").isOk());
  CHECK(!atomicWriteFile("/nonexistent-screw-dir/file", "x").isOk());
  AtomicWriteOptions bad;
  bad.mode = 077777;
  CHECK(!atomicWriteFile("/tmp/screw-never-created", "x", bad).isOk());
  CHECK(!fs::exists("/tmp/screw-never-created"));
}

SCREW_TEST(atomicWrite_failureLeavesOriginalAndNoTempFile) {
  const fs::path dir = makeTempDir();
  write(dir / "keep", "original");
  AtomicWriteOptions options;
  options.uid = 12345;
  const int rc = runAsNobody([&] {
    // "nobody" may write into the directory but cannot give the file to another user.
    // Replacing a root-owned file in a 0777 dir is allowed, so the chown step is what fails.
    const Status s = atomicWriteFile((dir / "keep").string(), "changed", options);
    return s.isOk() ? 1 : 0;
  });
  CHECK_EQ(rc, 0);
  CHECK_EQ(readTextFile((dir / "keep").string()).value_or("?"), std::string("original"));
  CHECK_EQ(leftovers(dir), static_cast<std::size_t>(0));
  fs::remove_all(dir);
}

SCREW_TEST(atomicWrite_unprivilegedUserCanWriteOwnFilesButNotRootOwnedDirs) {
  const fs::path dir = makeTempDir();
  const int rc = runAsNobody([&] {
    if (!atomicWriteFile((dir / "mine").string(), "data").isOk()) return 1;
    if (atomicWriteFile("/etc/screw-denied-test", "x").isOk()) return 2;  // /etc is not writable by nobody
    return 0;
  });
  CHECK_EQ(rc, 0);
  CHECK(!fs::exists("/etc/screw-denied-test"));
  fs::remove_all(dir);
}
