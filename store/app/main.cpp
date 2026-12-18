// screw-store: standalone SCREW PLAY STORE window (the desktop shell hosts the same widget as org.screwos.store).
#include <QApplication>
#include <QCommandLineParser>

#include "screw/appfs/screw_appfs.h"
#include "store_window.h"

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  QApplication::setApplicationName("screw-store");
  QApplication::setApplicationDisplayName("SCREW PLAY STORE");
  QCommandLineParser p;
  p.addHelpOption();
  QCommandLineOption dark("dark", "Use the dark theme when the setting is 'Match SCREW OS'.");
  p.addOption(dark);
  p.process(app);

  screw::appfs::ScrewAppFS fs;
  const auto st = fs.initialize();
  if (!st.isOk()) {
    qCritical("Cannot open the application store folder: %s", st.message().c_str());
    return 1;
  }
  screw::store_ui::StoreWindow w(&fs);
  w.setSystemDark(p.isSet(dark));
  w.resize(1100, 720);
  w.show();
  return QApplication::exec();
}
