#include <unistd.h>

#include <cstdlib>
#include <filesystem>

#include "screw/core/config.h"
#include "screw/core/file_utils.h"
#include "test_framework.h"

using namespace screw::core;
namespace fs = std::filesystem;

namespace {

fs::path makeTempDir() {
  const auto dir = fs::temp_directory_path() / ("screw-test-config-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  return dir;
}

}  // namespace

SCREW_TEST(parse_readsSectionsCommentsAndQuotes) {
  Config c;
  const Status s = c.loadFromString(
      "# leading comment\n"
      "global = 1\n"
      "\n"
      "[appearance]\n"
      "accent = #FF6A38\n"
      "; another comment\n"
      "label = \"  padded  \"\n"
      "[desktop]\n"
      "animations=on\r\n");
  CHECK(s.isOk());
  CHECK_EQ(c.getString("global"), std::string("1"));
  CHECK_EQ(c.getString("appearance.accent"), std::string("#FF6A38"));
  CHECK_EQ(c.getString("appearance.label"), std::string("  padded  "));
  CHECK(c.getBool("desktop.animations", false));
  CHECK_EQ(c.size(), static_cast<std::size_t>(4));
}

SCREW_TEST(parse_reportsLineNumberAndLeavesConfigUnchanged) {
  Config c;
  CHECK(c.set("keep.me", "yes").isOk());
  const Status s = c.loadFromString("[a]\nok = 1\nthis line is broken\n");
  CHECK(!s.isOk());
  CHECK(s.message().find("line 3") != std::string::npos);
  CHECK(!c.has("a.ok"));  // nothing from the failed load was applied
  CHECK_EQ(c.getString("keep.me"), std::string("yes"));
}

SCREW_TEST(parse_rejectsBadSectionHeaders) {
  Config c;
  CHECK(!c.loadFromString("[unterminated\nk=v\n").isOk());
  CHECK(!c.loadFromString("[]\nk=v\n").isOk());
  CHECK(!c.loadFromString("= value without key\n").isOk());
}

SCREW_TEST(parse_mergesOverExistingValues) {
  Config c = Config::withDefaults();
  CHECK(c.loadFromString("[appearance]\ntheme = light\n").isOk());
  CHECK_EQ(c.getString("appearance.theme"), std::string("light"));
  CHECK_EQ(c.getString("appearance.accent"), std::string("#FF6A38"));  // default retained
}

SCREW_TEST(typedGetters_useFallbackOnMissingOrMalformed) {
  Config c;
  CHECK(c.loadFromString("n = 42\nneg = -7\nbad = 12x\nf = 2.5\nflag = Yes\nodd = maybe\n").isOk());
  CHECK_EQ(c.getInt("n", 0), static_cast<std::int64_t>(42));
  CHECK_EQ(c.getInt("neg", 0), static_cast<std::int64_t>(-7));
  CHECK_EQ(c.getInt("bad", 99), static_cast<std::int64_t>(99));
  CHECK_EQ(c.getInt("missing", 5), static_cast<std::int64_t>(5));
  CHECK(c.getDouble("f", 0.0) == 2.5);
  CHECK(c.getDouble("bad", 1.5) == 1.5);
  CHECK(c.getBool("flag", false));
  CHECK(c.getBool("odd", true));
  CHECK(!c.getBool("missing", false));
}

SCREW_TEST(set_validatesKeysAndValues) {
  Config c;
  CHECK(!c.set("", "x").isOk());
  CHECK(!c.set("a=b", "x").isOk());
  CHECK(!c.set(" padded", "x").isOk());
  CHECK(!c.set("#comment", "x").isOk());
  CHECK(!c.set("ok", "line1\nline2").isOk());
  CHECK(c.set("section.key", "value").isOk());
  CHECK(c.setInt("section.count", 3).isOk());
  CHECK(c.setBool("section.flag", true).isOk());
  CHECK(c.setDouble("section.ratio", 0.25).isOk());
  CHECK_EQ(c.getInt("section.count"), static_cast<std::int64_t>(3));
  CHECK(c.getBool("section.flag"));
  CHECK(c.getDouble("section.ratio") == 0.25);
}

SCREW_TEST(remove_deletesExistingKeysOnly) {
  Config c;
  CHECK(c.set("a.b", "1").isOk());
  CHECK(c.remove("a.b"));
  CHECK(!c.remove("a.b"));
  CHECK(!c.has("a.b"));
}

SCREW_TEST(serialize_roundTripsAwkwardValues) {
  Config original;
  CHECK(original.set("top", "level").isOk());
  CHECK(original.set("a.leading", "  spaces  ").isOk());
  CHECK(original.set("a.quoted", "\"already quoted\"").isOk());
  CHECK(original.set("a.lone_quote", "\"").isOk());
  CHECK(original.set("a.empty", "").isOk());
  CHECK(original.set("b.hash", "#FF6A38").isOk());
  CHECK(original.set("b.nested.key", "deep").isOk());

  Config reloaded;
  const Status s = reloaded.loadFromString(original.toString());
  CHECK(s.isOk());
  CHECK_EQ(reloaded.toString(), original.toString());
  CHECK(reloaded.keys() == original.keys());
  for (const std::string& key : original.keys()) {
    CHECK_EQ(reloaded.getString(key, "<missing>"), original.getString(key));
  }
}

SCREW_TEST(saveAndLoad_roundTripsThroughFileAtomically) {
  const fs::path dir = makeTempDir();
  const std::string path = (dir / "deep" / "dir" / "screw.conf").string();

  Config original = Config::withDefaults();
  CHECK(original.setInt("desktop.dock_size", 64).isOk());
  CHECK(original.saveToFile(path).isOk());
  CHECK(!fs::exists(path + ".tmp"));  // temp file was renamed away

  Config loaded;
  CHECK(loaded.loadFromFile(path).isOk());
  CHECK_EQ(loaded.toString(), original.toString());

  // Overwriting an existing file works and keeps no stray temp file.
  CHECK(original.set("appearance.theme", "light").isOk());
  CHECK(original.saveToFile(path).isOk());
  Config again;
  CHECK(again.loadFromFile(path).isOk());
  CHECK_EQ(again.getString("appearance.theme"), std::string("light"));
  CHECK(!fs::exists(path + ".tmp"));

  fs::remove_all(dir);
}

SCREW_TEST(loadFromFile_reportsMissingAndMalformedFiles) {
  const fs::path dir = makeTempDir();
  Config c;
  const Status missing = c.loadFromFile((dir / "nope.conf").string());
  CHECK(!missing.isOk());
  CHECK(missing.message().find("nope.conf") != std::string::npos);

  const std::string bad = (dir / "bad.conf").string();
  Config writer;
  CHECK(writer.saveToFile(bad).isOk());  // empty but valid
  CHECK(c.loadFromFile(bad).isOk());

  fs::remove_all(dir);
}

SCREW_TEST(saveToFile_failsCleanlyOnUnwritableLocation) {
  Config c;
  const Status s = c.saveToFile("/proc/screw-cannot-exist/screw.conf");
  CHECK(!s.isOk());
  CHECK(!s.message().empty());
  CHECK(!c.saveToFile("").isOk());
}

SCREW_TEST(defaults_matchSpecifiedPalette) {
  const Config c = Config::withDefaults();
  CHECK_EQ(c.getString("appearance.theme"), std::string("dark"));
  CHECK_EQ(c.getString("appearance.accent"), std::string("#FF6A38"));
  CHECK_EQ(c.getString("appearance.secondary"), std::string("#8DDAE5"));
  CHECK_EQ(c.getString("logging.level"), std::string("info"));
}

SCREW_TEST(defaultUserConfigPath_honoursXdgThenHome) {
  const char* oldXdg = std::getenv("XDG_CONFIG_HOME");
  const char* oldHome = std::getenv("HOME");
  const std::string savedXdg = oldXdg ? oldXdg : "";
  const std::string savedHome = oldHome ? oldHome : "";
  const bool hadXdg = oldXdg != nullptr;
  const bool hadHome = oldHome != nullptr;

  ::setenv("XDG_CONFIG_HOME", "/tmp/xdg-test", 1);
  CHECK_EQ(Config::defaultUserConfigPath(), std::string("/tmp/xdg-test/screw/screw.conf"));

  ::setenv("XDG_CONFIG_HOME", "relative/path", 1);  // non-absolute is ignored per XDG spec
  ::setenv("HOME", "/home/tester", 1);
  CHECK_EQ(Config::defaultUserConfigPath(), std::string("/home/tester/.config/screw/screw.conf"));

  ::unsetenv("XDG_CONFIG_HOME");
  CHECK_EQ(Config::defaultUserConfigPath(), std::string("/home/tester/.config/screw/screw.conf"));

  if (hadXdg) ::setenv("XDG_CONFIG_HOME", savedXdg.c_str(), 1); else ::unsetenv("XDG_CONFIG_HOME");
  if (hadHome) ::setenv("HOME", savedHome.c_str(), 1); else ::unsetenv("HOME");
}
