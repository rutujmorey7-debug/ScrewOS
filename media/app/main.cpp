// screw-media: standalone SCREW Media Player. Also hands files and play/pause/next commands to a running instance.
#include <QApplication>
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QFileInfo>
#include <QJsonArray>

#include "media_window.h"

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  QApplication::setApplicationName("screw-media");
  QApplication::setApplicationDisplayName("SCREW Media Player");
  QApplication::setApplicationVersion("1.0");
  QCommandLineParser p;
  p.setApplicationDescription("SCREW Media Player - plays music and video files");
  p.addHelpOption();
  p.addVersionOption();
  p.addPositionalArgument("files", "Media files or folders to play.", "[files...]");
  const QStringList cmds{"play-pause", "play", "pause", "stop", "next", "previous"};
  for (const QString& c : cmds) p.addOption(QCommandLineOption(c, "Control a running player: " + c + "."));
  QCommandLineOption dark("dark", "Use the dark theme when the setting is 'Match SCREW OS'.");
  QCommandLineOption lib("library", "Use this library file (testing).", "file");
  p.addOption(dark);
  p.addOption(lib);
  p.process(app);

  QStringList files;
  for (const QString& f : p.positionalArguments()) files << QFileInfo(f).absoluteFilePath();
  QString cmd;
  for (const QString& c : cmds)
    if (p.isSet(c)) cmd = c == "play-pause" ? "toggle" : c;

  if (!p.isSet(lib)) {
    QJsonObject o{{"cmd", cmd.isEmpty() ? (files.isEmpty() ? "raise" : "") : cmd}, {"files", QJsonArray::fromStringList(files)}};
    if (screw::media_ui::sendToRunningPlayer(o)) return 0;
  }
  if (!cmd.isEmpty() && files.isEmpty()) {
    qWarning("SCREW Media Player is not running.");
    return 1;
  }

  screw::media_ui::MediaWindow w(p.value(lib));
  w.setSystemDark(p.isSet(dark));
  if (!p.isSet(lib)) w.listenForCommands();
  // Desktop notifications through the freedesktop service, when a notification daemon is running.
  w.setNotifier([](const QString& title, const QString& body) {
    QDBusInterface i("org.freedesktop.Notifications", "/org/freedesktop/Notifications", "org.freedesktop.Notifications", QDBusConnection::sessionBus());
    if (i.isValid()) i.call("Notify", "SCREW Media Player", 0u, "screw-media", title, body, QStringList(), QVariantMap(), 5000);
  });
  w.resize(1180, 760);
  w.show();
  if (!files.isEmpty()) w.openPaths(files);
  return QApplication::exec();
}
