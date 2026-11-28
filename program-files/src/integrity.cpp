#include <sys/stat.h>

#include <algorithm>
#include <filesystem>
#include <set>

#include "internal.h"

namespace screw::appfs {

using core::Status;
using detail::readIn;

namespace {

template <class T>
Result<T> failure(std::string message) {
  Result<T> r;
  r.status = Status::failure(std::move(message));
  return r;
}

constexpr std::size_t kMaxFile = 256ULL * 1024 * 1024;

}  // namespace

Result<IntegrityReport> ScrewAppFS::verify_app_integrity(const std::string& id) const {
  if (auto s = check_ready(); !s.isOk()) return failure<IntegrityReport>(s.message());
  if (auto s = check_id(id); !s.isOk()) return failure<IntegrityReport>(s.message());
  Record record;
  if (auto s = read_record(id, record); !s.isOk()) return failure<IntegrityReport>(s.message());

  IntegrityReport report;
  auto problem = [&](const std::string& text) {
    report.ok = false;
    report.problems.push_back(text);
  };

  std::vector<IndexEntry> index;
  if (auto s = read_index(id, index); !s.isOk()) problem(s.message());

  SafeRoot apps;
  if (auto s = SafeRoot::open(path("apps/" + id), apps); !s.isOk()) {
    problem("application folder is missing");
    Result<IntegrityReport> r;
    r.status = Status::success();
    r.value = std::move(report);
    return r;
  }
  for (const char* dir : {"bin", "resources", "modules", "assets"}) {
    if (!apps.exists(dir)) problem(std::string("folder '") + dir + "' is missing");
  }

  std::set<std::string> expected;
  for (const auto& e : index) {
    expected.insert(e.path);
    ++report.filesChecked;
    std::string content;
    if (!apps.exists(e.path)) {
      problem("missing file: " + e.path);
      continue;
    }
    if (auto s = apps.readFile(e.path, kMaxFile, content); !s.isOk()) {
      problem("unreadable file: " + e.path + " (" + s.message() + ")");
      continue;
    }
    if (content.size() != e.size || core::sha256Hex(content) != e.sha256) {
      problem("modified file: " + e.path);
      continue;
    }
    if (e.executable) {
      struct stat st {};
      if (::lstat((path("apps/" + id) + "/" + e.path).c_str(), &st) != 0 || (st.st_mode & 0100) == 0) {
        problem("file lost its executable permission: " + e.path);
      }
    }
    if (e.path == "manifest.json" && core::sha256Hex(content) != record.manifestSha256) {
      problem("manifest does not match the registry record");
    }
  }

  namespace fs = std::filesystem;
  std::error_code ec;
  const std::string base = path("apps/" + id);
  fs::recursive_directory_iterator it(base, fs::directory_options::none, ec), end;
  for (; !ec && it != end; it.increment(ec)) {
    const auto st = it->symlink_status(ec);
    if (ec) break;
    const std::string rel = it->path().lexically_relative(base).generic_string();
    if (fs::is_directory(st)) continue;
    if (!fs::is_regular_file(st)) {
      problem("unexpected link or special file: " + rel);
    } else if (expected.count(rel) == 0 && !index.empty()) {
      problem("unexpected file: " + rel);
    }
  }
  if (ec) problem("cannot scan the application folder: " + ec.message());

  for (const char* area : {"data", "config", "cache"}) {
    SafeRoot r;
    if (!SafeRoot::open(path(area), r).isOk() || !r.exists(id)) problem(std::string(area) + " storage folder is missing");
  }

  Result<IntegrityReport> r;
  r.status = Status::success();
  r.value = std::move(report);
  return r;
}

Result<RepairReport> ScrewAppFS::repair_app(const std::string& id) {
  if (auto s = check_ready(); !s.isOk()) return failure<RepairReport>(s.message());
  if (auto s = check_id(id); !s.isOk()) return failure<RepairReport>(s.message());
  Lock lock;
  if (auto s = acquire_lock(lock); !s.isOk()) return failure<RepairReport>(s.message());
  Record record;
  if (auto s = read_record(id, record); !s.isOk()) return failure<RepairReport>(s.message());

  RepairReport report;
  std::string bytes;
  packaging::Package package;
  bool havePackage = false;
  if (auto s = readIn(path("recovery/packages/" + id), record.version + ".screwapp", kMaxFile, bytes); !s.isOk()) {
    report.unrepaired.push_back("the stored original package is missing; reinstall the app from its package");
  } else if (core::sha256Hex(bytes) != record.packageSha256) {
    report.unrepaired.push_back("the stored original package is damaged; reinstall the app from its package");
  } else if (auto d = packaging::decodePackage(bytes, package); !d.isOk()) {
    report.unrepaired.push_back("the stored original package cannot be read: " + d.message());
  } else {
    havePackage = true;
  }

  if (havePackage) {
    SafeRoot apps;
    SafeRoot appsParent;
    if (auto s = SafeRoot::open(path("apps"), appsParent); !s.isOk()) return failure<RepairReport>(s.message());
    if (!appsParent.exists(id)) {
      if (auto s = appsParent.makeDirectories(id); !s.isOk()) return failure<RepairReport>(s.message());
      report.actions.push_back("recreated the application folder");
    }
    if (auto s = SafeRoot::open(path("apps/" + id), apps); !s.isOk()) {
      report.unrepaired.push_back("application folder is not usable: " + s.message());
    } else {
      for (const char* dir : {"bin", "resources", "modules", "assets"}) {
        if (!apps.exists(dir)) {
          if (apps.makeDirectories(dir).isOk()) report.actions.push_back(std::string("recreated folder ") + dir);
        }
      }
      std::set<std::string> expected;
      for (const auto& f : package.files) {
        expected.insert(f.path);
        std::string current;
        const bool present = apps.exists(f.path);
        const bool good = present && apps.readFile(f.path, kMaxFile, current).isOk() && current == f.content;
        if (!good) {
          if (const auto slash = f.path.rfind('/'); slash != std::string::npos) (void)apps.makeDirectories(f.path.substr(0, slash));
          SafeRoot::WriteOptions w;
          w.mode = f.executable ? 0700 : 0600;
          if (auto wr = apps.writeFile(f.path, f.content, w); wr.isOk()) {
            report.actions.push_back((present ? "restored modified file " : "restored missing file ") + f.path);
          } else {
            report.unrepaired.push_back("cannot restore " + f.path + ": " + wr.message());
          }
        } else if (f.executable) {
          struct stat st {};
          const std::string abs = path("apps/" + id) + "/" + f.path;
          if (::lstat(abs.c_str(), &st) == 0 && (st.st_mode & 0100) == 0 && ::chmod(abs.c_str(), 0700) == 0) {
            report.actions.push_back("restored executable permission of " + f.path);
          }
        }
      }
      namespace fs = std::filesystem;
      std::error_code ec;
      const std::string base = path("apps/" + id);
      std::vector<std::string> extras;
      for (fs::recursive_directory_iterator it(base, fs::directory_options::none, ec), end; !ec && it != end; it.increment(ec)) {
        const auto st = it->symlink_status(ec);
        if (ec) break;
        if (fs::is_directory(st)) continue;
        const std::string rel = it->path().lexically_relative(base).generic_string();
        if (!fs::is_regular_file(st) || expected.count(rel) == 0) extras.push_back(rel);
      }
      for (const auto& rel : extras) {
        if (auto rm = apps.remove(rel, false); rm.isOk()) report.actions.push_back("removed unexpected file " + rel);
        else report.unrepaired.push_back("cannot remove unexpected " + rel + ": " + rm.message());
      }
      // Index: rewrite from the original package so later checks have a correct baseline.
      const std::string wanted = detail::indexToJson(detail::buildIndex(package.files));
      std::string currentIndex;
      if (!readIn(path("system/index"), id + ".json", 16 * 1024 * 1024, currentIndex).isOk() || currentIndex != wanted) {
        if (detail::writeIn(path("system/index"), id + ".json", wanted).isOk()) report.actions.push_back("rewrote the file index");
        else report.unrepaired.push_back("cannot rewrite the file index");
      }
    }
  }

  if (auto s = create_storage_dirs(id, nullptr); !s.isOk()) report.unrepaired.push_back("storage folders: " + s.message());
  if (auto s = refresh_launcher(id); !s.isOk()) report.unrepaired.push_back("launcher entry: " + s.message());

  if (havePackage && report.unrepaired.empty()) {
    auto check = verify_app_integrity(id);
    if (check.ok() && !check.value.ok) {
      for (const auto& p : check.value.problems) report.unrepaired.push_back("still failing: " + p);
    }
  }
  log(report.unrepaired.empty() ? "INFO" : "WARN",
      "repair " + id + ": " + std::to_string(report.actions.size()) + " fixed, " + std::to_string(report.unrepaired.size()) + " not fixed");
  Result<RepairReport> r;
  r.status = Status::success();
  r.value = std::move(report);
  return r;
}

}  // namespace screw::appfs
