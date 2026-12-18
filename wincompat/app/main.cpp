#include <QApplication>
#include "center_window.h"
#include "open_window.h"

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  app.setApplicationName("screw-wincompat");
  QString file;
  for (const QString& a : app.arguments().mid(1))
    if (!a.startsWith("--") && file.isEmpty()) file = a;
  if (!file.isEmpty()) {
    screw::wincompat::ui::OpenWindow w(file);
    w.show();
    return app.exec();
  }
  screw::wincompat::ui::CenterWindow w;
  w.show();
  return app.exec();
}
