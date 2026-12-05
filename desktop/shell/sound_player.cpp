#include "sound_player.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>

namespace screw::shell {

QList<SoundPlayer::Event> SoundPlayer::allEvents() {
  return {Event::VolumeChange, Event::Unmute, Event::DeviceAdded, Event::DeviceRemoved, Event::Notification, Event::Error, Event::Test};
}

QString SoundPlayer::eventName(Event e) {
  switch (e) {
    case Event::VolumeChange: return "Volume change";
    case Event::Unmute: return "Unmute";
    case Event::DeviceAdded: return "Device connected";
    case Event::DeviceRemoved: return "Device removed";
    case Event::Notification: return "Notification";
    case Event::Error: return "Error";
    case Event::Test: return "Test sound";
  }
  return {};
}

QString SoundPlayer::fileName(Event e) {
  switch (e) {
    case Event::VolumeChange: return "audio-volume-change.oga";
    case Event::Unmute: return "dialog-information.oga";
    case Event::DeviceAdded: return "device-added.oga";
    case Event::DeviceRemoved: return "device-removed.oga";
    case Event::Notification: return "message.oga";
    case Event::Error: return "suspend-error.oga";
    case Event::Test: return "complete.oga";
  }
  return {};
}

QString SoundPlayer::findSoundsDir() {
  QStringList candidates;
  const QByteArray env = qgetenv("SCREW_SOUNDS_DIR");
  if (!env.isEmpty()) candidates << QString::fromLocal8Bit(env);
  const QString app = QCoreApplication::applicationDirPath();
  candidates << app + "/../share/screw/sounds" << "/usr/share/screw/sounds" << "/usr/local/share/screw/sounds";
#ifdef SCREW_SOUNDS_SOURCE_DIR
  candidates << QString(SCREW_SOUNDS_SOURCE_DIR);  // development builds run from the build tree
#endif
  for (const QString& c : candidates) {
    if (QFileInfo::exists(c + "/" + fileName(Event::Test))) return QDir::cleanPath(c);
  }
  return {};
}

SoundPlayer::SoundPlayer(QString soundsDir, QString playerPath, QObject* parent) : QObject(parent) {
  dir_ = soundsDir.isEmpty() ? findSoundsDir() : soundsDir;
  if (!dir_.isEmpty() && !QFileInfo::exists(dir_ + "/" + fileName(Event::Test))) dir_.clear();  // not a sounds folder
  if (playerPath.isEmpty()) {
    for (const char* name : {"pw-play", "paplay", "ffplay"}) {
      playerPath = QStandardPaths::findExecutable(name);
      if (!playerPath.isEmpty()) break;
    }
  }
  player_ = playerPath;
}

SoundPlayer::~SoundPlayer() {
  for (auto* p : findChildren<QProcess*>()) {
    p->disconnect(this);
    p->kill();
    p->waitForFinished(300);
  }
}

QString SoundPlayer::playerName() const { return player_.isEmpty() ? QString() : QFileInfo(player_).fileName(); }

QString SoundPlayer::unavailableReason() const {
  if (player_.isEmpty()) return "No audio player found (pw-play, paplay or ffplay).";
  if (dir_.isEmpty()) return "The sound files are not installed.";
  return {};
}

bool SoundPlayer::play(Event e, bool force) {
  if (!available() || (!force && !enabled())) return false;
  if (e == Event::VolumeChange) {  // dragging a slider must not start dozens of overlapping sounds
    if (sinceVolume_.isValid() && sinceVolume_.elapsed() < 150) return false;
    sinceVolume_.start();
  }
  const QString file = dir_ + "/" + fileName(e);
  if (!QFileInfo::exists(file)) return false;
  QStringList args;
  if (playerName() == "ffplay") args = {"-nodisp", "-autoexit", "-loglevel", "quiet", file};
  else args = {file};
  auto* p = new QProcess(this);
  connect(p, &QProcess::finished, p, &QObject::deleteLater);
  connect(p, &QProcess::errorOccurred, p, [p](QProcess::ProcessError err) {
    if (err == QProcess::FailedToStart) p->deleteLater();
  });
  QTimer::singleShot(15000, p, [p] {
    if (p->state() != QProcess::NotRunning) p->kill();
  });
  p->start(player_, args);
  return true;
}

}  // namespace screw::shell
