#include "screw/core/palette.h"
#include "screw/core/system_info.h"
#include "test_framework.h"

using namespace screw::core;

namespace {

const char* kOsRelease =
    "PRETTY_NAME=\"Ubuntu 24.04.5 LTS\"\n"
    "NAME=\"Ubuntu\"\n"
    "VERSION_ID=\"24.04\"\n"
    "ID=ubuntu\n"
    "# comment\n"
    "HOME_URL=\"https://www.ubuntu.com/\"\n";

const char* kCpuInfo =
    "processor\t: 0\n"
    "vendor_id\t: GenuineIntel\n"
    "model name\t: Intel(R) Core(TM) i5-10210U CPU @ 1.60GHz\n"
    "cpu MHz\t\t: 2100.000\n"
    "\n"
    "processor\t: 1\n"
    "model name\t: Some Other Model\n";

const char* kMemInfo =
    "MemTotal:        8023000 kB\n"
    "MemFree:         1000000 kB\n"
    "MemAvailable:    4096000 kB\n"
    "SwapTotal:       2097152 kB\n"
    "SwapFree:        2097000 kB\n";

}  // namespace

SCREW_TEST(parseOsRelease_readsFieldsAndStripsQuotes) {
  const auto os = parseOsRelease(kOsRelease);
  CHECK(os.has_value());
  if (!os) return;
  CHECK_EQ(os->prettyName, std::string("Ubuntu 24.04.5 LTS"));
  CHECK_EQ(os->name, std::string("Ubuntu"));
  CHECK_EQ(os->version, std::string("24.04"));
  CHECK_EQ(os->id, std::string("ubuntu"));
}

SCREW_TEST(parseOsRelease_fallsBackToNameAndRejectsEmpty) {
  const auto os = parseOsRelease("NAME='Debian GNU/Linux'\n");
  CHECK(os.has_value());
  if (os) CHECK_EQ(os->prettyName, std::string("Debian GNU/Linux"));
  CHECK(!parseOsRelease("ID=foo\n").has_value());
  CHECK(!parseOsRelease("").has_value());
}

SCREW_TEST(parseCpuModel_returnsFirstModelName) {
  const auto model = parseCpuModel(kCpuInfo);
  CHECK(model.has_value());
  if (model) CHECK_EQ(*model, std::string("Intel(R) Core(TM) i5-10210U CPU @ 1.60GHz"));
  CHECK(!parseCpuModel("processor : 0\nBogoMIPS : 48.00\n").has_value());
}

SCREW_TEST(parseMemInfo_readsKiBValues) {
  const auto mem = parseMemInfo(kMemInfo);
  CHECK(mem.has_value());
  if (!mem) return;
  CHECK_EQ(mem->totalKiB, static_cast<std::uint64_t>(8023000));
  CHECK(mem->availableKiB.has_value() && *mem->availableKiB == 4096000U);
  CHECK(mem->swapTotalKiB.has_value() && *mem->swapTotalKiB == 2097152U);
  CHECK(mem->swapFreeKiB.has_value() && *mem->swapFreeKiB == 2097000U);
}

SCREW_TEST(parseMemInfo_handlesMissingOptionalFieldsAndGarbage) {
  const auto mem = parseMemInfo("MemTotal: 1024 kB\n");
  CHECK(mem.has_value());
  if (mem) CHECK(!mem->availableKiB.has_value());  // not invented when absent
  CHECK(!parseMemInfo("MemFree: 5 kB\n").has_value());
  CHECK(!parseMemInfo("MemTotal: lots kB\n").has_value());
  CHECK(!parseMemInfo("").has_value());
}

SCREW_TEST(parseUptime_readsFirstField) {
  const auto up = parseUptime("12345.67 54321.00\n");
  CHECK(up.has_value());
  if (up) CHECK(*up == 12345.67);
  CHECK(!parseUptime("").has_value());
  CHECK(!parseUptime("abc 1\n").has_value());
  CHECK(!parseUptime("-5 1\n").has_value());
}

SCREW_TEST(formatDuration_usesLargestUnits) {
  CHECK_EQ(formatDuration(0), std::string("0s"));
  CHECK_EQ(formatDuration(59.9), std::string("59s"));
  CHECK_EQ(formatDuration(125), std::string("2m 5s"));
  CHECK_EQ(formatDuration(3661), std::string("1h 1m"));
  CHECK_EQ(formatDuration(90061), std::string("1d 1h 1m"));
  CHECK_EQ(formatDuration(-3), std::string("0s"));
}

SCREW_TEST(formatKiB_picksReadableUnit) {
  CHECK_EQ(formatKiB(512), std::string("512 KiB"));
  CHECK_EQ(formatKiB(2048), std::string("2.0 MiB"));
  CHECK_EQ(formatKiB(8023000), std::string("7.7 GiB"));
}

SCREW_TEST(collectSystemSnapshot_readsTheRealRunningSystem) {
  // This test reads the machine it runs on; it asserts invariants, not values.
  const SystemSnapshot snap = collectSystemSnapshot();
  CHECK(snap.kernel.has_value());
  if (snap.kernel) {
    CHECK_EQ(snap.kernel->sysname, std::string("Linux"));
    CHECK(!snap.kernel->release.empty());
  }
  CHECK(snap.hostname.has_value());
  CHECK(snap.os.has_value());
  CHECK(snap.cpu.has_value() && snap.cpu->logicalCores >= 1);
  CHECK(snap.memory.has_value() && snap.memory->totalKiB > 0);
  if (snap.memory && snap.memory->availableKiB) {
    CHECK(*snap.memory->availableKiB <= snap.memory->totalKiB);
  }
  CHECK(snap.uptimeSeconds.has_value() && *snap.uptimeSeconds > 0.0);

  const std::string report = formatSnapshot(snap);
  CHECK(report.find("Kernel") != std::string::npos);
  CHECK(report.find("Memory") != std::string::npos);
}

SCREW_TEST(palette_matchesSpecifiedColors) {
  const Palette dark = darkPalette();
  CHECK_EQ(dark.background, std::string("#080A0B"));
  CHECK_EQ(dark.surface, std::string("#14191C"));
  CHECK_EQ(dark.text, std::string("#F0EEE7"));
  CHECK_EQ(dark.mutedText, std::string("#A9B2B7"));
  CHECK_EQ(dark.accent, std::string("#FF6A38"));
  CHECK_EQ(dark.secondary, std::string("#8DDAE5"));
  CHECK(dark.dark);

  CHECK(!paletteForTheme("light").dark);
  CHECK(paletteForTheme("anything-else").dark);
}
