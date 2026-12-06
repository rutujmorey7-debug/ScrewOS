// Network & Internet pages: Wi-Fi, Ethernet, VPN, Airplane mode, Advanced. Everything comes from NetworkManager (nmcli).
#include <QPushButton>
#include <QTimer>

#include "../shell_context.h"
#include "../sound_player.h"
#include "../system_controls.h"
#include "network_control.h"
#include "page_helpers.h"
#include "settings_pages.h"

namespace screw::settings {

using shell::ShellContext;
using shell::SystemControls;

namespace {

QString joinOrDash(const QStringList& l) { return l.isEmpty() ? QString("None") : l.join(", "); }

void addDeviceInfo(DeviceInformationCard* card, const NetDeviceInfo& i) {
  card->addRow("Status", i.state.isEmpty() ? "Unknown" : i.state);
  card->addRow("Connection", i.connection.isEmpty() ? "None" : i.connection);
  card->addRow("MAC address", i.hwAddress.isEmpty() ? "Unknown" : i.hwAddress);
  card->addRow("IPv4 address", joinOrDash(i.ipv4));
  card->addRow("IPv6 address", joinOrDash(i.ipv6));
  card->addRow("Gateway", i.gateway.isEmpty() ? "None" : i.gateway);
  card->addRow("DNS servers", joinOrDash(i.dns));
  card->addRow("MTU", i.mtu.isEmpty() ? "Unknown" : i.mtu);
}

/// Base for the pages that need NetworkManager's device/profile list.
class NetPage : public RebuildPage {
 public:
  NetPage(ShellContext& ctx, const QString& title, const QString& description, QString nmcli)
      : RebuildPage(title, description), ctx_(ctx), nmcli_(nmcli), net_(nmcli, this) {
    connect(&net_, &NetControl::refreshed, this, [this] { rebuild(); });
    connect(&net_, &NetControl::detailsReady, this, [this] { rebuild(); });
    connect(&net_, &NetControl::applied, this, [this](bool ok, const QString& err) {
      if (!ok) {
        SettingsDialog::error(this, "Network change failed", err);
        ctx_.sounds()->play(shell::SoundPlayer::Event::Error);
      }
    });
    poll_.setInterval(8000);
    connect(&poll_, &QTimer::timeout, this, [this] { refresh(); });
  }
  void refresh() override {
    net_.refresh();
    if (wantDetails()) net_.loadDetails();
  }

 protected:
  void showEvent(QShowEvent* e) override {
    RebuildPage::showEvent(e);
    poll_.start();
  }
  void hideEvent(QHideEvent* e) override {
    RebuildPage::hideEvent(e);
    poll_.stop();
  }
  virtual bool wantDetails() const { return false; }
  virtual void build() = 0;
  void rebuild() {
    clearContent();
    if (!net_.known()) {
      addNote("Network settings are not available", net_.unavailableReason());
      return;
    }
    build();
  }
  ShellContext& ctx_;
  QString nmcli_;
  NetControl net_;
  QTimer poll_;
};

// ---- Wi-Fi ---------------------------------------------------------------------------------------------

class WifiPage : public NetPage {
 public:
  WifiPage(ShellContext& ctx, QString nmcli) : NetPage(ctx, "Wi-Fi", "Connect to wireless networks and manage saved ones.", nmcli), sc_(SystemControls::Tools{nmcli, {}}, this) {
    connect(&sc_, &SystemControls::networksChanged, this, [this] { rebuild(); });
    connect(&sc_, &SystemControls::changed, this, [this] {
      if (!rebuilding_) rebuild();
    });
    connect(&sc_, &SystemControls::failed, this, [this](const QString& m) { SettingsDialog::error(this, "Wi-Fi", m); });
    connect(&sc_, &SystemControls::connectFinished, this, [this](const QString& ssid, bool ok, const QString& msg) {
      busySsid_.clear();
      if (!ok) {
        SettingsDialog::error(this, "Could not connect to " + ssid, msg.isEmpty() ? "The connection failed." : msg);
        ctx_.sounds()->play(shell::SoundPlayer::Event::Error);
      } else ctx_.sounds()->play(shell::SoundPlayer::Event::DeviceAdded);
      net_.refresh();
    });
  }
  void refresh() override {
    NetPage::refresh();
    sc_.refresh();
  }

 protected:
  void build() override {
    rebuilding_ = true;
    if (!net_.hasDevice("wifi")) {
      addNote("No Wi-Fi adapter found", "This device has no wireless adapter that NetworkManager can use.");
      rebuilding_ = false;
      return;
    }
    auto* on = new SettingsToggle(host_);
    on->setObjectName("wifiToggle");
    on->setCheckedSilently(sc_.wifiEnabled());
    connect(on, &QAbstractButton::toggled, this, [this](bool v) { sc_.setWifiEnabled(v); });
    addRow("Wi-Fi", sc_.wifiEnabled() ? (sc_.activeSsid().isEmpty() ? "On, not connected" : "Connected to " + sc_.activeSsid()) : "Off", on);
    if (sc_.wifiEnabled()) {
      auto* scan = new QPushButton("Scan", host_);
      scan->setObjectName("scanWifi");
      connect(scan, &QPushButton::clicked, this, [this] { sc_.scan(); });
      addRow("Look for networks", "Searches for nearby wireless networks.", scan);
      addLabel("Available networks");
      const auto nets = sc_.networks();
      if (nets.isEmpty()) addLabel("No networks found yet. Press Scan.", "muted");
      for (const auto& n : nets) addNetwork(n);
    }
    addLabel("Saved networks");
    bool any = false;
    for (const NetProfile& p : net_.profiles()) {
      if (!p.isWifi()) continue;
      any = true;
      auto* forget = new QPushButton("Forget", host_);
      forget->setObjectName("forget:" + p.name);
      connect(forget, &QPushButton::clicked, this, [this, p] {
        if (SettingsDialog::confirm(this, "Forget network", "Forget \"" + p.name + "\"? You will need the password to join it again.", "Forget", true)) {
          const QString e = net_.forget(p.uuid);
          if (!e.isEmpty()) SettingsDialog::error(this, "Cannot forget network", e);
        }
      });
      addRow(p.name, p.active() ? "Connected" : "Saved", forget);
    }
    if (!any) addLabel("No saved networks.", "muted");
    rebuilding_ = false;
  }

 private:
  bool isSaved(const QString& ssid) const {
    for (const NetProfile& p : net_.profiles())
      if (p.isWifi() && p.name == ssid) return true;
    return false;
  }
  void addNetwork(const SystemControls::WifiNetwork& n) {
    auto* b = new QPushButton(n.active ? "Disconnect" : "Connect", host_);
    b->setObjectName((n.active ? "disconnect:" : "connect:") + n.ssid);
    b->setEnabled(busySsid_.isEmpty());
    connect(b, &QPushButton::clicked, this, [this, n] {
      if (n.active) {
        sc_.disconnectWifi();
        return;
      }
      QString password;
      if (!n.security.isEmpty() && !isSaved(n.ssid)) {
        if (!SettingsDialog::askPassword(this, "Connect to " + n.ssid, "Password for \"" + n.ssid + "\" (" + n.security + "):", &password) || password.isEmpty()) return;
      }
      busySsid_ = n.ssid;
      sc_.connectTo(n.ssid, password);
      rebuild();
    });
    const QString detail = QString("Signal %1%  -  %2").arg(n.signal).arg(n.security.isEmpty() ? "Open (no password)" : n.security) + (isSaved(n.ssid) ? "  -  Saved" : "") + (busySsid_ == n.ssid ? "  -  Connecting..." : "");
    addRow(n.ssid, detail, b);
  }
  SystemControls sc_;
  QString busySsid_;
  bool rebuilding_ = false;
};

// ---- Ethernet ------------------------------------------------------------------------------------------

class EthernetPage : public NetPage {
 public:
  EthernetPage(ShellContext& ctx, QString nmcli) : NetPage(ctx, "Ethernet", "Wired network adapters and their connection details.", nmcli) {}

 protected:
  bool wantDetails() const override { return true; }
  void build() override {
    bool any = false;
    for (const NetDevice& d : net_.devices()) {
      if (d.type != "ethernet") continue;
      any = true;
      auto* card = new DeviceInformationCard(d.name, host_);
      addDeviceInfo(card, net_.details().contains(d.name) ? net_.details().value(d.name) : NetDeviceInfo{d.name, d.type, d.state, d.connection, {}, {}, {}, {}, {}, {}});
      layout_->addWidget(card);
      const bool managed = d.state != "unmanaged" && d.state != "unavailable";
      auto* b = new QPushButton(d.connected() ? "Disconnect" : "Connect", host_);
      b->setObjectName((d.connected() ? "eth-disconnect:" : "eth-connect:") + d.name);
      b->setEnabled(managed);
      connect(b, &QPushButton::clicked, this, [this, d] {
        const QString e = net_.connectDevice(d.name, !d.connected());
        if (!e.isEmpty()) SettingsDialog::error(this, "Cannot change connection", e);
      });
      addRow(d.connected() ? "Connected" : "Not connected",
             d.state == "unmanaged"      ? "NetworkManager does not manage this adapter."
             : d.state == "unavailable" ? "The cable is unplugged or the adapter is off."
                                         : "Connect or disconnect this adapter.",
             b);
    }
    if (!any) addNote("No Ethernet adapter found", "NetworkManager reports no wired network adapter.");
  }
};

// ---- VPN -----------------------------------------------------------------------------------------------

class VpnPage : public NetPage {
 public:
  VpnPage(ShellContext& ctx, QString nmcli) : NetPage(ctx, "VPN", "Connect to VPN profiles that NetworkManager knows (OpenVPN, WireGuard, ...).", nmcli) {}

 protected:
  void build() override {
    bool any = false;
    for (const NetProfile& p : net_.profiles()) {
      if (!p.isVpn()) continue;
      any = true;
      auto* b = new QPushButton(p.active() ? "Disconnect" : "Connect", host_);
      b->setObjectName((p.active() ? "vpn-disconnect:" : "vpn-connect:") + p.name);
      connect(b, &QPushButton::clicked, this, [this, p] {
        const QString e = p.active() ? net_.deactivate(p.uuid) : net_.activate(p.uuid);
        if (!e.isEmpty()) SettingsDialog::error(this, "Cannot change VPN", e);
      });
      addRow(p.name, QString(p.type == "wireguard" ? "WireGuard" : "VPN") + (p.active() ? "  -  Connected" : "  -  Not connected"), b);
    }
    if (!any)
      addNote("No VPN profiles", "NetworkManager has no VPN profile. Import one with: nmcli connection import type wireguard file <file> "
                                 "(or type openvpn). Creating profiles from this page is not supported yet.");
  }
};

// ---- Airplane mode -------------------------------------------------------------------------------------

class AirplanePage : public NetPage {
 public:
  AirplanePage(ShellContext& ctx, QString nmcli) : NetPage(ctx, "Airplane mode", "Turn off wireless radios.", nmcli), sc_(SystemControls::Tools{nmcli, {}}, this) {
    connect(&sc_, &SystemControls::changed, this, [this] { rebuild(); });
    connect(&sc_, &SystemControls::failed, this, [this](const QString& m) { SettingsDialog::error(this, "Airplane mode", m); });
  }
  void refresh() override {
    NetPage::refresh();
    sc_.refresh();
  }

 protected:
  void build() override {
    auto* on = new SettingsToggle(host_);
    on->setObjectName("airplaneToggle");
    on->setCheckedSilently(sc_.airplane());
    connect(on, &QAbstractButton::toggled, this, [this](bool v) { sc_.setAirplane(v); });
    addRow("Airplane mode", "Turns off Wi-Fi and mobile broadband through NetworkManager. Bluetooth is controlled on its own page.", on);
    auto* info = new DeviceInformationCard("Radios", host_);
    info->addRow("Wi-Fi adapter", net_.hasDevice("wifi") ? "Present" : "Not found");
    info->addRow("Wi-Fi", !net_.hasDevice("wifi") ? "No adapter" : (sc_.wifiEnabled() ? "On" : "Off"));
    layout_->addWidget(info);
  }

 private:
  SystemControls sc_;
};

// ---- Advanced ------------------------------------------------------------------------------------------

class AdvancedNetPage : public NetPage {
 public:
  AdvancedNetPage(ShellContext& ctx, QString nmcli) : NetPage(ctx, "Advanced network settings", "All network adapters with their addresses and DNS servers.", nmcli) {}

 protected:
  bool wantDetails() const override { return true; }
  void build() override {
    bool any = false;
    for (const NetDevice& d : net_.devices()) {
      if (d.type == "loopback") continue;
      any = true;
      auto* card = new DeviceInformationCard(d.name + "  (" + d.type + ")", host_);
      addDeviceInfo(card, net_.details().contains(d.name) ? net_.details().value(d.name) : NetDeviceInfo{d.name, d.type, d.state, d.connection, {}, {}, {}, {}, {}, {}});
      layout_->addWidget(card);
    }
    if (!any) addNote("No network adapters", "NetworkManager reports no adapters besides the loopback interface.");
  }
};

}  // namespace

SettingsPage* createWifiPage(ShellContext& c, const QString& p) { return new WifiPage(c, p); }
SettingsPage* createEthernetPage(ShellContext& c, const QString& p) { return new EthernetPage(c, p); }
SettingsPage* createVpnPage(ShellContext& c, const QString& p) { return new VpnPage(c, p); }
SettingsPage* createAirplanePage(ShellContext& c, const QString& p) { return new AirplanePage(c, p); }
SettingsPage* createAdvancedNetworkPage(ShellContext& c, const QString& p) { return new AdvancedNetPage(c, p); }

void registerNetworkPages(Catalog& c) {
  const QString cat = "Network & Internet";
  c.add({"network.wifi", cat, "Wi-Fi", "Wireless networks", {"wireless", "wlan", "internet", "password", "ssid", "network"},
         {{"Wi-Fi", {"wireless", "on", "off"}}, {"Look for networks", {"scan", "search"}}, {"Available networks", {"connect"}}, {"Saved networks", {"forget", "remembered"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new WifiPage(ctx, {}); }});
  c.add({"network.ethernet", cat, "Ethernet", "Wired connections", {"cable", "lan", "wired", "ip address"},
         {{"Ethernet adapters", {"wired", "lan"}}}, [](ShellContext& ctx) -> SettingsPage* { return new EthernetPage(ctx, {}); }});
  c.add({"network.vpn", cat, "VPN", "VPN profiles", {"wireguard", "openvpn", "tunnel", "private network"},
         {{"VPN connections", {"wireguard", "openvpn"}}}, [](ShellContext& ctx) -> SettingsPage* { return new VpnPage(ctx, {}); }});
  c.add({"network.airplane", cat, "Airplane mode", "Turn off wireless radios", {"flight", "radio", "wireless off"},
         {{"Airplane mode", {"flight mode", "radios off"}}}, [](ShellContext& ctx) -> SettingsPage* { return new AirplanePage(ctx, {}); }});
  c.add({"network.advanced", cat, "Advanced network settings", "Adapters, addresses and DNS", {"ip", "dns", "gateway", "mac address", "mtu", "ipv6", "adapter"},
         {{"IP address", {"ipv4", "ipv6"}}, {"DNS servers", {"dns"}}, {"MAC address", {"hardware address"}}}, [](ShellContext& ctx) -> SettingsPage* { return new AdvancedNetPage(ctx, {}); }});
}

}  // namespace screw::settings
