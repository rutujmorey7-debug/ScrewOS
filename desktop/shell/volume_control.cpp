#include "volume_control.h"

#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

namespace screw::shell {

VolumeControl::VolumeControl(QString wpctlPath, QString amixerPath, QObject* parent) : QObject(parent) {
  if (wpctlPath.isEmpty()) wpctlPath = QStandardPaths::findExecutable("wpctl");
  if (amixerPath.isEmpty()) amixerPath = QStandardPaths::findExecutable("amixer");
  if (!wpctlPath.isEmpty()) {
    backend_ = "wpctl";
    program_ = wpctlPath;
  } else if (!amixerPath.isEmpty()) {
    backend_ = "amixer";
    program_ = amixerPath;
  }
}

VolumeControl::~VolumeControl() {
  for (auto* p : findChildren<QProcess*>()) {
    p->disconnect(this);
    if (p->state() != QProcess::NotRunning) {
      p->kill();
      p->waitForFinished(500);
    }
  }
}

std::optional<VolumeControl::State> VolumeControl::parseWpctl(const QString& out) {
  static const QRegularExpression re(R"(^\s*Volume:\s*([0-9]+(?:\.[0-9]+)?)(.*)$)", QRegularExpression::MultilineOption);
  const auto m = re.match(out);
  if (!m.hasMatch()) return std::nullopt;
  State s;
  s.percent = qBound(0, static_cast<int>(m.captured(1).toDouble() * 100.0 + 0.5), 150);
  s.muted = m.captured(2).contains("[MUTED]");
  return s;
}

std::optional<VolumeControl::State> VolumeControl::parseAmixer(const QString& out) {
  static const QRegularExpression re(R"(\[([0-9]{1,3})%\](?:.*\[(on|off)\])?)");
  const auto m = re.match(out);
  if (!m.hasMatch()) return std::nullopt;
  State s;
  s.percent = qBound(0, m.captured(1).toInt(), 150);
  s.muted = m.captured(2) == "off";
  return s;
}

QStringList VolumeControl::readArgs() const {
  return backend_ == "wpctl" ? QStringList{"get-volume", "@DEFAULT_AUDIO_SINK@"} : QStringList{"sget", "Master"};
}
QStringList VolumeControl::setArgs(int percent) const {
  return backend_ == "wpctl" ? QStringList{"set-volume", "@DEFAULT_AUDIO_SINK@", QString::number(percent / 100.0, 'f', 2)}
                             : QStringList{"sset", "Master", QString::number(percent) + "%"};
}
QStringList VolumeControl::muteArgs() const {
  return backend_ == "wpctl" ? QStringList{"set-mute", "@DEFAULT_AUDIO_SINK@", "toggle"} : QStringList{"sset", "Master", "toggle"};
}

void VolumeControl::run(const QStringList& args, bool parseResult) {
  if (!available()) return;
  busy_ = true;
  auto* p = new QProcess(this);
  p->setProcessChannelMode(QProcess::MergedChannels);
  connect(p, &QProcess::finished, this, [this, p, parseResult] { finished(p, parseResult); });
  connect(p, &QProcess::errorOccurred, this, [this, p, parseResult](QProcess::ProcessError e) {
    if (e == QProcess::FailedToStart) finished(p, parseResult);
  });
  QTimer::singleShot(3000, p, [p] {
    if (p->state() != QProcess::NotRunning) p->kill();
  });
  p->start(program_, args);
}

void VolumeControl::finished(QProcess* p, bool parseResult) {
  if (!busy_) return;  // errorOccurred and finished can both fire
  busy_ = false;
  const QString out = QString::fromLocal8Bit(p->readAllStandardOutput());
  const bool ok = p->exitStatus() == QProcess::NormalExit && p->exitCode() == 0;
  p->deleteLater();
  if (ok && parseResult) {
    const auto s = backend_ == "wpctl" ? parseWpctl(out) : parseAmixer(out);
    if (s) {
      known_ = true;
      state_ = *s;
      emit changed();
    }
  }
  if (pending_ >= 0) {
    const int v = pending_;
    pending_ = -1;
    setPercent(v);
    return;
  }
  if (!parseResult) refresh();  // read back what the system really did
}

void VolumeControl::refresh() {
  if (!available() || busy_) return;
  run(readArgs(), true);
}

void VolumeControl::setPercent(int percent) {
  if (!available()) return;
  percent = qBound(0, percent, 100);
  if (busy_) {
    pending_ = percent;
    return;
  }
  run(setArgs(percent), false);
}

void VolumeControl::toggleMute() {
  if (!available() || busy_) return;
  run(muteArgs(), false);
}

}  // namespace screw::shell
