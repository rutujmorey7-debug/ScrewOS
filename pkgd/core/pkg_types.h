// Shared value types for the SCREW OS APT package manager (library, service and Play Store UI).
#pragma once
#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>

namespace screw::pkg {

// The eight catalogue categories shown in the Play Store.
enum class Category { Internet, Development, Education, Graphics, Multimedia, Office, SystemUtilities, Accessories, Other };

QString categoryName(Category c);
QString categoryId(Category c);                 // stable id used in the UI and tests
Category categoryFromId(const QString& id);
// Map freedesktop/AppStream categories (and as a fallback a Debian section) to a catalogue category.
Category mapCategories(const QStringList& freedesktopCategories);
Category mapSection(const QString& debianSection);

struct AppInfo {
  QString package;       // dpkg package name
  QString name;          // display name (AppStream) or package name
  QString summary;       // one line
  QString description;   // long description (plain text)
  QString homepage;
  QString icon;          // AppStream icon: absolute file path if cached, else a theme icon name, else empty
  QString section;
  QString installedVersion;
  QString candidateVersion;
  QString origin;        // e.g. "Ubuntu noble/universe"
  Category category = Category::Other;
  qint64 downloadSize = 0;   // bytes of the candidate .deb
  qint64 installedSize = 0;  // bytes on disk once installed
  bool installed = false;
  bool upgradable = false;
  bool fromAppStream = false;
  bool isProtected = false;  // part of the base system: never offered for removal
};

struct PlanItem {
  QString name;
  QString version;      // version that will be installed (empty for removals)
  QString oldVersion;   // installed version (upgrades / removals)
  qint64 downloadSize = 0;
  qint64 installedSize = 0;
};

enum class Op { Install, Remove, Upgrade, UpgradeAll };

QString opName(Op op);
bool opFromName(const QString& s, Op* out);

// What an operation would do. Computed by libapt-pkg in memory; nothing is changed.
struct Plan {
  Op op = Op::Install;
  QStringList targets;
  QList<PlanItem> installs;  // newly installed (includes dependencies)
  QList<PlanItem> upgrades;
  QList<PlanItem> removes;
  qint64 downloadBytes = 0;
  qint64 diskDelta = 0;      // + more disk used, - freed
  QString refusal;           // non-empty: the operation must not run; shown to the user
  QString hash;              // sha256 over the exact transaction; the service re-computes and compares
  bool ok() const { return refusal.isEmpty(); }
  bool empty() const { return installs.isEmpty() && upgrades.isEmpty() && removes.isEmpty(); }
};

// Package names: Debian policy, lower-case only, so nothing here can be mistaken for an option or shell syntax.
bool validPackageName(const QString& name);
// "name=version" pins; the version charset follows Debian policy.
bool validVersion(const QString& v);

}  // namespace screw::pkg
