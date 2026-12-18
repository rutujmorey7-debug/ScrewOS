// SCREW Control Center - entry point.
//
// Command line (unrecognised options, such as Qt's -platform, are left to Qt):
//   --version            print the version and exit (no GUI)
//   --print-info         print live system information and exit (no GUI)
//   --config <path>      use this configuration file instead of the user default
//   --smoke              show the window, render it once, then exit (for automated tests)
//   --screenshot <path>  render the window to a PNG file, then exit

#include <QApplication>
#include <QPixmap>
#include <QTimer>

#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>

#include "main_window.h"
#include "screw/core/config.h"
#include "screw/core/logger.h"
#include "screw/core/system_info.h"
#include "screw/core/version.h"

namespace {

struct Options {
  bool version = false;
  bool printInfo = false;
  bool smoke = false;
  std::string configPath;
  std::string screenshotPath;
  bool bad = false;
};

Options parseOptions(int argc, char** argv) {
  Options opts;
  for (int i = 1; i < argc; ++i) {
    const char* arg = argv[i];
    if (std::strcmp(arg, "--version") == 0) {
      opts.version = true;
    } else if (std::strcmp(arg, "--print-info") == 0) {
      opts.printInfo = true;
    } else if (std::strcmp(arg, "--smoke") == 0) {
      opts.smoke = true;
    } else if (std::strcmp(arg, "--config") == 0 || std::strcmp(arg, "--screenshot") == 0) {
      if (i + 1 >= argc) {
        std::cerr << "error: " << arg << " requires a value\n";
        opts.bad = true;
        return opts;
      }
      (std::strcmp(arg, "--config") == 0 ? opts.configPath : opts.screenshotPath) = argv[++i];
    }
  }
  return opts;
}

}  // namespace

int main(int argc, char** argv) {
  using namespace screw::core;

  const Options opts = parseOptions(argc, argv);
  if (opts.bad) return 2;

  if (opts.version) {
    std::cout << kProductName << " " << kVersionString << " - " << kTagline << "\n";
    return 0;
  }

  // Configuration: defaults, overlaid by the user's file when it exists.
  Config config = Config::withDefaults();
  const std::string configPath = opts.configPath.empty() ? Config::defaultUserConfigPath() : opts.configPath;
  std::error_code ec;
  if (!configPath.empty() && std::filesystem::exists(configPath, ec)) {
    const Status status = config.loadFromFile(configPath);
    if (!status) {
      SCREW_LOG_WARN("control-center", "ignoring configuration file: " << status.message());
      config = Config::withDefaults();
    } else {
      SCREW_LOG_INFO("control-center", "loaded configuration from " << configPath);
    }
  } else if (!opts.configPath.empty()) {
    std::cerr << "error: configuration file '" << opts.configPath << "' not found\n";
    return 1;
  }

  const std::string levelName = config.getString("logging.level", "info");
  if (const auto level = parseLogLevel(levelName)) {
    Logger::instance().setLevel(*level);
  } else {
    SCREW_LOG_WARN("control-center", "unknown logging.level '" << levelName << "', using info");
  }

  if (opts.printInfo) {
    std::cout << formatSnapshot(collectSystemSnapshot());
    return 0;
  }

  QApplication app(argc, argv);
  QApplication::setApplicationName("SCREW Control Center");
  QApplication::setApplicationVersion(kVersionString);
  QApplication::setOrganizationName("SCREW OS");

  screw::controlcenter::MainWindow window(config, configPath);
  window.show();
  SCREW_LOG_INFO("control-center", "window shown");

  if (!opts.screenshotPath.empty() || opts.smoke) {
    // Let the event loop lay the window out once, then render and quit.
    int exitCode = 0;
    QTimer::singleShot(300, &app, [&]() {
      const QPixmap image = window.grab();
      if (image.isNull() || image.width() < 100 || image.height() < 100) {
        SCREW_LOG_ERROR("control-center", "rendering produced an empty image");
        exitCode = 3;
      } else if (!opts.screenshotPath.empty() &&
                 !image.save(QString::fromStdString(opts.screenshotPath), "PNG")) {
        SCREW_LOG_ERROR("control-center", "cannot write screenshot to " << opts.screenshotPath);
        exitCode = 4;
      } else {
        SCREW_LOG_INFO("control-center", "rendered " << image.width() << "x" << image.height() << " window");
      }
      app.quit();
    });
    const int rc = app.exec();
    return exitCode != 0 ? exitCode : rc;
  }

  return app.exec();
}
