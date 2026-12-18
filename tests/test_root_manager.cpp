#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>

#include "screw/core/file_utils.h"
#include "screw/core/sha256.h"
#include "screw/root/path_policy.h"
#include "screw/root/root_operations.h"
#include "test_framework.h"

using namespace screw::root;
namespace core = screw::core;
namespace fs = std::filesystem;

namespace {

/// A scratch area with a backup store, audit log and a "critical" subdirectory, all in /tmp.
struct Sandbox {
  fs::path dir;
  fs::path work;      // ordinary files live here
  fs::path critical;  // treated as critical by the policy
  core::BackupStore backups;
  core::AuditLog audit;
  RootOperations ops;
  RequestContext ctx;

  explicit Sandbox(const std::string& tag, std::uint64_t maxBackupBytes = core::BackupStore::kDefaultMaxFileBytes)
      : dir(fs::temp_directory_path() / ("screw-test-root-" + tag + "-" + std::to_string(::getpid()))),
        work(dir / "work"),
        critical(dir / "critical"),
        backups((dir / "state" / "backups").string(), maxBackupBytes),
        audit((dir / "state" / "audit" / "audit.jsonl").string()),
        ops(&backups, &audit,
            PathPolicy({(dir / "state").string()}, {critical.string()})) {
    fs::remove_all(dir);
    fs::create_directories(work);
    fs::create_directories(critical);
    ::chmod(dir.c_str(), 0777);
    ::chmod(work.c_str(), 0777);
    ctx.uid = 1000;
    ctx.user = "alice";
  }
  ~Sandbox() { fs::remove_all(dir); }

  std::vector<core::AuditEntry> entries() {
    std::vector<core::AuditEntry> out;
    (void)audit.readAll(out);
    return out;
  }
};

void write(const fs::path& p, const std::string& text) {
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  out << text;
}

std::string read(const fs::path& p) { return core::readTextFile(p.string()).value_or("<unreadable>"); }

unsigned modeOf(const fs::path& p) {
  struct stat st {};
  return ::stat(p.c_str(), &st) == 0 ? (static_cast<unsigned>(st.st_mode) & 07777U) : 99999U;
}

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

// ---- PathPolicy ------------------------------------------------------------------------------------

SCREW_TEST(pathPolicy_isNormalizedAbsolute_rejectsTrickyPaths) {
  CHECK(PathPolicy::isNormalizedAbsolute("/"));
  CHECK(PathPolicy::isNormalizedAbsolute("/etc/hosts"));
  CHECK(PathPolicy::isNormalizedAbsolute("/home/a b/.config/x.conf"));
  CHECK(!PathPolicy::isNormalizedAbsolute(""));
  CHECK(!PathPolicy::isNormalizedAbsolute("etc/hosts"));
  CHECK(!PathPolicy::isNormalizedAbsolute("/etc/../etc/hosts"));
  CHECK(!PathPolicy::isNormalizedAbsolute("/etc/./hosts"));
  CHECK(!PathPolicy::isNormalizedAbsolute("/etc//hosts"));
  CHECK(!PathPolicy::isNormalizedAbsolute("/etc/hosts/"));
  CHECK(!PathPolicy::isNormalizedAbsolute("/etc/.."));
  CHECK(!PathPolicy::isNormalizedAbsolute(std::string("/etc/ho\0sts", 11)));
  CHECK(PathPolicy::isNormalizedAbsolute("/etc/..hidden"));  // only exact "." and ".." components are special
}

SCREW_TEST(pathPolicy_classifiesDeniedCriticalAndOrdinaryPaths) {
  const PathPolicy policy({"/var/lib/screw", "/var/log/screw"});
  for (const char* denied : {"/", "relative", "/etc/../etc/hosts", "/proc/sys/kernel/hostname", "/proc",
                             "/sys/class/net", "/var/lib/screw/backups/x.data", "/var/log/screw/audit.jsonl",
                             "/var/log/screw"}) {
    CHECK(policy.evaluate(denied).verdict == PathVerdict::Denied);
    CHECK(!policy.evaluate(denied).reason.empty());
  }
  for (const char* critical : {"/etc/passwd", "/etc/shadow", "/etc/sudoers", "/etc/sudoers.d/90-x", "/etc/fstab",
                               "/boot/grub/grub.cfg", "/etc/pam.d/sshd", "/etc/ssh/sshd_config", "/dev/sda",
                               "/usr/bin/sudo", "/lib/x86_64-linux-gnu/libc.so.6", "/etc/default/grub"}) {
    CHECK(policy.evaluate(critical).verdict == PathVerdict::NeedsConfirmation);
  }
  for (const char* fine : {"/tmp/x", "/home/alice/.bashrc", "/etc/hosts", "/etc/hostname", "/etc/screw/screw.conf",
                           "/var/lib/screwdriver", "/usr/local/bin/tool", "/opt/app/config"}) {
    CHECK(policy.evaluate(fine).verdict == PathVerdict::Allowed);
  }
}

SCREW_TEST(pathPolicy_protectedAreasStayProtectedThroughSymlinks) {
  const fs::path dir = fs::temp_directory_path() / ("screw-test-policy-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir / "state");
  fs::create_directories(dir / "other");
  fs::create_symlink(dir / "state", dir / "other" / "sneaky");  // a link INTO the protected directory
  fs::create_symlink("/proc", dir / "other" / "toproc");

  const PathPolicy policy({(dir / "state").string()});
  CHECK(policy.evaluate((dir / "other" / "sneaky" / "audit.jsonl").string()).verdict == PathVerdict::Denied);
  CHECK(policy.evaluate((dir / "other" / "toproc" / "sys" / "kernel" / "hostname").string()).verdict ==
        PathVerdict::Denied);
  CHECK(policy.evaluate((dir / "other" / "fine.txt").string()).verdict == PathVerdict::Allowed);
  fs::remove_all(dir);
}

// ---- editFile ---------------------------------------------------------------------------------------

SCREW_TEST(editFile_createsNewFileAndAuditsStartAndResult) {
  Sandbox sb("edit-new");
  const OperationResult r = sb.ops.editFile(sb.ctx, (sb.work / "new.conf").string(), "key=value\n");
  CHECK(r.ok());
  CHECK(r.backupId.empty());  // nothing existed to back up
  CHECK_EQ(read(sb.work / "new.conf"), std::string("key=value\n"));

  const auto log = sb.entries();
  CHECK_EQ(log.size(), static_cast<std::size_t>(2));
  if (log.size() == 2) {
    CHECK_EQ(log[0].result, std::string("started"));  // intent is recorded before the change
    CHECK_EQ(log[1].result, std::string("ok"));
    CHECK_EQ(log[1].action, std::string("edit-file"));
    CHECK_EQ(log[1].target, (sb.work / "new.conf").string());
    CHECK_EQ(log[1].uid, 1000U);
    CHECK_EQ(log[1].user, std::string("alice"));
    CHECK(log[1].detail.find(core::sha256Hex("key=value\n")) != std::string::npos);
  }
}

SCREW_TEST(editFile_backsUpExistingFileKeepsModeAndOwnerAndBackupRestores) {
  Sandbox sb("edit-old");
  const fs::path file = sb.work / "app.conf";
  write(file, "old=1\n");
  CHECK(::chmod(file.c_str(), 0640) == 0);
  CHECK(::chown(file.c_str(), 4242, 4343) == 0);

  const OperationResult r = sb.ops.editFile(sb.ctx, file.string(), "new=2\n");
  CHECK(r.ok());
  CHECK(!r.backupId.empty());
  CHECK_EQ(read(file), std::string("new=2\n"));
  CHECK_EQ(modeOf(file), 0640U);
  struct stat st {};
  CHECK(::stat(file.c_str(), &st) == 0);
  CHECK_EQ(st.st_uid, 4242U);
  CHECK_EQ(st.st_gid, 4343U);

  core::BackupRecord rec;
  CHECK(sb.backups.find(r.backupId, rec).isOk());
  CHECK_EQ(rec.sha256, core::sha256Hex("old=1\n"));

  // Undo the edit through the Root Manager restore path.
  const OperationResult undo = sb.ops.restoreBackup(sb.ctx, r.backupId);
  CHECK(undo.ok());
  CHECK_EQ(read(file), std::string("old=1\n"));
  CHECK(!undo.backupId.empty());  // the edited version was saved first
  CHECK_EQ(modeOf(file), 0640U);

  bool sawRestore = false;
  for (const auto& e : sb.entries()) sawRestore = sawRestore || (e.action == "restore" && e.result == "ok");
  CHECK(sawRestore);
}

SCREW_TEST(editFile_criticalPathNeedsExplicitConfirmation) {
  Sandbox sb("edit-critical");
  const fs::path file = sb.critical / "important";
  write(file, "original");

  const OperationResult denied = sb.ops.editFile(sb.ctx, file.string(), "changed");
  CHECK(denied.kind == ResultKind::Denied);
  CHECK(denied.message.find("confirmation required") != std::string::npos);
  CHECK_EQ(read(file), std::string("original"));
  const auto afterDenied = sb.entries();
  CHECK_EQ(afterDenied.size(), static_cast<std::size_t>(1));  // refusals are audited too
  if (!afterDenied.empty()) CHECK_EQ(afterDenied[0].result, std::string("denied"));

  RequestContext confirmed = sb.ctx;
  confirmed.confirmCritical = true;
  const OperationResult ok = sb.ops.editFile(confirmed, file.string(), "changed");
  CHECK(ok.ok());
  CHECK(!ok.backupId.empty());
  CHECK_EQ(read(file), std::string("changed"));
  bool noted = false;
  for (const auto& e : sb.entries()) noted = noted || e.detail.find("critical path confirmed") != std::string::npos;
  CHECK(noted);
}

SCREW_TEST(editFile_refusesProtectedAndMalformedPaths) {
  Sandbox sb("edit-denied");
  RequestContext confirmed = sb.ctx;
  confirmed.confirmCritical = true;  // confirmation never unlocks a hard denial

  CHECK(sb.ops.editFile(confirmed, sb.audit.path(), "forged log\n").kind == ResultKind::Denied);
  CHECK(sb.ops.editFile(confirmed, (sb.dir / "state" / "backups" / "x.data").string(), "x").kind ==
        ResultKind::Denied);
  CHECK(sb.ops.editFile(confirmed, "relative.txt", "x").kind == ResultKind::Denied);
  CHECK(sb.ops.editFile(confirmed, (sb.work.string() + "/../work/x"), "x").kind == ResultKind::Denied);
  CHECK(sb.ops.editFile(confirmed, "/proc/sys/kernel/hostname", "x").kind == ResultKind::Denied);
  CHECK(!fs::exists(sb.work / "x"));
  CHECK(read(sb.audit.path()).find("forged log") == std::string::npos);
}

SCREW_TEST(editFile_refusesSymlinkTargetsAndLeavesThemAlone) {
  Sandbox sb("edit-symlink");
  write(sb.work / "real", "precious");
  fs::create_symlink(sb.work / "real", sb.work / "link");
  const OperationResult r = sb.ops.editFile(sb.ctx, (sb.work / "link").string(), "evil");
  CHECK(!r.ok());
  CHECK_EQ(read(sb.work / "real"), std::string("precious"));
  CHECK(fs::is_symlink(sb.work / "link"));
}

SCREW_TEST(editFile_failsClosedWhenNoBackupCanBeMade) {
  Sandbox sb("edit-nobackup", /*maxBackupBytes=*/50);
  const fs::path file = sb.work / "big.conf";
  write(file, std::string(200, 'o'));
  const OperationResult r = sb.ops.editFile(sb.ctx, file.string(), "small");
  CHECK(!r.ok());
  CHECK(r.message.find("backup") != std::string::npos);
  CHECK_EQ(read(file), std::string(200, 'o'));  // unchanged: no backup, no edit

  const auto log = sb.entries();
  CHECK(!log.empty());
  if (!log.empty()) CHECK_EQ(log.back().result, std::string("failed"));
}

SCREW_TEST(editFile_failsClosedWhenAuditLogIsUnavailable) {
  const fs::path dir = fs::temp_directory_path() / ("screw-test-root-noaudit-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir / "work");
  write(dir / "work" / "f", "original");

  core::BackupStore backups((dir / "backups").string());
  core::AuditLog brokenAudit("/proc/screw-no-such-dir/audit.jsonl");
  RootOperations ops(&backups, &brokenAudit, PathPolicy());
  RequestContext ctx;
  ctx.user = "alice";

  const OperationResult r = ops.editFile(ctx, (dir / "work" / "f").string(), "changed");
  CHECK(!r.ok());
  CHECK(r.message.find("audit log is unavailable") != std::string::npos);
  CHECK_EQ(read(dir / "work" / "f"), std::string("original"));

  // The same fail-closed rule applies to every other operation.
  CHECK(::chmod((dir / "work" / "f").c_str(), 0644) == 0);
  CHECK(!ops.changeMode(ctx, (dir / "work" / "f").string(), 0600).ok());
  CHECK_EQ(modeOf(dir / "work" / "f"), 0644U);
  struct stat st {};
  CHECK(::stat((dir / "work" / "f").c_str(), &st) == 0);
  CHECK(!ops.changeOwner(ctx, (dir / "work" / "f").string(), 777, 777).ok());
  struct stat after {};
  CHECK(::stat((dir / "work" / "f").c_str(), &after) == 0);
  CHECK_EQ(after.st_uid, st.st_uid);
  fs::remove_all(dir);
}

SCREW_TEST(editFile_rejectsOversizedContentBeforeAnything_happens) {
  Sandbox sb("edit-huge");
  const std::string huge(RootOperations::kMaxContentBytes + 1, 'h');
  const OperationResult r = sb.ops.editFile(sb.ctx, (sb.work / "huge").string(), huge);
  CHECK(!r.ok());
  CHECK(!fs::exists(sb.work / "huge"));
  CHECK(sb.entries().empty());
}

// ---- changeMode ---------------------------------------------------------------------------------------

SCREW_TEST(changeMode_changesFilesAndDirectoriesAndAuditsOldAndNewMode) {
  Sandbox sb("chmod");
  write(sb.work / "f", "x");
  CHECK(::chmod((sb.work / "f").c_str(), 0644) == 0);
  fs::create_directory(sb.work / "d");
  CHECK(::chmod((sb.work / "d").c_str(), 0755) == 0);

  CHECK(sb.ops.changeMode(sb.ctx, (sb.work / "f").string(), 0600).ok());
  CHECK_EQ(modeOf(sb.work / "f"), 0600U);
  CHECK(sb.ops.changeMode(sb.ctx, (sb.work / "d").string(), 0700).ok());
  CHECK_EQ(modeOf(sb.work / "d"), 0700U);

  bool sawTransition = false;
  for (const auto& e : sb.entries()) {
    sawTransition = sawTransition || (e.action == "chmod" && e.result == "ok" && e.detail == "0644 -> 0600");
  }
  CHECK(sawTransition);
  CHECK(!sb.ops.changeMode(sb.ctx, (sb.work / "f").string(), 077777).ok());
  CHECK(!sb.ops.changeMode(sb.ctx, (sb.work / "missing").string(), 0600).ok());
}

SCREW_TEST(changeMode_refusesSymlinksAndDeviceNodesWithoutTouchingThem) {
  Sandbox sb("chmod-special");
  write(sb.work / "real", "x");
  CHECK(::chmod((sb.work / "real").c_str(), 0644) == 0);
  fs::create_symlink(sb.work / "real", sb.work / "link");
  CHECK(!sb.ops.changeMode(sb.ctx, (sb.work / "link").string(), 0777).ok());
  CHECK_EQ(modeOf(sb.work / "real"), 0644U);  // the link's target was not changed

  RequestContext confirmed = sb.ctx;
  confirmed.confirmCritical = true;
  struct stat before {};
  CHECK(::stat("/dev/null", &before) == 0);
  const OperationResult dev = sb.ops.changeMode(confirmed, "/dev/null", 0600);  // critical + unsupported type
  CHECK(!dev.ok());
  struct stat after {};
  CHECK(::stat("/dev/null", &after) == 0);
  CHECK_EQ(after.st_mode, before.st_mode);
}

SCREW_TEST(changeMode_setuidAndSetgidNeedExplicitConfirmation) {
  Sandbox sb("chmod-suid");
  write(sb.work / "tool", "#!/bin/sh\n");
  CHECK(::chmod((sb.work / "tool").c_str(), 0755) == 0);

  const OperationResult denied = sb.ops.changeMode(sb.ctx, (sb.work / "tool").string(), 04755);
  CHECK(denied.kind == ResultKind::Denied);
  CHECK(denied.message.find("setuid") != std::string::npos);
  CHECK_EQ(modeOf(sb.work / "tool"), 0755U);

  RequestContext confirmed = sb.ctx;
  confirmed.confirmCritical = true;
  CHECK(sb.ops.changeMode(confirmed, (sb.work / "tool").string(), 04755).ok());
  CHECK_EQ(modeOf(sb.work / "tool"), 04755U);
  CHECK(sb.ops.changeMode(sb.ctx, (sb.work / "tool").string(), 0755).ok());  // removing the bit needs no confirmation
}

// ---- changeOwner ----------------------------------------------------------------------------------------

SCREW_TEST(changeOwner_changesOwnerAndGroupIndependentlyAndAudits) {
  Sandbox sb("chown");
  write(sb.work / "f", "x");
  CHECK(::chown((sb.work / "f").c_str(), 1111, 2222) == 0);

  CHECK(sb.ops.changeOwner(sb.ctx, (sb.work / "f").string(), 3333, std::nullopt).ok());
  struct stat st {};
  CHECK(::stat((sb.work / "f").c_str(), &st) == 0);
  CHECK_EQ(st.st_uid, 3333U);
  CHECK_EQ(st.st_gid, 2222U);  // group untouched

  CHECK(sb.ops.changeOwner(sb.ctx, (sb.work / "f").string(), std::nullopt, 4444).ok());
  CHECK(::stat((sb.work / "f").c_str(), &st) == 0);
  CHECK_EQ(st.st_uid, 3333U);
  CHECK_EQ(st.st_gid, 4444U);

  bool sawTransition = false;
  for (const auto& e : sb.entries()) sawTransition = sawTransition || e.detail == "1111:2222 -> 3333:2222";
  CHECK(sawTransition);

  CHECK(!sb.ops.changeOwner(sb.ctx, (sb.work / "f").string(), std::nullopt, std::nullopt).ok());
  write(sb.work / "real", "x");
  fs::create_symlink(sb.work / "real", sb.work / "link");
  CHECK(!sb.ops.changeOwner(sb.ctx, (sb.work / "link").string(), 5, 5).ok());
  CHECK(::stat((sb.work / "real").c_str(), &st) == 0);
  CHECK_EQ(st.st_uid, 0U);
}

SCREW_TEST(operations_runWithoutPrivilegeFailCleanlyAndLeaveFilesAlone) {
  Sandbox sb("unpriv");
  write(sb.work / "rootfile", "x");
  CHECK(::chmod((sb.work / "rootfile").c_str(), 0644) == 0);
  CHECK(::chmod(sb.dir.c_str(), 0777) == 0);
  fs::create_directories(sb.dir / "state");
  ::chmod((sb.dir / "state").c_str(), 0777);
  fs::create_directories(sb.dir / "state" / "audit");
  ::chmod((sb.dir / "state" / "audit").c_str(), 0777);

  const int rc = runAsNobody([&] {
    if (sb.ops.changeMode(sb.ctx, (sb.work / "rootfile").string(), 0777).ok()) return 1;
    if (sb.ops.changeOwner(sb.ctx, (sb.work / "rootfile").string(), 65534, 65534).ok()) return 2;
    return 0;
  });
  CHECK_EQ(rc, 0);
  CHECK_EQ(modeOf(sb.work / "rootfile"), 0644U);

  // The refusals must come from the kernel (EPERM) at the chmod/chown step, not from an earlier
  // failure such as the audit log: the "started" entries exist and the failures name the cause.
  std::size_t started = 0, kernelRefusals = 0;
  for (const auto& e : sb.entries()) {
    if (e.result == "started") ++started;
    if (e.result == "failed" && e.detail.find("Operation not permitted") != std::string::npos) ++kernelRefusals;
  }
  CHECK_EQ(started, static_cast<std::size_t>(2));
  CHECK_EQ(kernelRefusals, static_cast<std::size_t>(2));
}

// ---- restoreBackup --------------------------------------------------------------------------------------

SCREW_TEST(restoreBackup_unknownIdsFailAndAreAudited) {
  Sandbox sb("restore-bad");
  CHECK(!sb.ops.restoreBackup(sb.ctx, "20260101T000000Z-deadbeef").ok());
  CHECK(!sb.ops.restoreBackup(sb.ctx, "../../etc/passwd").ok());
  const auto log = sb.entries();
  CHECK_EQ(log.size(), static_cast<std::size_t>(2));
  for (const auto& e : log) CHECK_EQ(e.result, std::string("failed"));
}

SCREW_TEST(restoreBackup_ofACriticalPathNeedsConfirmation) {
  Sandbox sb("restore-critical");
  const fs::path file = sb.critical / "f";
  write(file, "v1");
  core::BackupRecord rec;
  CHECK(sb.backups.backupFile(file.string(), "t", rec).isOk());
  write(file, "v2");

  const OperationResult denied = sb.ops.restoreBackup(sb.ctx, rec.id);
  CHECK(denied.kind == ResultKind::Denied);
  CHECK_EQ(read(file), std::string("v2"));

  RequestContext confirmed = sb.ctx;
  confirmed.confirmCritical = true;
  CHECK(sb.ops.restoreBackup(confirmed, rec.id).ok());
  CHECK_EQ(read(file), std::string("v1"));
}
