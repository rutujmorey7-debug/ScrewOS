// Offscreen test of the Control Center animation dialog: controls <-> settings <-> config file.
#include <QApplication>

#include <unistd.h>

#include <filesystem>
#include <iostream>

#include "motion_dialog.h"

namespace {
int failures = 0;
#define EXPECT(cond)                                                           \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::cerr << __FILE__ << ":" << __LINE__ << ": EXPECT failed: " #cond "\n"; \
      ++failures;                                                              \
    }                                                                          \
  } while (0)
}  // namespace

int main(int argc, char** argv) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
  namespace sm = screw::motion;
  namespace fs = std::filesystem;
  const fs::path dir = fs::temp_directory_path() / ("screw-test-mdlg-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  const std::string path = (dir / "screw.conf").string();

  // Existing unrelated settings must survive a save.
  screw::core::Config config;
  EXPECT(config.set("appearance.theme", "light").isOk());
  EXPECT(config.saveToFile(path).isOk());

  {
    screw::controlcenter::MotionDialog dialog(config, path);
    EXPECT(dialog.settings().enabled);  // defaults load
    sm::MotionSettings s;
    s.enabled = true;
    s.speed = 2.0;
    s.reducedMotion = false;
    s.style = sm::MotionStyle::Expressive;
    s.dockBounce = false;
    dialog.setSettings(s);
    const auto back = dialog.settings();
    EXPECT(back.speed == 2.0);
    EXPECT(back.style == sm::MotionStyle::Expressive);
    EXPECT(!back.dockBounce);
    EXPECT(dialog.save().isEmpty());
  }

  screw::core::Config reloaded;
  EXPECT(reloaded.loadFromFile(path).isOk());
  const auto loaded = sm::MotionSettings::fromConfig(reloaded);
  EXPECT(loaded.speed == 2.0);
  EXPECT(loaded.style == sm::MotionStyle::Expressive);
  EXPECT(!loaded.dockBounce);
  EXPECT(reloaded.getString("appearance.theme") == "light");  // untouched

  {  // no path: saving is refused with a message, not silently ignored
    screw::controlcenter::MotionDialog dialog(config, "");
    EXPECT(!dialog.save().isEmpty());
  }
  {  // unwritable location is reported
    screw::controlcenter::MotionDialog dialog(config, "/proc/screw-nope/screw.conf");
    EXPECT(!dialog.save().isEmpty());
  }
  fs::remove_all(dir);
  if (failures == 0) std::cout << "motion dialog tests passed\n";
  return failures == 0 ? 0 : 1;
}
