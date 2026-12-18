#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>

#include "internal.h"

namespace screw::appfs {

using core::Status;
using detail::readIn;
using detail::writeIn;

namespace {

constexpr std::size_t kMaxJournalBytes = 128 * 1024 * 1024;

template <class T>
Result<T> failure(std::string message) {
  Result<T> r;
  r.status = Status::failure(std::move(message));
  return r;
}

bool isSafeToken(const std::string& s) {
  if (s.empty() || s.size() > 96) return false;
  for (const char c : s) {
    const bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_' || c == '.';
    if (!ok) return false;
  }
  return s != "." && s != "..";
}

/// A journal is read back from disk after a crash, so nothing in it is trusted: every path must be
/// one this code would have generated.
std::string validateTxn(const ScrewAppFS::Txn& t) {
  if (!packaging::isValidAppId(t.id)) return "bad app id";
  if (!isSafeToken(t.opId)) return "bad operation id";
  if (t.op != "install" && t.op != "update" && t.op != "restore" && t.op != "uninstall") return "unknown operation";
  const std::string staging = "runtime/staging/" + t.opId;
  if (t.stagingRoot != staging) return "unexpected staging path";
  if (!t.packagePath.empty() && t.packagePath != "recovery/packages/" + t.id + "/" + t.newVersion + ".screwapp") {
    return "unexpected package path";
  }
  if (!t.packagePath.empty() && !isSafeToken(t.newVersion)) return "bad version";
  for (const auto& s : t.createdStorage) {
    if (s != "data" && s != "config" && s != "cache") return "unknown storage area";
  }
  for (const auto& s : t.swaps) {
    const bool finalOk = s.finalPath == "apps/" + t.id || s.finalPath == "data/" + t.id || s.finalPath == "config/" + t.id;
    if (!finalOk) return "unexpected swap target";
    if (s.stagingPath.compare(0, staging.size() + 1, staging + "/") != 0 || s.backupPath.compare(0, staging.size() + 1, staging + "/") != 0) {
      return "swap path outside staging";
    }
    if (!packaging::isSafeRelativePath(s.stagingPath) || !packaging::isSafeRelativePath(s.backupPath)) return "unsafe swap path";
  }
  return {};
}

bool rootExists(const std::string& absRoot, const std::string& relative) {
  SafeRoot r;
  return SafeRoot::open(absRoot, r).isOk() && r.exists(relative);
}

Status removeIfExists(const std::string& absRoot, const std::string& relative, bool recursive) {
  SafeRoot r;
  if (auto s = SafeRoot::open(absRoot, r); !s.isOk()) return s;
  if (!r.exists(relative)) return Status::success();
  return r.remove(relative, recursive);
}

}  // namespace

// ---- journal ------------------------------------------------------------------------------

Status ScrewAppFS::write_journal(const Txn& txn, const std::string& state) const {
  return writeIn(path("runtime/journal"), txn.opId + ".json", detail::txnToJson(txn, state));
}

void ScrewAppFS::drop_txn(const Txn& txn) const {
  (void)removeTree(path(txn.stagingRoot));
  (void)removeIfExists(path("runtime/journal"), txn.opId + ".json", false);
}

Status ScrewAppFS::roll_back(const Txn& t) {
  // Decide from what is on disk, not from the journal state: a crash can fall between a rename and
  // the journal update, so a "staged" journal may already describe a finished swap.
  SafeRoot root;
  if (auto st = SafeRoot::open(root_, root); !st.isOk()) return st;
  for (auto it = t.swaps.rbegin(); it != t.swaps.rend(); ++it) {
    const auto& s = *it;
    if (root.exists(s.backupPath)) {
      // The old content was moved aside: put it back (whatever stands at the final path is new).
      if (root.exists(s.finalPath)) {
        if (auto st = root.remove(s.finalPath, true); !st.isOk()) return st;
      }
      if (auto st = root.rename(s.backupPath, s.finalPath, false); !st.isOk()) return st;
    } else if (!root.exists(s.stagingPath) && root.exists(s.finalPath) && !s.hadOld) {
      // Nothing was there before and the staged content has been moved into place: remove it.
      if (auto st = root.remove(s.finalPath, true); !st.isOk()) return st;
    }
  }
  for (const auto& area : t.createdStorage) {
    if (auto st = removeIfExists(path(area), t.id, true); !st.isOk()) return st;
  }
  if (t.oldRegistry) {
    if (auto st = writeIn(path("registry"), t.id + ".json", *t.oldRegistry); !st.isOk()) return st;
  } else if (auto st = removeIfExists(path("registry"), t.id + ".json", false); !st.isOk()) {
    return st;
  }
  if (t.oldIndex) {
    if (auto st = writeIn(path("system/index"), t.id + ".json", *t.oldIndex); !st.isOk()) return st;
  } else if (auto st = removeIfExists(path("system/index"), t.id + ".json", false); !st.isOk()) {
    return st;
  }
  if (t.packageIsNew && !t.packagePath.empty()) {
    if (auto st = removeIfExists(root_, t.packagePath, false); !st.isOk()) return st;
    const std::string dir = t.packagePath.substr(0, t.packagePath.rfind('/'));
    if (auto parent = SafeRoot(); SafeRoot::open(root_, parent).isOk()) (void)parent.remove(dir, false);  // only if now empty
  }
  return Status::success();
}

Status ScrewAppFS::roll_forward(const Txn& t) {
  if (t.op == "uninstall") {
    if (auto s = removeIfExists(path("registry"), t.id + ".json", false); !s.isOk()) return s;
    if (fault("uninstall:registry-removed")) return Status::failure("fault injected at uninstall:registry-removed");
    if (auto s = removeIfExists(path("system/index"), t.id + ".json", false); !s.isOk()) return s;
    if (auto s = removeIfExists(path("apps"), t.id, true); !s.isOk()) return s;
    if (fault("uninstall:apps-removed")) return Status::failure("fault injected at uninstall:apps-removed");
    for (const auto& area : t.createdStorage) {  // for uninstall: the areas to delete
      if (auto s = removeIfExists(path(area), t.id, true); !s.isOk()) return s;
    }
    if (auto s = removeIfExists(path("recovery/packages"), t.id, true); !s.isOk()) return s;
    if (!options_.desktopDir.empty()) ::unlink((options_.desktopDir + "/screw-" + t.id + ".desktop").c_str());
    drop_txn(t);
    return Status::success();
  }
  if (auto s = writeIn(path("registry"), t.id + ".json", t.newRegistry); !s.isOk()) return s;
  if (fault(t.op + ":registry")) return Status::failure("fault injected at " + t.op + ":registry");
  if (auto s = writeIn(path("system/index"), t.id + ".json", t.newIndex); !s.isOk()) return s;
  if (fault(t.op + ":index")) return Status::failure("fault injected at " + t.op + ":index");
  if (auto s = refresh_launcher(t.id); !s.isOk()) log("WARN", "launcher entry of " + t.id + ": " + s.message());
  drop_txn(t);
  return Status::success();
}

Status ScrewAppFS::execute(Txn& t) {
  auto crash = [&](const std::string& point) { return fault(t.op + ":" + point); };
  auto faultStatus = [&](const std::string& point) { return Status::failure("fault injected at " + t.op + ":" + point); };
  auto abortWith = [&](const Status& why) {
    if (auto undo = roll_back(t); !undo.isOk()) {
      log("ERROR", t.op + " " + t.id + " failed (" + why.message() + ") and rollback also failed: " + undo.message() +
                       " - recovery will retry at the next start");
      return Status::failure(why.message() + " (rollback incomplete: " + undo.message() + ")");
    }
    drop_txn(t);
    log("ERROR", t.op + " " + t.id + " failed and was rolled back: " + why.message());
    return why;
  };

  if (auto s = write_journal(t, "staged"); !s.isOk()) {
    (void)removeTree(path(t.stagingRoot));
    return s;
  }
  if (crash("staged")) return faultStatus("staged");

  SafeRoot root;
  if (auto s = SafeRoot::open(root_, root); !s.isOk()) return abortWith(s);
  for (auto& swap : t.swaps) {
    swap.hadOld = root.exists(swap.finalPath);
  }
  // The flags above changed after the first journal write: write again so a crash sees the truth.
  if (auto s = write_journal(t, "staged"); !s.isOk()) return abortWith(s);

  if (!t.packagePath.empty() && !t.packageBytes.empty()) {
    SafeRoot packages;
    if (auto s = SafeRoot::open(path("recovery/packages"), packages); !s.isOk()) return abortWith(s);
    if (auto s = packages.makeDirectories(t.id); !s.isOk()) return abortWith(s);
    SafeRoot::WriteOptions w;
    if (auto s = packages.writeFile(t.id + "/" + t.newVersion + ".screwapp", t.packageBytes, w); !s.isOk()) return abortWith(s);
  }
  for (auto& swap : t.swaps) {
    if (swap.hadOld) {
      if (auto s = root.rename(swap.finalPath, swap.backupPath, false); !s.isOk()) return abortWith(s);
      if (crash("moved-old")) return faultStatus("moved-old");
    }
    if (auto s = root.rename(swap.stagingPath, swap.finalPath, false); !s.isOk()) return abortWith(s);
  }
  if (auto s = create_storage_dirs(t.id, nullptr); !s.isOk()) return abortWith(s);
  if (auto s = write_journal(t, "swapped"); !s.isOk()) return abortWith(s);
  if (crash("swapped")) return faultStatus("swapped");

  // Commit point: once this journal state is on disk the operation completes, even after a crash.
  if (auto s = write_journal(t, "committed"); !s.isOk()) return abortWith(s);
  if (crash("committed")) return faultStatus("committed");
  if (auto s = roll_forward(t); !s.isOk()) {
    log("ERROR", t.op + " " + t.id + " committed but not finished: " + s.message());
    return s;
  }
  return Status::success();
}

// ---- recovery -----------------------------------------------------------------------------

void ScrewAppFS::recover_journals() {
  SafeRoot journal;
  if (!SafeRoot::open(path("runtime/journal"), journal).isOk()) return;
  std::vector<std::string> names;
  if (!journal.list("", names).isOk()) return;
  std::sort(names.begin(), names.end());
  for (const auto& name : names) {
    if (name.size() < 6 || name.compare(name.size() - 5, 5, ".json") != 0) continue;
    std::string text;
    if (!journal.readFile(name, kMaxJournalBytes, text).isOk()) {
      recovery_.actions.push_back("journal " + name + " could not be read; left in place");
      continue;
    }
    recover_one(name, text);
  }
  // With the lock held and no journal left, anything in staging is an orphan of a crashed operation.
  SafeRoot staging;
  std::vector<std::string> leftovers;
  if (SafeRoot::open(path("runtime/staging"), staging).isOk() && staging.list("", leftovers).isOk()) {
    SafeRoot remaining;
    std::vector<std::string> journals;
    const bool noJournals = SafeRoot::open(path("runtime/journal"), remaining).isOk() && remaining.list("", journals).isOk() &&
                            std::none_of(journals.begin(), journals.end(), [](const std::string& n) {
                              return n.size() > 5 && n.compare(n.size() - 5, 5, ".json") == 0;
                            });
    if (noJournals) {
      for (const auto& name : leftovers) {
        (void)removeTree(path("runtime/staging/" + name));
        recovery_.actions.push_back("removed orphaned staging folder " + name);
      }
    }
  }
}

void ScrewAppFS::recover_one(const std::string& journalName, const std::string& text) {
  auto quarantine = [&](const std::string& why) {
    SafeRoot journal;
    if (SafeRoot::open(path("runtime/journal"), journal).isOk()) {
      (void)journal.rename(journalName, journalName + ".bad", true);
    }
    recovery_.actions.push_back("journal " + journalName + " is unusable (" + why + "); moved aside as " + journalName + ".bad");
    log("ERROR", "journal " + journalName + " unusable: " + why);
  };
  Txn txn;
  std::string state, error;
  if (!detail::txnFromJson(text, txn, state, error)) return quarantine(error);
  if (const std::string bad = validateTxn(txn); !bad.empty()) return quarantine(bad);
  if (journalName != txn.opId + ".json") return quarantine("name does not match its operation id");

  if (state == "committed") {
    if (auto s = roll_forward(txn); s.isOk()) {
      recovery_.actions.push_back("completed interrupted " + txn.op + " of " + txn.id);
      log("INFO", "recovery: completed " + txn.op + " of " + txn.id);
    } else {
      recovery_.actions.push_back("could not complete " + txn.op + " of " + txn.id + ": " + s.message());
      log("ERROR", "recovery: " + s.message());
    }
    return;
  }
  if (state == "staged" || state == "swapped") {
    if (txn.op == "uninstall") return quarantine("uninstall journal in state " + state);
    if (auto s = roll_back(txn); s.isOk()) {
      drop_txn(txn);
      (void)refresh_launcher(txn.id);
      recovery_.actions.push_back("rolled back interrupted " + txn.op + " of " + txn.id);
      log("INFO", "recovery: rolled back " + txn.op + " of " + txn.id);
    } else {
      recovery_.actions.push_back("rollback of " + txn.op + " of " + txn.id + " failed: " + s.message());
      log("ERROR", "recovery: rollback failed: " + s.message());
    }
    return;
  }
  quarantine("unknown state '" + state + "'");
}

// ---- install / update / uninstall -----------------------------------------------------------

Result<AppInfo> ScrewAppFS::install_app(const std::string& packagePath, const InstallOptions& options) {
  packaging::Package package;
  if (auto s = packaging::readPackageFile(packagePath, package); !s.isOk()) return failure<AppInfo>(s.message());
  return install_app(package, options);
}
Result<AppInfo> ScrewAppFS::install_app(const packaging::Package& package, const InstallOptions& options) {
  return install_impl(package, options, false);
}
Result<AppInfo> ScrewAppFS::update_app(const std::string& packagePath, const InstallOptions& options) {
  packaging::Package package;
  if (auto s = packaging::readPackageFile(packagePath, package); !s.isOk()) return failure<AppInfo>(s.message());
  return update_app(package, options);
}
Result<AppInfo> ScrewAppFS::update_app(const packaging::Package& package, const InstallOptions& options) {
  return install_impl(package, options, true);
}

Result<AppInfo> ScrewAppFS::install_impl(const packaging::Package& input, const InstallOptions& options, bool requireInstalled) {
  const char* verb = requireInstalled ? "update" : "install";
  if (auto s = check_ready(); !s.isOk()) return failure<AppInfo>(s.message());

  // Re-validate even in-memory packages: callers may have built them by hand.
  packaging::Package package = input;
  packaging::Manifest manifest;
  if (auto s = packaging::validatePackageFiles(package.files, manifest, packaging::PackageLimits{}); !s.isOk()) {
    return failure<AppInfo>("invalid package: " + s.message());
  }
  package.manifest = manifest;
  const std::string id = manifest.id;

  for (const auto& g : options.grantedPermissions) {
    if (std::find(manifest.permissions.begin(), manifest.permissions.end(), g) == manifest.permissions.end()) {
      return failure<AppInfo>("permission '" + g + "' was granted but the app does not request it");
    }
  }

  Lock lock;
  if (auto s = acquire_lock(lock); !s.isOk()) return failure<AppInfo>(s.message());

  Record oldRecord;
  const bool installed = read_record(id, oldRecord).isOk();
  if (requireInstalled && !installed) return failure<AppInfo>("'" + id + "' is not installed; use install_app");
  if (installed) {
    if (!requireInstalled && !options.allowSameVersion) {
      return failure<AppInfo>("'" + id + "' is already installed (version " + oldRecord.version + "); use update_app");
    }
    const int cmp = packaging::compareVersions(manifest.version, oldRecord.version);
    if (cmp < 0) return failure<AppInfo>("refusing to downgrade '" + id + "' from " + oldRecord.version + " to " + manifest.version);
    if (cmp == 0 && !options.allowSameVersion) {
      return failure<AppInfo>("version " + manifest.version + " of '" + id + "' is already installed");
    }
  }

  if (installed) {
    // Keep a way back: app files and registry record of the version being replaced.
    auto backup = backup_impl(id, false, true);
    if (!backup.ok()) return failure<AppInfo>("cannot back up the current version first: " + backup.error());
  }

  Txn txn;
  txn.op = verb;
  txn.opId = detail::newOperationId();
  txn.id = id;
  txn.oldVersion = installed ? oldRecord.version : "";
  txn.newVersion = manifest.version;
  txn.stagingRoot = "runtime/staging/" + txn.opId;
  txn.packagePath = "recovery/packages/" + id + "/" + manifest.version + ".screwapp";
  txn.packageIsNew = !rootExists(root_, txn.packagePath);
  if (!isSafeToken(manifest.version)) return failure<AppInfo>("version string not usable in a file name");

  std::string packageBytes;
  if (auto s = packaging::encodePackage(package, packageBytes); !s.isOk()) return failure<AppInfo>(s.message());
  txn.packageBytes = packageBytes;

  // Stage the new app tree.
  const std::string stagingAbs = path(txn.stagingRoot);
  if (::mkdir(stagingAbs.c_str(), 0700) != 0) return failure<AppInfo>(std::string("cannot create staging folder: ") + std::strerror(errno));
  auto cleanupStaging = [&]() { (void)removeTree(stagingAbs); };
  SafeRoot staging;
  if (auto s = SafeRoot::open(stagingAbs, staging); !s.isOk()) {
    cleanupStaging();
    return failure<AppInfo>(s.message());
  }
  static const char* const kRequired[] = {"apps", "apps/bin", "apps/resources", "apps/modules", "apps/assets"};
  for (const char* dir : kRequired) {
    if (auto s = staging.makeDirectories(dir); !s.isOk()) {
      cleanupStaging();
      return failure<AppInfo>(s.message());
    }
  }
  for (const auto& file : package.files) {
    const std::string rel = "apps/" + file.path;
    if (const auto slash = rel.rfind('/'); slash != std::string::npos) {
      if (auto s = staging.makeDirectories(rel.substr(0, slash)); !s.isOk()) {
        cleanupStaging();
        return failure<AppInfo>(s.message());
      }
    }
    SafeRoot::WriteOptions w;
    w.overwrite = false;
    w.mode = file.executable ? 0700 : 0600;
    if (auto s = staging.writeFile(rel, file.content, w); !s.isOk()) {
      cleanupStaging();
      return failure<AppInfo>("cannot stage " + file.path + ": " + s.message());
    }
  }

  // Records.
  std::string manifestContent;
  for (const auto& f : package.files) {
    if (f.path == "manifest.json") manifestContent = f.content;
  }
  Record record;
  record.id = id;
  record.version = manifest.version;
  record.installedAt = installed ? oldRecord.installedAt : detail::nowSeconds();
  record.updatedAt = detail::nowSeconds();
  record.system = options.system || (installed && oldRecord.system);
  if (!options.grantedPermissions.empty() || !installed) {
    record.granted = options.grantedPermissions;
  } else {
    for (const auto& g : oldRecord.granted) {  // an update never widens permissions silently
      if (std::find(manifest.permissions.begin(), manifest.permissions.end(), g) != manifest.permissions.end()) record.granted.push_back(g);
    }
  }
  record.manifestSha256 = core::sha256Hex(manifestContent);
  record.packageSha256 = core::sha256Hex(packageBytes);
  txn.newRegistry = detail::recordToJson(record);
  txn.newIndex = detail::indexToJson(detail::buildIndex(package.files));
  if (installed) {
    std::string text;
    if (readIn(path("registry"), id + ".json", 1024 * 1024, text).isOk()) txn.oldRegistry = text;
    if (readIn(path("system/index"), id + ".json", 16 * 1024 * 1024, text).isOk()) txn.oldIndex = text;
  }
  for (const char* area : {"data", "config", "cache"}) {
    if (!rootExists(path(area), id)) txn.createdStorage.push_back(area);
  }
  txn.swaps.push_back({"apps/" + id, txn.stagingRoot + "/apps", txn.stagingRoot + "/old-apps", false});

  if (auto s = execute(txn); !s.isOk()) {
    return failure<AppInfo>(std::string(verb) + " of '" + id + "' failed: " + s.message());
  }
  log("INFO", std::string(verb) + " " + id + " " + manifest.version);
  AppInfo info;
  if (auto s = load_info(id, true, info); !s.isOk()) return failure<AppInfo>(s.message());
  Result<AppInfo> r;
  r.status = Status::success();
  r.value = std::move(info);
  return r;
}

Status ScrewAppFS::uninstall_app(const std::string& id, const UninstallOptions& options) {
  if (auto s = check_ready(); !s.isOk()) return s;
  if (auto s = check_id(id); !s.isOk()) return s;
  Lock lock;
  if (auto s = acquire_lock(lock); !s.isOk()) return s;
  Record record;
  if (auto s = read_record(id, record); !s.isOk()) return s;
  if (record.system && !options.allowSystem) {
    log("WARN", "refused to uninstall system app " + id);
    return Status::failure("'" + id + "' is a system app and cannot be uninstalled");
  }
  bool persistent = true;
  {
    AppInfo info;
    if (load_info(id, false, info).isOk()) persistent = info.manifest.persistent;
  }
  Txn txn;
  txn.op = "uninstall";
  txn.opId = detail::newOperationId();
  txn.id = id;
  txn.oldVersion = record.version;
  txn.stagingRoot = "runtime/staging/" + txn.opId;
  txn.createdStorage.push_back("cache");  // for uninstall: the areas to delete (cache always goes)
  if (options.deleteData || !persistent) {
    txn.createdStorage.push_back("data");
    txn.createdStorage.push_back("config");
  }
  if (auto s = write_journal(txn, "committed"); !s.isOk()) return s;
  if (fault("uninstall:started")) return Status::failure("fault injected at uninstall:started");
  if (auto s = roll_forward(txn); !s.isOk()) {
    log("ERROR", "uninstall " + id + " incomplete: " + s.message());
    return s;
  }
  log("INFO", "uninstall " + id + (options.deleteData || !persistent ? " (data deleted)" : " (data kept)"));
  return Status::success();
}

}  // namespace screw::appfs
