#include "apt_catalog.h"

#include <apt-pkg/algorithms.h>
#include <apt-pkg/cachefile.h>
#include <apt-pkg/configuration.h>
#include <apt-pkg/depcache.h>
#include <apt-pkg/error.h>
#include <apt-pkg/init.h>
#include <apt-pkg/pkgrecords.h>
#include <apt-pkg/pkgsystem.h>
#include <apt-pkg/policy.h>
#include <apt-pkg/upgrade.h>
#include <apt-pkg/version.h>

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <algorithm>
#include <cstring>
#include <mutex>

namespace screw::pkg {
namespace {

std::once_flag g_aptInit;
bool g_aptInitOk = false;

QString aptErrors() {
  QString out;
  std::string msg;
  while (!_error->empty()) {
    _error->PopMessage(msg);
    if (!out.isEmpty()) out += "; ";
    out += QString::fromStdString(msg);
  }
  return out;
}

QString q(const char* s) { return s ? QString::fromUtf8(s) : QString(); }

bool ubuntuOrigin(const pkgCache::VerIterator& v) {
  for (auto vf = v.FileList(); !vf.end(); ++vf) {
    const pkgCache::PkgFileIterator f = vf.File();
    if (!f.end() && f.Origin() && std::strcmp(f.Origin(), "Ubuntu") == 0 && f.Archive() && f.Component() &&
        q(f.Archive()).startsWith("noble")) {
      static const QStringList comps{"main", "restricted", "universe", "multiverse"};
      if (comps.contains(q(f.Component()))) return true;
    }
  }
  return false;
}

QString originLabel(const pkgCache::VerIterator& v) {
  for (auto vf = v.FileList(); !vf.end(); ++vf) {
    const pkgCache::PkgFileIterator f = vf.File();
    if (!f.end() && f.Origin() && f.Archive()) return q(f.Origin()) + " " + q(f.Archive()) + (f.Component() ? "/" + q(f.Component()) : QString());
  }
  return {};
}

bool skipFallbackName(const QString& n) {
  static const QStringList badSuffix{"-dev", "-doc", "-docs", "-data", "-common", "-dbg", "-dbgsym", "-bin", "-core", "-l10n", "-locale", "-i18n", "-examples", "-demo", "-plugin", "-plugins", "-utils-common", "-headers", "-static"};
  static const QStringList badPrefix{"lib", "linux-", "fonts-", "language-pack", "task-", "python3-", "python-", "golang-", "node-", "ruby-", "php-", "r-cran-", "r-bioc-", "gir1.2-", "ubuntu-", "xserver-", "xfonts-", "kde-", "gnome-shell-extension", "texlive-", "openjdk-", "dh-", "gcc-", "g++-", "cpp-", "firmware-", "wamerican", "wbritish", "hunspell-", "aspell-", "myspell-", "mythes-", "hyphen-", "libreoffice-l10n", "libreoffice-help"};
  for (const QString& s : badSuffix)
    if (n.endsWith(s)) return true;
  for (const QString& p : badPrefix)
    if (n.startsWith(p) && !n.startsWith("libreoffice")) return true;
  return false;
}

}  // namespace

struct AptCatalog::Impl {
  pkgCacheFile cf;
  std::unique_ptr<pkgRecords> recs;
  QList<AppInfo> apps;
  QHash<QString, QString> shortDesc;  // package -> apt short description, for search
  AppStreamIndex as;
};

AptCatalog::AptCatalog(CatalogOptions opt) : d_(std::make_unique<Impl>()), opt_(std::move(opt)) {}
AptCatalog::~AptCatalog() = default;

int AptCatalog::packageCount() const {
  pkgCache* c = d_->cf.GetPkgCache();
  return c ? static_cast<int>(c->Head().PackageCount) : 0;
}

bool AptCatalog::isProtectedName(const QString& p) {
  static const QStringList exact{"apt", "dpkg", "bash", "dash", "sudo", "login", "passwd", "init", "udev", "labwc", "wireplumber", "xwayland", "coreutils", "util-linux", "grub-common", "e2fsprogs", "mount", "pkexec", "polkitd", "dbus", "dbus-daemon", "kmod", "initramfs-tools", "libc6", "sed", "grep", "tar", "gzip", "findutils", "base-files", "base-passwd", "ubuntu-minimal", "ubuntu-standard", "ubuntu-desktop"};
  static const QStringList prefixes{"screw", "ubuntu-", "systemd", "linux-", "grub", "polkit", "dbus", "pipewire", "network-manager", "bluez", "xdg-", "qt6-", "libqt6", "mesa", "casper", "cloud-init", "netplan", "openssh-server", "xserver-xorg", "wayland", "plymouth", "libapt", "libc6", "libstdc++", "libgcc"};
  if (exact.contains(p)) return true;
  for (const QString& pre : prefixes)
    if (p.startsWith(pre)) return true;
  return false;
}

bool AptCatalog::open() {
  error_.clear();
  d_->apps.clear();
  d_->shortDesc.clear();
  d_->as = AppStreamIndex();
  d_->recs.reset();
  d_->cf.Close();
  std::call_once(g_aptInit, [] {
    g_aptInitOk = pkgInitConfig(*_config) && pkgInitSystem(*_config, _system);
  });
  if (!g_aptInitOk) {
    error_ = "Could not initialise libapt-pkg: " + aptErrors();
    return false;
  }
  _error->Discard();
  if (!d_->cf.Open(nullptr, false)) {
    error_ = "Could not read the package database: " + aptErrors();
    return false;
  }
  _error->Discard();
  pkgCache* cache = d_->cf.GetPkgCache();
  pkgPolicy* policy = d_->cf.GetPolicy();
  if (!cache || !policy) {
    error_ = "The package database is unavailable.";
    return false;
  }
  d_->recs = std::make_unique<pkgRecords>(*cache);

  int withCandidate = 0;
  for (auto P = cache->PkgBegin(); !P.end(); ++P)
    if (!policy->GetCandidateVer(P).end() && ++withCandidate > 0) break;
  listsMissing_ = withCandidate == 0;

  if (!opt_.buildAppList) {
    source_ = Source::None;
    return true;
  }
  d_->as.loadDirectory(opt_.aptListsDir, opt_.arch, opt_.locale);
  source_ = !d_->as.isEmpty() ? Source::AppStream : (opt_.allowSectionFallback ? Source::DebianSections : Source::None);

  auto addPackage = [&](const pkgCache::PkgIterator& P, const AppStreamEntry* e) {
    const pkgCache::VerIterator cand = policy->GetCandidateVer(P);
    const pkgCache::VerIterator cur = P.CurrentVer();
    if (cand.end() && cur.end()) return;
    const QString name = q(P.Name());
    if (!cand.end() && !ubuntuOrigin(cand) && cur.end()) return;  // never offer non-Ubuntu packages
    AppInfo a = info(name, e == nullptr);  // AppStream supplies the text; skip apt's description lookup
    if (a.package.isEmpty()) return;
    if (e) {
      a.fromAppStream = true;
      a.name = e->name;
      if (!e->summary.isEmpty()) a.summary = e->summary;
      a.category = mapCategories(e->categories);
      if (a.category == Category::Other) a.category = mapSection(a.section);
      if (e->iconIsStock) a.icon = e->icon;
      else a.icon = findCachedIcon(e->icon, opt_.iconRoots);
    }
    d_->shortDesc.insert(name, a.summary);
    d_->apps.append(a);
  };

  if (source_ == Source::AppStream) {
    for (auto it = d_->as.entries().cbegin(); it != d_->as.entries().cend(); ++it) {
      const pkgCache::PkgIterator P = cache->FindPkg(it.key().toStdString(), "native");
      if (!P.end()) addPackage(P, &it.value());
    }
  } else if (source_ == Source::DebianSections) {
    for (auto P = cache->PkgBegin(); !P.end(); ++P) {
      const std::string arch = P.Arch();
      if (arch != "all" && arch != opt_.arch.toStdString()) continue;
      const pkgCache::VerIterator cand = policy->GetCandidateVer(P);
      if (cand.end() || (P->Flags & (pkgCache::Flag::Essential | pkgCache::Flag::Important))) continue;
      const QString name = q(P.Name());
      if (skipFallbackName(name)) continue;
      const Category c = mapSection(q(cand.Section()));
      if (c == Category::Other) continue;
      if (cand->Priority == pkgCache::State::Required || cand->Priority == pkgCache::State::Important) continue;
      addPackage(P, nullptr);
    }
  }
  std::sort(d_->apps.begin(), d_->apps.end(), [](const AppInfo& a, const AppInfo& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
  _error->Discard();
  return true;
}

AppInfo AptCatalog::info(const QString& package, bool withDescription) const {
  AppInfo a;
  pkgCache* cache = d_->cf.GetPkgCache();
  pkgPolicy* policy = d_->cf.GetPolicy();
  if (!cache || !policy || !validPackageName(package)) return a;
  const pkgCache::PkgIterator P = cache->FindPkg(package.toStdString(), "native");
  if (P.end()) return a;
  const pkgCache::VerIterator cand = policy->GetCandidateVer(P);
  const pkgCache::VerIterator cur = P.CurrentVer();
  const pkgCache::VerIterator v = !cand.end() ? cand : cur;
  if (v.end()) return a;
  a.package = q(P.Name());
  a.name = a.package;
  a.section = q(v.Section());
  a.category = mapSection(a.section);
  a.installed = !cur.end();
  a.installedVersion = cur.end() ? QString() : q(cur.VerStr());
  a.candidateVersion = cand.end() ? QString() : q(cand.VerStr());
  a.upgradable = a.installed && !cand.end() && cache->VS->CmpVersion(cur.VerStr(), cand.VerStr()) < 0;
  a.downloadSize = static_cast<qint64>(v->Size);
  a.installedSize = static_cast<qint64>(v->InstalledSize);
  a.origin = originLabel(v);
  a.isProtected = isProtected(a.package);
  if (d_->recs && withDescription) {
    const pkgCache::DescIterator desc = v.TranslatedDescription();
    if (!desc.end()) {
      pkgRecords::Parser& par = d_->recs->Lookup(desc.FileList());
      a.summary = QString::fromStdString(par.ShortDesc());
      QString lng = QString::fromStdString(par.LongDesc());
      if (lng.startsWith(a.summary)) lng = lng.mid(a.summary.size()).trimmed();
      // Debian long descriptions use " ." for blank lines and a leading space for continuation.
      QStringList out;
      for (QString l : lng.split('\n')) {
        if (l.trimmed() == ".") l.clear();
        out << (l.startsWith(' ') ? l.mid(1) : l);
      }
      a.description = out.join('\n').trimmed();
    }
    if (!v.FileList().end()) a.homepage = QString::fromStdString(d_->recs->Lookup(v.FileList()).Homepage());
  }
  if (const AppStreamEntry* e = d_->as.find(a.package)) {
    a.fromAppStream = true;
    a.name = e->name;
    if (!e->summary.isEmpty()) a.summary = e->summary;
    a.category = mapCategories(e->categories);
    if (a.category == Category::Other) a.category = mapSection(a.section);
    a.icon = e->iconIsStock ? e->icon : findCachedIcon(e->icon, opt_.iconRoots);
  }
  return a;
}

bool AptCatalog::isProtected(const QString& package) const {
  if (isProtectedName(package)) return true;
  pkgCache* cache = d_->cf.GetPkgCache();
  if (!cache) return false;
  const pkgCache::PkgIterator P = cache->FindPkg(package.toStdString(), "native");
  if (P.end()) return false;
  if (P->Flags & (pkgCache::Flag::Essential | pkgCache::Flag::Important)) return true;
  const pkgCache::VerIterator cur = P.CurrentVer();
  return !cur.end() && (cur->Priority == pkgCache::State::Required || cur->Priority == pkgCache::State::Important);
}

QList<AppInfo> AptCatalog::search(const Query& qy) const {
  QList<AppInfo> out;
  const QStringList words = qy.text.toLower().split(' ', Qt::SkipEmptyParts);
  for (const AppInfo& a : d_->apps) {
    if (qy.filterCategory && a.category != qy.category) continue;
    if (qy.installedOnly && !a.installed) continue;
    if (qy.notInstalledOnly && a.installed) continue;
    if (qy.upgradableOnly && !a.upgradable) continue;
    if (!words.isEmpty()) {
      const QString hay = (a.package + ' ' + a.name + ' ' + a.summary).toLower();
      bool all = true;
      for (const QString& w : words)
        if (!hay.contains(w)) all = false;
      if (!all) continue;
    }
    out.append(a);
  }
  if (!words.isEmpty()) {
    // best matches first: exact name, name prefix, then the rest in alphabetical order
    const QString w = words.first();
    auto rank = [&](const AppInfo& a) {
      if (a.package == w || a.name.compare(w, Qt::CaseInsensitive) == 0) return 0;
      if (a.package.startsWith(w) || a.name.startsWith(w, Qt::CaseInsensitive)) return 1;
      if (a.package.contains(w) || a.name.contains(w, Qt::CaseInsensitive)) return 2;
      return 3;
    };
    std::stable_sort(out.begin(), out.end(), [&](const AppInfo& a, const AppInfo& b) { return rank(a) < rank(b); });
  }
  if (qy.limit > 0 && out.size() > qy.limit) out = out.mid(0, qy.limit);
  return out;
}

QList<AppInfo> AptCatalog::upgradable() const {
  QList<AppInfo> out;
  pkgCache* cache = d_->cf.GetPkgCache();
  pkgPolicy* policy = d_->cf.GetPolicy();
  if (!cache || !policy) return out;
  const std::string arch = opt_.arch.toStdString();
  for (auto P = cache->PkgBegin(); !P.end(); ++P) {
    const pkgCache::VerIterator cur = P.CurrentVer();
    if (cur.end()) continue;
    const std::string pa = P.Arch();
    if (pa != "all" && pa != arch) continue;
    const pkgCache::VerIterator cand = policy->GetCandidateVer(P);
    if (cand.end() || cache->VS->CmpVersion(cur.VerStr(), cand.VerStr()) >= 0) continue;
    AppInfo a = info(q(P.Name()), true);  // updates include non-AppStream packages, so they need apt's own summary
    if (!a.package.isEmpty()) out.append(a);
  }
  std::sort(out.begin(), out.end(), [](const AppInfo& a, const AppInfo& b) { return a.package < b.package; });
  return out;
}

Plan AptCatalog::plan(Op op, const QStringList& targets) const {
  Plan pl;
  pl.op = op;
  pl.targets = targets;
  pkgCache* cache = d_->cf.GetPkgCache();
  pkgPolicy* policy = d_->cf.GetPolicy();
  if (!cache || !policy) {
    pl.refusal = "The package database is not available.";
    return pl;
  }
  if (op == Op::UpgradeAll) {
    if (!targets.isEmpty()) {
      pl.refusal = "Upgrade-all takes no package names.";
      return pl;
    }
  } else if (targets.isEmpty() || targets.size() > 20) {
    pl.refusal = "Choose between one and twenty packages.";
    return pl;
  }
  for (const QString& t : targets)
    if (!validPackageName(t)) {
      pl.refusal = "Invalid package name.";
      return pl;
    }

  pkgDepCache dc(cache, policy);
  if (!dc.Init(nullptr)) {
    pl.refusal = "Could not read the package state: " + aptErrors();
    return pl;
  }
  _error->Discard();

  for (const QString& t : targets) {
    const pkgCache::PkgIterator P = cache->FindPkg(t.toStdString(), "native");
    if (P.end() || (policy->GetCandidateVer(P).end() && P.CurrentVer().end())) {
      pl.refusal = "\"" + t + "\" is not in the Ubuntu package lists.";
      return pl;
    }
    const bool installed = !P.CurrentVer().end();
    const pkgCache::VerIterator cand = policy->GetCandidateVer(P);
    pkgDepCache::ActionGroup group(dc);
    switch (op) {
      case Op::Install:
        if (installed) {
          pl.refusal = "\"" + t + "\" is already installed.";
          return pl;
        }
        if (cand.end() || !ubuntuOrigin(cand)) {
          pl.refusal = "\"" + t + "\" is not available from the Ubuntu repositories.";
          return pl;
        }
        dc.MarkInstall(P, true, 0, true);
        break;
      case Op::Upgrade:
        if (!installed || cand.end() || cache->VS->CmpVersion(P.CurrentVer().VerStr(), cand.VerStr()) >= 0) {
          pl.refusal = "\"" + t + "\" has no update available.";
          return pl;
        }
        if (!ubuntuOrigin(cand)) {
          pl.refusal = "The update for \"" + t + "\" does not come from the Ubuntu repositories.";
          return pl;
        }
        dc.MarkInstall(P, true, 0, true);
        break;
      case Op::Remove:
        if (!installed) {
          pl.refusal = "\"" + t + "\" is not installed.";
          return pl;
        }
        if (isProtected(t)) {
          pl.refusal = "\"" + t + "\" is part of the base system and cannot be removed here.";
          return pl;
        }
        dc.MarkDelete(P, false, 0, true);
        break;
      case Op::UpgradeAll:
        break;
    }
  }
  if (op == Op::UpgradeAll) {
    if (!APT::Upgrade::Upgrade(dc, APT::Upgrade::FORBID_REMOVE_PACKAGES | APT::Upgrade::FORBID_INSTALL_NEW_PACKAGES)) {
      pl.refusal = "The updates cannot be applied together: " + aptErrors();
      return pl;
    }
  }
  if (dc.BrokenCount() != 0) {
    pkgProblemResolver fix(&dc);
    if (!fix.Resolve(true)) {
      pl.refusal = "The dependencies cannot be resolved: " + aptErrors();
      return pl;
    }
  }
  _error->Discard();

  auto item = [&](const pkgCache::PkgIterator& P, pkgDepCache::StateCache& st) {
    PlanItem it;
    it.name = q(P.Name());
    const pkgCache::VerIterator inst = st.InstVerIter(*cache);
    const pkgCache::VerIterator cur = P.CurrentVer();
    if (!inst.end() && st.Install()) {
      it.version = q(inst.VerStr());
      it.downloadSize = static_cast<qint64>(inst->Size);
      it.installedSize = static_cast<qint64>(inst->InstalledSize);
    }
    if (!cur.end()) {
      it.oldVersion = q(cur.VerStr());
      if (st.Delete()) it.installedSize = static_cast<qint64>(cur->InstalledSize);
    }
    return it;
  };

  for (auto P = cache->PkgBegin(); !P.end(); ++P) {
    pkgDepCache::StateCache& st = dc[P];
    if (st.Delete()) {
      pl.removes.append(item(P, st));
    } else if (st.Install()) {
      if (st.Downgrade()) {
        pl.refusal = "\"" + q(P.Name()) + "\" would be downgraded.";
        return pl;
      }
      if (st.NewInstall()) pl.installs.append(item(P, st));
      else if (st.Upgrade()) pl.upgrades.append(item(P, st));
      else continue;
      if (!ubuntuOrigin(st.InstVerIter(*cache))) {
        pl.refusal = "\"" + q(P.Name()) + "\" would come from outside the Ubuntu repositories.";
        return pl;
      }
    }
  }
  auto byName = [](const PlanItem& a, const PlanItem& b) { return a.name < b.name; };
  std::sort(pl.installs.begin(), pl.installs.end(), byName);
  std::sort(pl.upgrades.begin(), pl.upgrades.end(), byName);
  std::sort(pl.removes.begin(), pl.removes.end(), byName);

  for (const PlanItem& r : pl.removes)
    if (isProtected(r.name)) {
      pl.refusal = r.name == (targets.isEmpty() ? QString() : targets.first())
                       ? "\"" + r.name + "\" is part of the base system and cannot be removed here."
                       : "Removing this would also remove the system package \"" + r.name + "\".";
      return pl;
    }
  if (op != Op::Remove && !pl.removes.isEmpty()) {
    pl.refusal = "This operation would remove installed packages, which is not allowed here.";
    return pl;
  }
  if (pl.removes.size() > 60) {
    pl.refusal = QString("Removing this would also remove %1 other packages. Use the terminal if you really want that.").arg(pl.removes.size() - 1);
    return pl;
  }
  if (pl.empty()) {
    pl.refusal = op == Op::UpgradeAll ? "Everything is up to date." : "Nothing to do.";
    return pl;
  }
  for (const PlanItem& i : pl.installs) pl.downloadBytes += i.downloadSize;
  for (const PlanItem& i : pl.upgrades) pl.downloadBytes += i.downloadSize;
  pl.diskDelta = static_cast<qint64>(dc.UsrSize());

  QStringList lines;
  for (const PlanItem& i : pl.installs) lines << "I " + i.name + " " + i.version;
  for (const PlanItem& i : pl.upgrades) lines << "U " + i.name + " " + i.version;
  for (const PlanItem& i : pl.removes) lines << "R " + i.name;
  lines.sort();
  pl.hash = QString::fromLatin1(QCryptographicHash::hash((opName(op) + "\n" + lines.join('\n')).toUtf8(), QCryptographicHash::Sha256).toHex());
  return pl;
}

QString formatSize(qint64 b) {
  const double v = static_cast<double>(b < 0 ? -b : b);
  QString s;
  if (v < 1024) s = QString::number(b < 0 ? -b : b) + " B";
  else if (v < 1024.0 * 1024) s = QString::number(v / 1024, 'f', 1) + " kB";
  else if (v < 1024.0 * 1024 * 1024) s = QString::number(v / (1024.0 * 1024), 'f', 1) + " MB";
  else s = QString::number(v / (1024.0 * 1024 * 1024), 'f', 2) + " GB";
  return b < 0 ? "-" + s : s;
}

}  // namespace screw::pkg
