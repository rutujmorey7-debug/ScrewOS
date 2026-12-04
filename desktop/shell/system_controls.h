#pragma once

#include <QList>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>
#include <functional>

namespace screw::shell {

/// Wi-Fi, airplane mode and battery saver through the tools Ubuntu ships: `nmcli` (NetworkManager) and
/// `powerprofilesctl` (power-profiles-daemon). Every command runs asynchronously with a timeout. A missing tool means
/// the feature reports "unavailable" (with the reason) instead of showing invented state.
/// Wi-Fi passwords are sent to nmcli on stdin (`--ask`), never on the command line.
class SystemControls : public QObject {
  Q_OBJECT
 public:
  struct Tools {
    QString nmcli;             ///< Empty = look up in PATH.
    QString powerprofilesctl;  ///< Empty = look up in PATH.
  };
  struct WifiNetwork {
    QString ssid;
    int signal = 0;
    QString security;  ///< Empty = open network.
    bool active = false;
  };

  explicit SystemControls(Tools tools = {}, QObject* parent = nullptr);
  ~SystemControls() override;

  bool networkAvailable() const noexcept { return !nmcli_.isEmpty(); }
  bool powerProfilesAvailable() const noexcept { return !ppctl_.isEmpty(); }
  /// True once `nmcli` has answered at least once (until then the state is unknown).
  bool networkKnown() const noexcept { return networkKnown_; }
  bool wifiEnabled() const noexcept { return wifiEnabled_; }
  bool airplane() const noexcept { return networkKnown_ && !wifiEnabled_ && !wwanEnabled_; }
  QString activeSsid() const { return activeSsid_; }
  QList<WifiNetwork> networks() const { return networks_; }
  bool powerProfileKnown() const noexcept { return !profile_.isEmpty(); }
  bool batterySaver() const noexcept { return profile_ == "power-saver"; }
  QString lastError() const { return lastError_; }

  void refresh();                           ///< Radio state, active network, power profile.
  void scan();                              ///< Rescan and update networks().
  void setWifiEnabled(bool on);
  void setAirplane(bool on);                ///< Turns every NetworkManager radio off/on (Wi-Fi and mobile broadband).
  void connectTo(const QString& ssid, const QString& password);
  void disconnectWifi();
  void setBatterySaver(bool on);

  // nmcli "terse" parsing: fields separated by ':' with "\:" and "\\" escapes.
  static QStringList splitTerse(const QString& line);
  static QList<WifiNetwork> parseWifiList(const QString& output);  ///< Sorted: active first, then strongest; duplicates merged.

 signals:
  void changed();
  void networksChanged();
  void connectFinished(const QString& ssid, bool ok, const QString& message);
  void failed(const QString& message);

 private:
  using Callback = std::function<void(bool ok, const QString& output)>;
  void run(const QString& program, const QStringList& args, const QByteArray& input, Callback cb);
  void nm(const QStringList& args, Callback cb, const QByteArray& input = {}) { run(nmcli_, args, input, std::move(cb)); }

  QString nmcli_, ppctl_;
  bool networkKnown_ = false, wifiEnabled_ = false, wwanEnabled_ = false;
  QString activeSsid_, profile_, lastError_;
  QList<WifiNetwork> networks_;
};

/// Screen backlight through sysfs (`/sys/class/backlight/*`). Writing needs permission (a udev rule or a seat helper);
/// when it is missing, `writable()` is false and the UI says so. Never sets the screen fully dark.
class BrightnessControl {
 public:
  explicit BrightnessControl(QString sysRoot = "/sys") : root_(std::move(sysRoot)) {}
  bool available() const;  ///< A backlight device exists.
  bool writable() const;
  int percent() const;      ///< -1 if unavailable.
  QString device() const;
  /// Returns an empty string on success, otherwise the reason it failed.
  QString setPercent(int percent);

 private:
  QString root_;
};

}  // namespace screw::shell
