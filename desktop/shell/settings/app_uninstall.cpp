#include "app_uninstall.h"

#include <QRegularExpression>
#include <QStandardPaths>

#include "../tool_runner.h"

namespace screw::settings {

AppUninstaller::AppUninstaller(Tools t, QObject* parent) : QObject(parent), dpkg_(t.dpkg), apt_(t.apt), pkexec_(t.pkexec) {
  if (dpkg_.isEmpty()) dpkg_ = QStandardPaths::findExecutable("dpkg");
  if (apt_.isEmpty()) apt_ = QStandardPaths::findExecutable("apt-get");
  if (pkexec_.isEmpty()) pkexec_ = QStandardPaths::findExecutable("pkexec");
}

QString AppUninstaller::missingToolReason() const {
  if (apt_.isEmpty()) return "apt-get is not installed, so packages cannot be removed here.";
  if (dpkg_.isEmpty()) return "dpkg is not installed, so the owning package cannot be found.";
  if (pkexec_.isEmpty()) return "pkexec (Polkit) is not installed, so removing packages needs administrator rights that cannot be requested.";
  return {};
}

bool AppUninstaller::validPackage(const QString& p) {
  static const QRegularExpression re("^[a-z0-9][a-z0-9+.-]{0,100}$");
  return re.match(p).hasMatch();
}

bool AppUninstaller::isProtected(const QString& p) {
  static const QStringList exact{"apt", "dpkg", "bash", "dash", "sudo", "login", "passwd", "init", "udev", "labwc", "wireplumber", "xwayland", "coreutils", "util-linux", "grub-common", "e2fsprogs", "mount", "pkexec", "polkitd", "dbus", "dbus-daemon", "kmod", "initramfs-tools"};
  static const QStringList prefixes{"screw", "ubuntu-", "systemd", "linux-", "grub", "polkit", "dbus", "pipewire", "network-manager", "bluez", "xdg-", "qt6-", "mesa", "casper", "cloud-init", "netplan", "openssh-server", "xserver-xorg", "wayland", "plymouth"};
  if (exact.contains(p)) return true;
  if (p.startsWith("lib") && !p.startsWith("libreoffice")) return true;  // libraries are never removed from here
  for (const QString& pre : prefixes)
    if (p.startsWith(pre)) return true;
  return false;
}

QString AppUninstaller::parseOwner(const QString& out) {
  // "pkg: /path", "pkg:amd64: /path" or "pkg1, pkg2: /path"
  const QString line = out.section('\n', 0, 0).trimmed();
  const int colon = line.indexOf(": /");
  if (colon < 0) return {};
  QString names = line.left(colon);
  names = names.section(',', 0, 0).trimmed();
  names = names.section(':', 0, 0);
  return validPackage(names) ? names : QString();
}

UninstallPlan AppUninstaller::parsePlan(const QString& package, const QString& sim) {
  UninstallPlan plan;
  plan.package = package;
  if (!validPackage(package)) {
    plan.refusal = "Invalid package name.";
    return plan;
  }
  static const QRegularExpression remv("^Remv\\s+(\\S+)");
  for (const QString& line : sim.split('\n')) {
    const auto m = remv.match(line);
    if (m.hasMatch()) plan.removes << m.captured(1).section(':', 0, 0);
  }
  if (!plan.removes.contains(package)) {
    plan.removes.clear();
    plan.refusal = "apt does not plan to remove this package.";
    return plan;
  }
  for (const QString& r : plan.removes) {
    if (isProtected(r)) {
      plan.refusal = r == package ? "\"" + r + "\" is part of the system and cannot be removed here."
                                  : "Removing it would also remove the system package \"" + r + "\".";
      return plan;
    }
  }
  if (plan.removes.size() > kMaxRemovals) plan.refusal = QString("Removing it would also remove %1 other packages. Use the terminal if you really want this.").arg(plan.removes.size() - 1);
  return plan;
}

void AppUninstaller::findOwner(const QString& path) {
  if (!canFindOwner()) {
    emit ownerFound(path, {});
    return;
  }
  shell::runTool(this, dpkg_, {"-S", "--", path}, 8000, [this, path](const shell::ToolResult& r) { emit ownerFound(path, r.ok ? parseOwner(r.output) : QString()); });
}

void AppUninstaller::plan(const QString& package) {
  if (!validPackage(package) || !canPlan()) {
    UninstallPlan p;
    p.package = package;
    p.refusal = !canPlan() ? missingToolReason() : "Invalid package name.";
    emit planReady(p);
    return;
  }
  shell::runTool(this, apt_, {"-s", "remove", "--", package}, 30000, [this, package](const shell::ToolResult& r) {
    if (!r.ok) {
      UninstallPlan p;
      p.package = package;
      p.refusal = "apt could not plan the removal: " + (r.error.isEmpty() ? r.output.section('\n', 0, 0) : r.error.section('\n', 0, 0));
      emit planReady(p);
      return;
    }
    emit planReady(parsePlan(package, r.output));
  });
}

void AppUninstaller::remove(const UninstallPlan& plan) {
  if (!plan.allowed() || !validPackage(plan.package)) {
    emit removeFinished(false, plan.refusal.isEmpty() ? "Nothing to remove." : plan.refusal);
    return;
  }
  if (!canRemove()) {
    emit removeFinished(false, missingToolReason());
    return;
  }
  // `apt-get remove` (not purge, never autoremove) so configuration files and other packages are left alone.
  shell::runTool(this, pkexec_, {apt_, "remove", "-y", "--", plan.package}, 600000, [this](const shell::ToolResult& r) {
    if (r.ok) emit removeFinished(true, {});
    else if (r.exitCode == 126 || r.exitCode == 127) emit removeFinished(false, "Administrator authorisation was not granted.");
    else emit removeFinished(false, r.error.isEmpty() ? r.output.section('\n', -2, -2).trimmed().left(160) : r.error.section('\n', 0, 0).left(160));
  });
}

}  // namespace screw::settings
