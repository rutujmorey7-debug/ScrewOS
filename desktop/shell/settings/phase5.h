#pragma once
// Pure logic behind the Phase 5 Settings pages (firewall state, updates, environment variables, security and gaming detection).
// Everything takes an optional root directory so tests can run against a fixture tree; the real system uses "".
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace screw::settings {

// ---- firewall ---------------------------------------------------------------------------------------------------------------------
struct FirewallState {
  bool enabled = false;                    ///< The marker written by the admin helper exists.
  QList<QPair<QString, int>> ports;        ///< Allowed inbound (protocol, port).
  bool nftPresent = false;
};
FirewallState readFirewallState(const QString& root = {});
bool validFirewallPort(const QString& proto, const QString& port);

// ---- updates ----------------------------------------------------------------------------------------------------------------------
struct Upgradable {
  QString name, newVersion, oldVersion;
};
/// Parses `apt list --upgradable` output ("pkg/suite 1.2 amd64 [upgradable from: 1.1]"); other lines are ignored.
QList<Upgradable> parseUpgradable(const QString& text);
bool rebootRequired(const QString& root = {});
/// Time of the last successful `apt update` (seconds since epoch) or 0 if unknown.
qint64 lastAptUpdate(const QString& root = {});

// ---- environment variables (systemd environment.d, applied at the next sign-in) ----------------------------------------------------
struct EnvVar {
  QString name, value;
};
bool validEnvName(const QString& name);
bool validEnvValue(const QString& value, QString* why = nullptr);
QList<EnvVar> parseEnvFile(const QString& text);
QString serializeEnvFile(const QList<EnvVar>& vars);
QString envFilePath(const QString& configHome);
bool saveEnvFile(const QString& configHome, const QList<EnvVar>& vars, QString* error);

// ---- device security --------------------------------------------------------------------------------------------------------------
enum class SecureBoot { NotEfi, Unknown, Enabled, Disabled };
SecureBoot readSecureBoot(const QString& root = {});
/// Number of device-mapper "crypt" devices in `lsblk -J -o NAME,TYPE` output (-1 if unparsable).
int countCryptDevices(const QByteArray& lsblkJson);
int videoDeviceCount(const QString& root = {});
bool soundCardPresent(const QString& root = {});
bool locationServicePresent(const QString& root = {});

// ---- gaming -----------------------------------------------------------------------------------------------------------------------
struct GamingStatus {
  bool gamemode = false, mangohud = false, steam = false, vulkan = false;
  QStringList controllers;   ///< Names of input devices that expose a joystick handler.
  QStringList gpus;          ///< "NVIDIA (nvidia)", "AMD (amdgpu)", ...
  QStringList protonTools;   ///< Proton builds found in the Steam folders (detection only).
};
GamingStatus detectGaming(const QString& root = {}, const QString& home = {});
QStringList parseControllers(const QString& procBusInputDevices);

}  // namespace screw::settings
