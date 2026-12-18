#include <dirent.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "internal.h"
#include "screw/core/atomic_write.h"

namespace screw::appfs {

using core::Status;
using detail::readIn;
using detail::writeIn;

namespace {

constexpr std::size_t kMaxRecordBytes = 1024 * 1024;
constexpr std::uint64_t kMaxLogBytes = 1024 * 1024;

template <class T>
Result<T> fail(std::string message) {
  Result<T> r;
  r.status = Status::failure(std::move(message));
  return r;
}
template <class T>
Result<T> okValue(T value) {
  Result<T> r;
  r.status = Status::success();
  r.value = std::move(value);
  return r;
}

std::string quotaCheck(void* context, std::uint64_t previous, std::uint64_t now) {
  const auto* q = static_cast<const std::pair<std::uint64_t, std::uint64_t>*>(context);  // used, quota
  const std::uint64_t base = q->first >= previous ? q->first - previous : 0;
  if (base + now > q->second) {
    return "storage quota exceeded (" + std::to_string(q->second / (1024 * 1024)) + " MiB for data, config and cache)";
  }
  return {};
}

const char* const kFolders[] = {"apps",    "data",      "config",           "cache",    "shared",          "registry", "logs",
                                "runtime", "runtime/journal", "runtime/staging", "recovery", "recovery/packages",
                                "recovery/backups", "system", "system/index"};

}  // namespace

const char* toString(Area area) noexcept {
  switch (area) {
    case Area::Apps: return "apps";
    case Area::Data: return "data";
    case Area::Config: return "config";
    case Area::Cache: return "cache";
  }
  return "?";
}

bool AppInfo::hasPermission(const std::string& name) const {
  return std::find(granted.begin(), granted.end(), name) != granted.end();
}

std::string ScrewAppFS::default_root() {
  const char* xdg = std::getenv("XDG_DATA_HOME");
  if (xdg != nullptr && xdg[0] == '/') return std::string(xdg) + "/screw/program-files";
  const char* home = std::getenv("HOME");
  if (home != nullptr && home[0] == '/') return std::string(home) + "/.local/share/screw/program-files";
  return {};
}

const std::vector<std::string>& ScrewAppFS::top_level_folders() {
  static const std::vector<std::string> folders = {"apps", "data", "config", "cache", "shared", "registry",
                                                   "logs", "runtime", "recovery", "system"};
  return folders;
}

ScrewAppFS::ScrewAppFS(Options options) : options_(std::move(options)) {
  root_ = options_.root.empty() ? default_root() : options_.root;
  while (root_.size() > 1 && root_.back() == '/') root_.pop_back();
}

std::string ScrewAppFS::path(const std::string& relative) const { return relative.empty() ? root_ : root_ + "/" + relative; }

Status ScrewAppFS::check_ready() const {
  return ready_ ? Status::success() : Status::failure("ScrewAppFS is not initialized (call initialize() first)");
}

Status ScrewAppFS::check_id(const std::string& id) const {
  if (!packaging::isValidAppId(id)) return Status::failure("invalid app id '" + id + "'");
  return Status::success();
}

bool ScrewAppFS::fault(const std::string& point) const { return options_.faultHook && options_.faultHook(point); }

void ScrewAppFS::log(const char* level, const std::string& message) const {
  if (!ready_) return;
  const std::string file = path("logs/appfs.log");
  struct stat st {};
  if (::lstat(file.c_str(), &st) == 0 && S_ISREG(st.st_mode) && static_cast<std::uint64_t>(st.st_size) > kMaxLogBytes) {
    ::rename(file.c_str(), (file + ".1").c_str());
  }
  const int fd = ::open(file.c_str(), O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (fd < 0) return;  // logging is best effort
  std::string line = detail::isoTimestamp(detail::nowSeconds()) + " " + level + " ";
  for (const char c : message) line.push_back((c == '\n' || c == '\r') ? ' ' : c);
  line.push_back('\n');
  const ssize_t ignored = ::write(fd, line.data(), line.size());
  (void)ignored;
  ::close(fd);
}

Status ScrewAppFS::acquire_lock(Lock& lock) const {
  const std::string file = path("runtime/lock");
  const int fd = ::open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (fd < 0) return Status::failure("cannot open lock file: " + std::string(std::strerror(errno)));
  while (::flock(fd, LOCK_EX) != 0) {
    if (errno == EINTR) continue;
    const int err = errno;
    ::close(fd);
    return Status::failure("cannot lock the application filesystem: " + std::string(std::strerror(err)));
  }
  lock.fd = fd;
  return Status::success();
}

Status ScrewAppFS::initialize() {
  if (root_.empty() || root_[0] != '/') return Status::failure("the application root must be an absolute path (no home directory found?)");
  std::error_code ec;
  std::filesystem::create_directories(root_, ec);
  if (ec) return Status::failure("cannot create '" + root_ + "': " + ec.message());
  ::chmod(root_.c_str(), 0700);

  for (const char* folder : kFolders) {
    const std::string full = path(folder);
    if (::mkdir(full.c_str(), 0700) != 0 && errno != EEXIST) {
      return Status::failure("cannot create '" + full + "': " + std::strerror(errno));
    }
    struct stat st {};
    if (::lstat(full.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
      return Status::failure("'" + full + "' exists but is not a real directory (symbolic link or file); refusing to use it");
    }
    if (st.st_uid != ::geteuid()) return Status::failure("'" + full + "' belongs to another user; refusing to use it");
    if ((st.st_mode & 077) != 0) ::chmod(full.c_str(), 0700);
  }

  std::string marker;
  if (auto s = readIn(path("system"), "fs.json", kMaxRecordBytes, marker); s.isOk()) {
    const auto parsed = core::parseJson(marker);
    const core::JsonValue* format = parsed.ok() ? parsed.value->find("format") : nullptr;
    if (format == nullptr || format->asInt().value_or(0) != 1) {
      return Status::failure("unsupported application filesystem format in system/fs.json");
    }
  } else {
    core::JsonValue o = core::JsonValue::makeObject();
    o.set("format", core::JsonValue::makeInt(1));
    o.set("layout", core::JsonValue::makeString("screw-program-files"));
    o.set("created_at", core::JsonValue::makeInt(detail::nowSeconds()));
    if (auto w = writeIn(path("system"), "fs.json", core::toJson(o, true)); !w.isOk()) return w;
  }

  ready_ = true;
  Lock lock;
  if (auto s = acquire_lock(lock); !s.isOk()) {
    ready_ = false;
    return s;
  }
  recovery_ = {};
  recover_journals();
  return Status::success();
}

Status ScrewAppFS::read_record(const std::string& id, Record& out) const {
  std::string text;
  if (auto s = readIn(path("registry"), id + ".json", kMaxRecordBytes, text); !s.isOk()) {
    return Status::failure("'" + id + "' is not installed");
  }
  std::string error;
  if (!detail::recordFromJson(text, out, error) || out.id != id) {
    return Status::failure("registry record of '" + id + "' is damaged (" + error + ")");
  }
  return Status::success();
}

Status ScrewAppFS::write_record(const Record& record) const {
  return writeIn(path("registry"), record.id + ".json", detail::recordToJson(record));
}

Status ScrewAppFS::read_index(const std::string& id, std::vector<IndexEntry>& out) const {
  std::string text;
  if (auto s = readIn(path("system/index"), id + ".json", 16 * 1024 * 1024, text); !s.isOk()) {
    return Status::failure("file index of '" + id + "' is missing");
  }
  std::string error;
  if (!detail::indexFromJson(text, out, error)) return Status::failure("file index of '" + id + "' is damaged (" + error + ")");
  return Status::success();
}

Status ScrewAppFS::load_info(const std::string& id, bool withUsage, AppInfo& out) const {
  if (auto s = check_ready(); !s.isOk()) return s;
  if (auto s = check_id(id); !s.isOk()) return s;
  Record record;
  if (auto s = read_record(id, record); !s.isOk()) return s;
  std::string manifestText;
  if (auto s = readIn(path("apps/" + id), "manifest.json", kMaxRecordBytes, manifestText); !s.isOk()) {
    return Status::failure("manifest of '" + id + "' is missing (try repair)");
  }
  auto parsed = packaging::parseManifest(manifestText);
  if (!parsed.manifest || !parsed.errors.empty() || parsed.manifest->id != id) {
    return Status::failure("manifest of '" + id + "' is invalid (try repair)");
  }
  AppInfo info;
  info.manifest = std::move(*parsed.manifest);
  info.granted = record.granted;
  info.system = record.system;
  info.installedAt = record.installedAt;
  info.updatedAt = record.updatedAt;
  info.appDir = path("apps/" + id);
  info.dataDir = path("data/" + id);
  info.configDir = path("config/" + id);
  info.cacheDir = path("cache/" + id);
  info.usage.quotaBytes = info.manifest.quotaMb * 1024ULL * 1024ULL;
  if (withUsage) {
    SafeRoot root;
    const std::pair<const char*, std::uint64_t*> parts[] = {{"apps", &info.usage.appBytes},
                                                            {"data", &info.usage.dataBytes},
                                                            {"config", &info.usage.configBytes},
                                                            {"cache", &info.usage.cacheBytes}};
    for (const auto& [folder, target] : parts) {
      if (SafeRoot::open(path(folder), root).isOk()) {
        std::uint64_t bytes = 0;
        if (root.totalSize(id, bytes).isOk()) *target = bytes;
      }
    }
  }
  out = std::move(info);
  return Status::success();
}

Status ScrewAppFS::create_storage_dirs(const std::string& id, std::vector<std::string>* created) const {
  static const char* const kDataFolders[] = {"documents", "database", "saved", "user-settings", "state"};
  const std::pair<const char*, const char*> areas[] = {{"data", "data"}, {"config", "config"}, {"cache", "cache"}};
  for (const auto& [folder, name] : areas) {
    SafeRoot root;
    if (auto s = SafeRoot::open(path(folder), root); !s.isOk()) return s;
    const bool existed = root.exists(id);
    if (auto s = root.makeDirectories(id); !s.isOk()) return s;
    if (!existed && created != nullptr) created->push_back(name);
  }
  SafeRoot data;
  if (auto s = SafeRoot::open(path("data"), data); !s.isOk()) return s;
  for (const char* sub : kDataFolders) {
    if (auto s = data.makeDirectories(id + "/" + sub); !s.isOk()) return s;
  }
  return Status::success();
}

Status ScrewAppFS::refresh_launcher(const std::string& id) const {
  if (options_.desktopDir.empty()) return Status::success();
  const std::string file = options_.desktopDir + "/screw-" + id + ".desktop";
  AppInfo info;
  if (auto s = load_info(id, false, info); !s.isOk()) {
    ::unlink(file.c_str());
    return Status::success();  // not installed (any more): no launcher
  }
  if (options_.launcherCommand.empty()) return Status::success();
  auto clean = [](const std::string& text) {
    std::string out;
    for (const char c : text) out.push_back(static_cast<unsigned char>(c) < 0x20 ? ' ' : c);
    return out;
  };
  std::string entry = "[Desktop Entry]\nType=Application\nVersion=1.0\n";
  entry += "Name=" + clean(info.manifest.name) + "\n";
  entry += "Comment=" + clean(info.manifest.description) + "\n";
  entry += "Exec=" + detail::desktopExecQuote(options_.launcherCommand) + " launch " + id + "\n";
  if (!info.manifest.icon.empty()) entry += "Icon=" + info.appDir + "/" + info.manifest.icon + "\n";
  entry += "Terminal=false\nCategories=Utility;\nX-Screw-App-Id=" + id + "\n";
  std::error_code ec;
  std::filesystem::create_directories(options_.desktopDir, ec);
  if (ec) return Status::failure("cannot create launcher folder: " + ec.message());
  core::AtomicWriteOptions w;
  w.mode = 0644;
  return core::atomicWriteFile(file, entry, w);
}

Status ScrewAppFS::area_root(const std::string& id, Area area, bool forWrite, AppInfo& info, SafeRoot& root) const {
  if (auto s = load_info(id, false, info); !s.isOk()) return s;
  if (area == Area::Apps) {
    if (forWrite) return Status::failure("the application folder is read-only; apps write to data, config or cache");
    return SafeRoot::open(info.appDir, root);
  }
  if (!info.hasPermission("storage")) {
    return Status::failure("'" + id + "' has not been granted the 'storage' permission");
  }
  const std::string dir = area == Area::Data ? info.dataDir : area == Area::Config ? info.configDir : info.cacheDir;
  if (auto s = SafeRoot::open(dir, root); !s.isOk()) {
    return Status::failure("storage of '" + id + "' does not exist yet (call create_app_storage)");
  }
  return Status::success();
}

bool ScrewAppFS::app_exists(const std::string& id) const {
  if (!ready_ || !packaging::isValidAppId(id)) return false;
  Record record;
  return read_record(id, record).isOk();
}

Result<AppInfo> ScrewAppFS::get_app_info(const std::string& id) const {
  AppInfo info;
  Result<AppInfo> r;
  r.status = load_info(id, true, info);
  if (r.ok()) r.value = std::move(info);
  return r;
}

Result<std::vector<AppInfo>> ScrewAppFS::list_installed_apps(std::vector<std::string>* problems) const {
  if (auto s = check_ready(); !s.isOk()) return fail<std::vector<AppInfo>>(s.message());
  SafeRoot reg;
  if (auto s = SafeRoot::open(path("registry"), reg); !s.isOk()) return fail<std::vector<AppInfo>>(s.message());
  std::vector<std::string> names;
  if (auto s = reg.list("", names); !s.isOk()) return fail<std::vector<AppInfo>>(s.message());
  std::sort(names.begin(), names.end());
  std::vector<AppInfo> apps;
  for (const auto& name : names) {
    if (name.size() < 6 || name.compare(name.size() - 5, 5, ".json") != 0) continue;
    const std::string id = name.substr(0, name.size() - 5);
    AppInfo info;
    if (auto s = load_info(id, true, info); s.isOk()) {
      apps.push_back(std::move(info));
    } else if (problems != nullptr) {
      problems->push_back(id + ": " + s.message());
    }
  }
  return okValue(std::move(apps));
}

Result<std::string> ScrewAppFS::get_app_data_path(const std::string& id) const {
  AppInfo info;
  if (auto s = load_info(id, false, info); !s.isOk()) return fail<std::string>(s.message());
  return okValue(info.dataDir);
}
Result<std::string> ScrewAppFS::get_app_config_path(const std::string& id) const {
  AppInfo info;
  if (auto s = load_info(id, false, info); !s.isOk()) return fail<std::string>(s.message());
  return okValue(info.configDir);
}
Result<std::string> ScrewAppFS::get_app_cache_path(const std::string& id) const {
  AppInfo info;
  if (auto s = load_info(id, false, info); !s.isOk()) return fail<std::string>(s.message());
  return okValue(info.cacheDir);
}

Status ScrewAppFS::create_app_storage(const std::string& id) {
  if (!app_exists(id)) return Status::failure("'" + id + "' is not installed");
  Lock lock;
  if (auto s = acquire_lock(lock); !s.isOk()) return s;
  return create_storage_dirs(id, nullptr);
}

Status ScrewAppFS::remove_app_storage(const std::string& id, unsigned parts) {
  if (!app_exists(id)) return Status::failure("'" + id + "' is not installed");
  Lock lock;
  if (auto s = acquire_lock(lock); !s.isOk()) return s;
  const std::pair<unsigned, const char*> table[] = {{kPartData, "data"}, {kPartConfig, "config"}, {kPartCache, "cache"}};
  for (const auto& [bit, folder] : table) {
    if ((parts & bit) == 0) continue;
    SafeRoot root;
    if (auto s = SafeRoot::open(path(folder), root); !s.isOk()) return s;
    if (root.exists(id)) {
      if (auto s = root.remove(id, true); !s.isOk()) return s;
    }
  }
  log("INFO", "remove_app_storage " + id + " parts=" + std::to_string(parts));
  return Status::success();
}

Result<StorageUsage> ScrewAppFS::get_storage_usage(const std::string& id) const {
  AppInfo info;
  if (auto s = load_info(id, true, info); !s.isOk()) return fail<StorageUsage>(s.message());
  return okValue(info.usage);
}

Result<std::string> ScrewAppFS::read_app_file(const std::string& id, Area area, const std::string& relative) const {
  AppInfo info;
  SafeRoot root;
  if (auto s = area_root(id, area, false, info, root); !s.isOk()) return fail<std::string>(s.message());
  std::string content;
  if (auto s = root.readFile(relative, options_.maxReadBytes, content); !s.isOk()) return fail<std::string>(s.message());
  return okValue(std::move(content));
}

Status ScrewAppFS::write_app_file(const std::string& id, Area area, const std::string& relative, const std::string& content,
                                  bool overwrite) {
  AppInfo info;
  SafeRoot root;
  if (auto s = area_root(id, area, true, info, root); !s.isOk()) return s;
  if (!packaging::isSafeRelativePath(relative)) return Status::failure("unsafe path '" + relative + "'");
  Lock lock;
  if (auto s = acquire_lock(lock); !s.isOk()) return s;
  if (const auto slash = relative.rfind('/'); slash != std::string::npos) {
    if (auto s = root.makeDirectories(relative.substr(0, slash)); !s.isOk()) return s;
  }
  StorageUsage usage;
  {
    AppInfo withUsage;
    if (load_info(id, true, withUsage).isOk()) usage = withUsage.usage;
  }
  std::pair<std::uint64_t, std::uint64_t> ctx{usage.usedBytes(), usage.quotaBytes};
  SafeRoot::WriteOptions o;
  o.overwrite = overwrite;
  o.mode = 0600;
  return root.writeFile(relative, content, o, quotaCheck, &ctx);
}

Status ScrewAppFS::move_app_file(const std::string& id, Area area, const std::string& from, const std::string& to, bool overwrite) {
  AppInfo info;
  SafeRoot root;
  if (auto s = area_root(id, area, true, info, root); !s.isOk()) return s;
  if (!packaging::isSafeRelativePath(from) || !packaging::isSafeRelativePath(to)) return Status::failure("unsafe path");
  Lock lock;
  if (auto s = acquire_lock(lock); !s.isOk()) return s;
  if (const auto slash = to.rfind('/'); slash != std::string::npos) {
    if (auto s = root.makeDirectories(to.substr(0, slash)); !s.isOk()) return s;
  }
  return root.rename(from, to, overwrite);
}

Status ScrewAppFS::delete_app_file(const std::string& id, Area area, const std::string& relative, bool recursive) {
  AppInfo info;
  SafeRoot root;
  if (auto s = area_root(id, area, true, info, root); !s.isOk()) return s;
  if (!packaging::isSafeRelativePath(relative)) return Status::failure("unsafe path '" + relative + "'");
  Lock lock;
  if (auto s = acquire_lock(lock); !s.isOk()) return s;
  return root.remove(relative, recursive);
}

Result<std::vector<std::string>> ScrewAppFS::list_app_files(const std::string& id, Area area, const std::string& relative) const {
  AppInfo info;
  SafeRoot root;
  if (auto s = area_root(id, area, false, info, root); !s.isOk()) return fail<std::vector<std::string>>(s.message());
  std::vector<std::string> names;
  if (auto s = root.list(relative, names); !s.isOk()) return fail<std::vector<std::string>>(s.message());
  std::sort(names.begin(), names.end());
  return okValue(std::move(names));
}

AppStorage ScrewAppFS::for_app(const std::string& id) { return AppStorage(this, id); }

}  // namespace screw::appfs
