#include "wizard.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QProcess>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStyle>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimeZone>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

#include "../helper/hello_validate.h"
#include "../../desktop/shell/system_controls.h"
#include "../../desktop/shell/tool_runner.h"

namespace screw::hello {
namespace {

QLabel* label(const QString& text, const char* name = nullptr, bool wrap = true) {
  auto* l = new QLabel(text);
  if (name != nullptr) l->setObjectName(name);
  l->setWordWrap(wrap);
  return l;
}

QFrame* card() {
  auto* f = new QFrame;
  f->setObjectName("card");
  auto* l = new QVBoxLayout(f);
  l->setContentsMargins(18, 16, 18, 16);
  l->setSpacing(10);
  return f;
}

std::string str(const QString& s) { return s.toStdString(); }

struct DesktopApp { QString id, name; };

/// Installed applications (from .desktop files) that declare a MIME type containing one of `needles`.
QList<DesktopApp> appsHandling(const QStringList& needles) {
  QList<DesktopApp> out;
  const QDir dir("/usr/share/applications");
  for (const QFileInfo& fi : dir.entryInfoList({"*.desktop"}, QDir::Files, QDir::Name)) {
    if (!validDesktopId(str(fi.fileName()))) continue;
    QFile f(fi.absoluteFilePath());
    if (!f.open(QIODevice::ReadOnly)) continue;
    QString name, mime;
    bool hidden = false, inEntry = false;
    for (const QString& line : QString::fromUtf8(f.readAll()).split('\n')) {
      if (line.startsWith('[')) inEntry = line.trimmed() == "[Desktop Entry]";
      if (!inEntry) continue;
      if (line.startsWith("Name=")) name = line.mid(5).trimmed();
      else if (line.startsWith("MimeType=")) mime = line.mid(9);
      else if (line.trimmed() == "NoDisplay=true" || line.trimmed() == "Hidden=true") hidden = true;
    }
    if (hidden || name.isEmpty()) continue;
    for (const QString& n : needles)
      if (mime.contains(n)) { out.append({fi.fileName(), name}); break; }
  }
  return out;
}

QStringList installedLocales() {
  QProcess p;
  p.start("locale", {"-a"});
  QStringList out;
  if (!p.waitForFinished(3000)) return out;
  for (QString l : QString::fromUtf8(p.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts)) {
    l = l.trimmed();
    const int dot = l.indexOf('.');
    if (dot < 0) continue;
    const QString enc = l.mid(dot + 1).toLower().remove('-');
    if (enc != "utf8") continue;
    const QString fixed = l.left(dot) + ".UTF-8";
    if (validLocale(str(fixed)) && !out.contains(fixed)) out.append(fixed);
  }
  out.sort();
  return out;
}

/// "layout code -> description" from the xkb rules file.
QList<QPair<QString, QString>> keyboardLayouts() {
  QList<QPair<QString, QString>> out;
  QFile f("/usr/share/X11/xkb/rules/base.lst");
  if (!f.open(QIODevice::ReadOnly)) return out;
  bool in = false;
  for (const QString& raw : QString::fromUtf8(f.readAll()).split('\n')) {
    if (raw.startsWith('!')) { in = raw.trimmed() == "! layout"; continue; }
    if (!in) continue;
    const QString line = raw.trimmed();
    const int sp = line.indexOf(' ');
    if (sp <= 0) continue;
    const QString code = line.left(sp);
    if (validKeyboardLayout(str(code))) out.append({code, line.mid(sp).trimmed()});
  }
  return out;
}

// ---------------------------------------------------------------------------------------------------------------------
class WelcomePage : public Page {
 public:
  WelcomePage(Wizard& w) : Page("Welcome to SCREW OS", "Let's get your computer ready. Choose a language to begin.", IconBadge::Kind::Logo) {
    const QStringList locales = installedLocales();
    if (locales.isEmpty()) {
      body()->addWidget(label("Only the built-in C.UTF-8 locale is installed on this system, so the system language stays as it is. "
                              "More languages can be added after setup (sudo dpkg-reconfigure locales).", "muted"));
    } else {
      list_ = new QListWidget;
      list_->setMinimumHeight(180);
      list_->setMaximumHeight(260);
      int sel = -1;
      for (const QString& l : locales) {
        const QLocale loc(l.left(l.indexOf('.')));
        auto* it = new QListWidgetItem(QString("%1 — %2").arg(loc.nativeLanguageName(), loc.nativeTerritoryName().isEmpty() ? l : loc.nativeTerritoryName()));
        it->setData(Qt::UserRole, l);
        list_->addItem(it);
        if (l == w.draft().locale) sel = list_->count() - 1;
      }
      if (sel < 0) {  // default: current LANG if installed, else en_US, else first
        const QString cur = qEnvironmentVariable("LANG").section('.', 0, 0) + ".UTF-8";
        for (int i = 0; i < list_->count() && sel < 0; ++i)
          if (list_->item(i)->data(Qt::UserRole).toString() == cur) sel = i;
        if (sel < 0) sel = 0;
      }
      list_->setCurrentRow(sel);
      w.draft().locale = list_->item(sel)->data(Qt::UserRole).toString();
      connect(list_, &QListWidget::currentItemChanged, this, [&w](QListWidgetItem* it) {
        if (it != nullptr) w.draft().locale = it->data(Qt::UserRole).toString();
      });
      body()->addWidget(list_);
      body()->addWidget(label("This sets the system language for programs that are translated. The SCREW OS desktop itself is currently English only.", "muted"));
    }
    auto* acc = new QPushButton("Accessibility options…");
    acc->setObjectName("link");
    connect(acc, &QPushButton::clicked, this, [&w] { w.showAccessibility(); });
    body()->addWidget(acc);
  }

 private:
  QListWidget* list_ = nullptr;
};

// ---------------------------------------------------------------------------------------------------------------------
class RegionPage : public Page {
 public:
  RegionPage(Wizard& w) : Page("Time, region and keyboard", "These settings are written to the system when setup finishes.", IconBadge::Kind::Region) {
    Draft& d = w.draft();
    auto* tz = new QComboBox;
    QStringList zones;
    for (const QByteArray& id : QTimeZone::availableTimeZoneIds()) {
      const QString z = QString::fromLatin1(id);
      if (validTimezoneName(str(z)) && QFile::exists("/usr/share/zoneinfo/" + z)) zones << z;
    }
    zones.sort();
    tz->addItems(zones);
    const QString sys = QString::fromLatin1(QTimeZone::systemTimeZoneId());
    d.timezone = zones.contains(sys) ? sys : (zones.contains("UTC") ? "UTC" : QString());
    if (!d.timezone.isEmpty()) tz->setCurrentText(d.timezone);
    else tz->setEnabled(false);
    connect(tz, &QComboBox::currentTextChanged, this, [&d](const QString& t) { d.timezone = t; });
    body()->addWidget(label("Time zone", "muted"));
    body()->addWidget(tz);

    auto* kb = new QComboBox;
    const auto layouts = keyboardLayouts();
    for (const auto& [code, name] : layouts) kb->addItem(name, code);
    d.keyboard = layouts.isEmpty() ? QString() : "us";
    const int us = kb->findData("us");
    if (us >= 0) kb->setCurrentIndex(us);
    kb->setEnabled(!layouts.isEmpty());
    connect(kb, &QComboBox::currentIndexChanged, this, [&d, kb](int i) { d.keyboard = kb->itemData(i).toString(); });
    body()->addWidget(label("Keyboard layout (takes effect the next time you sign in)", "muted"));
    body()->addWidget(kb);

    auto* clock = new QComboBox;
    clock->addItem("24-hour clock", "24");
    clock->addItem("12-hour clock (AM/PM)", "12");
    connect(clock, &QComboBox::currentIndexChanged, this, [&d, clock](int i) { d.clock = clock->itemData(i).toString(); });
    body()->addWidget(label("Time format", "muted"));
    body()->addWidget(clock);

    auto* ntp = new QCheckBox("Set the time automatically over the network (NTP)");
    ntp->setChecked(true);
    connect(ntp, &QCheckBox::toggled, this, [&d](bool on) { d.ntp = on; });
    body()->addWidget(ntp);
  }
};

// ---------------------------------------------------------------------------------------------------------------------
class NetworkPage : public Page {
 public:
  NetworkPage() : Page("Connect to the internet", "You can skip this and stay offline. Everything except updates works without a connection.", IconBadge::Kind::Wifi),
                  sc_({}, this) {
    status_ = label({}, "muted");
    body()->addWidget(status_);
    list_ = new QListWidget;
    list_->setMinimumHeight(150);
    list_->setMaximumHeight(210);
    body()->addWidget(list_);
    pass_ = new QLineEdit;
    pass_->setEchoMode(QLineEdit::Password);
    pass_->setPlaceholderText("Wi-Fi password");
    pass_->hide();
    body()->addWidget(pass_);
    auto* row = new QHBoxLayout;
    scan_ = new QPushButton("Search again");
    connect_ = new QPushButton("Connect");
    connect_->setObjectName("primary");
    disc_ = new QPushButton("Disconnect");
    row->addWidget(scan_);
    row->addStretch();
    row->addWidget(disc_);
    row->addWidget(connect_);
    body()->addLayout(row);
    msg_ = label({}, "muted");
    body()->addWidget(msg_);
    body()->addWidget(label("Troubleshooting: make sure Wi-Fi is switched on and in range. If no network cards appear here, NetworkManager cannot see a Wi-Fi adapter; "
                            "you can still continue offline and connect later in Settings.", "muted"));

    connect(scan_, &QPushButton::clicked, this, [this] { msg_->setText("Searching…"); sc_.scan(); });
    connect(&sc_, &shell::SystemControls::networksChanged, this, [this] { fill(); });
    connect(&sc_, &shell::SystemControls::changed, this, [this] { fill(); });
    connect(&sc_, &shell::SystemControls::failed, this, [this](const QString& m) { msg_->setText(m); });
    connect(&sc_, &shell::SystemControls::connectFinished, this, [this](const QString& ssid, bool ok, const QString& m) {
      busy_ = false;
      pass_->clear();
      msg_->setObjectName(ok ? "ok" : "error");
      msg_->style()->unpolish(msg_);
      msg_->style()->polish(msg_);
      msg_->setText(ok ? "Connected to " + ssid + "." : "Could not connect to " + ssid + (m.isEmpty() ? "." : ": " + m));
      fill();
    });
    connect(list_, &QListWidget::currentRowChanged, this, [this] { updateButtons(); });
    connect(pass_, &QLineEdit::textChanged, this, [this] { updateButtons(); });
    connect(pass_, &QLineEdit::returnPressed, this, [this] { doConnect(); });
    connect(connect_, &QPushButton::clicked, this, [this] { doConnect(); });
    connect(disc_, &QPushButton::clicked, this, [this] { sc_.disconnectWifi(); });
    fill();
  }
  bool skippable() const override { return true; }
  void entered() override {
    sc_.refresh();
    ethernet();
    QTimer::singleShot(0, this, [this] { if (sc_.networkAvailable()) sc_.scan(); });
  }

 private:
  void ethernet() {
    const QString nmcli = QStandardPaths::findExecutable("nmcli");
    if (nmcli.isEmpty()) return;
    shell::runTool(this, nmcli, {"-t", "-f", "DEVICE,TYPE,STATE", "dev"}, 5000, [this](const shell::ToolResult& r) {
      QStringList parts;
      bool any = false;
      for (const QString& line : r.output.split('\n', Qt::SkipEmptyParts)) {
        const QStringList f = shell::SystemControls::splitTerse(line);
        if (f.size() >= 3 && f[1] == "ethernet") { any = true; parts << "Ethernet (" + f[0] + "): " + f[2]; }
      }
      eth_ = any ? parts.join("   ") : "No Ethernet adapter found.";
      fill();
    });
  }
  void fill() {
    const QString keep = list_->currentItem() != nullptr ? list_->currentItem()->data(Qt::UserRole).toString() : QString();
    list_->blockSignals(true);
    list_->clear();
    for (const auto& n : sc_.networks()) {
      const int bars = n.signal >= 75 ? 4 : n.signal >= 50 ? 3 : n.signal >= 25 ? 2 : 1;
      auto* it = new QListWidgetItem(QString("%1%2    %3   %4%5").arg(n.active ? "✓ " : "", n.ssid, QString(bars, QChar(0x25AE)) + QString(4 - bars, QChar(0x25AF)),
                                                                     n.security.isEmpty() ? "open" : "secured", n.active ? " — connected" : ""));
      it->setData(Qt::UserRole, n.ssid);
      it->setData(Qt::UserRole + 1, !n.security.isEmpty());
      list_->addItem(it);
      if (n.ssid == keep) list_->setCurrentItem(it);
    }
    list_->blockSignals(false);
    QString s;
    if (!sc_.networkAvailable()) s = "NetworkManager (nmcli) was not found, so networks cannot be managed here. You can continue offline.";
    else if (!sc_.networkKnown()) s = "Checking the network…";
    else if (!sc_.wifiEnabled()) s = "Wi-Fi is turned off or there is no Wi-Fi adapter.";
    else if (sc_.networks().isEmpty()) s = "No Wi-Fi networks found.";
    else s = sc_.activeSsid().isEmpty() ? "Choose a network." : "Connected to " + sc_.activeSsid() + ".";
    if (!eth_.isEmpty()) s += "   " + eth_;
    status_->setText(s);
    updateButtons();
  }
  void updateButtons() {
    auto* it = list_->currentItem();
    const bool has = it != nullptr;
    const bool secured = has && it->data(Qt::UserRole + 1).toBool();
    pass_->setVisible(secured);
    connect_->setEnabled(has && !busy_ && (!secured || pass_->text().size() >= 8));
    disc_->setEnabled(!sc_.activeSsid().isEmpty());
    scan_->setEnabled(sc_.networkAvailable());
  }
  void doConnect() {
    auto* it = list_->currentItem();
    if (it == nullptr || busy_ || !connect_->isEnabled()) return;
    busy_ = true;
    msg_->setObjectName("muted");
    msg_->setText("Connecting…");
    updateButtons();
    sc_.connectTo(it->data(Qt::UserRole).toString(), pass_->text());  // password goes to nmcli on stdin
  }
  shell::SystemControls sc_;
  QLabel *status_, *msg_;
  QListWidget* list_;
  QLineEdit* pass_;
  QPushButton *scan_, *connect_, *disc_;
  QString eth_;
  bool busy_ = false;
};

// ---------------------------------------------------------------------------------------------------------------------
class AccountPage : public Page {
 public:
  AccountPage(Wizard& w) : Page("Create your account", "This account is a real Linux user. It can administer the computer (sudo).", IconBadge::Kind::Person), w_(w) {
    full_ = new QLineEdit;
    full_->setPlaceholderText("Full name");
    user_ = new QLineEdit;
    user_->setPlaceholderText("User name (lowercase letters, digits, - and _)");
    host_ = new QLineEdit;
    host_->setPlaceholderText("Computer name");
    pw_ = new QLineEdit;
    pw_->setPlaceholderText("Password (at least 8 characters)");
    pw_->setEchoMode(QLineEdit::Password);
    pw2_ = new QLineEdit;
    pw2_->setPlaceholderText("Confirm password");
    pw2_->setEchoMode(QLineEdit::Password);
    meter_ = new StrengthMeter;
    hint_ = label({}, "muted");
    show_ = new QCheckBox("Show passwords");
    for (QWidget* x : {static_cast<QWidget*>(full_), static_cast<QWidget*>(user_), static_cast<QWidget*>(host_)}) body()->addWidget(x);
    body()->addWidget(pw_);
    body()->addWidget(pw2_);
    body()->addWidget(meter_);
    body()->addWidget(hint_);
    body()->addWidget(show_);
    auto* pic = new QHBoxLayout;
    avatar_ = new QLabel;
    avatar_->setFixedSize(56, 56);
    pickBtn_ = new QPushButton("Choose a profile picture (optional)…");
    pickBtn_->setObjectName("link");
    pic->addWidget(avatar_);
    pic->addWidget(pickBtn_);
    pic->addStretch();
    body()->addLayout(pic);
    auto* auto_ = new QCheckBox("Sign in automatically (not for shared computers)");
    auto_->setChecked(false);
    body()->addWidget(auto_);
    body()->addWidget(label("Signing in uses your password through the standard Linux login (PAM). If you forget it, another administrator can reset it with "
                            "“sudo passwd <user>”, or you can boot the recovery mode. There is no online recovery.", "muted"));

    connect(full_, &QLineEdit::textEdited, this, [this] {
      if (!userEdited_) user_->setText(suggest(full_->text()));
      sync();
    });
    connect(user_, &QLineEdit::textEdited, this, [this] { userEdited_ = true; if (!hostEdited_) host_->setText(user_->text().isEmpty() ? QString() : user_->text() + "-pc"); sync(); });
    connect(user_, &QLineEdit::textChanged, this, [this] { if (!hostEdited_) host_->setText(user_->text().isEmpty() ? QString() : user_->text() + "-pc"); sync(); });
    connect(host_, &QLineEdit::textEdited, this, [this] { hostEdited_ = true; sync(); });
    connect(pw_, &QLineEdit::textChanged, this, [this] { sync(); });
    connect(pw2_, &QLineEdit::textChanged, this, [this] { sync(); });
    connect(show_, &QCheckBox::toggled, this, [this](bool on) {
      pw_->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
      pw2_->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
    });
    connect(auto_, &QCheckBox::toggled, this, [this](bool on) { w_.draft().autoLogin = on; });
    connect(pickBtn_, &QPushButton::clicked, this, [this] {
      const QString f = QFileDialog::getOpenFileName(this, "Choose a profile picture", QDir::homePath(), "Pictures (*.png *.jpg *.jpeg)");
      if (!f.isEmpty()) setPicture(f);
    });
    sync();
  }
  void setPicture(const QString& path) {
    const QFileInfo fi(path);
    QImageReader r(path);
    const QByteArray fmt = r.format();
    if (!fi.isFile() || fi.size() > 2 * 1024 * 1024 || (fmt != "png" && fmt != "jpeg")) {
      hint_->setText("That picture was not used: it must be a PNG or JPEG under 2 MB.");
      return;
    }
    const QPixmap px = QPixmap::fromImageReader(&r);
    if (px.isNull()) return;
    avatar_->setPixmap(px.scaled(56, 56, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation));
    w_.draft().picture = fi.absoluteFilePath();
  }
  QString problem() const override { return problem_; }
  // test hooks
  void fill(const QString& full, const QString& user, const QString& pw, const QString& pw2) {
    full_->setText(full); user_->setText(user); userEdited_ = true; pw_->setText(pw); pw2_->setText(pw2); sync();
  }

 private:
  static QString suggest(const QString& full) {
    QString first = full.trimmed().split(' ', Qt::SkipEmptyParts).value(0).toLower(), out;
    for (const QChar c : first)
      if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out += c;
    if (!out.isEmpty() && out[0].isDigit()) out.prepend('u');
    return out;
  }
  void sync() {
    Draft& d = w_.draft();
    d.fullName = full_->text().trimmed();
    d.userName = user_->text();
    d.computerName = host_->text();
    d.password = pw_->text();
    meter_->setLevel(pw_->text().isEmpty() ? 0 : passwordStrength(str(pw_->text())));
    QString p;
    const std::string u = str(d.userName);
    if (d.fullName.isEmpty()) p = "Enter your name.";
    else if (!validFullName(str(d.fullName))) p = "The name cannot contain : , = or control characters.";
    else if (!(p = QString::fromStdString(usernameProblem(u))).isEmpty()) {}
    else if (!validHostname(str(d.computerName))) p = "Computer name: letters, digits and hyphens, up to 63 characters.";
    else if (!validPassword(str(d.password))) p = d.password.isEmpty() ? "Choose a password." : "Use 8 to 128 characters.";
    else if (d.password != pw2_->text()) p = "The passwords do not match.";
    problem_ = p;
    static const char* names[] = {"", "Weak password", "Fair password", "Good password", "Strong password"};
    hint_->setText(!p.isEmpty() ? p : QString(names[meter_ ? passwordStrength(str(d.password)) : 0]) + " — the passwords match.");
    emit changed();
  }
  Wizard& w_;
  QLineEdit *full_, *user_, *host_, *pw_, *pw2_;
  StrengthMeter* meter_;
  QLabel *hint_, *avatar_;
  QCheckBox* show_;
  QPushButton* pickBtn_;
  bool userEdited_ = false, hostEdited_ = false;
  QString problem_;
 public:
  friend class Wizard;
};

// ---------------------------------------------------------------------------------------------------------------------
class PrivacyPage : public Page {
 public:
  PrivacyPage() : Page("Your privacy", "SCREW OS starts with the most private settings. There is nothing to switch off.", IconBadge::Kind::Hand) {
    auto* c = card();
    for (const char* t : {
             "Diagnostics and crash reports: SCREW OS contains no telemetry, analytics or crash-reporting code, so nothing is collected or sent.",
             "Location: SCREW OS has no location service. No app is given location access.",
             "App permissions: programs run with your own user rights only. The SCREW AI service has no network access (it runs in its own sandbox).",
             "Background services: NetworkManager (network), the SCREW AI service (only if installed and enabled). This setup assistant sends nothing anywhere.",
             "The only network traffic is what you start yourself: updates, downloads, web browsing, Wi-Fi."})
      c->layout()->addWidget(label(QString::fromUtf8(t)));
    body()->addWidget(c);
  }
};

// ---------------------------------------------------------------------------------------------------------------------
class AccessPage : public Page {
 public:
  AccessPage(Wizard& w) : Page("Accessibility", "Changes apply immediately and are saved for your account.", IconBadge::Kind::Access) {
    Draft& d = w.draft();
    auto* size = new QComboBox;
    size->addItem("Text size: Default", 9);
    size->addItem("Text size: Larger", 11);
    size->addItem("Text size: Large", 13);
    size->addItem("Text size: Extra large", 15);
    connect(size, &QComboBox::currentIndexChanged, this, [&w, &d, size](int i) { d.fontSize = size->itemData(i).toInt(); w.refreshLook(); });
    body()->addWidget(size);
    auto* red = new QCheckBox("Reduce motion (no page transitions or moving background)");
    connect(red, &QCheckBox::toggled, this, [&w, &d](bool on) { d.reducedMotion = on; w.refreshLook(); });
    body()->addWidget(red);
    auto* c = card();
    c->layout()->addWidget(label("Keyboard: Tab / Shift+Tab move between controls, Space toggles, Enter continues, Alt+Left goes back."));
    c->layout()->addWidget(label("Not included yet: a screen reader, an on-screen keyboard and a high-contrast theme. They are not shown here because they do not exist in "
                                 "SCREW OS yet.", "muted"));
    body()->addWidget(c);
  }
};

// ---------------------------------------------------------------------------------------------------------------------
class AppearancePage : public Page {
 public:
  AppearancePage(Wizard& w) : Page("Choose your look", "You can change all of this later in Settings.", IconBadge::Kind::Palette) {
    Draft& d = w.draft();
    auto* row = new QHBoxLayout;
    for (const char* m : {"light", "dark"}) {
      auto* b = new QPushButton(QString(m) == "light" ? "Light" : "Dark");
      b->setCheckable(true);
      b->setChecked(d.mode == m);
      b->setProperty("mode", m);
      modes_.append(b);
      connect(b, &QPushButton::clicked, this, [&w, &d, b, this] {
        d.mode = b->property("mode").toString();
        for (auto* o : modes_) o->setChecked(o == b);
        w.refreshLook();
      });
      row->addWidget(b);
    }
    body()->addLayout(row);
    body()->addWidget(label("Accent colour", "muted"));
    auto* ac = new QHBoxLayout;
    for (const char* c : {"#0078d4", "#7a5cff", "#e0457b", "#e8590c", "#2e8b57", "#5f6b7a"}) {
      auto* b = new QPushButton;
      b->setFixedSize(40, 40);
      b->setToolTip(c);
      b->setStyleSheet(QString("QPushButton { background: %1; border-radius: 20px; padding: 0; min-height: 0; } QPushButton:hover { border: 3px solid white; padding: 0; }").arg(c));
      connect(b, &QPushButton::clicked, this, [&w, &d, c] { d.accent = c; w.refreshLook(); });
      ac->addWidget(b);
    }
    ac->addStretch();
    body()->addLayout(ac);
    body()->addWidget(label("Wallpaper", "muted"));
    auto* wp = new QComboBox;
    wp->addItem("Aurora", "gradient:aurora");
    wp->addItem("Ember", "gradient:ember");
    wp->addItem("Graphite", "gradient:graphite");
    connect(wp, &QComboBox::currentIndexChanged, this, [&w, &d, wp](int i) { d.wallpaper = wp->itemData(i).toString(); w.refreshLook(); });
    body()->addWidget(wp);
  }

 private:
  QList<QPushButton*> modes_;
};

// ---------------------------------------------------------------------------------------------------------------------
class AppsPage : public Page {
 public:
  AppsPage(Wizard& w) : Page("Apps and storage", "Pick defaults for web links and office documents. Nothing is installed or changed on your disks.", IconBadge::Kind::Apps) {
    Draft& d = w.draft();
    auto addCombo = [&](const QString& caption, const QList<DesktopApp>& apps, QString Draft::*field) {
      body()->addWidget(label(caption, "muted"));
      auto* c = new QComboBox;
      c->addItem("Keep the system default", QString());
      for (const auto& a : apps) c->addItem(a.name, a.id);
      c->setEnabled(!apps.isEmpty());
      connect(c, &QComboBox::currentIndexChanged, this, [&d, c, field](int i) { d.*field = c->itemData(i).toString(); });
      body()->addWidget(c);
      if (apps.isEmpty()) body()->addWidget(label("No matching application is installed.", "muted"));
    };
    addCombo("Default web browser", appsHandling({"x-scheme-handler/http"}), &Draft::browser);
    addCombo("Default office suite", appsHandling({"vnd.oasis.opendocument.text", "wordprocessingml.document"}), &Draft::office);
    const QStorageInfo si = QStorageInfo::root();
    auto gb = [](qint64 b) { return QString::number(static_cast<double>(b) / 1073741824.0, 'f', 1) + " GB"; };
    body()->addWidget(label(QString("Storage: %1 free of %2 on %3 (%4).").arg(gb(si.bytesAvailable()), gb(si.bytesTotal()), QString::fromUtf8(si.rootPath().toUtf8()), QString::fromUtf8(si.fileSystemType())), "muted"));
    body()->addWidget(label("Setup never formats or partitions a disk. Installing SCREW OS next to another system is done by the installer, with its own confirmation.", "muted"));
  }
};

// ---------------------------------------------------------------------------------------------------------------------
class FinishPage : public Page {
 public:
  FinishPage(Wizard& w) : Page("Ready to go", "Review your choices, then finish.", IconBadge::Kind::Check), w_(w) {
    auto* c = card();
    summary_ = label({});
    c->layout()->addWidget(summary_);
    body()->addWidget(c);
    status_ = label({}, "muted");
    body()->addWidget(status_);
    const QString lic = QFile::exists("/usr/share/screw/LICENSE") ? "/usr/share/screw/LICENSE" : QString();
    if (!lic.isEmpty()) {
      auto* b = new QPushButton("Read the license…");
      b->setObjectName("link");
      connect(b, &QPushButton::clicked, this, [this, lic] {
        QFile f(lic);
        if (f.open(QIODevice::ReadOnly)) status_->setText(QString::fromUtf8(f.read(6000)));
      });
      body()->addWidget(b);
    }
  }
  void entered() override {
    const Draft& d = w_.draft();
    QStringList s;
    s << "<b>" + d.fullName.toHtmlEscaped() + "</b> (user name " + d.userName.toHtmlEscaped() + ")";
    s << "Computer name: " + d.computerName.toHtmlEscaped();
    s << "Appearance: " + d.mode + " mode, wallpaper " + d.wallpaper.section(':', 1) + (d.fontSize != 9 ? ", larger text" : "") + (d.reducedMotion ? ", reduced motion" : "");
    if (!d.timezone.isEmpty()) s << "Time zone: " + d.timezone + (d.ntp ? " (automatic time)" : "");
    if (!d.locale.isEmpty()) s << "Language: " + d.locale;
    s << (d.autoLogin ? "Automatic sign-in: on" : "Automatic sign-in: off (you will sign in with your password)");
    summary_->setText(s.join("<br>"));
    summary_->setTextFormat(Qt::RichText);
  }
  void setStatus(const QString& t, const char* kind) {
    status_->setObjectName(kind);
    status_->style()->unpolish(status_);
    status_->style()->polish(status_);
    status_->setText(t);
  }

 private:
  Wizard& w_;
  QLabel *summary_, *status_;
};

class Dots : public QWidget {
 public:
  Dots(Wizard& w) : w_(w) { setFixedHeight(14); }
 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const int n = w_.pageCount(), step = 18;
    const int x0 = (width() - n * step) / 2 + step / 2;
    p.setPen(Qt::NoPen);
    for (int i = 0; i < n; ++i) {
      QColor c = i == w_.current() ? w_.look().accent : w_.look().muted();
      if (i != w_.current()) c.setAlpha(110);
      p.setBrush(c);
      p.drawEllipse(QPointF(x0 + i * step, 7), i == w_.current() ? 5 : 3.5, i == w_.current() ? 5 : 3.5);
    }
  }
 private:
  Wizard& w_;
};

}  // namespace

// ---------------------------------------------------------------------------------------------------------------------
QByteArray Draft::helperInput() const {
  QByteArray out;
  auto add = [&out](const QString& k, const QString& v) { out += k.toUtf8() + "=" + v.toUtf8() + "\n"; };
  add("username", userName);
  add("fullname", fullName);
  add("hostname", computerName);
  add("password", password);
  add("autologin", autoLogin ? "1" : "0");
  if (!locale.isEmpty()) add("locale", locale);
  if (!timezone.isEmpty()) add("timezone", timezone);
  add("ntp", ntp ? "1" : "0");
  if (!keyboard.isEmpty()) add("keyboard", keyboard);
  if (!picture.isEmpty()) add("picture", picture);
  add("pref.theme.mode", mode);
  add("pref.theme.accent", accent);
  add("pref.theme.wallpaper", wallpaper);
  add("pref.theme.font_size", QString::number(fontSize));
  add("pref.motion.reduced", reducedMotion ? "true" : "false");
  add("pref.clock.format", clock);
  if (!browser.isEmpty()) add("pref.default.browser", browser);
  if (!office.isEmpty()) add("pref.default.office", office);
  return out;
}

Page::Page(const QString& title, const QString& subtitle, IconBadge::Kind icon, QWidget* parent) : QWidget(parent) {
  auto* l = new QVBoxLayout(this);
  l->setContentsMargins(40, 20, 40, 10);
  l->setSpacing(12);
  badge_ = new IconBadge(icon);
  l->addWidget(badge_, 0, Qt::AlignHCenter);
  auto* t = label(title, "title");
  t->setAlignment(Qt::AlignHCenter);
  auto* s = label(subtitle, "subtitle");
  s->setAlignment(Qt::AlignHCenter);
  l->addWidget(t);
  l->addWidget(s);
  l->addSpacing(6);
  auto* b = new QVBoxLayout;
  b->setSpacing(10);
  l->addLayout(b);
  l->addStretch();
  body_ = b;
}

Wizard::Wizard(QWidget* parent) : QWidget(parent) {
  setObjectName("root");
  setAttribute(Qt::WA_StyledBackground, true);
  backdrop_ = new Backdrop(this);
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 24);
  auto* centre = new QHBoxLayout;
  centre->addStretch(1);
  auto* col = new QVBoxLayout;
  stack_ = new QStackedWidget;
  col->addWidget(stack_, 1);
  errorLabel_ = label({}, "error");
  errorLabel_->setAlignment(Qt::AlignHCenter);
  col->addWidget(errorLabel_);
  navBar_ = new QWidget;
  auto* nav = new QHBoxLayout(navBar_);
  nav->setContentsMargins(40, 0, 40, 0);
  backBtn_ = new QPushButton("Back");
  skipBtn_ = new QPushButton("Skip");
  skipBtn_->setObjectName("link");
  continueBtn_ = new QPushButton("Continue");
  continueBtn_->setObjectName("primary");
  continueBtn_->setDefault(true);
  nav->addWidget(backBtn_);
  nav->addStretch();
  nav->addWidget(skipBtn_);
  nav->addWidget(continueBtn_);
  col->addWidget(navBar_);
  dots_ = new Dots(*this);
  col->addWidget(dots_);
  auto* colW = new QWidget;
  colW->setLayout(col);
  colW_ = colW;
  centre->addWidget(colW);
  centre->addStretch(1);
  outer->addLayout(centre);

  auto add = [this](Page* p) {
    auto* sa = new QScrollArea;
    sa->setWidgetResizable(true);
    sa->setFrameShape(QFrame::NoFrame);
    sa->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sa->setStyleSheet("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }");
    sa->setWidget(p);
    stack_->addWidget(sa);
    pages_.append(p);
    connect(p, &Page::changed, this, [this] { updateNav(); });
  };
  add(new WelcomePage(*this));
  add(new RegionPage(*this));
  add(new NetworkPage);
  add(new AccountPage(*this));
  add(new PrivacyPage);
  add(new AccessPage(*this));
  add(new AppearancePage(*this));
  add(new AppsPage(*this));
  add(new FinishPage(*this));

  connect(backBtn_, &QPushButton::clicked, this, [this] { back(); });
  connect(skipBtn_, &QPushButton::clicked, this, [this] { skip(); });
  connect(continueBtn_, &QPushButton::clicked, this, [this] { next(); });
  refreshLook();
  noTransitions_ = true;  // the first page just appears; main() re-enables transitions
  show_(0, true);
  noTransitions_ = false;
}

void Wizard::testFillAccount(const QString& full, const QString& user, const QString& pw, const QString& pw2) {
  static_cast<AccountPage*>(pages_[3])->fill(full, user, pw, pw2);
}

int Wizard::pageCount() const { return static_cast<int>(pages_.size()); }
Page* Wizard::page(int i) const { return pages_.value(i); }

void Wizard::refreshLook() {
  look_.dark = draft_.mode == "dark";
  look_.accent = QColor(draft_.accent);
  look_.basePt = draft_.fontSize + 4;
  look_.animations = !draft_.reducedMotion;
  look_.wallpaper = draft_.wallpaper;
  setStyleSheet(look_.styleSheet());
  backdrop_->setLook(look_);
  for (Page* p : pages_) {
    p->badge()->setAccent(look_.accent);
    p->applyLook(look_);
  }
  dots_->update();
}

void Wizard::resizeEvent(QResizeEvent* e) {
  QWidget::resizeEvent(e);
  backdrop_->setGeometry(rect());
  if (colW_ != nullptr) colW_->setFixedWidth(std::clamp(width() - 48, 320, 780));
  backdrop_->lower();
}

void Wizard::keyPressEvent(QKeyEvent* e) {
  if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && continueBtn_->isEnabled() && !qobject_cast<QPushButton*>(focusWidget())) next();
  else if (e->key() == Qt::Key_Left && (e->modifiers() & Qt::AltModifier)) back();
  else QWidget::keyPressEvent(e);
}

QString Wizard::nextProblem() const { return pages_[index_]->problem(); }

void Wizard::updateNav() {
  const bool last = index_ == pageCount() - 1;
  backBtn_->setVisible(index_ > 0 && !finished_ && !busy_);
  skipBtn_->setVisible(pages_[index_]->skippable());
  const QString p = nextProblem();
  continueBtn_->setEnabled(p.isEmpty() && !busy_);
  continueBtn_->setText(last ? (finished_ ? "Finish and Enter SCREW OS" : "Set up SCREW OS") : (index_ == 0 ? "Continue" : "Continue"));
  errorLabel_->setText(index_ == pageCount() - 1 ? QString() : QString());
  dots_->update();
}

void Wizard::show_(int i, bool forward) {
  Q_UNUSED(forward);
  index_ = i;
  stack_->setCurrentIndex(i);
  pages_[i]->entered();
  updateNav();
  if (look_.animations && !noTransitions_) {
    QWidget* w = stack_->currentWidget();
    auto* fx = new QGraphicsOpacityEffect(w);
    w->setGraphicsEffect(fx);
    auto* a = new QPropertyAnimation(fx, "opacity", fx);
    a->setDuration(260);
    a->setStartValue(0.0);
    a->setEndValue(1.0);
    a->setEasingCurve(QEasingCurve::OutCubic);
    connect(a, &QPropertyAnimation::finished, w, [w] { w->setGraphicsEffect(nullptr); });
    a->start();
  }
}

bool Wizard::next() {
  if (busy_) return false;
  if (!nextProblem().isEmpty()) return false;
  if (index_ == pageCount() - 1) {
    if (finished_) { emit setupFinished(true); return true; }
    applyAndFinish();
    return true;
  }
  if (returnTo_ >= 0) {
    const int r = returnTo_;
    returnTo_ = -1;
    show_(r, false);
  } else {
    show_(index_ + 1, true);
  }
  return true;
}

void Wizard::back() {
  if (busy_ || finished_) return;
  if (returnTo_ >= 0) { const int r = returnTo_; returnTo_ = -1; show_(r, false); }
  else if (index_ > 0) show_(index_ - 1, false);
}

void Wizard::skip() {
  if (pages_[index_]->skippable()) show_(index_ + 1, true);
}

void Wizard::showAccessibility() {
  returnTo_ = index_;
  show_(5, true);
}

void Wizard::applyAndFinish() {
  auto* fp = static_cast<FinishPage*>(pages_.last());
  busy_ = true;
  updateNav();
  fp->setStatus("Setting up your account…", "muted");
  auto* proc = new QProcess(this);
  auto* timer = new QTimer(proc);
  timer->setSingleShot(true);
  connect(timer, &QTimer::timeout, proc, [proc] { proc->kill(); });
  connect(proc, &QProcess::finished, this, [this, proc, fp](int code, QProcess::ExitStatus st) {
    busy_ = false;
    const QString err = QString::fromUtf8(proc->readAllStandardError()).trimmed();
    proc->deleteLater();
    if (st == QProcess::NormalExit && code == 0) {
      finished_ = true;
      draft_.password.fill(QChar(0));
      draft_.password.clear();
      fp->setStatus(QString("All set, %1. Choose “Finish and Enter SCREW OS”, then sign in with your password.").arg(draft_.fullName), "ok");
      fp->badge()->setAccent(QColor(0x2e, 0x8b, 0x57));
    } else {
      QString why = err.section('\n', -1).trimmed();
      if (code == 126 || code == 127) why = "Administrator permission was not granted (code " + QString::number(code) + ").";
      applyError_ = why.isEmpty() ? "Setup could not be completed (exit code " + QString::number(code) + ")." : why;
      fp->setStatus(applyError_ + " Nothing is lost; you can try again.", "error");
    }
    updateNav();
    emit setupFinished(finished_);
  });
  connect(proc, &QProcess::errorOccurred, this, [this, proc, fp](QProcess::ProcessError e) {
    if (e != QProcess::FailedToStart) return;
    busy_ = false;
    applyError_ = "Could not start the setup helper (" + helperProgram_ + ").";
    fp->setStatus(applyError_, "error");
    proc->deleteLater();
    updateNav();
    emit setupFinished(false);
  });
  proc->setProcessChannelMode(QProcess::SeparateChannels);
  proc->start(helperProgram_, helperArgs_);
  proc->write(draft_.helperInput());
  proc->closeWriteChannel();
  timer->start(90000);
}

}  // namespace screw::hello
