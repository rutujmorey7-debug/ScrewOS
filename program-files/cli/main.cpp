// screw-appfs: command-line front end of the SCREW application filesystem.
// Every command goes through the same ScrewAppFS API the desktop uses; nothing is simulated.
#include <unistd.h>

#include <climits>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iostream>
#include <sstream>

#include "screw/appfs/screw_appfs.h"

using namespace screw::appfs;
namespace packaging = screw::packaging;

namespace {

void usage(std::ostream& out) {
  out << "usage: screw-appfs [--root DIR] <command> [options]\n"
         "  init                              create the layout / run crash recovery\n"
         "  pack DIR OUT.screwapp             build a package from a folder (manifest.json, bin/, ...)\n"
         "  install PKG [--grant a,b|--grant-all] [--system]\n"
         "  update PKG [--grant a,b|--grant-all]\n"
         "  uninstall ID [--delete-data] [--allow-system]\n"
         "  list | info ID | paths ID | usage ID\n"
         "  verify ID | repair ID\n"
         "  backup ID [--no-data] | backups ID | restore ID NAME [--no-data] | delete-backup ID NAME\n"
         "  launch ID [--wait] [--allow-root] [-- ARGS...]\n";
}

std::string bytes(std::uint64_t n) {
  char buf[32];
  if (n >= 1024ULL * 1024) std::snprintf(buf, sizeof buf, "%.1f MiB", static_cast<double>(n) / (1024.0 * 1024.0));
  else if (n >= 1024) std::snprintf(buf, sizeof buf, "%.1f KiB", static_cast<double>(n) / 1024.0);
  else std::snprintf(buf, sizeof buf, "%llu B", static_cast<unsigned long long>(n));
  return buf;
}

std::string when(std::int64_t t) {
  const std::time_t tt = static_cast<std::time_t>(t);
  struct tm tmv {};
  ::gmtime_r(&tt, &tmv);
  char buf[32];
  std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M:%S UTC", &tmv);
  return buf;
}

std::string join(const std::vector<std::string>& v) {
  std::string s;
  for (std::size_t i = 0; i < v.size(); ++i) s += (i ? ", " : "") + v[i];
  return s.empty() ? "(none)" : s;
}

std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> out;
  std::stringstream ss(s);
  std::string item;
  while (std::getline(ss, item, ',')) {
    if (!item.empty()) out.push_back(item);
  }
  return out;
}

int fail(const std::string& message) {
  std::cerr << "screw-appfs: " << message << "\n";
  return 1;
}

void printInfo(const AppInfo& a) {
  std::cout << a.manifest.name << " (" << a.manifest.id << ") " << a.manifest.version << (a.system ? "  [system app]" : "") << "\n"
            << "  author:      " << a.manifest.author << "\n"
            << "  permissions: requested " << join(a.manifest.permissions) << "; granted " << join(a.granted) << "\n"
            << "  installed:   " << when(a.installedAt) << ", updated " << when(a.updatedAt) << "\n"
            << "  storage:     app " << bytes(a.usage.appBytes) << ", data " << bytes(a.usage.dataBytes) << ", config "
            << bytes(a.usage.configBytes) << ", cache " << bytes(a.usage.cacheBytes) << " (quota " << bytes(a.usage.quotaBytes)
            << " for data+config+cache)\n";
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> args(argv + 1, argv + argc);
  Options options;
  if (args.size() >= 2 && args[0] == "--root") {
    options.root = args[1];
    args.erase(args.begin(), args.begin() + 2);
  }
  if (args.empty() || args[0] == "-h" || args[0] == "--help") {
    usage(args.empty() ? std::cerr : std::cout);
    return args.empty() ? 2 : 0;
  }
  char self[PATH_MAX];
  const ssize_t n = ::readlink("/proc/self/exe", self, sizeof self - 1);
  if (n > 0) options.launcherCommand.assign(self, static_cast<std::size_t>(n));
  if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg != nullptr && xdg[0] == '/') options.desktopDir = std::string(xdg) + "/applications";
  else if (const char* home = std::getenv("HOME"); home != nullptr && home[0] == '/') options.desktopDir = std::string(home) + "/.local/share/applications";

  const std::string cmd = args[0];
  args.erase(args.begin());
  auto has = [&](const char* flag) {
    for (auto it = args.begin(); it != args.end(); ++it) {
      if (*it == flag) {
        args.erase(it);
        return true;
      }
    }
    return false;
  };
  auto valueOf = [&](const char* flag) {
    for (auto it = args.begin(); it != args.end(); ++it) {
      if (*it == flag && it + 1 != args.end()) {
        std::string v = *(it + 1);
        args.erase(it, it + 2);
        return v;
      }
    }
    return std::string();
  };

  if (cmd == "pack") {
    if (args.size() != 2) return usage(std::cerr), 2;
    if (auto s = screw::packaging::packDirectory(args[0], args[1]); !s.isOk()) return fail(s.message());
    std::cout << "created " << args[1] << "\n";
    return 0;
  }

  // Launch needs to separate app arguments first.
  std::vector<std::string> appArgs;
  if (cmd == "launch") {
    for (auto it = args.begin(); it != args.end(); ++it) {
      if (*it == "--") {
        appArgs.assign(it + 1, args.end());
        args.erase(it, args.end());
        break;
      }
    }
  }

  ScrewAppFS fs(options);
  if (auto s = fs.initialize(); !s.isOk()) return fail(s.message());
  for (const auto& action : fs.recovery_report().actions) std::cerr << "recovery: " << action << "\n";

  if (cmd == "init") {
    std::cout << "application filesystem ready at " << fs.root() << "\n";
    return 0;
  }
  if (cmd == "install" || cmd == "update") {
    const bool grantAll = has("--grant-all");
    const std::string grant = valueOf("--grant");
    InstallOptions o;
    o.system = has("--system");
    if (args.size() != 1) return usage(std::cerr), 2;
    packaging::Package pkg;
    if (auto s = packaging::readPackageFile(args[0], pkg); !s.isOk()) return fail(s.message());
    o.grantedPermissions = grantAll ? pkg.manifest.permissions : split(grant);
    std::cout << pkg.manifest.name << " " << pkg.manifest.version << " requests: " << join(pkg.manifest.permissions) << "\n"
              << "granting: " << join(o.grantedPermissions) << "\n";
    auto r = cmd == "install" ? fs.install_app(pkg, o) : fs.update_app(pkg, o);
    if (!r.ok()) return fail(r.error());
    printInfo(r.value);
    return 0;
  }
  if (cmd == "uninstall") {
    UninstallOptions o;
    o.deleteData = has("--delete-data");
    o.allowSystem = has("--allow-system");
    if (args.size() != 1) return usage(std::cerr), 2;
    if (auto s = fs.uninstall_app(args[0], o); !s.isOk()) return fail(s.message());
    std::cout << "uninstalled " << args[0] << (o.deleteData ? " (data deleted)" : " (data kept)") << "\n";
    return 0;
  }
  if (cmd == "list") {
    std::vector<std::string> problems;
    auto r = fs.list_installed_apps(&problems);
    if (!r.ok()) return fail(r.error());
    for (const auto& a : r.value) std::cout << a.manifest.id << "  " << a.manifest.version << "  " << a.manifest.name << (a.system ? "  [system]" : "") << "\n";
    if (r.value.empty()) std::cout << "no applications installed\n";
    for (const auto& p : problems) std::cerr << "problem: " << p << "\n";
    return problems.empty() ? 0 : 1;
  }
  if (args.size() < 1) return usage(std::cerr), 2;
  const std::string id = args[0];
  if (cmd == "info" || cmd == "usage") {
    auto r = fs.get_app_info(id);
    if (!r.ok()) return fail(r.error());
    printInfo(r.value);
    return 0;
  }
  if (cmd == "paths") {
    auto info = fs.get_app_info(id);
    if (!info.ok()) return fail(info.error());
    std::cout << "app    " << info.value.appDir << "\ndata   " << info.value.dataDir << "\nconfig " << info.value.configDir << "\ncache  "
              << info.value.cacheDir << "\n";
    return 0;
  }
  if (cmd == "verify") {
    auto r = fs.verify_app_integrity(id);
    if (!r.ok()) return fail(r.error());
    std::cout << r.value.filesChecked << " files checked: " << (r.value.ok ? "OK" : "PROBLEMS FOUND") << "\n";
    for (const auto& p : r.value.problems) std::cout << "  - " << p << "\n";
    return r.value.ok ? 0 : 1;
  }
  if (cmd == "repair") {
    auto r = fs.repair_app(id);
    if (!r.ok()) return fail(r.error());
    for (const auto& a : r.value.actions) std::cout << "fixed: " << a << "\n";
    for (const auto& a : r.value.unrepaired) std::cout << "NOT fixed: " << a << "\n";
    if (r.value.actions.empty() && r.value.unrepaired.empty()) std::cout << "nothing to repair\n";
    return r.value.fullyRepaired() ? 0 : 1;
  }
  if (cmd == "backup") {
    const bool noData = has("--no-data");
    auto r = fs.backup_app(id, !noData);
    if (!r.ok()) return fail(r.error());
    std::cout << "backup " << r.value.name << " (" << bytes(r.value.sizeBytes) << (r.value.includesData ? ", with data" : ", app only") << ")\n";
    return 0;
  }
  if (cmd == "backups") {
    auto r = fs.list_backups(id);
    if (!r.ok()) return fail(r.error());
    for (const auto& b : r.value) std::cout << b.name << "  " << when(b.createdAt) << "  v" << b.version << "  " << bytes(b.sizeBytes) << (b.includesData ? "  +data" : "") << "\n";
    if (r.value.empty()) std::cout << "no backups\n";
    return 0;
  }
  if (cmd == "restore" || cmd == "delete-backup") {
    const bool noData = has("--no-data");
    if (args.size() != 2) return usage(std::cerr), 2;
    if (cmd == "delete-backup") {
      if (auto s = fs.delete_backup(id, args[1]); !s.isOk()) return fail(s.message());
      std::cout << "deleted " << args[1] << "\n";
      return 0;
    }
    RestoreOptions o;
    o.restoreData = !noData;
    auto r = fs.restore_app(id, args[1], o);
    if (!r.ok()) return fail(r.error());
    printInfo(r.value);
    return 0;
  }
  if (cmd == "launch") {
    LaunchOptions o;
    o.wait = has("--wait");
    o.allowRunAsRoot = has("--allow-root");
    o.args = appArgs;
    auto r = fs.launch_app(id, o);
    if (!r.ok()) return fail(r.error());
    if (o.wait) {
      std::cout << id << " exited with code " << r.value.exitCode << "\n";
      return r.value.exitCode;
    }
    std::cout << "started " << id << " (pid " << r.value.pid << ")\n";
    return 0;
  }
  usage(std::cerr);
  return 2;
}
