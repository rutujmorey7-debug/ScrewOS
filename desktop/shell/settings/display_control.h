#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

namespace screw::settings {

struct DisplayMode {
  int width = 0, height = 0;
  double hz = 0;  ///< 0 when the compositor does not report a refresh rate.
  bool current = false, preferred = false;
};

struct DisplayOutput {
  QString name, description, make, model;
  bool enabled = true;
  QList<DisplayMode> modes;
  int x = 0, y = 0;
  QString transform = "normal";
  double scale = 1.0;
  const DisplayMode* currentMode() const {
    for (const DisplayMode& m : modes)
      if (m.current) return &m;
    return nullptr;
  }
};

/// Monitors through `wlr-randr` (wlroots compositors such as labwc). Every call is asynchronous. Changes only affect the
/// running session. Without the tool, without a compositor or when the output cannot be parsed, `known()` is false and
/// `unavailableReason()` says why; no monitor is ever invented.
class DisplayControl : public QObject {
  Q_OBJECT
 public:
  explicit DisplayControl(QString program = {}, QObject* parent = nullptr);

  bool toolInstalled() const noexcept { return !program_.isEmpty(); }
  bool known() const noexcept { return known_; }
  QString unavailableReason() const { return reason_; }
  const QList<DisplayOutput>& outputs() const noexcept { return outputs_; }
  const DisplayOutput* output(const QString& name) const;

  void refresh();
  /// Each returns an empty string when the request was sent, otherwise why it was refused (nothing is run then).
  QString setMode(const QString& output, int w, int h, double hz);
  QString setScale(const QString& output, double scale);
  QString setTransform(const QString& output, const QString& transform);
  QString setEnabled(const QString& output, bool on);
  QString setPosition(const QString& output, int x, int y);

  static QList<DisplayOutput> parse(const QString& text);
  static const QStringList& transforms();

 signals:
  void refreshed();
  void applied(bool ok, const QString& error);  ///< After every change request; the state is refreshed afterwards.

 private:
  QString send(const QString& outputName, const QStringList& args);

  QString program_, reason_;
  bool known_ = false;
  bool busy_ = false;
  QList<DisplayOutput> outputs_;
};

}  // namespace screw::settings
