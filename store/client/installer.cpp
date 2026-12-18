#include "installer.h"

#include <QJsonArray>

#include "screw/core/sha256.h"
#include "screw/packaging/manifest.h"
#include "screw/packaging/package.h"

namespace screw::store {

PackageMeta PackageMeta::fromJson(const QJsonObject& o) {
  PackageMeta m;
  m.appId = o["app_id"].toString();
  m.version = o["version"].toString();
  m.sha256 = o["sha256"].toString();
  m.signature = o["signature"].toString();
  m.sizeBytes = static_cast<qint64>(o["size_bytes"].toDouble());
  for (const QJsonValue& p : o["permissions"].toArray()) m.permissions << p.toObject()["name"].toString();
  for (const QJsonValue& d : o["dependencies"].toArray()) m.dependencies.push_back({d.toObject()["app_id"].toString(), d.toObject()["min_version"].toString()});
  return m;
}

QJsonObject PackageMeta::toJson() const {
  QJsonArray perms, deps;
  for (const QString& p : permissions) perms.append(QJsonObject{{"name", p}});
  for (const Dep& d : dependencies) deps.append(QJsonObject{{"app_id", d.appId}, {"min_version", d.minVersion}});
  return {{"app_id", appId}, {"version", version}, {"sha256", sha256}, {"signature", signature}, {"size_bytes", static_cast<double>(sizeBytes)}, {"permissions", perms}, {"dependencies", deps}};
}

QString Installer::verify(const QString& path, const PackageMeta& meta) const {
  if (meta.sha256.size() != 64 || meta.signature.isEmpty()) return "The store did not provide a checksum and signature for this package.";
  const auto actual = core::sha256File(path.toStdString());
  if (!actual) return "The downloaded package could not be read.";
  if (QString::fromStdString(*actual).compare(meta.sha256, Qt::CaseInsensitive) != 0)
    return "The downloaded package is corrupted or was modified in transit (checksum mismatch). It was not installed.";
  QString err;
  if (!trust_->verifyWithAny(meta.appId, meta.version, meta.sha256.toLower(), meta.signature, &err)) return err;
  return {};
}

OpResult Installer::finish(const appfs::Result<appfs::AppInfo>& r, const QString& what) {
  if (!r.ok()) return {false, QString("%1 failed: %2").arg(what, QString::fromStdString(r.error())), {}};
  return {true, {}, QString::fromStdString(r.value.manifest.version)};
}

static QString checkIdentity(const QString& path, const PackageMeta& meta, packaging::Package* out) {
  const auto st = packaging::readPackageFile(path.toStdString(), *out);
  if (!st.isOk()) return "The package is not valid: " + QString::fromStdString(st.message());
  if (QString::fromStdString(out->manifest.id) != meta.appId || QString::fromStdString(out->manifest.version) != meta.version)
    return "The package contents do not match what the store announced (id or version differs). It was not installed.";
  return {};
}

OpResult Installer::install(const QString& path, const PackageMeta& meta) {
  if (fs_ == nullptr) return {false, "The application filesystem is not available.", {}};
  if (const QString e = verify(path, meta); !e.isEmpty()) return {false, e, {}};
  packaging::Package pkg;
  if (const QString e = checkIdentity(path, meta, &pkg); !e.isEmpty()) return {false, e, {}};
  if (fs_->app_exists(meta.appId.toStdString())) return {false, "This application is already installed. Use Update instead.", {}};
  appfs::InstallOptions opt;
  opt.grantedPermissions = pkg.manifest.permissions;  // the UI shows the list and confirms before calling
  return finish(fs_->install_app(pkg, opt), "Installation");
}

OpResult Installer::update(const QString& path, const PackageMeta& meta) {
  if (fs_ == nullptr) return {false, "The application filesystem is not available.", {}};
  if (const QString e = verify(path, meta); !e.isEmpty()) return {false, e, {}};
  packaging::Package pkg;
  if (const QString e = checkIdentity(path, meta, &pkg); !e.isEmpty()) return {false, e, {}};
  if (!fs_->app_exists(meta.appId.toStdString())) return {false, "This application is not installed.", {}};
  appfs::InstallOptions opt;
  const auto old = fs_->get_app_info(meta.appId.toStdString());
  if (old.ok()) opt.grantedPermissions = old.value.granted;  // updates never widen permissions (ScrewAppFS enforces it)
  const auto r = fs_->update_app(pkg, opt);
  OpResult out = finish(r, "The update");
  if (!out.ok) out.error += " Your installed version was not changed.";
  return out;
}

OpResult Installer::installUnsigned(const QString& path, bool isUpdate) {
  if (fs_ == nullptr) return {false, "The application filesystem is not available.", {}};
  appfs::InstallOptions opt;
  packaging::Package pkg;
  const auto st = packaging::readPackageFile(path.toStdString(), pkg);
  if (!st.isOk()) return {false, "The package is not valid: " + QString::fromStdString(st.message()), {}};
  opt.grantedPermissions = pkg.manifest.permissions;
  return finish(isUpdate ? fs_->update_app(pkg, opt) : fs_->install_app(pkg, opt), isUpdate ? "The update" : "Installation");
}

OpResult Installer::uninstall(const QString& appId, bool deleteData) {
  if (fs_ == nullptr) return {false, "The application filesystem is not available.", {}};
  const auto info = fs_->get_app_info(appId.toStdString());
  appfs::UninstallOptions opt;
  opt.deleteData = deleteData;
  const auto st = fs_->uninstall_app(appId.toStdString(), opt);
  if (!st.isOk()) return {false, "Uninstall failed: " + QString::fromStdString(st.message()), {}};
  return {true, {}, info.ok() ? QString::fromStdString(info.value.manifest.version) : QString()};
}

OpResult Installer::rollback(const QString& appId) {
  if (fs_ == nullptr) return {false, "The application filesystem is not available.", {}};
  const auto list = fs_->list_backups(appId.toStdString());
  if (!list.ok() || list.value.empty()) return {false, "There is no earlier version to roll back to.", {}};
  auto best = list.value.front();
  for (const auto& b : list.value)
    if (b.createdAt > best.createdAt) best = b;
  appfs::RestoreOptions ro;
  ro.restoreData = false;  // keep the user's current data; only the program files go back
  return finish(fs_->restore_app(appId.toStdString(), best.name, ro), "Rollback");
}

QString Installer::installedVersion(const QString& appId) const {
  if (fs_ == nullptr) return {};
  const auto i = fs_->get_app_info(appId.toStdString());
  return i.ok() ? QString::fromStdString(i.value.manifest.version) : QString();
}

bool Installer::dependencySatisfied(const PackageMeta::Dep& dep, const QStringList& systemApps) const {
  if (systemApps.contains(dep.appId)) return true;
  const QString v = installedVersion(dep.appId);
  if (v.isEmpty()) return false;
  return dep.minVersion.isEmpty() || packaging::compareVersions(v.toStdString(), dep.minVersion.toStdString()) >= 0;
}

}  // namespace screw::store
