// SCREW desktop shell.
//
//   screw-shell [--config FILE] [--windowed WxH] [--open APP_ID]... [--smoke] [--screenshot FILE.png] [--version]
//
// Full screen by default. --smoke opens the given apps (default: Finder, Appearance, Task Manager),
// lets the animations finish, checks that the windows are really on screen and exits (0 = ok).

#include <QApplication>
#include <QPixmap>
#include <QScreen>
#include <QStyleFactory>
#include <QTimer>

#include <iostream>

#include "builtin_apps.h"
#include "shell_context.h"
#include "dock.h"
#include "top_bar.h"
#include "shell_window.h"
#include "screw/core/config.h"
#include "screw/core/version.h"

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  app.setApplicationName("screw-shell");
  app.setStyle(QStyleFactory::create("Fusion"));

  std::string configPath = screw::core::Config::defaultUserConfigPath();
  QSize windowed;
  bool smoke = false;
  QString shot;
  QStringList open;
  const QStringList args = app.arguments();
  for (int i = 1; i < args.size(); ++i) {
    const QString& a = args[i];
    auto next = [&]() { return i + 1 < args.size() ? args[++i] : QString(); };
    if (a == "--version") {
      std::cout << screw::core::kProductName << " shell " << screw::core::kVersionString << "\n";
      return 0;
    } else if (a == "--config") {
      configPath = next().toStdString();
    } else if (a == "--windowed") {
      const QStringList wh = next().split('x');
      if (wh.size() != 2 || wh[0].toInt() < 640 || wh[1].toInt() < 480) {
        std::cerr << "--windowed needs WxH of at least 640x480\n";
        return 2;
      }
      windowed = QSize(wh[0].toInt(), wh[1].toInt());
    } else if (a == "--open") {
      open << next();
    } else if (a == "--smoke") {
      smoke = true;
    } else if (a == "--screenshot") {
      shot = next();
    }
  }

  screw::shell::ThemeManager themes(configPath);
  screw::shell::ShellContext context(themes);
  screw::shell::registerBuiltinApps(context);
  screw::shell::ShellWindow shell(context);
  if (windowed.isValid()) {
    shell.resize(windowed);
    shell.show();
  } else {
    shell.setWindowFlag(Qt::FramelessWindowHint);
    shell.showFullScreen();
  }
  if (!themes.loadWarnings().empty()) context.notify("Settings file", QString::fromStdString(themes.loadWarnings()));

  if (smoke && open.isEmpty()) open << "org.screwos.finder" << "org.screwos.appearance" << "org.screwos.taskmanager";
  QTimer::singleShot(0, [&] {
    for (const QString& id : open) shell.openApp(id);
  });
  if (smoke || !shot.isEmpty()) {
    QTimer::singleShot(1200, [&] {
      int code = 0;
      if (!shot.isEmpty()) {
        if (!shell.grab().save(shot)) {
          std::cerr << "cannot write " << shot.toStdString() << "\n";
          code = 1;
        }
      }
      if (smoke) {
        const int visible = shell.visibleFrameCount();
        std::cout << "windows: " << context.windows().all().size() << " visible: " << visible << " dock entries: " << shell.dock()->entries().size()
                  << " clock: " << shell.topBar()->clockText().toStdString() << "\n";
        if (static_cast<qsizetype>(visible) != open.size() || shell.topBar()->clockText().isEmpty()) {
          std::cerr << "SMOKE FAILED\n";
          code = 1;
        } else {
          std::cout << "SMOKE OK\n";
        }
      }
      app.exit(code);
    });
  }
  return app.exec();
}
