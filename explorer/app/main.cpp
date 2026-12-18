// SCREW Explorer - entry point.
//   screw-explorer [--smoke] [--screenshot <png>] [path]
//   --smoke-open  like --smoke, then open the first file in the folder as a double-click would (for tests)
//   --smoke       show the window, render once, verify it listed something, exit (for tests)
#include <QApplication>
#include <QDir>
#include <QPixmap>
#include <QTimer>

#include <cstring>
#include <iostream>

#include "explorer_window.h"
#include "screw/appfs/protection.h"
#include "screw/appfs/screw_appfs.h"
#include "screw/explorer/file_operations.h"

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  QString start = QDir::homePath();
  bool smoke = false, smokeOpen = false;
  QString shot;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--smoke") == 0) smoke = true;
    else if (std::strcmp(argv[i], "--smoke-open") == 0) smoke = smokeOpen = true;
    else if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) shot = argv[++i];
    else if (argv[i][0] == '/') start = argv[i];
  }
  // Keep the application filesystem's bookkeeping and installed apps safe from accidental deletion.
  const std::string programFiles = screw::appfs::ScrewAppFS::default_root();
  if (!programFiles.empty()) {
    screw::explorer::setExtraProtection(
        [programFiles](const std::string& path) { return screw::appfs::program_files_protection_reason(programFiles, path); });
  }
  screw::explorer_app::ExplorerWindow window(start);
  window.show();
  if (smoke || !shot.isEmpty()) window.waitForLoad(5000);
  if (smoke || !shot.isEmpty()) {
    QTimer::singleShot(200, [&] {
      if (!shot.isEmpty() && !window.grab().save(shot)) {
        std::cerr << "cannot write screenshot\n";
        QApplication::exit(2);
        return;
      }
      std::cout << "explorer smoke: path=" << window.location().toString().toStdString() << " rows=" << window.rowCount()
                << " tabs=" << window.tabCount() << "\n";
      if (smokeOpen) {
        QString file;
        for (int r = 0; r < window.model()->rowCount(); ++r)
          if (window.model()->item(r).kind == screw::explorer_app::ItemKind::File) {
            file = window.model()->item(r).path;
            break;
          }
        if (file.isEmpty()) {
          QApplication::exit(4);
          return;
        }
        window.activatePath(file);
        QTimer::singleShot(800, [] { QApplication::exit(0); });  // give xdg-open time to start
        return;
      }
      QApplication::exit(window.rowCount() > 0 ? 0 : 3);
    });
  }
  return app.exec();
}
