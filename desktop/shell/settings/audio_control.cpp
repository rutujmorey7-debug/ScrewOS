#include "audio_control.h"

#include <QRegularExpression>
#include <QStandardPaths>

#include "../tool_runner.h"

namespace screw::settings {

AudioControl::AudioControl(QString program, QObject* parent) : QObject(parent), program_(std::move(program)) {
  if (program_.isEmpty()) program_ = QStandardPaths::findExecutable("wpctl");
  reason_ = program_.isEmpty() ? "The audio tool (wpctl, part of PipeWire/WirePlumber) is not installed." : "Audio devices have not been read yet.";
}

const AudioDevice* AudioControl::defaultDevice(Kind k) const {
  for (const AudioDevice& d : devices(k))
    if (d.isDefault) return &d;
  return nullptr;
}

AudioStatus AudioControl::parseStatus(const QString& text) {
  static const QRegularExpression dev(R"(^\s*(\*)?\s*(\d+)\.\s+(.*?)\s*(?:\[vol:\s*([0-9]+(?:\.[0-9]+)?)(\s+MUTED)?\])?\s*$)");
  AudioStatus st;
  QString section;
  bool inAudio = false;
  for (QString line : text.split('\n')) {
    // Strip the tree-drawing characters.
    QString t = line;
    t.remove(QRegularExpression(QString::fromUtf8("[│├└─]")));
    const QString trimmed = t.trimmed();
    if (trimmed.isEmpty()) continue;
    if (!line.startsWith(' ') && !line.startsWith(QChar(0x2502)) && !line.startsWith(QChar(0x251c)) && !line.startsWith(QChar(0x2514))) {
      inAudio = trimmed == "Audio";
      section.clear();
      continue;
    }
    if (!inAudio) continue;
    if (trimmed.endsWith(':') && !trimmed.contains(QRegularExpression(R"(^\*?\s*\d+\.)"))) {
      section = trimmed.chopped(1);
      continue;
    }
    if (section != "Sinks" && section != "Sources") continue;
    const auto m = dev.match(t);
    if (!m.hasMatch()) continue;
    AudioDevice d;
    d.id = m.captured(2).toInt();
    d.name = m.captured(3).trimmed();
    d.isDefault = !m.captured(1).isEmpty();
    if (!m.captured(4).isEmpty()) d.volumePercent = qBound(0, static_cast<int>(m.captured(4).toDouble() * 100.0 + 0.5), 150);
    d.muted = !m.captured(5).isEmpty();
    (section == "Sinks" ? st.sinks : st.sources).push_back(d);
  }
  return st;
}

void AudioControl::refresh() {
  if (!toolInstalled()) return;
  shell::runTool(this, program_, {"status"}, 5000, [this](const shell::ToolResult& r) {
    known_ = false;
    status_ = {};
    if (!r.started) reason_ = "The audio tool could not be started: " + r.error;
    else if (!r.ok) reason_ = "The audio server (PipeWire) is not reachable" + (r.error.isEmpty() ? QString(".") : ": " + r.error.section('\n', 0, 0));
    else {
      status_ = parseStatus(r.output);
      if (status_.sinks.isEmpty() && status_.sources.isEmpty()) reason_ = "No audio devices were found.";
      else {
        known_ = true;
        reason_.clear();
      }
    }
    emit refreshed();
  });
}

QString AudioControl::send(const QStringList& args) {
  if (!toolInstalled()) return reason_;
  shell::runTool(this, program_, args, 5000, [this](const shell::ToolResult& r) {
    emit applied(r.ok, r.ok ? QString() : (r.error.isEmpty() ? QString("wpctl failed.") : r.error.section('\n', 0, 0)));
    refresh();
  });
  return {};
}

QString AudioControl::setDefault(Kind k, int id) {
  for (const AudioDevice& d : devices(k))
    if (d.id == id) return send({"set-default", QString::number(id)});
  return "Unknown audio device.";
}

QString AudioControl::setVolume(Kind k, int percent) {
  if (percent < 0 || percent > 150) return "Volume must be between 0 and 150%.";
  if (!defaultDevice(k)) return "No default device.";
  return send({"set-volume", k == Kind::Output ? "@DEFAULT_AUDIO_SINK@" : "@DEFAULT_AUDIO_SOURCE@", QString::number(percent / 100.0, 'f', 2)});
}

QString AudioControl::setMuted(Kind k, bool muted) {
  if (!defaultDevice(k)) return "No default device.";
  return send({"set-mute", k == Kind::Output ? "@DEFAULT_AUDIO_SINK@" : "@DEFAULT_AUDIO_SOURCE@", muted ? "1" : "0"});
}

}  // namespace screw::settings
