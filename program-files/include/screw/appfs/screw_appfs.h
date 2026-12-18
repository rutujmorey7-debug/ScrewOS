#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "screw/appfs/safe_fs.h"
#include "screw/core/status.h"
#include "screw/packaging/manifest.h"
#include "screw/packaging/package.h"

/// ScrewAppFS: the application filesystem of SCREW OS.
///
/// On-disk layout below the root (default ~/.local/share/screw/program-files), all folders 0700:
///   apps/<id>/{bin,resources,modules,assets,manifest.json}   installed, read-only app files
///   data/<id>/{documents,database,saved,user-settings,state}  persistent user data of the app
///   config/<id>/   cache/<id>/    app settings, disposable cache
///   shared/        resources shared between permitted apps (folder only; no sharing API yet)
///   registry/<id>.json            install records (version, grants, system flag, hashes)
///   logs/appfs.log                every install/update/uninstall/repair/backup/restore/launch
///   runtime/{journal,staging,lock}  in-flight operations; used for crash recovery
///   recovery/{packages,backups}   stored original packages (for repair) and backups
///   system/{fs.json,index/<id>.json}  format marker and per-app file index (sizes + SHA-256)
///
/// Threat model, stated honestly: apps are ordinary programs running as the same user, so this
/// layer protects the *API* (path traversal and symlink tricks, permission checks, quotas,
/// atomic installs, integrity detection). It is not a kernel sandbox: a malicious app binary
/// could still call open(2) directly. Kernel-level confinement is future work.
namespace screw::appfs {

using core::Status;

/// A value or an error.
template <class T>
struct Result {
  Status status = Status::failure("not run");
  T value{};
  bool ok() const noexcept { return status.isOk(); }
  const std::string& error() const noexcept { return status.message(); }
};

enum class Area { Apps, Data, Config, Cache };
const char* toString(Area area) noexcept;

/// Bit flags for remove_app_storage().
enum StorageParts : unsigned { kPartData = 1, kPartConfig = 2, kPartCache = 4, kPartAll = 7 };

struct StorageUsage {
  std::uint64_t appBytes = 0;
  std::uint64_t dataBytes = 0;
  std::uint64_t configBytes = 0;
  std::uint64_t cacheBytes = 0;
  std::uint64_t quotaBytes = 0;  ///< Limit for data + config + cache.
  std::uint64_t usedBytes() const noexcept { return dataBytes + configBytes + cacheBytes; }
};

struct AppInfo {
  packaging::Manifest manifest;
  std::vector<std::string> granted;  ///< Permissions the user approved (subset of requested).
  bool system = false;               ///< Protected from accidental removal.
  std::int64_t installedAt = 0;      ///< Unix seconds.
  std::int64_t updatedAt = 0;
  std::string appDir, dataDir, configDir, cacheDir;
  StorageUsage usage;
  bool hasPermission(const std::string& name) const;
};

struct InstallOptions {
  /// Permissions the user approved after seeing the list; must be a subset of the manifest's.
  std::vector<std::string> grantedPermissions;
  bool allowSameVersion = false;  ///< Reinstall the same version (repair by reinstall).
  bool system = false;            ///< Mark as a system app (set by the OS image/installer only).
};

struct UninstallOptions {
  bool deleteData = false;   ///< false = keep data/ and config/ (cache is always removed).
  bool allowSystem = false;  ///< Required to remove a system app; UIs must not set it casually.
};

struct LaunchOptions {
  std::vector<std::string> args;
  bool wait = false;            ///< Wait for the app to exit and report its exit code.
  bool allowRunAsRoot = false;  ///< By default launching as uid 0 is refused.
};

struct LaunchResult {
  int pid = 0;
  bool exited = false;   ///< Only meaningful with wait = true.
  int exitCode = 0;      ///< 128+signal if killed by a signal.
};

struct IntegrityReport {
  bool ok = true;
  std::vector<std::string> problems;  ///< Missing/modified/unexpected files, bad manifest, ...
  std::uint64_t filesChecked = 0;
};

struct RepairReport {
  std::vector<std::string> actions;     ///< What was fixed.
  std::vector<std::string> unrepaired;  ///< What could not be fixed (and why).
  bool fullyRepaired() const noexcept { return unrepaired.empty(); }
};

struct BackupInfo {
  std::string name;  ///< File name inside recovery/backups/<id>/.
  std::string path;
  std::string appId;
  std::string version;
  std::int64_t createdAt = 0;
  bool includesData = false;
  std::uint64_t sizeBytes = 0;
};

struct RestoreOptions {
  bool restoreData = true;  ///< Replace data/ and config/ with the backed-up copies (when present).
};

struct RecoveryReport {
  std::vector<std::string> actions;  ///< What recovery did after an interrupted operation.
};

/// Test hook: called at named points of multi-step operations ("install:staged",
/// "install:swapped", "install:registry", "install:committed", "uninstall:started", ...).
/// Returning true makes the operation stop at once, leaving the state exactly as a crash would.
using FaultHook = std::function<bool(const std::string& point)>;

struct Options {
  std::string root;             ///< Empty = ScrewAppFS::default_root().
  std::string desktopDir;       ///< If set, launcher entries (.desktop) are kept here.
  std::string launcherCommand;  ///< Absolute path of screw-appfs, used in launcher entries.
  FaultHook faultHook;
  packaging::ArchiveLimits backupLimits{200000, 512ULL * 1024 * 1024, 256ULL * 1024 * 1024};
  std::size_t maxReadBytes = 64ULL * 1024 * 1024;  ///< Largest file read_app_file() returns.
};

class AppStorage;

class ScrewAppFS {
 public:
  /// $XDG_DATA_HOME/screw/program-files or ~/.local/share/screw/program-files ("" if no home).
  static std::string default_root();

  explicit ScrewAppFS(Options options = {});

  /// Creates the folder layout if needed (idempotent, never touches existing apps), then recovers
  /// from any interrupted install/update/uninstall/restore. Must succeed before other calls.
  Status initialize();
  const RecoveryReport& recovery_report() const noexcept { return recovery_; }
  const std::string& root() const noexcept { return root_; }

  // ---- installation ---------------------------------------------------------------------
  /// Installs from a package file or an in-memory package. Atomic: the app is staged, swapped in
  /// with renames and committed through a journal; any failure or crash rolls back to the
  /// previous state. Creates the app's storage. Refuses downgrades. Never runs the app.
  Result<AppInfo> install_app(const std::string& packagePath, const InstallOptions& options = {});
  Result<AppInfo> install_app(const packaging::Package& package, const InstallOptions& options = {});
  /// Like install_app but the app must already be installed and the version must be newer
  /// (or equal with allowSameVersion). Takes a backup of the old version first. User data is kept.
  Result<AppInfo> update_app(const std::string& packagePath, const InstallOptions& options = {});
  Result<AppInfo> update_app(const packaging::Package& package, const InstallOptions& options = {});
  /// Removes the app, its registry record, index, launcher entry and cache. With deleteData the
  /// data and config go too; otherwise they stay for a later reinstall. System apps are refused
  /// unless options.allowSystem.
  Status uninstall_app(const std::string& id, const UninstallOptions& options = {});

  // ---- queries --------------------------------------------------------------------------
  bool app_exists(const std::string& id) const;
  Result<AppInfo> get_app_info(const std::string& id) const;
  /// Apps found through the registry. Broken records are skipped and described in `problems`.
  Result<std::vector<AppInfo>> list_installed_apps(std::vector<std::string>* problems = nullptr) const;

  // ---- paths and storage ---------------------------------------------------------------
  Result<std::string> get_app_data_path(const std::string& id) const;
  Result<std::string> get_app_config_path(const std::string& id) const;
  Result<std::string> get_app_cache_path(const std::string& id) const;
  /// Creates data/<id> (documents, database, saved, user-settings, state), config/<id>, cache/<id>.
  /// Idempotent. The app must be installed.
  Status create_app_storage(const std::string& id);
  /// Deletes the selected storage parts of an installed app (default: everything).
  Status remove_app_storage(const std::string& id, unsigned parts = kPartAll);
  Result<StorageUsage> get_storage_usage(const std::string& id) const;

  // ---- file API (what apps use) ---------------------------------------------------------
  /// Reads a file inside the app's own area. Apps (read-only resources) need no permission;
  /// data/config/cache need the "storage" permission. Paths are relative to the area.
  Result<std::string> read_app_file(const std::string& id, Area area, const std::string& relative) const;
  /// Atomically writes a file; creates folders. Needs "storage"; the Apps area is read-only;
  /// refuses when data+config+cache would exceed the manifest quota.
  Status write_app_file(const std::string& id, Area area, const std::string& relative, const std::string& content,
                        bool overwrite = true);
  Status move_app_file(const std::string& id, Area area, const std::string& from, const std::string& to,
                       bool overwrite = false);
  Status delete_app_file(const std::string& id, Area area, const std::string& relative, bool recursive = false);
  Result<std::vector<std::string>> list_app_files(const std::string& id, Area area, const std::string& relative = "") const;

  // ---- integrity, repair, backups -------------------------------------------------------
  /// Compares apps/<id> with the index written at install: missing, modified and unexpected
  /// files, manifest vs registry, entry point executable, required folders.
  Result<IntegrityReport> verify_app_integrity(const std::string& id) const;
  /// Restores missing/modified files from the stored original package and recreates missing
  /// folders and storage. Reports what it could not fix.
  Result<RepairReport> repair_app(const std::string& id);
  /// Writes recovery/backups/<id>/<timestamp>-<version>.screwbak with the app files, registry
  /// record and (optionally) data + config. Size is bounded by Options::backupLimits.
  Result<BackupInfo> backup_app(const std::string& id, bool includeData = true);
  Result<std::vector<BackupInfo>> list_backups(const std::string& id) const;
  Status delete_backup(const std::string& id, const std::string& backupName);
  /// Restores from a backup (also works for an app that was uninstalled). Atomic like install.
  Result<AppInfo> restore_app(const std::string& id, const std::string& backupName, const RestoreOptions& options = {});

  // ---- launching ------------------------------------------------------------------------
  /// Starts the app's registered entry point as the current user: new session, no new
  /// privileges, working directory = its data folder, environment SCREW_APP_ID / _DIR / _DATA /
  /// _CONFIG / _CACHE. Refuses if the app's files fail the quick integrity check. Without
  /// `wait` the caller must reap the child pid.
  Result<LaunchResult> launch_app(const std::string& id, const LaunchOptions& options = {});

  /// Convenience handle bound to one app id (the developer API).
  AppStorage for_app(const std::string& id);

  /// Names of the required top-level folders (for tools and tests).
  static const std::vector<std::string>& top_level_folders();

  /// Implementation details (defined in src/internal.h); public only so helpers in the .cpp files
  /// can name them. Not part of the API.
  struct Record;
  struct IndexEntry;
  struct Txn;
  struct Lock;

 private:
  std::string path(const std::string& relative) const;
  Status check_ready() const;
  Status check_id(const std::string& id) const;
  bool fault(const std::string& point) const;
  void log(const char* level, const std::string& message) const;
  Status acquire_lock(Lock& lock) const;

  Status read_record(const std::string& id, Record& out) const;
  Status write_record(const Record& record) const;
  Status read_index(const std::string& id, std::vector<IndexEntry>& out) const;
  Status load_info(const std::string& id, bool withUsage, AppInfo& out) const;
  Status create_storage_dirs(const std::string& id, std::vector<std::string>* created) const;
  Status refresh_launcher(const std::string& id) const;
  Status area_root(const std::string& id, Area area, bool forWrite, AppInfo& info, SafeRoot& root) const;

  /// Runs a prepared install/update/restore: journal, swap, commit, clean up (see install_ops.cpp).
  Status execute(Txn& txn);
  Status roll_back(const Txn& txn);     ///< Undoes a not-yet-committed transaction (inspects the filesystem).
  Status roll_forward(const Txn& txn);  ///< Completes a committed transaction.
  Status write_journal(const Txn& txn, const std::string& state) const;
  void drop_txn(const Txn& txn) const;  ///< Removes staging area and journal.
  void recover_journals();
  void recover_one(const std::string& journalName, const std::string& text);
  Result<AppInfo> install_impl(const packaging::Package& package, const InstallOptions& options, bool requireInstalled);
  Result<BackupInfo> backup_impl(const std::string& id, bool includeData, bool lockHeld);
  Status remove_dirs_for_uninstall(const std::string& id, bool deleteData);

  Options options_;
  std::string root_;
  bool ready_ = false;
  RecoveryReport recovery_;
  friend class AppStorage;
};

/// What an application uses to reach its own storage:
///   auto storage = fs.for_app("com.screwos.browser");
///   storage.data_path();  storage.write(Area::Config, "settings.json", text);
class AppStorage {
 public:
  AppStorage(ScrewAppFS* fs, std::string id) : fs_(fs), id_(std::move(id)) {}
  const std::string& id() const noexcept { return id_; }
  Result<std::string> data_path() const { return fs_->get_app_data_path(id_); }
  Result<std::string> config_path() const { return fs_->get_app_config_path(id_); }
  Result<std::string> cache_path() const { return fs_->get_app_cache_path(id_); }
  Result<std::string> read(Area area, const std::string& relative) const { return fs_->read_app_file(id_, area, relative); }
  Status write(Area area, const std::string& relative, const std::string& content, bool overwrite = true) {
    return fs_->write_app_file(id_, area, relative, content, overwrite);
  }
  Status remove(Area area, const std::string& relative, bool recursive = false) {
    return fs_->delete_app_file(id_, area, relative, recursive);
  }
  Result<StorageUsage> usage() const { return fs_->get_storage_usage(id_); }

 private:
  ScrewAppFS* fs_;
  std::string id_;
};

}  // namespace screw::appfs
