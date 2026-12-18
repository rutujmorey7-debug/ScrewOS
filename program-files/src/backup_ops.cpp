#include <algorithm>
#include <cerrno>
#include <cstring>
#include <filesystem>

#include "internal.h"

namespace screw::appfs {

using core::Status;
using detail::readIn;

namespace {

constexpr char kBackupMagic[9] = {'S', 'C', 'R', 'E', 'W', 'B', 'A', 'K', '\0'};

template <class T>
Result<T> failure(std::string message) {
  Result<T> r;
  r.status = Status::failure(std::move(message));
  return r;
}

/// All regular files below `absDir` as paths relative to it (symbolic links and special files are
/// refused, not followed). Missing directory = empty list.
Status collectFiles(const std::string& absDir, std::vector<std::string>& out) {
  namespace fs = std::filesystem;
  std::error_code ec;
  if (!fs::exists(fs::symlink_status(absDir, ec))) return Status::success();
  fs::recursive_directory_iterator it(absDir, fs::directory_options::none, ec), end;
  if (ec) return Status::failure("cannot read '" + absDir + "': " + ec.message());
  for (; it != end; it.increment(ec)) {
    if (ec) return Status::failure("cannot read '" + absDir + "': " + ec.message());
    const auto st = it->symlink_status(ec);
    if (ec) return Status::failure(ec.message());
    const std::string rel = it->path().lexically_relative(absDir).generic_string();
    if (fs::is_directory(st)) continue;
    if (!fs::is_regular_file(st)) return Status::failure("'" + rel + "' is a link or special file; not backed up");
    if (!packaging::isSafeRelativePath(rel)) return Status::failure("'" + rel + "' has a path that cannot be stored");
    out.push_back(rel);
  }
  std::sort(out.begin(), out.end());
  return Status::success();
}

Status addTree(const std::string& absDir, const std::string& prefix, const std::vector<ScrewAppFS::IndexEntry>* exec,
               std::size_t maxFile, std::vector<packaging::ArchiveFile>& files) {
  std::vector<std::string> names;
  if (auto s = collectFiles(absDir, names); !s.isOk()) return s;
  SafeRoot root;
  if (names.empty()) return Status::success();
  if (auto s = SafeRoot::open(absDir, root); !s.isOk()) return s;
  for (const auto& rel : names) {
    packaging::ArchiveFile f;
    f.path = prefix + rel;
    if (auto s = root.readFile(rel, maxFile, f.content); !s.isOk()) return Status::failure(rel + ": " + s.message());
    if (exec != nullptr) {
      for (const auto& e : *exec) {
        if (e.path == rel) f.executable = e.executable;
      }
    }
    files.push_back(std::move(f));
  }
  return Status::success();
}

struct ParsedName {
  std::int64_t createdAt = 0;
  std::string version;
  bool data = false;
};

bool parseBackupName(const std::string& name, ParsedName& out) {
  const std::string ext = ".screwbak";
  if (name.size() <= ext.size() + 18 || name.compare(name.size() - ext.size(), ext.size(), ext) != 0) return false;
  std::string stem = name.substr(0, name.size() - ext.size());
  struct tm tmv {};
  if (stem.size() < 18 || strptime(stem.substr(0, 16).c_str(), "%Y%m%dT%H%M%SZ", &tmv) == nullptr || stem[16] != '-') return false;
  out.createdAt = static_cast<std::int64_t>(::timegm(&tmv));
  std::string rest = stem.substr(17);
  if (const auto n = rest.rfind("-n"); n != std::string::npos && n + 2 < rest.size() &&
                                       std::all_of(rest.begin() + static_cast<std::ptrdiff_t>(n) + 2, rest.end(), [](char c) { return c >= '0' && c <= '9'; })) {
    rest.erase(n);
  }
  if (rest.size() > 5 && rest.compare(rest.size() - 5, 5, "-data") == 0) {
    out.data = true;
    rest.erase(rest.size() - 5);
  } else if (rest.size() > 4 && rest.compare(rest.size() - 4, 4, "-app") == 0) {
    rest.erase(rest.size() - 4);
  } else {
    return false;
  }
  out.version = rest;
  return !rest.empty();
}

bool validBackupName(const std::string& name) {
  ParsedName p;
  return name.find('/') == std::string::npos && parseBackupName(name, p);
}

}  // namespace

Result<BackupInfo> ScrewAppFS::backup_app(const std::string& id, bool includeData) {
  if (auto s = check_ready(); !s.isOk()) return failure<BackupInfo>(s.message());
  Lock lock;
  if (auto s = acquire_lock(lock); !s.isOk()) return failure<BackupInfo>(s.message());
  return backup_impl(id, includeData, true);
}

Result<BackupInfo> ScrewAppFS::backup_impl(const std::string& id, bool includeData, bool lockHeld) {
  if (auto s = check_ready(); !s.isOk()) return failure<BackupInfo>(s.message());
  Lock lock;
  if (!lockHeld) {
    if (auto s = acquire_lock(lock); !s.isOk()) return failure<BackupInfo>(s.message());
  }
  AppInfo info;
  if (auto s = load_info(id, false, info); !s.isOk()) return failure<BackupInfo>(s.message());
  std::vector<IndexEntry> index;
  (void)read_index(id, index);  // only used for the executable flags
  const std::size_t maxFile = static_cast<std::size_t>(options_.backupLimits.maxFileBytes);

  std::vector<packaging::ArchiveFile> files;
  const std::int64_t now = detail::nowSeconds();
  {
    core::JsonValue meta = core::JsonValue::makeObject();
    meta.set("app_id", core::JsonValue::makeString(id));
    meta.set("version", core::JsonValue::makeString(info.manifest.version));
    meta.set("created_at", core::JsonValue::makeInt(now));
    meta.set("includes_data", core::JsonValue::makeBool(includeData));
    files.push_back({"meta.json", core::toJson(meta, true), false});
  }
  std::string text;
  if (auto s = readIn(path("registry"), id + ".json", 1024 * 1024, text); !s.isOk()) return failure<BackupInfo>(s.message());
  files.push_back({"registry.json", text, false});
  if (auto s = addTree(info.appDir, "app/", &index, maxFile, files); !s.isOk()) return failure<BackupInfo>("backup failed: " + s.message());
  if (includeData) {
    if (auto s = addTree(info.dataDir, "data/", nullptr, maxFile, files); !s.isOk()) return failure<BackupInfo>("backup failed: " + s.message());
    if (auto s = addTree(info.configDir, "config/", nullptr, maxFile, files); !s.isOk()) return failure<BackupInfo>("backup failed: " + s.message());
  }

  std::string bytes;
  if (auto s = packaging::encodeArchive(files, kBackupMagic, bytes, options_.backupLimits); !s.isOk()) {
    return failure<BackupInfo>("backup too large or invalid: " + s.message());
  }

  SafeRoot backups;
  if (auto s = SafeRoot::open(path("recovery/backups"), backups); !s.isOk()) return failure<BackupInfo>(s.message());
  if (auto s = backups.makeDirectories(id); !s.isOk()) return failure<BackupInfo>(s.message());
  const std::string base = detail::compactTimestamp(now) + "-" + info.manifest.version + (includeData ? "-data" : "-app");
  std::string name = base + ".screwbak";
  for (int n = 2; backups.exists(id + "/" + name); ++n) name = base + "-n" + std::to_string(n) + ".screwbak";
  SafeRoot::WriteOptions w;
  w.overwrite = false;
  if (auto s = backups.writeFile(id + "/" + name, bytes, w); !s.isOk()) return failure<BackupInfo>(s.message());

  BackupInfo result;
  result.name = name;
  result.path = path("recovery/backups/" + id + "/" + name);
  result.appId = id;
  result.version = info.manifest.version;
  result.createdAt = now;
  result.includesData = includeData;
  result.sizeBytes = bytes.size();
  log("INFO", "backup " + id + " " + name);
  Result<BackupInfo> r;
  r.status = Status::success();
  r.value = std::move(result);
  return r;
}

Result<std::vector<BackupInfo>> ScrewAppFS::list_backups(const std::string& id) const {
  if (auto s = check_ready(); !s.isOk()) return failure<std::vector<BackupInfo>>(s.message());
  if (auto s = check_id(id); !s.isOk()) return failure<std::vector<BackupInfo>>(s.message());
  Result<std::vector<BackupInfo>> r;
  r.status = Status::success();
  SafeRoot backups;
  if (!SafeRoot::open(path("recovery/backups"), backups).isOk() || !backups.exists(id)) return r;
  std::vector<std::string> names;
  if (auto s = backups.list(id, names); !s.isOk()) return failure<std::vector<BackupInfo>>(s.message());
  std::sort(names.begin(), names.end());
  for (const auto& name : names) {
    ParsedName p;
    if (!parseBackupName(name, p)) continue;
    BackupInfo b;
    b.name = name;
    b.path = path("recovery/backups/" + id + "/" + name);
    b.appId = id;
    b.version = p.version;
    b.createdAt = p.createdAt;
    b.includesData = p.data;
    b.sizeBytes = backups.fileSize(id + "/" + name);
    r.value.push_back(std::move(b));
  }
  return r;
}

Status ScrewAppFS::delete_backup(const std::string& id, const std::string& backupName) {
  if (auto s = check_ready(); !s.isOk()) return s;
  if (auto s = check_id(id); !s.isOk()) return s;
  if (!validBackupName(backupName)) return Status::failure("'" + backupName + "' is not a backup name");
  Lock lock;
  if (auto s = acquire_lock(lock); !s.isOk()) return s;
  SafeRoot backups;
  if (auto s = SafeRoot::open(path("recovery/backups"), backups); !s.isOk()) return s;
  const std::string rel = id + "/" + backupName;
  if (!backups.exists(rel)) return Status::failure("backup '" + backupName + "' does not exist");
  if (auto s = backups.remove(rel, false); !s.isOk()) return s;
  log("INFO", "delete_backup " + id + " " + backupName);
  return Status::success();
}

Result<AppInfo> ScrewAppFS::restore_app(const std::string& id, const std::string& backupName, const RestoreOptions& options) {
  if (auto s = check_ready(); !s.isOk()) return failure<AppInfo>(s.message());
  if (auto s = check_id(id); !s.isOk()) return failure<AppInfo>(s.message());
  if (!validBackupName(backupName)) return failure<AppInfo>("'" + backupName + "' is not a backup name");
  Lock lock;
  if (auto s = acquire_lock(lock); !s.isOk()) return failure<AppInfo>(s.message());

  std::string bytes;
  if (auto s = readIn(path("recovery/backups/" + id), backupName,
                      static_cast<std::size_t>(options_.backupLimits.maxTotalBytes) + 16 * 1024 * 1024, bytes);
      !s.isOk()) {
    return failure<AppInfo>("cannot read backup: " + s.message());
  }
  std::vector<packaging::ArchiveFile> files;
  if (auto s = packaging::decodeArchive(bytes, kBackupMagic, files, options_.backupLimits); !s.isOk()) {
    return failure<AppInfo>("backup is damaged: " + s.message());
  }

  std::string metaText, registryText;
  std::vector<packaging::ArchiveFile> appFiles, dataFiles, configFiles;
  for (auto& f : files) {
    if (f.path == "meta.json") metaText = f.content;
    else if (f.path == "registry.json") registryText = f.content;
    else if (f.path.compare(0, 4, "app/") == 0) appFiles.push_back({f.path.substr(4), std::move(f.content), f.executable});
    else if (f.path.compare(0, 5, "data/") == 0) dataFiles.push_back({f.path.substr(5), std::move(f.content), false});
    else if (f.path.compare(0, 7, "config/") == 0) configFiles.push_back({f.path.substr(7), std::move(f.content), false});
    else return failure<AppInfo>("backup contains an unexpected entry '" + f.path + "'");
  }
  const auto meta = core::parseJson(metaText);
  const core::JsonValue* metaId = meta.ok() ? meta.value->find("app_id") : nullptr;
  const core::JsonValue* metaData = meta.ok() ? meta.value->find("includes_data") : nullptr;
  if (metaId == nullptr || !metaId->isString() || metaId->text != id || metaData == nullptr || !metaData->isBool()) {
    return failure<AppInfo>("backup does not belong to '" + id + "'");
  }
  Record backed;
  std::string error;
  if (!detail::recordFromJson(registryText, backed, error) || backed.id != id) return failure<AppInfo>("backup registry record is invalid");

  packaging::Package package;
  if (auto s = packaging::validatePackageFiles(appFiles, package.manifest, packaging::PackageLimits{}); !s.isOk()) {
    return failure<AppInfo>("backed-up application files are invalid: " + s.message());
  }
  if (package.manifest.id != id || package.manifest.version != backed.version) {
    return failure<AppInfo>("backup contents do not match its registry record");
  }
  package.files = appFiles;
  const bool withData = options.restoreData && metaData->boolean;

  Record oldRecord;
  const bool installed = read_record(id, oldRecord).isOk();
  if (installed) {
    auto safety = backup_impl(id, withData, true);  // a way back from the restore itself
    if (!safety.ok()) return failure<AppInfo>("cannot back up the current state first: " + safety.error());
  }

  Txn txn;
  txn.op = "restore";
  txn.opId = detail::newOperationId();
  txn.id = id;
  txn.oldVersion = installed ? oldRecord.version : "";
  txn.newVersion = backed.version;
  txn.stagingRoot = "runtime/staging/" + txn.opId;
  txn.packagePath = "recovery/packages/" + id + "/" + backed.version + ".screwapp";

  const std::string stagingAbs = path(txn.stagingRoot);
  if (::mkdir(stagingAbs.c_str(), 0700) != 0) return failure<AppInfo>(std::string("cannot create staging folder: ") + std::strerror(errno));
  auto fail = [&](const std::string& why) {
    (void)removeTree(stagingAbs);
    return failure<AppInfo>(why);
  };
  SafeRoot staging;
  if (auto s = SafeRoot::open(stagingAbs, staging); !s.isOk()) return fail(s.message());
  auto stage = [&](const std::string& area, const std::vector<packaging::ArchiveFile>& list) -> Status {
    if (auto s = staging.makeDirectories(area); !s.isOk()) return s;
    for (const auto& f : list) {
      const std::string rel = area + "/" + f.path;
      if (const auto slash = rel.rfind('/'); slash != std::string::npos) {
        if (auto s = staging.makeDirectories(rel.substr(0, slash)); !s.isOk()) return s;
      }
      SafeRoot::WriteOptions w;
      w.overwrite = false;
      w.mode = f.executable ? 0700 : 0600;
      if (auto s = staging.writeFile(rel, f.content, w); !s.isOk()) return Status::failure(f.path + ": " + s.message());
    }
    return Status::success();
  };
  for (const char* dir : {"bin", "resources", "modules", "assets"}) {
    if (auto s = staging.makeDirectories(std::string("apps/") + dir); !s.isOk()) return fail(s.message());
  }
  if (auto s = stage("apps", appFiles); !s.isOk()) return fail(s.message());
  txn.swaps.push_back({"apps/" + id, txn.stagingRoot + "/apps", txn.stagingRoot + "/old-apps", false});
  if (withData) {
    if (auto s = stage("data", dataFiles); !s.isOk()) return fail(s.message());
    if (auto s = stage("config", configFiles); !s.isOk()) return fail(s.message());
    txn.swaps.push_back({"data/" + id, txn.stagingRoot + "/data", txn.stagingRoot + "/old-data", false});
    txn.swaps.push_back({"config/" + id, txn.stagingRoot + "/config", txn.stagingRoot + "/old-config", false});
  }
  {
    SafeRoot probe;
    for (const char* area : {"data", "config", "cache"}) {
      const bool swapped = withData && std::string(area) != "cache";
      if (!swapped && SafeRoot::open(path(area), probe).isOk() && !probe.exists(id)) txn.createdStorage.push_back(area);
    }
  }

  // The stored package: keep an existing one (it is the original), otherwise rebuild it.
  Record record = backed;
  record.installedAt = installed ? oldRecord.installedAt : backed.installedAt;
  record.updatedAt = detail::nowSeconds();
  record.system = backed.system || (installed && oldRecord.system);
  std::string stored;
  if (readIn(path("recovery/packages/" + id), backed.version + ".screwapp", 256 * 1024 * 1024, stored).isOk()) {
    txn.packageIsNew = false;
    record.packageSha256 = core::sha256Hex(stored);
  } else {
    if (auto s = packaging::encodePackage(package, stored); !s.isOk()) return fail(s.message());
    txn.packageIsNew = true;
    txn.packageBytes = stored;
    record.packageSha256 = core::sha256Hex(stored);
  }
  for (const auto& f : appFiles) {
    if (f.path == "manifest.json") record.manifestSha256 = core::sha256Hex(f.content);
  }
  txn.newRegistry = detail::recordToJson(record);
  txn.newIndex = detail::indexToJson(detail::buildIndex(appFiles));
  if (installed) {
    std::string text;
    if (readIn(path("registry"), id + ".json", 1024 * 1024, text).isOk()) txn.oldRegistry = text;
    if (readIn(path("system/index"), id + ".json", 16 * 1024 * 1024, text).isOk()) txn.oldIndex = text;
  }

  if (auto s = execute(txn); !s.isOk()) return failure<AppInfo>("restore of '" + id + "' failed: " + s.message());
  log("INFO", "restore " + id + " from " + backupName + (withData ? " (with data)" : " (app only)"));
  AppInfo info;
  if (auto s = load_info(id, true, info); !s.isOk()) return failure<AppInfo>(s.message());
  Result<AppInfo> r;
  r.status = Status::success();
  r.value = std::move(info);
  return r;
}

}  // namespace screw::appfs
