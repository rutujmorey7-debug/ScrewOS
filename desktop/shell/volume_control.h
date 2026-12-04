#pragma once

#include <QObject>
#include <QProcess>
#include <QString>

#include <optional>

namespace screw::shell {

/// System output volume through the tools the OS ships: `wpctl` (PipeWire/WirePlumber) if present, otherwise `amixer`
/// (ALSA). Commands run asynchronously (never blocking the UI) with a timeout. When neither tool exists, or a read has
/// not succeeded, `known()` is false and the UI says so instead of showing an invented level.
class VolumeControl : public QObject {
  Q_OBJECT
 public:
  struct State {
    int percent = 0;
    bool muted = false;
  };
  /// Empty paths = look the tools up in PATH. Tests pass fake scripts.
  explicit VolumeControl(QString wpctlPath = {}, QString amixerPath = {}, QObject* parent = nullptr);

  ~VolumeControl() override;

  bool available() const noexcept { return !backend_.isEmpty(); }
  bool known() const noexcept { return known_; }
  QString backend() const { return backend_; }
  State state() const noexcept { return state_; }

  void refresh();
  void setPercent(int percent);  ///< Clamped to 0..100; rapid calls are coalesced into the latest value.
  void toggleMute();

  /// "Volume: 0.45" / "Volume: 0.45 [MUTED]" (wpctl) and "... [45%] [on|off]" (amixer).
  static std::optional<State> parseWpctl(const QString& output);
  static std::optional<State> parseAmixer(const QString& output);

 signals:
  void changed();

 private:
  void run(const QStringList& args, bool parseResult);
  void finished(QProcess* p, bool parseResult);
  QStringList readArgs() const;
  QStringList setArgs(int percent) const;
  QStringList muteArgs() const;

  QString backend_;  ///< "wpctl", "amixer" or empty.
  QString program_;
  bool known_ = false;
  State state_;
  bool busy_ = false;
  int pending_ = -1;
};

}  // namespace screw::shell
