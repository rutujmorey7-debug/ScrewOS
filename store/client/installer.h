#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <memory>

#include "screw/appfs/screw_appfs.h"
#include "signature.h"

namespace screw::store {

/// What the server says about one published version (GET /apps/{id}/versions/{v}/meta).
struct PackageMeta {
  QString appId, version, sha256, signature;
  qint64 sizeBytes = 0;
  QStringList permissions;
  struct Dep { QString appId, minVersion; };
  QList<Dep> dependencies;
  static PackageMeta fromJson(const QJsonObject& o);
  QJsonObject toJson() const;
};

struct OpResult {
  bool ok = false;
  QString error;  ///< Human-readable.
  QString version;
};

/// The security-critical part of installing: everything here is synchronous and never touches the network.
/// Order: SHA-256 of the file == store-announced hash, signature verified with a trusted key, package decoded and
/// validated by ScrewAppFS (layout, manifest, id/version == meta), only then install/update. Never runs the app,
/// never uses root.
class Installer {
 public:
  Installer(appfs::ScrewAppFS* fs, const TrustStore* trust) : fs_(fs), trust_(trust) {}

  /// Verifies a downloaded package against `meta` (hash + signature). Empty string = fine.
  QString verify(const QString& packagePath, const PackageMeta& meta) const;
  OpResult install(const QString& packagePath, const PackageMeta& meta);
  OpResult update(const QString& packagePath, const PackageMeta& meta);
  /// A package with no store signature (offline file). Hash-only integrity: the caller must have asked the user.
  OpResult installUnsigned(const QString& packagePath, bool isUpdate);
  OpResult uninstall(const QString& appId, bool deleteData);
  /// Restores the newest backup made by an update (ScrewAppFS backs up before every update).
  OpResult rollback(const QString& appId);

  /// True when `dep` is satisfied by what is installed (or by an OS component: org.screwos.* ids that exist in the catalogue as `system`).
  bool dependencySatisfied(const PackageMeta::Dep& dep, const QStringList& systemApps) const;
  QString installedVersion(const QString& appId) const;

 private:
  OpResult finish(const appfs::Result<appfs::AppInfo>& r, const QString& what);
  appfs::ScrewAppFS* fs_;
  const TrustStore* trust_;
};

}  // namespace screw::store
