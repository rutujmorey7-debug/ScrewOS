#include "display_control.h"

#include <QRegularExpression>
#include <QStandardPaths>

#include "../tool_runner.h"

namespace screw::settings {

DisplayControl::DisplayControl(QString program, QObject* parent) : QObject(parent), program_(std::move(program)) {
  if (program_.isEmpty()) program_ = QStandardPaths::findExecutable("wlr-randr");
  if (program_.isEmpty()) reason_ = "The display tool (wlr-randr) is not installed.";
  else reason_ = "Display information has not been read yet.";
}

const QStringList& DisplayControl::transforms() {
  static const QStringList t{"normal", "90", "180", "270"};
  return t;
}

const DisplayOutput* DisplayControl::output(const QString& name) const {
  for (const DisplayOutput& o : outputs_)
    if (o.name == name) return &o;
  return nullptr;
}

QList<DisplayOutput> DisplayControl::parse(const QString& text) {
  static const QRegularExpression head(R"re(^(\S+)\s*(?:"(.*)")?\s*$)re");
  static const QRegularExpression mode(R"(^\s+(\d+)x(\d+) px(?:,\s*([0-9]+(?:\.[0-9]+)?) Hz)?(?:\s*\((.*)\))?\s*$)");
  QList<DisplayOutput> out;
  bool inModes = false;
  for (const QString& raw : text.split('\n')) {
    if (raw.trimmed().isEmpty()) continue;
    if (!raw.startsWith(' ') && !raw.startsWith('\t')) {
      const auto m = head.match(raw);
      if (!m.hasMatch()) return {};  // not wlr-randr output
      DisplayOutput o;
      o.name = m.captured(1);
      o.description = m.captured(2);
      out.push_back(o);
      inModes = false;
      continue;
    }
    if (out.isEmpty()) return {};
    DisplayOutput& o = out.last();
    const QString line = raw.trimmed();
    if (inModes) {
      const auto m = mode.match(raw);
      if (m.hasMatch()) {
        DisplayMode dm;
        dm.width = m.captured(1).toInt();
        dm.height = m.captured(2).toInt();
        dm.hz = m.captured(3).toDouble();
        const QString flags = m.captured(4);
        dm.current = flags.contains("current");
        dm.preferred = flags.contains("preferred");
        o.modes.push_back(dm);
        continue;
      }
      inModes = false;
    }
    const int colon = line.indexOf(':');
    if (colon < 0) continue;
    const QString key = line.left(colon), val = line.mid(colon + 1).trimmed();
    if (key == "Modes") inModes = true;
    else if (key == "Make") o.make = val == "(null)" ? QString() : val;
    else if (key == "Model") o.model = val == "(null)" ? QString() : val;
    else if (key == "Enabled") o.enabled = val == "yes";
    else if (key == "Transform") o.transform = val;
    else if (key == "Scale") o.scale = val.toDouble();
    else if (key == "Position") {
      const auto parts = val.split(',');
      if (parts.size() == 2) {
        o.x = parts[0].toInt();
        o.y = parts[1].toInt();
      }
    }
  }
  return out;
}

void DisplayControl::refresh() {
  if (!toolInstalled()) return;
  shell::runTool(this, program_, {}, 5000, [this](const shell::ToolResult& r) {
    known_ = false;
    outputs_.clear();
    if (!r.started) reason_ = "The display tool could not be started: " + r.error;
    else if (!r.ok) reason_ = r.error.isEmpty() ? "The display tool failed." : "No connection to the compositor: " + r.error.section('\n', 0, 0);
    else {
      outputs_ = parse(r.output);
      if (outputs_.isEmpty()) reason_ = "The compositor reported no displays (or output in an unknown format).";
      else {
        known_ = true;
        reason_.clear();
      }
    }
    emit refreshed();
  });
}

QString DisplayControl::send(const QString& outputName, const QStringList& args) {
  if (!toolInstalled()) return reason_;
  if (busy_) return "Another display change is still being applied.";
  busy_ = true;
  QStringList full{"--output", outputName};
  full << args;
  shell::runTool(this, program_, full, 8000, [this](const shell::ToolResult& r) {
    busy_ = false;
    QString err;
    if (!r.ok) err = r.error.isEmpty() ? "wlr-randr failed." : r.error.section('\n', 0, 0);
    emit applied(r.ok, err);
    refresh();
  });
  return {};
}

QString DisplayControl::setMode(const QString& name, int w, int h, double hz) {
  const DisplayOutput* o = output(name);
  if (!o) return "Unknown display.";
  bool found = false;
  for (const DisplayMode& m : o->modes)
    if (m.width == w && m.height == h && (hz <= 0 || qAbs(m.hz - hz) < 0.01)) found = true;
  if (!found) return "This display does not support that mode.";
  QString mode = QString("%1x%2").arg(w).arg(h);
  if (hz > 0) mode += "@" + QString::number(hz, 'f', 3) + "Hz";
  return send(name, {"--mode", mode});
}

QString DisplayControl::setScale(const QString& name, double scale) {
  if (!output(name)) return "Unknown display.";
  if (!(scale >= 0.5 && scale <= 4.0)) return "Scale must be between 50% and 400%.";
  return send(name, {"--scale", QString::number(scale, 'f', 2)});
}

QString DisplayControl::setTransform(const QString& name, const QString& transform) {
  if (!output(name)) return "Unknown display.";
  if (!transforms().contains(transform)) return "Unsupported orientation.";
  return send(name, {"--transform", transform});
}

QString DisplayControl::setEnabled(const QString& name, bool on) {
  const DisplayOutput* o = output(name);
  if (!o) return "Unknown display.";
  if (!on) {
    int enabled = 0;
    for (const DisplayOutput& x : outputs_) enabled += x.enabled ? 1 : 0;
    if (o->enabled && enabled <= 1) return "At least one display must stay on.";
  }
  return send(name, {on ? "--on" : "--off"});
}

QString DisplayControl::setPosition(const QString& name, int x, int y) {
  if (!output(name)) return "Unknown display.";
  if (x < -32000 || x > 32000 || y < -32000 || y > 32000) return "Position out of range.";
  return send(name, {"--pos", QString("%1,%2").arg(x).arg(y)});
}

}  // namespace screw::settings
