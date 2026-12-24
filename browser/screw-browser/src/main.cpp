#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QWebEngineUrlScheme>
#include <unistd.h>

#include "app.h"
#include "browserwindow.h"
#include "kryscheme.h"

#ifndef SCREW_BROWSER_VERSION
#define SCREW_BROWSER_VERSION "0.1.0"
#endif

int main(int argc, char** argv) {
  // Must happen before the application object exists.
  screwb::KrySchemeHandler::registerScheme();
  QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
  if (qgetenv("QT_QPA_PLATFORM") == "wayland") qputenv("QT_QPA_PLATFORM", "wayland;xcb");
  {  // Software rendering in VMs without a render node, instead of a black window.
    if (QDir("/dev/dri").entryList({"renderD*"}, QDir::System | QDir::Files | QDir::Readable).isEmpty() && !qEnvironmentVariableIsSet("SCREW_BROWSER_GPU")) {
      QByteArray flags = qgetenv("QTWEBENGINE_CHROMIUM_FLAGS");
      if (!flags.contains("--disable-gpu")) qputenv("QTWEBENGINE_CHROMIUM_FLAGS", flags + " --disable-gpu");
    }
  }

  QApplication app(argc, argv);
  QApplication::setApplicationName("screw-browser");
  QApplication::setApplicationDisplayName("SCREW Browser");
  QApplication::setApplicationVersion(SCREW_BROWSER_VERSION);
  QApplication::setOrganizationName("SCREW OS");
  QApplication::setDesktopFileName("org.screwos.browser");
  QApplication::setWindowIcon(QIcon::fromTheme("screw-browser", QIcon(":/res/logo.svg")));
  QApplication::setQuitOnLastWindowClosed(true);

  QCommandLineParser p;
  p.setApplicationDescription("SCREW Browser: native Qt 6 web browser for SCREW OS");
  p.addHelpOption();
  p.addVersionOption();
  p.addOption({{"n", "new-window"}, "Open the address(es) in a new window."});
  p.addOption({{"p", "private-window"}, "Open a private browsing window."});
  p.addPositionalArgument("url", "Addresses to open (http, https, file, kry://).", "[url...]");
  p.process(app);

  QStringList urls = p.positionalArguments();
  for (QString& u : urls)
    if (QFileInfo::exists(u) && !u.contains("://")) u = QUrl::fromLocalFile(QFileInfo(u).absoluteFilePath()).toString();  // "screw-browser page.html"
  if (!p.isSet("private-window") && screwb::BrowserApp::sendToRunning(urls)) return 0;

  screwb::BrowserApp b;
  b.listen();
  if (p.isSet("private-window")) b.newWindow(true, urls.isEmpty() ? QUrl() : QUrl::fromUserInput(urls.first()));
  else b.openUrls(urls, p.isSet("new-window"));
  return app.exec();
}
