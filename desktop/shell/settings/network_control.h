#pragma once

#include <QList>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>

namespace screw::settings {

struct NetDevice {
  QString name, type, state, connection;  ///< type: ethernet, wifi, loopback, bridge, ...
  bool connected() const { return state.startsWith("connected"); }
};

struct NetProfile {
  QString name, uuid, type, device;  ///< type: 802-11-wireless, 802-3-ethernet, vpn, wireguard, ...; device non-empty = active
  bool active() const { return !device.isEmpty(); }
  bool isVpn() const { return type == "vpn" || type == "wireguard"; }
  bool isWifi() const { return type == "802-11-wireless"; }
};

struct NetDeviceInfo {
  QString name, type, state, connection, hwAddress, mtu, gateway;
  QStringList ipv4, ipv6, dns;
};

/// NetworkManager (`nmcli`) beyond what the quick settings need: devices, saved profiles (Wi-Fi, Ethernet, VPN), device
/// details and profile/device actions. Asynchronous; nothing is invented when NetworkManager is missing or not running.
/// Only profile UUIDs and known device names are ever passed to nmcli.
class NetControl : public QObject {
  Q_OBJECT
 public:
  explicit NetControl(QString nmcli = {}, QObject* parent = nullptr);

  bool toolInstalled() const noexcept { return !program_.isEmpty(); }
  bool known() const noexcept { return known_; }
  QString unavailableReason() const { return reason_; }
  const QList<NetDevice>& devices() const noexcept { return devices_; }
  const QList<NetProfile>& profiles() const noexcept { return profiles_; }
  const QMap<QString, NetDeviceInfo>& details() const noexcept { return details_; }
  bool hasDevice(const QString& type) const;

  void refresh();         ///< Devices and saved profiles.
  void loadDetails();     ///< IP, DNS, gateway, MAC of every non-loopback device (after refresh()).
  QString activate(const QString& uuid);
  QString deactivate(const QString& uuid);
  QString forget(const QString& uuid);                      ///< Deletes a saved profile.
  QString connectDevice(const QString& device, bool on);    ///< Ethernet connect / disconnect.

  static QList<NetDevice> parseDevices(const QString& terse);
  static QList<NetProfile> parseProfiles(const QString& terse);
  static QMap<QString, NetDeviceInfo> parseDeviceShow(const QString& terse);
  static bool validUuid(const QString& s);

 signals:
  void refreshed();
  void detailsReady();
  void applied(bool ok, const QString& error);

 private:
  QString send(const QStringList& args);
  QString program_, reason_;
  bool known_ = false;
  QList<NetDevice> devices_;
  QList<NetProfile> profiles_;
  QMap<QString, NetDeviceInfo> details_;
};

}  // namespace screw::settings
