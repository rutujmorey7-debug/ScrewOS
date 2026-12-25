// Read-only view of the APT package database, built on libapt-pkg. This runs in the unprivileged UI:
// it never takes the dpkg lock and never changes anything. It also computes (in memory) what an
// install/remove/upgrade would do, so the user can confirm exact package lists before anything runs.
#pragma once
#include <memory>

#include "appstream_index.h"
#include "pkg_types.h"

namespace screw::pkg {

struct Query {
  QString text;                         // matched against package name, display name, summary and description
  Category category = Category::Other;  // ignored unless filterCategory
  bool filterCategory = false;
  bool installedOnly = false;
  bool notInstalledOnly = false;
  bool upgradableOnly = false;
  int limit = 0;                        // 0 = unlimited
};

struct CatalogOptions {
  QString aptListsDir = "/var/lib/apt/lists";
  QString arch = "amd64";
  QStringList iconRoots{"/var/lib/swcatalog/icons", "/var/cache/swcatalog/icons", "/usr/share/swcatalog/icons"};
  QString locale = "C";
  // When AppStream data is missing the catalogue falls back to Debian sections. Never silently: see source().
  bool allowSectionFallback = true;
  // false: open the APT cache for planning only (the privileged service never needs the application list).
  bool buildAppList = true;
};

class AptCatalog {
 public:
  explicit AptCatalog(CatalogOptions opt = {});
  ~AptCatalog();
  AptCatalog(const AptCatalog&) = delete;
  AptCatalog& operator=(const AptCatalog&) = delete;

  // (Re)opens the APT cache and rebuilds the application list. False + error() on failure.
  bool open();
  QString error() const { return error_; }

  enum class Source { None, AppStream, DebianSections };
  Source source() const { return source_; }
  // True when the package lists are missing/empty (apt-get update was never run).
  bool listsMissing() const { return listsMissing_; }
  int packageCount() const;  // all packages with a candidate, not just applications

  QList<AppInfo> search(const Query& q) const;
  // Any package (application or not), for details pages and installed checks. package empty on unknown names.
  // withDescription=false skips the (slow on compressed lists) apt description lookup; summary stays empty then.
  AppInfo info(const QString& package, bool withDescription = true) const;
  QList<AppInfo> upgradable() const;
  QList<AppInfo> installedApps() const { Query q; q.installedOnly = true; return search(q); }

  // True for packages that make up the base system: never removed from the store.
  bool isProtected(const QString& package) const;
  static bool isProtectedName(const QString& package);

  // Computes the transaction. All names are validated; every installed or upgraded package must come from an
  // Ubuntu origin. The returned hash identifies the transaction and is checked again by the privileged service.
  Plan plan(Op op, const QStringList& targets) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> d_;
  CatalogOptions opt_;
  QString error_;
  Source source_ = Source::None;
  bool listsMissing_ = false;
};

QString formatSize(qint64 bytes);

}  // namespace screw::pkg
