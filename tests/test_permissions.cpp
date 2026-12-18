#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>

#include "screw/core/permissions.h"
#include "test_framework.h"

using namespace screw::core;
namespace fs = std::filesystem;

namespace {

fs::path makeTempDir() {
  const auto dir = fs::temp_directory_path() / ("screw-test-perm-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}

}  // namespace

SCREW_TEST(formatModeString_matchesLsConventions) {
  CHECK_EQ(formatModeString(FileType::Regular, 0644), std::string("-rw-r--r--"));
  CHECK_EQ(formatModeString(FileType::Regular, 0755), std::string("-rwxr-xr-x"));
  CHECK_EQ(formatModeString(FileType::Directory, 0700), std::string("drwx------"));
  CHECK_EQ(formatModeString(FileType::Directory, 01777), std::string("drwxrwxrwt"));
  CHECK_EQ(formatModeString(FileType::Directory, 01776), std::string("drwxrwxrwT"));
  CHECK_EQ(formatModeString(FileType::Regular, 04755), std::string("-rwsr-xr-x"));
  CHECK_EQ(formatModeString(FileType::Regular, 04644), std::string("-rwSr--r--"));
  CHECK_EQ(formatModeString(FileType::Directory, 02775), std::string("drwxrwsr-x"));
  CHECK_EQ(formatModeString(FileType::Symlink, 0777), std::string("lrwxrwxrwx"));
  CHECK_EQ(formatModeString(FileType::CharDevice, 0666), std::string("crw-rw-rw-"));
  CHECK_EQ(formatModeString(FileType::Regular, 0), std::string("----------"));
}

SCREW_TEST(parseOctalMode_acceptsOnlyValidOctal) {
  CHECK(parseOctalMode("755") == 0755U);
  CHECK(parseOctalMode("0644") == 0644U);
  CHECK(parseOctalMode("4755") == 04755U);
  CHECK(parseOctalMode("0") == 0U);
  CHECK(!parseOctalMode("").has_value());
  CHECK(!parseOctalMode("789").has_value());
  CHECK(!parseOctalMode("12345").has_value());
  CHECK(!parseOctalMode("rwx").has_value());
  CHECK(!parseOctalMode("-1").has_value());
}

SCREW_TEST(inspectPath_reportsRealModeOwnerAndType) {
  const fs::path dir = makeTempDir();
  const fs::path file = dir / "script.sh";
  { std::ofstream(file) << "#!/bin/sh\n"; }
  CHECK(::chmod(file.c_str(), 04755) == 0);

  FileInfo info;
  Status s = inspectPath(file.string(), info);
  CHECK(s.isOk());
  CHECK(info.type == FileType::Regular);
  CHECK_EQ(info.permissions, 04755U);
  CHECK_EQ(info.modeString, std::string("-rwsr-xr-x"));
  CHECK_EQ(info.sizeBytes, 10ULL);
  CHECK_EQ(info.uid, ::geteuid());
  CHECK_EQ(info.gid, ::getegid());
  CHECK(!info.onVirtualFilesystem);
  if (const auto user = lookupUser(::geteuid())) CHECK_EQ(info.owner, user->name);

  FileInfo dirInfo;
  CHECK(inspectPath(dir.string(), dirInfo).isOk());
  CHECK(dirInfo.type == FileType::Directory);

  fs::remove_all(dir);
}

SCREW_TEST(inspectPath_doesNotFollowSymlinks) {
  const fs::path dir = makeTempDir();
  const fs::path target = dir / "target.txt";
  { std::ofstream(target) << "x"; }
  fs::create_symlink(target, dir / "link");
  fs::create_symlink(dir / "missing", dir / "dangling");

  FileInfo link;
  CHECK(inspectPath((dir / "link").string(), link).isOk());
  CHECK(link.type == FileType::Symlink);
  CHECK_EQ(link.symlinkTarget, target.string());

  FileInfo dangling;  // a broken link is still inspectable
  CHECK(inspectPath((dir / "dangling").string(), dangling).isOk());
  CHECK(dangling.type == FileType::Symlink);

  fs::remove_all(dir);
}

SCREW_TEST(inspectPath_failsForMissingPath) {
  FileInfo info;
  const Status s = inspectPath("/nonexistent/screw/path", info);
  CHECK(!s.isOk());
  CHECK(s.message().find("/nonexistent/screw/path") != std::string::npos);
}

SCREW_TEST(inspectPath_flagsProcAndSysAsVirtual) {
  FileInfo proc;
  CHECK(inspectPath("/proc/self/status", proc).isOk());
  CHECK(proc.onVirtualFilesystem);
  CHECK(isVirtualFilesystemPath("/proc"));
  if (fs::exists("/sys/kernel")) CHECK(isVirtualFilesystemPath("/sys/kernel"));
  CHECK(!isVirtualFilesystemPath("/etc"));
  CHECK(!isVirtualFilesystemPath("/nonexistent/screw"));
}

SCREW_TEST(hasAccess_reflectsModeBitsForTheCurrentUser) {
  const fs::path dir = makeTempDir();
  const fs::path file = dir / "f";
  { std::ofstream(file) << "x"; }

  CHECK(::chmod(file.c_str(), 0600) == 0);
  CHECK(hasAccess(file.string(), Access::Read));
  CHECK(hasAccess(file.string(), Access::Write));
  CHECK(!hasAccess(file.string(), Access::Execute));  // true even for root: no x bit at all

  CHECK(::chmod(file.c_str(), 0700) == 0);
  CHECK(hasAccess(file.string(), Access::Execute));

  if (!isRoot()) {  // root bypasses read/write checks
    CHECK(::chmod(file.c_str(), 0000) == 0);
    CHECK(!hasAccess(file.string(), Access::Read));
  }
  CHECK(!hasAccess((dir / "missing").string(), Access::Read));
  fs::remove_all(dir);
}

SCREW_TEST(userAndGroupLookup_roundTripsAndRejectsUnknown) {
  const auto root = lookupUser(0u);
  CHECK(root.has_value());
  if (root) {
    CHECK_EQ(root->name, std::string("root"));
    const auto byName = lookupUser(std::string("root"));
    CHECK(byName.has_value() && byName->uid == 0U);
  }
  const auto rootGroup = lookupGroup(0u);
  CHECK(rootGroup.has_value() && rootGroup->name == "root");
  CHECK(lookupGroup(std::string("root")).has_value());

  CHECK(!lookupUser(std::string("no-such-user-screw")).has_value());
  CHECK(!lookupGroup(std::string("no-such-group-screw")).has_value());
  CHECK(!lookupUser(4000000000u).has_value());

  CHECK_EQ(currentUid(), static_cast<std::uint32_t>(::geteuid()));
  CHECK_EQ(isRoot(), ::geteuid() == 0);
}
