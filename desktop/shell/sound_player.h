#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <functional>

namespace screw::shell {

/// Interface sounds. Files are bundled with the OS (no network). Playback uses the first of pw-play, paplay or ffplay that
/// exists; with none of them, or without the sound files, `available()` is false and `unavailableReason()` says why.
class SoundPlayer : public QObject {
  Q_OBJECT
 public:
  enum class Event { VolumeChange, Unmute, DeviceAdded, DeviceRemoved, Notification, Error, Test };
  static QList<Event> allEvents();
  static QString eventName(Event e);  ///< "Volume change", ...
  static QString fileName(Event e);   ///< "audio-volume-change.oga", ...

  /// Empty arguments = discover. `playerPath` may be a fake script in tests.
  explicit SoundPlayer(QString soundsDir = {}, QString playerPath = {}, QObject* parent = nullptr);
  ~SoundPlayer() override;

  bool available() const noexcept { return !player_.isEmpty() && !dir_.isEmpty(); }
  QString unavailableReason() const;
  QString soundsDir() const { return dir_; }
  QString playerName() const;

  /// Interface sounds can be turned off by the user; `play(e, true)` ignores that (used by the Test button).
  void setEnabledProvider(std::function<bool()> p) { enabled_ = std::move(p); }
  bool enabled() const { return !enabled_ || enabled_(); }

  /// Starts playback and returns immediately. Returns false when nothing was played (disabled, unavailable, throttled).
  bool play(Event e, bool force = false);

  static QString findSoundsDir();

 private:
  QString dir_, player_;
  std::function<bool()> enabled_;
  QElapsedTimer sinceVolume_;
};

}  // namespace screw::shell
