// SCREW Explorer - entry point.
//   screw-explorer [--smoke] [--screenshot <png>] [path]
//   --smoke       show the window, render once, verify it listed something, exit (for tests)
#include <QApplication>
#include <QDir>
#include <QPixmap>
#include <QTimer>

#include <cstring>
#include <iostream>

#include "explorer_window.h"

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  QString start = QDir::homePath();
  bool smoke = false;
  QString shot;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--smoke") == 0) smoke = true;
    else if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) shot = argv[++i];
    else if (argv[i][0] == '/') start = argv[i];
  }
  screw::explorer_app::ExplorerWindow window(start);
  window.show();
  if (smoke || !shot.isEmpty()) {
    QTimer::singleShot(200, [&] {
      if (!shot.isEmpty() && !window.grab().save(shot)) {
        std::cerr << "cannot write screenshot\n";
        QApplication::exit(2);
        return;
      }
      std::cout << "explorer smoke: path=" << window.currentPath().toStdString() << " rows=" << window.rowCount()
                << " tabs=" << window.tabCount() << "\n";
      QApplication::exit(window.rowCount() > 0 ? 0 : 3);
    });
  }
  return app.exec();
}
