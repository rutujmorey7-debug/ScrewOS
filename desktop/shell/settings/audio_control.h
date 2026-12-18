#pragma once

#include <QList>
#include <QObject>
#include <QString>

namespace screw::settings {

struct AudioDevice {
  int id = -1;
  QString name;
  bool isDefault = false;
  int volumePercent = -1;  ///< -1 = not reported.
  bool muted = false;
};

struct AudioStatus {
  QList<AudioDevice> sinks, sources;
};

/// Output and input devices through `wpctl` (PipeWire/WirePlumber): lists devices, switches the default device and sets
/// volume/mute of the default output and input. Asynchronous. When wpctl is missing or the audio server is not running,
/// `known()` is false with a reason; no device is ever invented.
class AudioControl : public QObject {
  Q_OBJECT
 public:
  enum class Kind { Output, Input };
  explicit AudioControl(QString program = {}, QObject* parent = nullptr);

  bool toolInstalled() const noexcept { return !program_.isEmpty(); }
  bool known() const noexcept { return known_; }
  QString unavailableReason() const { return reason_; }
  const QList<AudioDevice>& devices(Kind k) const noexcept { return k == Kind::Output ? status_.sinks : status_.sources; }
  const AudioDevice* defaultDevice(Kind k) const;

  void refresh();
  QString setDefault(Kind k, int id);
  QString setVolume(Kind k, int percent);
  QString setMuted(Kind k, bool muted);

  /// Parses `wpctl status`.
  static AudioStatus parseStatus(const QString& text);

 signals:
  void refreshed();
  void applied(bool ok, const QString& error);

 private:
  QString send(const QStringList& args);
  QString program_, reason_;
  bool known_ = false;
  AudioStatus status_;
};

}  // namespace screw::settings
