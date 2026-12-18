// Phase 5 pages: Privacy & Security (Firewall, Device security), Updates & Recovery, Gaming, Accessibility, Developer > Environment
// variables. Every control calls a real service (the admin helper, apt, nftables files, the theme manager, environment.d); anything the
// system cannot do is reported as such instead of being offered.
#include <QComboBox>
#include <QDateTime>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStandardPaths>

#include "../shell_context.h"
#include "../tool_runner.h"
#include "dev_tools.h"
#include "page_helpers.h"
#include "phase5.h"
#include "settings_catalog.h"
#include "settings_pages.h"

namespace screw::settings {
using shell::ShellContext;
namespace {

QWidget* row(QWidget* parent, std::initializer_list<QWidget*> ws) {
  auto* w = new QWidget(parent);
  auto* h = new QHBoxLayout(w);
  h->setContentsMargins(0, 0, 0, 0);
  for (QWidget* c : ws) h->addWidget(c);
  return w;
}

// ---- Firewall ---------------------------------------------------------------------------------------------------------------------
class FirewallPage : public RebuildPage {
 public:
  FirewallPage()
      : RebuildPage("Firewall", "Blocks unsolicited incoming connections with nftables. Outgoing connections are never blocked.") {
    admin_ = new AdminClient(this);
    connect(admin_, &AdminClient::finished, this, [this](bool ok, const QString& msg) {
      busy_ = false;
      status_ = ok ? "Done." : msg;
      ok_ = ok;
      if (!ok) SettingsDialog::error(this, "Firewall", msg);
      build();
    });
    build();
  }
  void refresh() override { if (!busy_) build(); }

 private:
  void run(const QString& op, const QStringList& args) {
    busy_ = true;
    status_ = "Working…";
    ok_ = true;
    if (!admin_->run(op, args)) { busy_ = false; status_ = "Another administrative action is already running."; ok_ = false; }
    build();
  }
  void build() {
    clearContent();
    const FirewallState st = readFirewallState();
    if (!st.nftPresent) {
      addNote("Firewall not available", "nftables (the nft program) is not installed on this system, so the firewall cannot be turned on.");
      return;
    }
    auto* toggle = new QPushButton(st.enabled ? "Turn off" : "Turn on", host_);
    toggle->setObjectName("firewallToggle");
    toggle->setEnabled(!busy_);
    connect(toggle, &QPushButton::clicked, this, [this, on = !st.enabled] {
      if (on && !SettingsDialog::confirm(this, "Turn on the firewall", "Incoming connections that are not on the allowed list will be blocked (for example SSH or file sharing to this computer). Outgoing connections are not affected.\n\nAdministrator permission is required.", "Turn on", false)) return;
      run("firewall-set", {on ? "on" : "off"});
    });
    addRow(st.enabled ? "Firewall is on" : "Firewall is off",
           st.enabled ? "Incoming connections are blocked unless listed below. The rules are loaded again at every start." : "All incoming connections are allowed.", toggle);
    if (!status_.isEmpty()) addNote(ok_ ? "Status" : "Last action failed", status_);

    addLabel("Allowed incoming ports");
    if (st.ports.isEmpty()) addNote("No ports allowed", "Nothing is allowed in from other computers, apart from replies to your own connections, ping and DHCP.");
    for (const auto& p : st.ports) {
      auto* rm = new QPushButton("Remove", host_);
      rm->setEnabled(!busy_);
      connect(rm, &QPushButton::clicked, this, [this, p] { run("firewall-port", {"del", p.first, QString::number(p.second)}); });
      addRow(p.first.toUpper() + " port " + QString::number(p.second), "Incoming connections to this port are allowed.", rm);
    }
    auto* proto = new QComboBox(host_);
    proto->addItems({"tcp", "udp"});
    auto* port = new QLineEdit(host_);
    port->setPlaceholderText("Port (1-65535)");
    port->setMaxLength(5);
    port->setObjectName("firewallPort");
    auto* add = new QPushButton("Allow", host_);
    add->setEnabled(!busy_);
    connect(add, &QPushButton::clicked, this, [this, proto, port] {
      if (!validFirewallPort(proto->currentText(), port->text().trimmed())) { SettingsDialog::error(this, "Firewall", "Enter a port number between 1 and 65535."); return; }
      run("firewall-port", {"add", proto->currentText(), QString::number(port->text().trimmed().toInt())});
    });
    addRow("Allow a port", "Opens one incoming port. Only open ports for services you run on purpose.", row(host_, {proto, port, add}));
    addNote("What this does not do", "Only incoming traffic is filtered; there are no per-application rules. This page shows the saved setting; the live rules cannot be read without administrator permission.");
  }
  AdminClient* admin_;
  QString status_;
  bool busy_ = false, ok_ = true;
};

// ---- Device security -----------------------------------------------------------------------------------------------------------------
class SecurityPage : public RebuildPage {
 public:
  SecurityPage() : RebuildPage("Device security", "What this computer reports about its own protection. These are status readouts, not switches.") { load(); }
  void refresh() override { load(); }

 private:
  void load() {
    shell::runTool(this, QStandardPaths::findExecutable("lsblk"), {"-J", "-o", "NAME,TYPE"}, 10000, [this](const shell::ToolResult& r) {
      crypt_ = r.started && r.ok ? countCryptDevices(r.output.toUtf8()) : -1;
      build();
    });
  }
  void build() {
    clearContent();
    const FirewallState fw = readFirewallState();
    addNote("Firewall", !fw.nftPresent ? "Not available (nftables is not installed)." : fw.enabled ? "On. Manage it under Privacy & Security > Firewall." : "Off. Manage it under Privacy & Security > Firewall.");
    QString sb;
    switch (readSecureBoot()) {
      case SecureBoot::NotEfi: sb = "Not applicable: this computer started in legacy BIOS mode."; break;
      case SecureBoot::Unknown: sb = "Unknown: the firmware did not report a Secure Boot state."; break;
      case SecureBoot::Enabled: sb = "On."; break;
      case SecureBoot::Disabled: sb = "Off."; break;
    }
    addNote("Secure Boot", sb);
    addNote("Disk encryption", crypt_ < 0 ? "Could not be determined (lsblk is not available)." : crypt_ == 0 ? "No encrypted (LUKS/dm-crypt) volumes are open on this computer." : QString::number(crypt_) + " encrypted volume(s) are open.");
    const int cams = videoDeviceCount();
    addNote("Camera", cams == 0 ? "No camera was detected." : QString::number(cams) + " video device(s) detected. SCREW OS has no per-app camera permission system; any app you run can use it.");
    addNote("Microphone and sound", soundCardPresent() ? "A sound card is present. Any app you run can record from it; there is no per-app permission system." : "No sound card was detected.");
    addNote("Location", locationServicePresent() ? "A location service (GeoClue) is installed." : "No location service is installed, so apps cannot ask this computer for its location.");
  }
  int crypt_ = -1;
};

// ---- Updates ------------------------------------------------------------------------------------------------------------------------
class UpdatesPage : public RebuildPage {
 public:
  UpdatesPage() : RebuildPage("Software updates", "Updates come from the Ubuntu package archive through apt. Installing needs administrator permission.") {
    admin_ = new AdminClient(this);
    connect(admin_, &AdminClient::output, this, [this](const QString& l) { lastLine_ = l.trimmed().isEmpty() ? lastLine_ : l.trimmed(); });
    connect(admin_, &AdminClient::finished, this, [this](bool ok, const QString& msg) {
      const bool wasUpgrade = upgrading_;
      busy_ = false;
      upgrading_ = false;
      status_ = ok ? (wasUpgrade ? "Updates installed." : "Package lists refreshed.") : msg;
      ok_ = ok;
      if (!ok) SettingsDialog::error(this, "Updates", msg);
      list();
    });
    list();
  }
  void refresh() override { if (!busy_) list(); }

 private:
  void list() {
    const QString apt = QStandardPaths::findExecutable("apt");
    if (apt.isEmpty()) { listed_ = false; build(); return; }
    shell::runTool(this, apt, {"list", "--upgradable"}, 30000, [this](const shell::ToolResult& r) {
      listed_ = r.started && r.ok;
      updates_ = listed_ ? parseUpgradable(r.output) : QList<Upgradable>();
      build();
    });
  }
  void start(const QString& op, bool upgrade) {
    busy_ = true;
    upgrading_ = upgrade;
    status_ = upgrade ? "Installing updates… this can take a while." : "Checking for updates…";
    ok_ = true;
    if (!admin_->run(op)) { busy_ = false; upgrading_ = false; status_ = "Another administrative action is already running."; ok_ = false; }
    build();
  }
  void build() {
    clearContent();
    if (QStandardPaths::findExecutable("apt").isEmpty()) { addNote("Updates not available", "apt is not installed, so software updates cannot be managed here."); return; }
    auto* check = new QPushButton("Check for updates", host_);
    check->setObjectName("checkUpdates");
    check->setEnabled(!busy_);
    connect(check, &QPushButton::clicked, this, [this] { start("apt-update", false); });
    const qint64 last = lastAptUpdate();
    addRow("Check for updates", last > 0 ? "Package lists last refreshed " + QDateTime::fromSecsSinceEpoch(last).toString("d MMM yyyy, HH:mm") + "." : "Package lists have not been refreshed on this computer yet.", check);
    if (!status_.isEmpty()) addNote(ok_ ? "Status" : "Last action failed", status_);
    if (!listed_) {
      addNote("Update list unavailable", "The list of available updates could not be read.");
    } else if (updates_.isEmpty()) {
      addNote("You're up to date", "No updates are waiting, as of the last time the package lists were refreshed.");
    } else {
      auto* inst = new QPushButton("Install all", host_);
      inst->setObjectName("installUpdates");
      inst->setEnabled(!busy_);
      connect(inst, &QPushButton::clicked, this, [this] {
        if (SettingsDialog::confirm(this, "Install updates", QString::number(updates_.size()) + " package(s) will be upgraded. This needs administrator permission and may take several minutes. Do not turn the computer off while it runs.", "Install", false)) start("apt-upgrade", true);
      });
      addRow(QString::number(updates_.size()) + " update(s) available", "Packages that need new dependencies are held back; this only upgrades what is already installed.", inst);
      int shown = 0;
      for (const Upgradable& u : updates_) {
        if (++shown > 30) { addNote("…and " + QString::number(updates_.size() - 30) + " more", ""); break; }
        addNote(u.name, u.oldVersion + "  →  " + u.newVersion);
      }
    }
    if (rebootRequired()) {
      auto* rb = new QPushButton("Restart now", host_);
      rb->setObjectName("restartNow");
      connect(rb, &QPushButton::clicked, this, [this] {
        if (SettingsDialog::confirm(this, "Restart", "Unsaved work in open apps will be lost.", "Restart", true)) shell::runTool(this, QStandardPaths::findExecutable("systemctl"), {"reboot"}, 10000, [](const shell::ToolResult&) {});
      });
      addRow("Restart required", "Some updates only take effect after a restart.", rb);
    }
  }
  AdminClient* admin_;
  QList<Upgradable> updates_;
  QString status_, lastLine_;
  bool listed_ = false, busy_ = false, upgrading_ = false, ok_ = true;
};

// ---- Recovery -----------------------------------------------------------------------------------------------------------------------
class RecoveryPage : public SettingsPage {
 public:
  explicit RecoveryPage(ShellContext& ctx) : SettingsPage("Recovery", "Start over with the desktop settings, or restart the computer."), ctx_(ctx) {
    auto* reset = new QPushButton("Reset settings", widget());
    reset->setObjectName("resetSettings");
    addSetting("Reset desktop settings", "Returns the theme, taskbar, notifications, clipboard and every other Settings option to its default. Your files, apps and accounts are not touched. A copy of the old settings file is kept next to it with the ending .bak.", reset);
    connect(reset, &QPushButton::clicked, this, [this] {
      if (!SettingsDialog::confirm(this, "Reset desktop settings", "All desktop settings will return to their defaults. A backup of the current settings file is kept (ending in .bak).", "Reset", true)) return;
      QString err;
      if (ctx_.themes().resetAll(&err)) SettingsDialog::error(this, "Reset desktop settings", "Settings were reset. A backup was saved as " + QString::fromStdString(ctx_.themes().configPath()) + ".bak");
      else SettingsDialog::error(this, "Reset desktop settings", "Nothing was reset: " + err);
    });
    auto* restart = new QPushButton("Restart", widget());
    restart->setObjectName("restartButton");
    addSetting("Restart this computer", "Closes all apps and restarts.", restart);
    connect(restart, &QPushButton::clicked, this, [this] {
      if (SettingsDialog::confirm(this, "Restart", "Unsaved work in open apps will be lost.", "Restart", true)) shell::runTool(this, QStandardPaths::findExecutable("systemctl"), {"reboot"}, 10000, [](const shell::ToolResult&) {});
    });
    addSection("Not available in this version");
    addSetting("Reset this PC / reinstall", "SCREW OS cannot reinstall or wipe the system from here. Reinstall by booting the installer medium.", nullptr);
    addSetting("System restore points", "Not implemented. Use the file backups you make yourself; the Windows Compatibility Center can back up its own Wine prefixes.", nullptr);
  }

 private:
  ShellContext& ctx_;
};

// ---- Gaming -------------------------------------------------------------------------------------------------------------------------
class GamingPage : public RebuildPage {
 public:
  GamingPage() : RebuildPage("Gaming", "What this computer has for games. Detection only unless a button is shown.") {
    admin_ = new AdminClient(this);
    connect(admin_, &AdminClient::finished, this, [this](bool ok, const QString& msg) {
      busy_ = false;
      status_ = ok ? "Installed." : msg;
      if (!ok) SettingsDialog::error(this, "Gaming", msg);
      build();
    });
    build();
  }
  void refresh() override { if (!busy_) build(); }

 private:
  QPushButton* installButton(const QString& setId, const QString& label) {
    auto* b = new QPushButton("Install", host_);
    b->setObjectName("install-" + setId);
    b->setEnabled(!busy_);
    connect(b, &QPushButton::clicked, this, [this, setId, label] {
      if (!SettingsDialog::confirm(this, "Install " + label, label + " will be installed from the Ubuntu archive. Administrator permission is required.", "Install", false)) return;
      busy_ = true;
      status_ = "Installing…";
      if (!admin_->run("pkg-install", setId)) { busy_ = false; status_ = "Another administrative action is already running."; }
      build();
    });
    return b;
  }
  void build() {
    clearContent();
    const GamingStatus g = detectGaming("", QStandardPaths::writableLocation(QStandardPaths::HomeLocation));
    if (!status_.isEmpty()) addNote("Status", status_);
    addNote("Graphics", g.gpus.isEmpty() ? "No graphics adapter was reported by the kernel." : g.gpus.join(", "));
    addNote("Vulkan", g.vulkan ? "The Vulkan loader is installed." : "The Vulkan loader (libvulkan) was not found, so Vulkan games and DXVK/Proton will not run.");
    addNote("Controllers", g.controllers.isEmpty() ? "No game controller is connected." : g.controllers.join(", "));
    addNote("Steam", g.steam ? "Steam was found." : "Steam is not installed. It is not part of SCREW OS; install it from steampowered.com or your package source.");
    addNote("Proton", g.protonTools.isEmpty() ? "No Proton builds were found in the Steam folders. SCREW OS only detects Proton; it does not download it." : g.protonTools.join(", "));
    addRow("GameMode", g.gamemode ? "Installed. Start a game with:  gamemoderun <game>  (Steam launch options:  gamemoderun %command%)." : "Not installed. GameMode tunes the CPU governor while a game runs.", g.gamemode ? nullptr : installButton("gamemode", "GameMode"));
    addRow("MangoHud", g.mangohud ? "Installed. Start a game with:  mangohud <game>  to show frame rate and temperatures." : "Not installed. Shows an in-game performance overlay.", g.mangohud ? nullptr : installButton("mangohud", "MangoHud"));
    addNote("Not available", "Per-game profiles, a Game Bar and capture are not implemented.");
  }
  AdminClient* admin_;
  QString status_;
  bool busy_ = false;
};

// ---- Accessibility -------------------------------------------------------------------------------------------------------------------
class AccessibilityPage : public SettingsPage {
 public:
  explicit AccessibilityPage(ShellContext& ctx) : SettingsPage("Accessibility", "Options that change how the desktop is drawn and animated."), ctx_(ctx) {
    size_ = new SettingsSlider(9, 24, " pt", widget());
    size_->setObjectName("textSize");
    addSetting("Text size", "The base font size for the desktop and every SCREW OS app.", size_);
    motion_ = new SettingsToggle(widget());
    motion_->setObjectName("reduceMotion");
    addSetting("Reduce motion", "Removes springs, bounce and large movements; remaining fades are kept very short.", motion_);
    anim_ = new SettingsToggle(widget());
    anim_->setObjectName("animations");
    addSetting("Animation effects", "Turn off to make every animation snap straight to its end state.", anim_);
    transp_ = new SettingsToggle(widget());
    transp_->setObjectName("transparency");
    addSetting("Transparency effects", "Translucent and blurred surfaces. Turning this off gives solid, easier-to-read backgrounds.", transp_);
    connect(size_, &SettingsSlider::valueChanged, this, [this](int v) { change([v](desktop::Theme& t) { t.fontSize = v; }); });
    connect(transp_, &QAbstractButton::toggled, this, [this](bool on) { change([on](desktop::Theme& t) { t.reducedGraphics = !on; }); });
    connect(motion_, &QAbstractButton::toggled, this, [this](bool on) { auto m = ctx_.themes().motion(); m.reducedMotion = on; ctx_.themes().setMotion(m); });
    connect(anim_, &QAbstractButton::toggled, this, [this](bool on) { auto m = ctx_.themes().motion(); m.enabled = on; ctx_.themes().setMotion(m); });
    addSection("Not available in this version");
    addSetting("Screen reader, magnifier, sticky keys, mouse pointer size, colour filters", "SCREW OS does not include these yet, so no controls are shown for them.", nullptr);
    refresh();
  }
  void refresh() override {
    size_->setValueSilently(ctx_.themes().theme().fontSize);
    motion_->setCheckedSilently(ctx_.themes().motion().reducedMotion);
    anim_->setCheckedSilently(ctx_.themes().motion().enabled);
    transp_->setCheckedSilently(!ctx_.themes().theme().reducedGraphics);
  }

 private:
  template <class F>
  void change(F&& fn) {
    desktop::Theme t = ctx_.themes().theme();
    fn(t);
    ctx_.themes().setTheme(t);
  }
  ShellContext& ctx_;
  SettingsSlider* size_;
  SettingsToggle *motion_, *anim_, *transp_;
};

// ---- Environment variables ----------------------------------------------------------------------------------------------------------
class EnvPage : public RebuildPage {
 public:
  EnvPage() : RebuildPage("Environment variables", "Variables set for every app you start after your next sign-in. Saved in your own settings folder; no administrator permission is used.") {
    home_ = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    build();
  }
  void refresh() override { build(); }

 private:
  void save(const QList<EnvVar>& vars) {
    QString err;
    if (!saveEnvFile(home_, vars, &err)) SettingsDialog::error(this, "Environment variables", err);
    build();
  }
  QList<EnvVar> load() const {
    QFile f(envFilePath(home_));
    return f.open(QIODevice::ReadOnly) ? parseEnvFile(QString::fromUtf8(f.read(1 << 20))) : QList<EnvVar>();
  }
  void build() {
    clearContent();
    const QList<EnvVar> vars = load();
    addNote("Where it is saved", envFilePath(home_) + "\nChanges take effect the next time you sign in; programs that are already running keep their old environment.");
    for (const EnvVar& v : vars) {
      auto* rm = new QPushButton("Remove", host_);
      connect(rm, &QPushButton::clicked, this, [this, vars, name = v.name] {
        QList<EnvVar> out;
        for (const EnvVar& e : vars) if (e.name != name) out.append(e);
        save(out);
      });
      addRow(v.name, v.value, rm);
    }
    if (vars.isEmpty()) addNote("No variables set", "");
    auto* name = new QLineEdit(host_);
    name->setPlaceholderText("NAME");
    name->setObjectName("envName");
    auto* value = new QLineEdit(host_);
    value->setPlaceholderText("value");
    value->setObjectName("envValue");
    auto* add = new QPushButton("Add", host_);
    connect(add, &QPushButton::clicked, this, [this, vars, name, value] {
      const QString n = name->text().trimmed();
      QString why;
      if (!validEnvName(n)) { SettingsDialog::error(this, "Environment variables", "A name may contain letters, digits and underscores, and cannot start with a digit."); return; }
      if (!validEnvValue(value->text(), &why)) { SettingsDialog::error(this, "Environment variables", why); return; }
      QList<EnvVar> out;
      for (const EnvVar& e : vars) if (e.name != n) out.append(e);
      out.append({n, value->text()});
      save(out);
    });
    addRow("Add or change a variable", "Setting an existing name replaces its value.", row(host_, {name, value, add}));
  }
  QString home_;
};

}  // namespace

void registerPhase5Pages(Catalog& c) {
  c.add({"gaming.overview", "Gaming", "Gaming", "Graphics, controllers, Steam, Proton, GameMode", {"games", "steam", "proton", "controller", "gamepad", "vulkan", "gpu", "gamemode", "mangohud", "fps"},
         {{"Graphics", {"gpu", "vulkan"}}, {"Controllers", {"gamepad", "joystick"}}, {"GameMode", {"performance"}}, {"MangoHud", {"overlay", "fps"}}},
         [](ShellContext&) -> SettingsPage* { return new GamingPage(); }});
  c.add({"accessibility.display", "Accessibility", "Accessibility", "Text size, reduced motion, transparency", {"text size", "font size", "motion", "animation", "contrast", "transparency", "ease of access", "bigger text"},
         {{"Text size", {"font", "bigger"}}, {"Reduce motion", {"animation", "vestibular"}}, {"Animation effects", {}}, {"Transparency effects", {"blur", "solid"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new AccessibilityPage(ctx); }});
  c.add({"privacy.firewall", "Privacy & Security", "Firewall", "Block unsolicited incoming connections", {"nftables", "ports", "network security", "block", "incoming"},
         {{"Firewall", {"nftables"}}, {"Allowed incoming ports", {"open port"}}, {"Allow a port", {"tcp", "udp"}}},
         [](ShellContext&) -> SettingsPage* { return new FirewallPage(); }});
  c.add({"privacy.security", "Privacy & Security", "Device security", "Secure Boot, disk encryption, camera, microphone, location", {"secure boot", "luks", "encryption", "camera", "microphone", "location", "privacy"},
         {{"Secure Boot", {"uefi"}}, {"Disk encryption", {"luks", "bitlocker"}}, {"Camera", {"webcam"}}, {"Microphone and sound", {"recording"}}, {"Location", {"gps"}}},
         [](ShellContext&) -> SettingsPage* { return new SecurityPage(); }});
  c.add({"updates.software", "Updates & Recovery", "Software updates", "Check for and install updates", {"apt", "upgrade", "patch", "windows update", "restart", "reboot"},
         {{"Check for updates", {"apt update"}}, {"Install all", {"upgrade"}}, {"Restart required", {"reboot"}}},
         [](ShellContext&) -> SettingsPage* { return new UpdatesPage(); }});
  c.add({"updates.recovery", "Updates & Recovery", "Recovery", "Reset settings, restart", {"reset", "restore", "factory", "defaults", "restart", "reboot"},
         {{"Reset desktop settings", {"defaults", "factory reset"}}, {"Restart this computer", {"reboot"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new RecoveryPage(ctx); }});
  c.add({"developer.env", "Developer", "Environment variables", "Per-user variables for apps and terminals", {"env", "path", "variable", "export", "environment.d"},
         {{"Add or change a variable", {"set env", "export"}}},
         [](ShellContext&) -> SettingsPage* { return new EnvPage(); }});
}

}  // namespace screw::settings
