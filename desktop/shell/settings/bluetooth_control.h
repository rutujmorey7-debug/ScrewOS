#pragma once

#include <QList>
#include <QObject>
#include <QString>

namespace screw::settings {

struct BtDevice {
  QString mac, name, icon;
  bool paired = false, connected = false, trusted = false;
};

/// Bluetooth through `bluetoothctl` (BlueZ). Asynchronous one-shot commands. Without the tool, the service or an adapter,
/// `known()` is false and `unavailableReason()` says which. Only validated MAC addresses reach the command line.
class BluetoothControl : public QObject {
  Q_OBJECT
 public:
  explicit BluetoothControl(QString program = {}, QObject* parent = nullptr);

  bool toolInstalled() const noexcept { return !program_.isEmpty(); }
  bool known() const noexcept { return known_; }
  QString unavailableReason() const { return reason_; }
  bool powered() const noexcept { return powered_; }
  bool scanning() const noexcept { return scanning_; }
  QString adapterName() const { return adapter_; }
  const QList<BtDevice>& devices() const noexcept { return devices_; }

  void refresh();
  QString setPowered(bool on);
  QString scan(int seconds = 8);  ///< Discovers for a few seconds, then refreshes the list.
  QString pair(const QString& mac);        ///< pair + trust + connect
  QString connectDevice(const QString& mac, bool on);
  QString remove(const QString& mac);

  static bool validMac(const QString& mac);
  struct Controller {
    bool present = false, powered = false, discovering = false;
    QString name;
  };
  static Controller parseShow(const QString& text);
  static QList<BtDevice> parseDevices(const QString& text);              ///< "Device AA:.. Name" lines
  static void parseInfo(const QString& text, BtDevice& d);

 signals:
  void refreshed();
  void applied(bool ok, const QString& error);

 private:
  QString send(const QStringList& args, int timeoutMs = 30000);
  void loadInfos(int index);
  QString program_, reason_, adapter_;
  bool known_ = false, powered_ = false, scanning_ = false;
  QList<BtDevice> devices_;
};

}  // namespace screw::settings
