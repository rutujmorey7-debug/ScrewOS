#include <sys/types.h>
#include <unistd.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <thread>

#include "screw/core/process_monitor.h"
#include "screw/core/resource_monitor.h"
#include "test_framework.h"

using namespace screw::core;
namespace fs = std::filesystem;

namespace {

fs::path makeTempDir(const std::string& tag) {
  const auto dir = fs::temp_directory_path() / ("screw-test-" + tag + "-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}

void writeFile(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out << text;
}

/// Builds a /proc/<pid>/stat line. Field numbers follow proc(5).
std::string statLine(int pid, const std::string& comm, char state, int ppid, unsigned long utime,
                     unsigned long stime, long threads, unsigned long start, long rssPages) {
  return std::to_string(pid) + " (" + comm + ") " + state + " " + std::to_string(ppid) +
         " 1 1 0 -1 4194304 100 0 0 0 " + std::to_string(utime) + " " + std::to_string(stime) +
         " 0 0 20 0 " + std::to_string(threads) + " 0 " + std::to_string(start) + " 1000000 " +
         std::to_string(rssPages) + " 18446744073709551615 1 1 0 0 0 0 0 0 0 0 0 0 17 0 0 0 0 0 0\n";
}

}  // namespace

// ---- Process monitor: parsing ------------------------------------------------------------

SCREW_TEST(parseProcStat_readsFieldsPerProcFiveManPage) {
  const auto info = parseProcStat(statLine(123, "bash", 'S', 1, 50, 25, 3, 9999, 256), 4096);
  CHECK(info.has_value());
  if (!info) return;
  CHECK_EQ(info->pid, 123);
  CHECK_EQ(info->name, std::string("bash"));
  CHECK_EQ(info->state, 'S');
  CHECK_EQ(info->ppid, 1);
  CHECK_EQ(info->utimeTicks, 50ULL);
  CHECK_EQ(info->stimeTicks, 25ULL);
  CHECK_EQ(info->threads, 3L);
  CHECK_EQ(info->startTimeTicks, 9999ULL);
  CHECK_EQ(info->rssKiB, static_cast<std::uint64_t>(1024));  // 256 pages * 4 KiB
}

SCREW_TEST(parseProcStat_handlesNamesWithSpacesAndParentheses) {
  const auto info = parseProcStat(statLine(7, "my (weird) proc", 'R', 2, 1, 2, 1, 10, 1), 4096);
  CHECK(info.has_value());
  if (info) {
    CHECK_EQ(info->name, std::string("my (weird) proc"));
    CHECK_EQ(info->state, 'R');
    CHECK_EQ(info->ppid, 2);
  }
}

SCREW_TEST(parseProcStat_rejectsMalformedInput) {
  CHECK(!parseProcStat("", 4096).has_value());
  CHECK(!parseProcStat("not a stat line", 4096).has_value());
  CHECK(!parseProcStat("12 (short) S 1 2 3\n", 4096).has_value());
  CHECK(!parseProcStat("abc (x) S 1 1 1 0 -1 0 0 0 0 0 1 1 0 0 20 0 1 0 5 0 1\n", 4096).has_value());
  CHECK(!parseProcStat(statLine(1, "x", 'S', 0, 0, 0, 1, 1, 1), 0).has_value());  // bad page size
}

SCREW_TEST(cpuPercentFromTicks_scalesByElapsedTimeAndTickRate) {
  CHECK(std::fabs(cpuPercentFromTicks(100, 1.0, 100) - 100.0) < 1e-9);
  CHECK(std::fabs(cpuPercentFromTicks(50, 2.0, 100) - 25.0) < 1e-9);
  CHECK(std::fabs(cpuPercentFromTicks(200, 1.0, 100) - 200.0) < 1e-9);  // two busy cores
  CHECK(cpuPercentFromTicks(10, 0.0, 100) == 0.0);
  CHECK(cpuPercentFromTicks(10, 1.0, 0) == 0.0);
}

// ---- Process monitor: fixture /proc tree ---------------------------------------------------

SCREW_TEST(processMonitor_fixtureTree_tracksCpuBetweenSamples) {
  const fs::path root = makeTempDir("proc");
  writeFile(root / "100" / "stat", statLine(100, "worker", 'S', 1, 1000, 500, 2, 5000, 100));
  writeFile(root / "100" / "cmdline", std::string("worker\0--flag\0value x\0", 22));
  writeFile(root / "200" / "stat", statLine(200, "kthread", 'S', 2, 0, 0, 1, 6000, 0));
  writeFile(root / "200" / "cmdline", "");  // kernel threads have no cmdline
  writeFile(root / "300" / "stat", "garbage that cannot be parsed\n");
  writeFile(root / "stat", "cpu 1 2 3 4\n");  // non-numeric entries must be ignored
  fs::create_directories(root / "self");

  ProcessMonitor monitor(root.string());
  auto first = monitor.sample();
  CHECK_EQ(first.size(), static_cast<std::size_t>(2));  // 300 is unparsable, others ignored
  if (first.size() == 2) {
    CHECK_EQ(first[0].pid, 100);
    CHECK_EQ(first[0].name, std::string("worker"));
    CHECK_EQ(first[0].cmdline, std::string("worker --flag value x"));
    CHECK_EQ(first[0].uid, static_cast<unsigned>(::geteuid()));  // owner of the fixture directory
    CHECK(!first[0].cpuPercent.has_value());                     // no baseline yet
    CHECK_EQ(first[1].pid, 200);
    CHECK(first[1].cmdline.empty());
  }

  // pid 100 burns 100 more ticks; pid 200 is gone; pid 400 appears.
  writeFile(root / "100" / "stat", statLine(100, "worker", 'R', 1, 1060, 540, 2, 5000, 100));
  fs::remove_all(root / "200");
  writeFile(root / "400" / "stat", statLine(400, "newcomer", 'S', 1, 5, 5, 1, 7000, 10));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));

  auto second = monitor.sample();
  CHECK_EQ(second.size(), static_cast<std::size_t>(2));
  if (second.size() == 2) {
    CHECK_EQ(second[0].pid, 100);
    CHECK(second[0].cpuPercent.has_value() && *second[0].cpuPercent > 0.0);
    CHECK_EQ(second[1].pid, 400);
    CHECK(!second[1].cpuPercent.has_value());  // first time seen
  }

  // Same pid but a different start time is a different process: no CPU delta.
  writeFile(root / "100" / "stat", statLine(100, "reused", 'S', 1, 5, 5, 1, 8000, 10));
  auto third = monitor.sample();
  for (const ProcessInfo& p : third) {
    if (p.pid == 100) CHECK(!p.cpuPercent.has_value());
  }
  fs::remove_all(root);
}

SCREW_TEST(processMonitor_missingRootYieldsEmptyList) {
  ProcessMonitor monitor("/nonexistent-screw-proc-root");
  CHECK(monitor.sample().empty());
}

// ---- Process monitor: the real system ------------------------------------------------------

SCREW_TEST(processMonitor_realProc_findsThisProcess) {
  ProcessMonitor monitor;
  const auto processes = monitor.sample();
  CHECK(!processes.empty());
  const ProcessInfo* self = nullptr;
  for (const ProcessInfo& p : processes) {
    if (p.pid == static_cast<int>(::getpid())) self = &p;
  }
  CHECK(self != nullptr);
  if (!self) return;
  CHECK_EQ(self->ppid, static_cast<int>(::getppid()));
  CHECK_EQ(self->uid, static_cast<unsigned>(::geteuid()));
  CHECK(self->rssKiB > 0);
  CHECK(self->threads >= 1);
  CHECK(!self->name.empty());
  CHECK(self->cmdline.find("test_monitors") != std::string::npos);
}

SCREW_TEST(processMonitor_realProc_measuresABusyLoop) {
  ProcessMonitor monitor;
  (void)monitor.sample();  // baseline

  const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(300);
  volatile unsigned long sink = 0;
  while (std::chrono::steady_clock::now() < until) sink = sink + 1;

  double measured = -1.0;
  for (const ProcessInfo& p : monitor.sample()) {
    if (p.pid == static_cast<int>(::getpid()) && p.cpuPercent) measured = *p.cpuPercent;
  }
  CHECK(measured > 30.0);  // a single-threaded busy loop uses close to 100 %
}

// ---- Resource monitor -------------------------------------------------------------------------

SCREW_TEST(parseCpuTimes_readsAggregateLineOnly) {
  const auto t = parseCpuTimes(
      "cpu  100 5 50 800 50 1 2 3 0 0\n"
      "cpu0 50 2 25 400 25 0 1 1 0 0\n"
      "intr 12345\n");
  CHECK(t.has_value());
  if (!t) return;
  CHECK_EQ(t->user, 100ULL);
  CHECK_EQ(t->nice, 5ULL);
  CHECK_EQ(t->system, 50ULL);
  CHECK_EQ(t->idle, 800ULL);
  CHECK_EQ(t->iowait, 50ULL);
  CHECK_EQ(t->steal, 3ULL);
  CHECK_EQ(t->total(), 1011ULL);
}

SCREW_TEST(parseCpuTimes_acceptsOldKernelsAndRejectsGarbage) {
  const auto old = parseCpuTimes("cpu 1 2 3 4\n");
  CHECK(old.has_value());
  if (old) CHECK_EQ(old->iowait, 0ULL);
  CHECK(!parseCpuTimes("cpu 1 2\n").has_value());
  CHECK(!parseCpuTimes("cpu a b c d\n").has_value());
  CHECK(!parseCpuTimes("cpu0 1 2 3 4\n").has_value());  // per-core line is not the aggregate
  CHECK(!parseCpuTimes("").has_value());
}

SCREW_TEST(cpuUsagePercent_computesBusyShareAndRejectsBadDeltas) {
  CpuTimes prev;
  prev.user = 100; prev.system = 50; prev.idle = 800; prev.iowait = 50;  // total 1000
  CpuTimes cur;
  cur.user = 200; cur.system = 100; cur.idle = 850; cur.iowait = 50;     // total 1200
  const auto pct = cpuUsagePercent(prev, cur);
  CHECK(pct.has_value());
  if (pct) CHECK(std::fabs(*pct - 75.0) < 1e-9);  // (200 - 50 idle) / 200

  CHECK(!cpuUsagePercent(cur, cur).has_value());   // no time passed
  CHECK(!cpuUsagePercent(cur, prev).has_value());  // counters went backwards
}

SCREW_TEST(parseLoadAvg_readsThreeAverages) {
  const auto load = parseLoadAvg("0.52 0.58 1.25 1/467 12345\n");
  CHECK(load.has_value());
  if (load) {
    CHECK(load->one == 0.52);
    CHECK(load->five == 0.58);
    CHECK(load->fifteen == 1.25);
  }
  CHECK(!parseLoadAvg("").has_value());
  CHECK(!parseLoadAvg("0.1 x 0.3\n").has_value());
}

SCREW_TEST(resourceMonitor_fixtureTree_needsBaselineThenReportsUsage) {
  const fs::path root = makeTempDir("res");
  writeFile(root / "stat", "cpu  100 0 50 800 50 0 0 0 0 0\n");
  writeFile(root / "loadavg", "1.00 2.00 3.00 1/100 5\n");
  writeFile(root / "meminfo", "MemTotal: 8000 kB\nMemAvailable: 2000 kB\n");

  ResourceMonitor monitor(root.string());
  const ResourceSample first = monitor.sample();
  CHECK(!first.cpuPercent.has_value());
  CHECK(first.load.has_value() && first.load->five == 2.0);
  CHECK(first.memory.has_value() && first.memory->totalKiB == 8000U);

  writeFile(root / "stat", "cpu  200 0 100 850 50 0 0 0 0 0\n");
  const ResourceSample second = monitor.sample();
  CHECK(second.cpuPercent.has_value());
  if (second.cpuPercent) CHECK(std::fabs(*second.cpuPercent - 75.0) < 1e-9);
  fs::remove_all(root);
}

SCREW_TEST(resourceMonitor_realProc_reportsPlausibleValues) {
  ResourceMonitor monitor;
  const ResourceSample first = monitor.sample();
  CHECK(!first.cpuPercent.has_value());
  CHECK(first.memory.has_value() && first.memory->totalKiB > 0);
  CHECK(first.load.has_value());

  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  const ResourceSample second = monitor.sample();
  // Idle ticks may not have advanced on a very quiet VM; if reported it must be a percentage.
  if (second.cpuPercent) CHECK(*second.cpuPercent >= 0.0 && *second.cpuPercent <= 100.0);
}
