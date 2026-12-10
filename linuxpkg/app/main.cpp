#include <QApplication>
#include <QFileDialog>
#include <QStandardPaths>
#include "installer_window.h"

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  app.setApplicationName("screw-pkg-installer");
  bool launcher = false;
  QString file;
  const QStringList args = app.arguments().mid(1);
  for (const QString& a : args) {
    if (a == "--launcher") launcher = true;
    else if (!a.startsWith("--") && file.isEmpty()) file = a;
  }
  if (file.isEmpty()) {
    file = QFileDialog::getOpenFileName(nullptr, launcher ? "Choose an AppImage or program" : "Choose a package",
                                        QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
    if (file.isEmpty()) return 0;
  }
  screw::linuxpkg::InstallerWindow w(file, launcher);
  w.show();
  return app.exec();
}
