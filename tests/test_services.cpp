#include <chrono>

#include "screw/core/process_runner.h"
#include "screw/core/service_manager.h"
#include "test_framework.h"

using namespace screw::core;
using std::chrono::milliseconds;

namespace {

// Output copied from the format of `systemctl list-units --type=service --all --no-legend --plain`.
// The failed unit carries systemd's bullet marker.
const char* kListOutput =
    "ssh.service                 loaded    active   running OpenBSD Secure Shell server\n"
    "cron.service                loaded    active   running Regular background program processing daemon\n"
    "\xE2\x97\x8F broken.service             loaded    failed   failed  A service that failed\n"
    "ghost.service               not-found inactive dead    ghost.service\n"
    "systemd-journald.socket     loaded    active   running not a service row\n"
    "short.service loaded\n"
    "\n";

const char* kShowOutput =
    "Id=ssh.service\n"
    "Description=OpenBSD Secure Shell server\n"
    "LoadState=loaded\n"
    "ActiveState=active\n"
    "SubState=running\n"
    "UnitFileState=enabled\n"
    "MainPID=812\n";

struct FakeRunner {
  std::vector<std::vector<std::string>> calls;
  CommandResult result;

  ServiceManager::CommandRunner fn() {
    return [this](const std::vector<std::string>& argv, milliseconds) {
      calls.push_back(argv);
      return result;
    };
  }
};

CommandResult ok(const std::string& out) {
  CommandResult r;
  r.started = true;
  r.exitCode = 0;
  r.stdoutText = out;
  return r;
}

CommandResult failed(int code, const std::string& err) {
  CommandResult r;
  r.started = true;
  r.exitCode = code;
  r.stderrText = err;
  return r;
}

}  // namespace

// ---- Parsers ---------------------------------------------------------------------------------

SCREW_TEST(parseListUnits_readsServiceRowsOnly) {
  const auto units = parseListUnits(kListOutput);
  CHECK_EQ(units.size(), static_cast<std::size_t>(4));
  if (units.size() != 4) return;
  CHECK_EQ(units[0].name, std::string("ssh.service"));
  CHECK_EQ(units[0].activeState, std::string("active"));
  CHECK_EQ(units[0].subState, std::string("running"));
  CHECK_EQ(units[0].description, std::string("OpenBSD Secure Shell server"));
  CHECK_EQ(units[1].description, std::string("Regular background program processing daemon"));
  CHECK_EQ(units[2].name, std::string("broken.service"));  // bullet marker stripped
  CHECK_EQ(units[2].activeState, std::string("failed"));
  CHECK_EQ(units[3].loadState, std::string("not-found"));
  CHECK(parseListUnits("").empty());
}

SCREW_TEST(parseShowOutput_splitsOnFirstEquals) {
  const auto v = parseShowOutput("A=1\nB=x=y\nnoequals\n=novalue\nC=\n");
  CHECK_EQ(v.at("A"), std::string("1"));
  CHECK_EQ(v.at("B"), std::string("x=y"));
  CHECK_EQ(v.at("C"), std::string(""));
  CHECK_EQ(v.size(), static_cast<std::size_t>(3));
}

SCREW_TEST(normalizeServiceName_appendsSuffixAndBlocksInjection) {
  CHECK(normalizeServiceName("ssh") == std::string("ssh.service"));
  CHECK(normalizeServiceName("ssh.service") == std::string("ssh.service"));
  CHECK(normalizeServiceName("getty@tty1") == std::string("getty@tty1.service"));
  CHECK(normalizeServiceName("systemd-resolved") == std::string("systemd-resolved.service"));
  CHECK(!normalizeServiceName("").has_value());
  CHECK(!normalizeServiceName("--now").has_value());       // option injection
  CHECK(!normalizeServiceName("-h").has_value());
  CHECK(!normalizeServiceName("a b").has_value());
  CHECK(!normalizeServiceName("a;reboot").has_value());
  CHECK(!normalizeServiceName("a/b").has_value());
  CHECK(!normalizeServiceName("$(id)").has_value());
  CHECK(!normalizeServiceName("a..b").has_value());
  CHECK(!normalizeServiceName(".hidden").has_value());
  CHECK(!normalizeServiceName(std::string(300, 'a')).has_value());
}

// ---- ServiceManager with an injected command runner ------------------------------------------------

SCREW_TEST(serviceManager_listServices_parsesRunnerOutput) {
  FakeRunner fake;
  fake.result = ok(kListOutput);
  ServiceManager mgr(nullptr, fake.fn(), [] { return true; });
  std::vector<ServiceUnit> units;
  CHECK(mgr.listServices(units).isOk());
  CHECK_EQ(units.size(), static_cast<std::size_t>(4));
  CHECK_EQ(fake.calls.size(), static_cast<std::size_t>(1));
  CHECK_EQ(fake.calls[0][0], std::string("systemctl"));
  bool hasNoPager = false;
  for (const auto& a : fake.calls[0]) hasNoPager = hasNoPager || a == "--no-pager";
  CHECK(hasNoPager);
}

SCREW_TEST(serviceManager_status_parsesAndHandlesMissingUnit) {
  FakeRunner fake;
  fake.result = ok(kShowOutput);
  ServiceManager mgr(nullptr, fake.fn(), [] { return true; });

  ServiceStatus s;
  CHECK(mgr.status("ssh", s).isOk());
  CHECK_EQ(s.name, std::string("ssh.service"));
  CHECK(s.isActive());
  CHECK_EQ(s.unitFileState, std::string("enabled"));
  CHECK(s.mainPid.has_value() && *s.mainPid == 812);
  // The unit name must come after "--" so it can never be read as an option.
  const auto& argv = fake.calls[0];
  CHECK_EQ(argv[argv.size() - 2], std::string("--"));
  CHECK_EQ(argv.back(), std::string("ssh.service"));

  fake.result = ok("LoadState=not-found\nActiveState=inactive\nSubState=dead\nMainPID=0\n");
  const Status missing = mgr.status("ghost", s);
  CHECK(!missing.isOk());
  CHECK(missing.message().find("not found") != std::string::npos);

  fake.result = ok("MainPID=0\nLoadState=loaded\nActiveState=inactive\nSubState=dead\n");
  CHECK(mgr.status("idle", s).isOk());
  CHECK(!s.mainPid.has_value());  // pid 0 means "no process", not a real pid

  fake.result = ok("garbage\n");
  CHECK(!mgr.status("weird", s).isOk());
}

SCREW_TEST(serviceManager_controlOperations_runPublishAndReportFailures) {
  FakeRunner fake;
  fake.result = ok("");
  EventBus bus;
  std::vector<Event> events;
  bus.subscribe("service.*", [&](const Event& e) { events.push_back(e); });
  ServiceManager mgr(&bus, fake.fn(), [] { return true; });

  CHECK(mgr.start("cron").isOk());
  CHECK(mgr.stop("cron").isOk());
  CHECK(mgr.restart("cron.service").isOk());
  CHECK_EQ(events.size(), static_cast<std::size_t>(3));
  if (events.size() == 3) {
    CHECK_EQ(events[0].topic, std::string("service.started"));
    CHECK_EQ(events[1].topic, std::string("service.stopped"));
    CHECK_EQ(events[2].topic, std::string("service.restarted"));
    CHECK_EQ(events[0].data.at("unit"), std::string("cron.service"));
  }

  events.clear();
  fake.result = failed(1, "Failed to start cron.service: Access denied\n");
  const Status denied = mgr.start("cron");
  CHECK(!denied.isOk());
  CHECK(denied.message().find("Access denied") != std::string::npos);
  CHECK(events.empty());  // no event for a failed operation

  fake.calls.clear();
  CHECK(!mgr.start("--now").isOk());
  CHECK(!mgr.stop("x;y").isOk());
  CHECK(fake.calls.empty());  // invalid names never reach systemctl
}

SCREW_TEST(serviceManager_reportsMissingSystemdAndCommandFailures) {
  FakeRunner fake;
  fake.result = ok("");
  ServiceManager noSystemd(nullptr, fake.fn(), [] { return false; });
  std::vector<ServiceUnit> units;
  CHECK(!noSystemd.listServices(units).isOk());
  CHECK(noSystemd.start("ssh").message().find("systemd is not running") != std::string::npos);
  CHECK(fake.calls.empty());

  CommandResult notStarted;
  notStarted.startError = "cannot run 'systemctl': No such file or directory";
  fake.result = notStarted;
  ServiceManager broken(nullptr, fake.fn(), [] { return true; });
  const Status s = broken.listServices(units);
  CHECK(!s.isOk());
  CHECK(s.message().find("No such file") != std::string::npos);

  CommandResult timeout;
  timeout.started = true;
  timeout.timedOut = true;
  fake.result = timeout;
  CHECK(broken.listServices(units).message().find("timed out") != std::string::npos);
}

SCREW_TEST(serviceManager_defaultProbe_matchesThisMachine) {
  // On a machine booted without systemd (containers, VMs like this one) the real manager
  // must say so instead of attempting to call systemctl.
  ServiceManager mgr;
  std::vector<ServiceUnit> units;
  const Status s = mgr.listServices(units);
  if (isSystemdBooted()) {
    CHECK(s.isOk() || !s.message().empty());
  } else {
    CHECK(!s.isOk());
    CHECK(s.message().find("systemd is not running") != std::string::npos);
  }
}

// ---- Process runner (real commands) ---------------------------------------------------------------

SCREW_TEST(runCommand_capturesStdoutStderrAndExitCode) {
  const CommandResult ok = runCommand({"sh", "-c", "echo out; echo err 1>&2; exit 3"});
  CHECK(ok.started);
  CHECK_EQ(ok.exitCode, 3);
  CHECK_EQ(ok.stdoutText, std::string("out\n"));
  CHECK_EQ(ok.stderrText, std::string("err\n"));
  CHECK(!ok.succeeded());
  CHECK(runCommand({"true"}).succeeded());
}

SCREW_TEST(runCommand_passesArgumentsWithoutShellInterpretation) {
  const CommandResult r = runCommand({"printf", "%s", "a b; $(id) `x` *"});
  CHECK(r.succeeded());
  CHECK_EQ(r.stdoutText, std::string("a b; $(id) `x` *"));
}

SCREW_TEST(runCommand_reportsMissingProgramAndEmptyCommand) {
  const CommandResult missing = runCommand({"screw-no-such-program"});
  CHECK(!missing.started);
  CHECK(!missing.startError.empty());
  CHECK(!runCommand({}).started);
  CHECK(!runCommand({""}).started);
}

SCREW_TEST(runCommand_killsOnTimeout) {
  const auto t0 = std::chrono::steady_clock::now();
  const CommandResult r = runCommand({"sleep", "30"}, milliseconds(200));
  const auto elapsed = std::chrono::steady_clock::now() - t0;
  CHECK(r.started);
  CHECK(r.timedOut);
  CHECK(!r.succeeded());
  CHECK(elapsed < std::chrono::seconds(5));
}

SCREW_TEST(runCommand_usesCLocaleAndNullStdin) {
  const CommandResult r = runCommand({"sh", "-c", "printf '%s' \"$LC_ALL\"; cat | wc -c"});
  CHECK(r.succeeded());
  CHECK_EQ(r.stdoutText.substr(0, 1), std::string("C"));
  CHECK(r.stdoutText.find('0') != std::string::npos);  // cat read EOF immediately from /dev/null
}

SCREW_TEST(runCommand_truncatesHugeOutputWithoutHanging) {
  const CommandResult r = runCommand({"sh", "-c", "head -c 3000000 /dev/zero"}, std::chrono::seconds(20));
  CHECK(r.succeeded());
  CHECK(r.outputTruncated);
  CHECK_EQ(r.stdoutText.size(), static_cast<std::size_t>(1U << 20));
}

SCREW_TEST(runCommand_deliversInputToStdinIncludingLargeAndBinaryData) {
  const CommandResult small = runCommand({"cat"}, std::chrono::seconds(10), "hello stdin\n");
  CHECK(small.succeeded());
  CHECK_EQ(small.stdoutText, std::string("hello stdin\n"));

  // Larger than a socket buffer and the output cap's chunking: forces several partial sends.
  std::string big(900 * 1024, '\0');
  for (std::size_t i = 0; i < big.size(); ++i) big[i] = static_cast<char>(i * 131 + 7);  // binary, has NULs
  const CommandResult large = runCommand({"cat"}, std::chrono::seconds(20), big);
  CHECK(large.succeeded());
  CHECK(large.stdoutText == big);
}

SCREW_TEST(runCommand_childThatIgnoresInputDoesNotHangOrCrashTheCaller) {
  const std::string big(4 * 1024 * 1024, 'x');
  const auto t0 = std::chrono::steady_clock::now();
  const CommandResult r = runCommand({"true"}, std::chrono::seconds(20), big);  // exits without reading
  CHECK(r.started);
  CHECK(!r.timedOut);
  CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::seconds(10));
  CHECK(runCommand({"true"}).succeeded());  // and we are still alive (no SIGPIPE)
}
