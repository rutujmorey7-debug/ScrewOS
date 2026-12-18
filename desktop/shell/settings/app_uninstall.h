#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

namespace screw::settings {

struct UninstallPlan {
  QString package;
  QStringList removes;  ///< Everything apt would remove (including `package`).
  QString refusal;      ///< Non-empty = must not be removed from here, with the reason.
  bool allowed() const { return refusal.isEmpty() && !removes.isEmpty(); }
};

/// Removing installed applications safely: finds the owning package (`dpkg -S`), simulates the removal (`apt-get -s remove`),
/// refuses protected system packages or removals that would take many other packages with them, and performs the removal
/// with `pkexec apt-get remove` so Polkit asks for authorisation. Nothing runs as root without that prompt.
class AppUninstaller : public QObject {
  Q_OBJECT
 public:
  struct Tools {
    QString dpkg, apt, pkexec;  ///< Empty = look up in PATH.
  };
  explicit AppUninstaller(Tools tools = {}, QObject* parent = nullptr);

  bool canFindOwner() const noexcept { return !dpkg_.isEmpty(); }
  bool canPlan() const noexcept { return !apt_.isEmpty(); }
  bool canRemove() const noexcept { return !apt_.isEmpty() && !pkexec_.isEmpty(); }
  QString missingToolReason() const;

  void findOwner(const QString& desktopFilePath);  ///< -> ownerFound
  void plan(const QString& package);                ///< -> planReady
  void remove(const UninstallPlan& plan);           ///< -> removeFinished

  static QString parseOwner(const QString& dpkgOutput);
  static UninstallPlan parsePlan(const QString& package, const QString& aptSimulation);
  static bool isProtected(const QString& package);
  static bool validPackage(const QString& package);
  static constexpr int kMaxRemovals = 8;

 signals:
  void ownerFound(const QString& path, const QString& package);  ///< package empty = not owned by a package
  void planReady(const UninstallPlan& plan);
  void removeFinished(bool ok, const QString& message);

 private:
  QString dpkg_, apt_, pkexec_;
};

}  // namespace screw::settings
