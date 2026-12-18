// Accounts (Your info, Other users) and Time & Language (Date & time, Language & region).
#include <QDateTime>
#include <QLocale>
#include <QTimer>
#include <QTimeZone>

#include "../shell_context.h"
#include "accounts_info.h"
#include "page_helpers.h"
#include "settings_pages.h"
#include "settings_sysinfo.h"
#include "time_control.h"

namespace screw::settings {

using shell::ShellContext;

namespace {

// ---- Date & time ---------------------------------------------------------------------------------------

class DateTimePage : public RebuildPage {
 public:
  DateTimePage(ShellContext& ctx, TimeControl::Tools tools) : RebuildPage("Date & time", "Time zone, automatic time and clock format."), ctx_(ctx), tc_(tools, this) {
    connect(&tc_, &TimeControl::refreshed, this, [this] { rebuild(); });
    connect(&tc_, &TimeControl::applied, this, [this](const QString&) { tc_.refresh(); });
    connect(&tc_, &TimeControl::failed, this, [this](const QString& m) {
      SettingsDialog::error(this, "Date & time", m);
      tc_.refresh();  // put the controls back to the real state
    });
    tick_.setInterval(1000);
    connect(&tick_, &QTimer::timeout, this, [this] { updateClock(); });
  }
  void refresh() override { tc_.refresh(); }

 protected:
  void showEvent(QShowEvent* e) override {
    RebuildPage::showEvent(e);
    tick_.start();
  }
  void hideEvent(QHideEvent* e) override {
    RebuildPage::hideEvent(e);
    tick_.stop();
  }

 private:
  bool hour12() const { return ctx_.themes().config().getString("clock.format") == "12"; }
  void updateClock() {
    if (clock_ == nullptr) return;
    const QDateTime now = QDateTime::currentDateTime();
    clock_->setText(QLocale().toString(now, hour12() ? "dddd, d MMMM yyyy  h:mm:ss AP" : "dddd, d MMMM yyyy  HH:mm:ss") + "  (" + now.timeZoneAbbreviation() + ")");
  }
  void rebuild() {
    clearContent();
    clock_ = new QLabel(host_);
    clock_->setObjectName("currentTime");
    clock_->setStyleSheet("font-size: 18px; font-weight: 600;");
    layout_->addWidget(clock_);
    updateClock();

    // The clock format is a local shell setting and works without systemd.
    auto* fmt = new SettingsDropdown(host_);
    fmt->setObjectName("clockFormat");
    fmt->addChoice("24-hour", "24");
    fmt->addChoice("12-hour", "12");
    fmt->setValueSilently(hour12() ? "12" : "24");
    connect(fmt, &QComboBox::activated, this, [this, fmt] {
      ctx_.themes().setSetting("clock.format", fmt->value().toStdString());
      updateClock();
    });
    addRow("Clock format", "Used by the taskbar clock.", fmt);

    if (!tc_.timeKnown()) {
      addNote("Time zone and automatic time are not available", tc_.timeReason());
      return;
    }
    auto* zone = new SettingsDropdown(host_);
    zone->setObjectName("timezone");
    zone->setMaxVisibleItems(15);
    for (const QString& z : tc_.timezones()) zone->addChoice(QString(z).replace('_', ' '), z);
    zone->setValueSilently(tc_.timezone());
    connect(zone, &QComboBox::activated, this, [this, zone] { tc_.setTimezone(zone->value()); });
    addRow("Time zone", "Changing it asks for administrator permission.", zone);

    auto* ntp = new SettingsToggle(host_);
    ntp->setObjectName("ntpToggle");
    ntp->setEnabled(tc_.canNtp());
    ntp->setCheckedSilently(tc_.ntp());
    connect(ntp, &QAbstractButton::toggled, this, [this](bool v) { tc_.setNtp(v); });
    addRow("Set time automatically", tc_.canNtp() ? (tc_.ntpSynchronized() ? "The clock is synchronised with a time server." : "Not synchronised yet.")
                                                  : "No time-synchronisation service is installed.",
           ntp);
  }
  ShellContext& ctx_;
  TimeControl tc_;
  QTimer tick_;
  QLabel* clock_ = nullptr;
};

// ---- Language & region ---------------------------------------------------------------------------------

QString localeLabel(const QString& loc) {
  const QLocale l(loc.section('.', 0, 0));
  const QString lang = l.nativeLanguageName();
  const QString terr = l.nativeTerritoryName();
  if (lang.isEmpty()) return loc;
  return (terr.isEmpty() ? lang : lang + " (" + terr + ")") + "  -  " + loc;
}

class LanguagePage : public RebuildPage {
 public:
  explicit LanguagePage(TimeControl::Tools tools) : RebuildPage("Language & region", "System language and keyboard layout."), tc_(tools, this) {
    connect(&tc_, &TimeControl::refreshed, this, [this] { rebuild(); });
    connect(&tc_, &TimeControl::applied, this, [this](const QString&) {
      SettingsDialog::error(this, "Language changed", "The new system language is used after you sign out and back in.");
      tc_.refresh();
    });
    connect(&tc_, &TimeControl::failed, this, [this](const QString& m) {
      SettingsDialog::error(this, "Language & region", m);
      tc_.refresh();
    });
  }
  void refresh() override { tc_.refresh(); }

 private:
  void rebuild() {
    clearContent();
    if (!tc_.localeKnown()) {
      addNote("Language settings are not available", tc_.localeReason());
      return;
    }
    const QStringList installed = tc_.installedLocales();
    if (installed.isEmpty()) {
      addNote("System language", tc_.systemLocale().isEmpty() ? "No language is set." : "Current: " + localeLabel(tc_.systemLocale()) + ". No other UTF-8 language is installed on this system.");
    } else {
      auto* box = new SettingsDropdown(host_);
      box->setObjectName("systemLocale");
      box->setMaxVisibleItems(15);
      for (const QString& l : installed) box->addChoice(localeLabel(l), l);
      if (!tc_.systemLocale().isEmpty() && !installed.contains(tc_.systemLocale())) box->addChoice(localeLabel(tc_.systemLocale()), tc_.systemLocale());
      box->setValueSilently(tc_.systemLocale());
      connect(box, &QComboBox::activated, this, [this, box] { tc_.setSystemLocale(box->value()); });
      addRow("System language", "Only languages generated on this system are listed. Changing it asks for administrator permission and applies at the next sign-in.", box);
    }
    auto* kb = new DeviceInformationCard("Keyboard", host_);
    kb->addRow("Console keymap", tc_.keymap().isEmpty() ? "Not set" : tc_.keymap());
    kb->addRow("Desktop layout", tc_.x11Layout().isEmpty() ? "Not set" : tc_.x11Layout());
    layout_->addWidget(kb);
    addNote("Keyboard layout", "Layouts are shown, not changed, here yet.");
  }
  TimeControl tc_;
};

// ---- Accounts ------------------------------------------------------------------------------------------

class YourInfoPage : public RebuildPage {
 public:
  YourInfoPage(QString passwd, QString group) : RebuildPage("Your info", "The account you are signed in with."), passwd_(std::move(passwd)), group_(std::move(group)) {}
  void refresh() override {
    clearContent();
    const sysinfo::UserInfo u = sysinfo::currentUser();
    auto* card = new DeviceInformationCard("Account", host_);
    card->addRow("Name", u.displayName);
    card->addRow("User name", u.login);
    card->addRow("Account type", u.administrator ? "Administrator" : "Standard user");
    card->addRow("User ID", QString::number(u.uid));
    card->addRow("Home folder", QString::fromLocal8Bit(qgetenv("HOME")));
    card->addRow("Computer name", sysinfo::hostName());
    const QStringList groups = groupsOf(u.login, passwd_, group_);
    card->addRow("Groups", groups.isEmpty() ? "None" : groups.join(", "));
    layout_->addWidget(card);
    addNote("Password and picture", "Changing the password or account picture is not available in Settings yet. Use the terminal command  passwd  for the password.");
  }

 private:
  QString passwd_, group_;
};

class OtherUsersPage : public RebuildPage {
 public:
  OtherUsersPage(QString passwd, QString group) : RebuildPage("Other users", "Accounts on this computer."), passwd_(std::move(passwd)), group_(std::move(group)) {}
  void refresh() override {
    clearContent();
    const QString me = sysinfo::currentUser().login;
    const auto accounts = listAccounts(passwd_, group_);
    int others = 0;
    for (const AccountEntry& a : accounts) {
      if (a.login == me) continue;
      ++others;
      addNote(a.displayName == a.login ? a.login : a.displayName + " (" + a.login + ")", QString(a.administrator ? "Administrator" : "Standard user") + " - home " + a.home);
    }
    if (others == 0) addNote("No other users", "This computer has no other accounts with a login shell.");
    addNote("Adding and removing users", "Not available in Settings yet; this list is read-only.");
  }

 private:
  QString passwd_, group_;
};

}  // namespace

SettingsPage* createDateTimePage(ShellContext& ctx, const QString& timedatectl, const QString& pkexec) {
  TimeControl::Tools t;
  if (!timedatectl.isEmpty()) t.timedatectl = timedatectl;
  if (!pkexec.isEmpty()) t.pkexec = pkexec;
  return new DateTimePage(ctx, t);
}
SettingsPage* createLanguagePage(const QString& localectl, const QString& locale, const QString& pkexec) {
  TimeControl::Tools t;
  if (!localectl.isEmpty()) t.localectl = localectl;
  if (!locale.isEmpty()) t.locale = locale;
  if (!pkexec.isEmpty()) t.pkexec = pkexec;
  return new LanguagePage(t);
}
SettingsPage* createYourInfoPage(const QString& passwdPath, const QString& groupPath) { return new YourInfoPage(passwdPath.isEmpty() ? "/etc/passwd" : passwdPath, groupPath.isEmpty() ? "/etc/group" : groupPath); }
SettingsPage* createOtherUsersPage(const QString& passwdPath, const QString& groupPath) { return new OtherUsersPage(passwdPath.isEmpty() ? "/etc/passwd" : passwdPath, groupPath.isEmpty() ? "/etc/group" : groupPath); }

void registerAccountsPages(Catalog& c) {
  c.add({"accounts.info", "Accounts", "Your info", "Your name, user name, account type and groups", {"profile", "user", "account", "administrator", "username", "groups"},
         {{"Account", {"name", "user name", "administrator"}}, {"Groups", {"sudo"}}},
         [](ShellContext&) -> SettingsPage* { return createYourInfoPage({}, {}); }});
  c.add({"accounts.other", "Accounts", "Other users", "Other accounts on this computer", {"users", "family", "accounts", "people"},
         {{"Other users", {"accounts", "people"}}},
         [](ShellContext&) -> SettingsPage* { return createOtherUsersPage({}, {}); }});
}

void registerTimeLanguagePages(Catalog& c) {
  c.add({"time.datetime", "Time & Language", "Date & time", "Time zone, automatic time and clock format", {"clock", "timezone", "ntp", "24-hour", "12-hour", "time zone"},
         {{"Clock format", {"24-hour", "12-hour"}}, {"Time zone", {"timezone"}}, {"Set time automatically", {"ntp", "sync"}}},
         [](ShellContext& ctx) -> SettingsPage* { return createDateTimePage(ctx, {}, {}); }});
  c.add({"time.language", "Time & Language", "Language & region", "System language and keyboard layout", {"locale", "keyboard", "layout", "translate", "region"},
         {{"System language", {"locale", "language"}}, {"Keyboard", {"layout", "keymap"}}},
         [](ShellContext&) -> SettingsPage* { return createLanguagePage({}, {}, {}); }});
}

}  // namespace screw::settings
