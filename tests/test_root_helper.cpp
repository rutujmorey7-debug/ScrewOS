#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <sstream>

#include "screw/core/file_utils.h"
#include "screw/core/flat_json.h"
#include "screw/core/permissions.h"
#include "screw/core/sha256.h"
#include "screw/root/helper_cli.h"
#include "screw/root/root_client.h"
#include "test_framework.h"

using namespace screw::root;
namespace core = screw::core;
namespace fs = std::filesystem;

namespace {

struct HelperEnv {
  fs::path dir;
  fs::path work;
  fs::path critical;
  HelperConfig config;

  explicit HelperEnv(const std::string& tag)
      : dir(fs::temp_directory_path() / ("screw-test-helper-" + tag + "-" + std::to_string(::getpid()))),
        work(dir / "work"),
        critical(dir / "critical") {
    fs::remove_all(dir);
    fs::create_directories(work);
    fs::create_directories(critical);
    config.backupDir = (dir / "state" / "backups").string();
    config.auditLog = (dir / "state" / "audit" / "audit.jsonl").string();
    config.protectedPaths = {(dir / "state").string()};
    config.extraCriticalPaths = {critical.string()};
    config.callerUid = 4321;
    config.requireRoot = true;  // the test process is root in this sandbox; asserted below where it matters
  }
  ~HelperEnv() { fs::remove_all(dir); }

  /// Runs the helper in-process and captures its output.
  struct Run {
    int code = -1;
    std::string out;
    std::string err;
  };
  Run run(const std::vector<std::string>& args, const std::string& input = {}) const {
    std::istringstream in(input);
    std::ostringstream out, err;
    Run r;
    r.code = runHelper(args, in, out, err, config);
    r.out = out.str();
    r.err = err.str();
    return r;
  }

  /// A RootClient wired directly to the in-process helper (no pkexec, no fork).
  RootClient client() const {
    const HelperConfig cfg = config;
    return RootClient(
        "/fake/screw-root-helper",
        [cfg](const std::vector<std::string>& argv, std::chrono::milliseconds, std::string_view input) {
          const std::vector<std::string> args(argv.begin() + 1, argv.end());  // drop the helper path
          std::istringstream in{std::string(input)};
          std::ostringstream out, err;
          core::CommandResult result;
          result.started = true;
          result.exitCode = runHelper(args, in, out, err, cfg);
          result.stdoutText = out.str();
          result.stderrText = err.str();
          return result;
        },
        /*elevate=*/false);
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

std::map<std::string, std::string> firstJson(const std::string& text) {
  const std::size_t nl = text.find('\n');
  return core::parseFlatJson(text.substr(0, nl)).value_or(std::map<std::string, std::string>{});
}

/// One field of the first JSON line, returned by value (a reference into the temporary map would dangle).
std::string firstField(const std::string& text, const std::string& key) {
  const auto json = firstJson(text);
  const auto it = json.find(key);
  return it == json.end() ? std::string("<missing>") : it->second;
}

}  // namespace

// ---- Helper command line ------------------------------------------------------------------------------------

SCREW_TEST(helper_versionAndUsageErrors) {
  HelperEnv env("usage");
  const auto version = env.run({"version"});
  CHECK_EQ(version.code, kExitOk);
  CHECK(version.out.find("root helper") != std::string::npos);

  for (const std::vector<std::string>& bad :
       {std::vector<std::string>{}, {"frobnicate"}, {"edit"}, {"edit", "/a", "/b"}, {"chmod", "755"},
        {"chmod", "rwx", "/a"}, {"chmod", "99999", "/a"}, {"chown", "root"}, {"chown", ":", "/a"},
        {"restore"}, {"edit", "--bogus", "/a"}, {"show-audit", "0"}, {"show-audit", "abc"},
        {"show-audit", "99999"}, {"list-backups", "/a", "/b"}}) {
    const auto r = env.run(bad);
    CHECK_EQ(r.code, kExitUsage);
    CHECK(firstJson(r.out).count("status") == 1);
    CHECK_EQ(firstField(r.out, "status"), std::string("error"));
  }
  CHECK(fs::is_empty(env.work));  // nothing was touched
}

SCREW_TEST(helper_editReadsStdinCreatesBackupAndReportsJson) {
  HelperEnv env("edit");
  const fs::path file = env.work / "app.conf";
  write(file, "a=1\n");

  const auto r = env.run({"edit", file.string()}, std::string("b=2\n\0binary", 11));
  CHECK_EQ(r.code, kExitOk);
  const auto json = firstJson(r.out);
  CHECK_EQ(json.at("status"), std::string("ok"));
  CHECK(json.count("backup_id") == 1);
  CHECK(read(file) == std::string("b=2\n\0binary", 11));  // NUL bytes survive the stdin path
  core::BackupStore store(env.config.backupDir);
  core::BackupRecord rec;
  CHECK(store.find(json.at("backup_id"), rec).isOk());
  CHECK_EQ(rec.sha256, core::sha256Hex("a=1\n"));
}

SCREW_TEST(helper_exitCodesDistinguishDeniedFromFailed) {
  HelperEnv env("exit");
  // Denied by policy.
  CHECK_EQ(env.run({"edit", "relative.txt"}, "x").code, kExitDenied);
  CHECK_EQ(env.run({"edit", "--confirm-critical", "relative.txt"}, "x").code, kExitDenied);  // confirm never unlocks this
  CHECK_EQ(env.run({"edit", (env.dir / "state" / "audit" / "audit.jsonl").string()}, "forged").code, kExitDenied);
  const auto needsConfirm = env.run({"edit", (env.critical / "f").string()}, "x");
  CHECK_EQ(needsConfirm.code, kExitDenied);
  CHECK_EQ(firstField(needsConfirm.out, "status"), std::string("denied"));
  CHECK(!fs::exists(env.critical / "f"));
  // With the flag it goes through.
  CHECK_EQ(env.run({"edit", "--confirm-critical", (env.critical / "f").string()}, "x").code, kExitOk);
  CHECK_EQ(read(env.critical / "f"), std::string("x"));
  // Fails (parent missing) -> failed, not denied.
  const auto failed = env.run({"edit", (env.work / "nodir" / "f").string()}, "x");
  CHECK_EQ(failed.code, kExitFailed);
  CHECK_EQ(firstField(failed.out, "status"), std::string("error"));
}

SCREW_TEST(helper_chmodAndChownAcceptNamesAndNumbers) {
  HelperEnv env("chmod");
  const fs::path file = env.work / "f";
  write(file, "x");
  CHECK(::chmod(file.c_str(), 0644) == 0);

  CHECK_EQ(env.run({"chmod", "600", file.string()}).code, kExitOk);
  CHECK_EQ(modeOf(file), 0600U);
  CHECK_EQ(env.run({"chmod", "0755", file.string()}).code, kExitOk);
  CHECK_EQ(modeOf(file), 0755U);
  CHECK_EQ(env.run({"chmod", "4755", file.string()}).code, kExitDenied);  // setuid needs confirmation
  CHECK_EQ(modeOf(file), 0755U);

  CHECK_EQ(env.run({"chown", "1234:5678", file.string()}).code, kExitOk);
  struct stat st {};
  CHECK(::stat(file.c_str(), &st) == 0);
  CHECK_EQ(st.st_uid, 1234U);
  CHECK_EQ(st.st_gid, 5678U);
  CHECK_EQ(env.run({"chown", ":9", file.string()}).code, kExitOk);  // group only
  CHECK(::stat(file.c_str(), &st) == 0);
  CHECK_EQ(st.st_uid, 1234U);
  CHECK_EQ(st.st_gid, 9U);
  CHECK_EQ(env.run({"chown", "root:root", file.string()}).code, kExitOk);  // by name
  CHECK(::stat(file.c_str(), &st) == 0);
  CHECK_EQ(st.st_uid, 0U);
  CHECK_EQ(st.st_gid, 0U);

  const auto unknown = env.run({"chown", "no-such-user-screw", file.string()});
  CHECK_EQ(unknown.code, kExitFailed);
  CHECK(firstField(unknown.out, "message").find("unknown user") != std::string::npos);
  CHECK_EQ(env.run({"chown", ":no-such-group-screw", file.string()}).code, kExitFailed);
}

SCREW_TEST(helper_auditsTheRealRequestingUser) {
  HelperEnv env("identity");
  CHECK_EQ(env.run({"edit", (env.work / "f").string()}, "x").code, kExitOk);
  core::AuditLog audit(env.config.auditLog);
  std::vector<core::AuditEntry> entries;
  CHECK(audit.readAll(entries).isOk());
  CHECK(!entries.empty());
  const auto user = core::lookupUser(4321u);
  for (const auto& e : entries) {
    CHECK_EQ(e.uid, 4321U);  // the requesting user, not root
    CHECK_EQ(e.user, user ? user->name : std::string("uid:4321"));
  }
}

SCREW_TEST(helper_refusesToRunWithoutRoot) {
  HelperEnv env("noroot");
  write(env.work / "f", "x");
  const int pid = ::fork();
  if (pid == 0) {
    ::chmod(env.dir.c_str(), 0777);
    if (::setgid(65534) != 0 || ::setuid(65534) != 0) _exit(100);
    const auto r = env.run({"chmod", "777", (env.work / "f").string()});
    _exit(r.code == kExitNotRoot ? 0 : 1);
  }
  int status = 0;
  ::waitpid(pid, &status, 0);
  CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  CHECK(!fs::exists(env.dir / "state"));  // not even the state directories were created
}

SCREW_TEST(helper_listBackupsAndShowAudit) {
  HelperEnv env("list");
  const fs::path file = env.work / "f";
  write(file, "v1");
  CHECK_EQ(env.run({"edit", file.string()}, "v2").code, kExitOk);
  CHECK_EQ(env.run({"edit", file.string()}, "v3").code, kExitOk);

  const auto all = env.run({"list-backups"});
  CHECK_EQ(all.code, kExitOk);
  std::size_t lines = 0;
  for (const char c : all.out) lines += c == '\n' ? 1 : 0;
  CHECK_EQ(lines, static_cast<std::size_t>(2));
  CHECK_EQ(env.run({"list-backups", (env.work / "other").string()}).out, std::string());

  const auto audit = env.run({"show-audit", "3"});
  CHECK_EQ(audit.code, kExitOk);
  std::size_t auditLines = 0;
  for (const char c : audit.out) auditLines += c == '\n' ? 1 : 0;
  CHECK_EQ(auditLines, static_cast<std::size_t>(3));  // limited to the last three of four entries
}

// ---- RootClient ---------------------------------------------------------------------------------------------

SCREW_TEST(client_buildsPkexecCommandLinesWithoutShellInterpretation) {
  std::vector<std::vector<std::string>> seen;
  std::vector<std::string> seenInput;
  RootClient client("/usr/libexec/screw/screw-root-helper",
                    [&](const std::vector<std::string>& argv, std::chrono::milliseconds, std::string_view input) {
                      seen.push_back(argv);
                      seenInput.emplace_back(input);
                      core::CommandResult r;
                      r.started = true;
                      r.exitCode = 0;
                      r.stdoutText = "{\"status\":\"ok\",\"message\":\"done\"}\n";
                      return r;
                    });

  const std::string nasty = "/tmp/a b; rm -rf $(x) `y`";
  CHECK(client.editFile(nasty, "content", true).ok);
  CHECK(client.changeMode("/etc/hosts", 0755).ok);
  CHECK(client.changeMode("/usr/bin/x", 04755, true).ok);
  CHECK(client.changeOwner("/f", 1000, 100).ok);
  CHECK(client.changeOwner("/f", std::nullopt, 50).ok);
  CHECK(client.changeOwner("/f", 7, std::nullopt).ok);
  CHECK(client.restoreBackup("20260101T000000Z-deadbeef").ok);

  CHECK_EQ(seen.size(), static_cast<std::size_t>(7));
  if (seen.size() != 7) return;
  const std::vector<std::string> prefix{"pkexec", "/usr/libexec/screw/screw-root-helper"};
  for (const auto& argv : seen) CHECK(std::vector<std::string>(argv.begin(), argv.begin() + 2) == prefix);

  CHECK(seen[0] == (std::vector<std::string>{"pkexec", "/usr/libexec/screw/screw-root-helper", "edit",
                                             "--confirm-critical", nasty}));  // one argv element, never a shell string
  CHECK_EQ(seenInput[0], std::string("content"));
  CHECK_EQ(seen[1][3], std::string("755"));
  CHECK_EQ(seen[2][3], std::string("--confirm-critical"));
  CHECK_EQ(seen[2][4], std::string("4755"));
  CHECK_EQ(seen[3][3], std::string("1000:100"));
  CHECK_EQ(seen[4][3], std::string(":50"));
  CHECK_EQ(seen[5][3], std::string("7"));
  CHECK_EQ(seen[6][2], std::string("restore"));
  CHECK(!client.changeOwner("/f", std::nullopt, std::nullopt).ok);  // rejected without running anything
  CHECK_EQ(seen.size(), static_cast<std::size_t>(7));

  RootClient direct("/h", nullptr, /*elevate=*/false);
  CHECK(direct.buildArgv({"edit", "/x"}) == (std::vector<std::string>{"/h", "edit", "/x"}));
}

SCREW_TEST(client_mapsPkexecAndRunnerFailuresToDistinctResults) {
  const auto clientReturning = [](core::CommandResult result) {
    return RootClient("/h", [result](const std::vector<std::string>&, std::chrono::milliseconds, std::string_view) {
      return result;
    });
  };
  core::CommandResult r;
  r.started = true;

  r.exitCode = 126;
  auto dismissed = clientReturning(r).editFile("/f", "x");
  CHECK(!dismissed.ok && dismissed.cancelled && !dismissed.denied);

  r.exitCode = 127;
  CHECK(clientReturning(r).changeMode("/f", 0600).cancelled);

  core::CommandResult missing;
  missing.startError = "cannot run 'pkexec': No such file or directory";
  auto notStarted = clientReturning(missing).editFile("/f", "x");
  CHECK(!notStarted.ok && !notStarted.cancelled);
  CHECK(notStarted.message.find("pkexec") != std::string::npos);

  core::CommandResult timeout;
  timeout.started = true;
  timeout.timedOut = true;
  CHECK(clientReturning(timeout).editFile("/f", "x").message.find("timed out") != std::string::npos);

  core::CommandResult garbage;
  garbage.started = true;
  garbage.exitCode = 5;
  garbage.stdoutText = "not json at all\n";
  garbage.stderrText = "segfault-ish noise\n";
  const auto bad = clientReturning(garbage).editFile("/f", "x");
  CHECK(!bad.ok);
  CHECK(bad.message.find("segfault-ish noise") != std::string::npos);

  core::CommandResult lying;  // status "ok" but a failing exit code must not count as success
  lying.started = true;
  lying.exitCode = 1;
  lying.stdoutText = "{\"status\":\"ok\",\"message\":\"x\"}\n";
  CHECK(!clientReturning(lying).editFile("/f", "x").ok);

  core::CommandResult denied;
  denied.started = true;
  denied.exitCode = 3;
  denied.stdoutText = "{\"status\":\"denied\",\"message\":\"nope\"}\n";
  const auto d = clientReturning(denied).editFile("/f", "x");
  CHECK(d.denied && !d.ok && !d.cancelled);
  CHECK_EQ(d.message, std::string("nope"));
}

SCREW_TEST(client_endToEndAgainstHelperLogic) {
  HelperEnv env("e2e");
  RootClient client = env.client();
  const fs::path file = env.work / "service.conf";
  write(file, "port=80\n");
  CHECK(::chmod(file.c_str(), 0640) == 0);

  // Edit: content travels over stdin, a backup id comes back.
  const ClientResult edited = client.editFile(file.string(), "port=8080\n");
  CHECK(edited.ok);
  CHECK(!edited.backupId.empty());
  CHECK_EQ(read(file), std::string("port=8080\n"));
  CHECK_EQ(modeOf(file), 0640U);

  // Backups listing round-trips through JSON.
  std::vector<core::BackupRecord> backups;
  CHECK(client.listBackups(backups).isOk());
  CHECK_EQ(backups.size(), static_cast<std::size_t>(1));
  if (backups.size() == 1) {
    CHECK_EQ(backups[0].id, edited.backupId);
    CHECK_EQ(backups[0].originalPath, file.string());
    CHECK_EQ(backups[0].mode, 0640U);
    CHECK_EQ(backups[0].sha256, core::sha256Hex("port=80\n"));
  }
  std::vector<core::BackupRecord> none;
  CHECK(client.listBackups(none, (env.work / "other").string()).isOk());
  CHECK(none.empty());

  // Mode and owner.
  CHECK(client.changeMode(file.string(), 0600).ok);
  CHECK_EQ(modeOf(file), 0600U);
  CHECK(client.changeOwner(file.string(), 1500, 1600).ok);
  struct stat st {};
  CHECK(::stat(file.c_str(), &st) == 0);
  CHECK_EQ(st.st_uid, 1500U);

  // Denied results arrive as "denied", not as errors.
  const ClientResult denied = client.editFile((env.critical / "x").string(), "x");
  CHECK(denied.denied && !denied.ok);
  CHECK(!fs::exists(env.critical / "x"));
  const ClientResult confirmed = client.editFile((env.critical / "x").string(), "x", /*confirmCritical=*/true);
  CHECK(confirmed.ok);

  // Restore the original content, then verify through the audit trail the client can read.
  const ClientResult restored = client.restoreBackup(edited.backupId);
  CHECK(restored.ok);
  CHECK_EQ(read(file), std::string("port=80\n"));

  std::vector<core::AuditEntry> audit;
  CHECK(client.recentAudit(audit, 100).isOk());
  CHECK(!audit.empty());
  bool sawEdit = false, sawRestore = false, sawDenied = false;
  for (const auto& e : audit) {
    CHECK_EQ(e.uid, 4321U);
    sawEdit = sawEdit || (e.action == "edit-file" && e.result == "ok" && e.target == file.string());
    sawRestore = sawRestore || (e.action == "restore" && e.result == "ok");
    sawDenied = sawDenied || e.result == "denied";
  }
  CHECK(sawEdit && sawRestore && sawDenied);
}
