#pragma once

#include <QString>
#include <QStringList>

#include "settings_catalog.h"

namespace screw::settings {

class SettingsPage;
/// Pages that talk to external tools can be created with a fake tool in tests.
SettingsPage* createDisplayPage(shell::ShellContext& ctx, const QString& wlrRandrPath);
SettingsPage* createSoundPage(shell::ShellContext& ctx, const QString& wpctlPath);
SettingsPage* createWifiPage(shell::ShellContext& ctx, const QString& nmcliPath);
SettingsPage* createEthernetPage(shell::ShellContext& ctx, const QString& nmcliPath);
SettingsPage* createVpnPage(shell::ShellContext& ctx, const QString& nmcliPath);
SettingsPage* createAirplanePage(shell::ShellContext& ctx, const QString& nmcliPath);
SettingsPage* createAdvancedNetworkPage(shell::ShellContext& ctx, const QString& nmcliPath);
SettingsPage* createBluetoothPage(shell::ShellContext& ctx, const QString& bluetoothctlPath);
SettingsPage* createInstalledAppsPage(shell::ShellContext& ctx, const QStringList& applicationDirs, const QString& userDir, const QString& dpkg, const QString& apt, const QString& pkexec);
SettingsPage* createDefaultAppsPage(shell::ShellContext& ctx, const QStringList& applicationDirs, const QString& userDir, const QString& configDir);
SettingsPage* createStartupPage(shell::ShellContext& ctx, const QStringList& applicationDirs, const QString& userDir, const QString& autostartUserDir, const QStringList& autostartSystemDirs);
SettingsPage* createDateTimePage(shell::ShellContext& ctx, const QString& timedatectl, const QString& pkexec);
SettingsPage* createLanguagePage(const QString& localectl, const QString& locale, const QString& pkexec);
SettingsPage* createYourInfoPage(const QString& passwdPath, const QString& groupPath);
SettingsPage* createOtherUsersPage(const QString& passwdPath, const QString& groupPath);
void registerAccountsPages(Catalog& catalog);
void registerTimeLanguagePages(Catalog& catalog);
void registerAppsPages(Catalog& catalog);
void registerDeveloperPages(Catalog& catalog);
void registerDrivePages(Catalog& catalog);
void registerPhase5Pages(Catalog& catalog);
void registerShortcutPages(Catalog& catalog);
void registerNetworkPages(Catalog& catalog);
void registerBluetoothPages(Catalog& catalog);
void registerDisplayPage(Catalog& catalog);
void registerSoundPage(Catalog& catalog);

/// Each function registers the pages of one area. Only fully working pages are registered.
void registerSystemPages(Catalog& catalog);
void registerPersonalizationPages(Catalog& catalog);

/// Registers every implemented page, in sidebar order.
inline void registerAllPages(Catalog& catalog) {
  registerDisplayPage(catalog);
  registerSoundPage(catalog);
  registerSystemPages(catalog);
  registerBluetoothPages(catalog);
  registerNetworkPages(catalog);
  registerPersonalizationPages(catalog);
  registerAppsPages(catalog);
  registerDeveloperPages(catalog);
  registerDrivePages(catalog);
  registerAccountsPages(catalog);
  registerTimeLanguagePages(catalog);
  registerPhase5Pages(catalog);
  registerShortcutPages(catalog);
}

}  // namespace screw::settings
