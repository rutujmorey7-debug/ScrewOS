// Bluetooth & devices: Bluetooth power, scanning, pairing and connections through bluetoothctl (BlueZ).
#include <QPushButton>
#include <QSet>
#include <QTimer>

#include "../shell_context.h"
#include "../sound_player.h"
#include "bluetooth_control.h"
#include "page_helpers.h"
#include "settings_pages.h"

namespace screw::settings {

using shell::ShellContext;

namespace {

QString kind(const QString& icon) {
  if (icon.contains("audio") || icon.contains("headset") || icon.contains("headphones")) return "Audio";
  if (icon.contains("input-keyboard")) return "Keyboard";
  if (icon.contains("input-mouse")) return "Mouse";
  if (icon.contains("input-gaming")) return "Game controller";
  if (icon.contains("phone")) return "Phone";
  if (icon.contains("computer")) return "Computer";
  return "Bluetooth device";
}

class BluetoothPage : public RebuildPage {
 public:
  BluetoothPage(ShellContext& ctx, QString program) : RebuildPage("Bluetooth & devices", "Turn Bluetooth on, find devices and manage the ones you have paired."), ctx_(ctx), bt_(std::move(program), this) {
    connect(&bt_, &BluetoothControl::refreshed, this, [this] { rebuild(); });
    connect(&bt_, &BluetoothControl::applied, this, [this](bool ok, const QString& err) {
      busy_.clear();
      if (!ok) {
        SettingsDialog::error(this, "Bluetooth", err);
        ctx_.sounds()->play(shell::SoundPlayer::Event::Error);
      }
    });
    poll_.setInterval(6000);
    connect(&poll_, &QTimer::timeout, this, [this] {
      if (busy_.isEmpty() && !bt_.scanning()) bt_.refresh();
    });
    rebuild();
  }
  void refresh() override { bt_.refresh(); }

 protected:
  void showEvent(QShowEvent* e) override {
    RebuildPage::showEvent(e);
    poll_.start();
  }
  void hideEvent(QHideEvent* e) override {
    RebuildPage::hideEvent(e);
    poll_.stop();
  }

 private:
  void rebuild() {
    clearContent();
    if (!bt_.known()) {
      addNote("Bluetooth is not available", bt_.unavailableReason());
      return;
    }
    // A device that just connected or disconnected gets the same sound as in the Sound page.
    QSet<QString> connected;
    for (const BtDevice& d : bt_.devices())
      if (d.connected) connected.insert(d.mac);
    if (haveSeen_) {
      if (!(connected - lastConnected_).isEmpty()) ctx_.sounds()->play(shell::SoundPlayer::Event::DeviceAdded);
      else if (!(lastConnected_ - connected).isEmpty()) ctx_.sounds()->play(shell::SoundPlayer::Event::DeviceRemoved);
    }
    lastConnected_ = connected;
    haveSeen_ = true;

    auto* on = new SettingsToggle(host_);
    on->setObjectName("btPower");
    on->setCheckedSilently(bt_.powered());
    connect(on, &QAbstractButton::toggled, this, [this](bool v) {
      const QString e = bt_.setPowered(v);
      if (!e.isEmpty()) SettingsDialog::error(this, "Bluetooth", e);
    });
    addRow("Bluetooth", bt_.powered() ? "On  -  visible as \"" + bt_.adapterName() + "\"" : "Off", on);
    if (!bt_.powered()) return;

    auto* scan = new QPushButton(bt_.scanning() ? "Scanning..." : "Scan", host_);
    scan->setObjectName("btScan");
    scan->setEnabled(!bt_.scanning());
    connect(scan, &QPushButton::clicked, this, [this] {
      const QString e = bt_.scan();
      if (!e.isEmpty()) SettingsDialog::error(this, "Bluetooth", e);
    });
    addRow("Add a device", "Searches for nearby devices for a few seconds. Put the device in pairing mode first.", scan);

    addLabel("My devices");
    bool any = false;
    for (const BtDevice& d : bt_.devices()) {
      if (!d.paired) continue;
      any = true;
      auto* box = new QWidget(host_);
      auto* hl = new QHBoxLayout(box);
      hl->setContentsMargins(0, 0, 0, 0);
      auto* c = new QPushButton(d.connected ? "Disconnect" : "Connect", box);
      c->setObjectName((d.connected ? "bt-disconnect:" : "bt-connect:") + d.mac);
      c->setEnabled(busy_.isEmpty());
      connect(c, &QPushButton::clicked, this, [this, d] {
        busy_ = d.mac;
        const QString e = bt_.connectDevice(d.mac, !d.connected);
        if (!e.isEmpty()) {
          busy_.clear();
          SettingsDialog::error(this, "Bluetooth", e);
        }
      });
      auto* r = new QPushButton("Remove", box);
      r->setObjectName("bt-remove:" + d.mac);
      connect(r, &QPushButton::clicked, this, [this, d] {
        if (SettingsDialog::confirm(this, "Remove device", "Remove \"" + d.name + "\"? You will need to pair it again.", "Remove", true)) {
          const QString e = bt_.remove(d.mac);
          if (!e.isEmpty()) SettingsDialog::error(this, "Bluetooth", e);
        }
      });
      hl->addWidget(c);
      hl->addWidget(r);
      addRow(d.name, kind(d.icon) + (d.connected ? "  -  Connected" : "  -  Paired") + "  -  " + d.mac, box);
    }
    if (!any) addLabel("No paired devices.", "muted");

    addLabel("Available devices");
    any = false;
    for (const BtDevice& d : bt_.devices()) {
      if (d.paired) continue;
      any = true;
      auto* p = new QPushButton("Pair", host_);
      p->setObjectName("bt-pair:" + d.mac);
      p->setEnabled(busy_.isEmpty());
      connect(p, &QPushButton::clicked, this, [this, d] {
        busy_ = d.mac;
        const QString e = bt_.pair(d.mac);
        if (!e.isEmpty()) {
          busy_.clear();
          SettingsDialog::error(this, "Bluetooth", e);
        }
      });
      addRow(d.name, kind(d.icon) + "  -  " + d.mac, p);
    }
    if (!any) addLabel("No other devices found. Press Scan.", "muted");
  }

  ShellContext& ctx_;
  BluetoothControl bt_;
  QTimer poll_;
  QString busy_;
  QSet<QString> lastConnected_;
  bool haveSeen_ = false;
};

}  // namespace

SettingsPage* createBluetoothPage(ShellContext& c, const QString& program) { return new BluetoothPage(c, program); }

void registerBluetoothPages(Catalog& c) {
  c.add({"devices.bluetooth", "Bluetooth & Devices", "Bluetooth & devices", "Bluetooth power, pairing and connections", {"bluetooth", "pair", "headphones", "speaker", "wireless", "mouse", "keyboard", "controller", "phone"},
         {{"Bluetooth", {"on", "off", "power"}}, {"Add a device", {"scan", "pair", "discover"}}, {"My devices", {"paired", "connect", "disconnect", "remove"}}, {"Available devices", {"pair", "nearby"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new BluetoothPage(ctx, {}); }});
}

}  // namespace screw::settings
