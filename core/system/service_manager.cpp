#include "screw/core/service_manager.h"

#include <sys/stat.h>

#include <algorithm>
#include <cctype>
#include <charconv>

namespace screw::core {

namespace {

std::string_view trim(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  return s;
}

bool endsWith(std::string_view s, std::string_view suffix) {
  return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

/// Removes systemd's "failed" bullet markers ("●" in UTF-8, or '*') and spaces from a line start.
std::string_view stripBullet(std::string_view line) {
  line = trim(line);
  constexpr std::string_view kBullet = "\xE2\x97\x8F";  // U+25CF
  if (line.substr(0, kBullet.size()) == kBullet) line.remove_prefix(kBullet.size());
  else if (!line.empty() && line.front() == '*') line.remove_prefix(1);
  return trim(line);
}

/// Splits off the next whitespace-delimited token; `rest` is advanced past it.
std::string_view nextToken(std::string_view& rest) {
  rest = trim(rest);
  std::size_t end = 0;
  while (end < rest.size() && !std::isspace(static_cast<unsigned char>(rest[end]))) ++end;
  const std::string_view token = rest.substr(0, end);
  rest.remove_prefix(end);
  return token;
}

constexpr std::chrono::milliseconds kQueryTimeout{10000};
constexpr std::chrono::milliseconds kControlTimeout{30000};

std::string failureText(const CommandResult& r) {
  if (!r.started) return r.startError;
  if (r.timedOut) return "timed out";
  std::string text(trim(r.stderrText));
  if (text.empty()) text = std::string(trim(r.stdoutText));
  if (text.empty()) text = "exit code " + std::to_string(r.exitCode);
  return text;
}

}  // namespace

std::vector<ServiceUnit> parseListUnits(std::string_view text) {
  std::vector<ServiceUnit> units;
  std::size_t pos = 0;
  while (pos < text.size()) {
    std::size_t end = text.find('\n', pos);
    if (end == std::string_view::npos) end = text.size();
    std::string_view rest = stripBullet(text.substr(pos, end - pos));
    pos = end + 1;
    if (rest.empty()) continue;

    ServiceUnit unit;
    const std::string_view name = nextToken(rest);
    if (!endsWith(name, ".service")) continue;
    const std::string_view load = nextToken(rest);
    const std::string_view active = nextToken(rest);
    const std::string_view sub = nextToken(rest);
    if (load.empty() || active.empty() || sub.empty()) continue;
    unit.name = std::string(name);
    unit.loadState = std::string(load);
    unit.activeState = std::string(active);
    unit.subState = std::string(sub);
    unit.description = std::string(trim(rest));
    units.push_back(std::move(unit));
  }
  return units;
}

std::map<std::string, std::string> parseShowOutput(std::string_view text) {
  std::map<std::string, std::string> values;
  std::size_t pos = 0;
  while (pos < text.size()) {
    std::size_t end = text.find('\n', pos);
    if (end == std::string_view::npos) end = text.size();
    const std::string_view line = text.substr(pos, end - pos);
    pos = end + 1;
    const std::size_t eq = line.find('=');
    if (eq == std::string_view::npos || eq == 0) continue;
    values[std::string(line.substr(0, eq))] = std::string(trim(line.substr(eq + 1)));
  }
  return values;
}

std::optional<std::string> normalizeServiceName(std::string_view name) {
  if (name.empty() || name.size() > 255) return std::nullopt;
  if (name.front() == '-' || name.front() == '.') return std::nullopt;
  for (const char c : name) {
    const auto u = static_cast<unsigned char>(c);
    const bool ok = std::isalnum(u) != 0 || c == ':' || c == '_' || c == '.' || c == '@' || c == '-' || c == '\\';
    if (!ok) return std::nullopt;
  }
  if (name.find("..") != std::string_view::npos) return std::nullopt;
  std::string normalized(name);
  if (!endsWith(normalized, ".service")) normalized += ".service";
  return normalized;
}

bool isSystemdBooted() {
  struct stat st {};
  return ::stat("/run/systemd/system", &st) == 0 && S_ISDIR(st.st_mode);
}

ServiceManager::ServiceManager(EventBus* bus, CommandRunner runner, std::function<bool()> systemdProbe)
    : bus_(bus), runner_(std::move(runner)), probe_(std::move(systemdProbe)) {
  if (!runner_) {
    runner_ = [](const std::vector<std::string>& argv, std::chrono::milliseconds timeout) {
      return runCommand(argv, timeout);
    };
  }
  if (!probe_) probe_ = &isSystemdBooted;
}

CommandResult ServiceManager::run(std::vector<std::string> args, std::chrono::milliseconds timeout) {
  std::vector<std::string> argv = {"systemctl", "--no-pager", "--no-ask-password"};
  argv.insert(argv.end(), std::make_move_iterator(args.begin()), std::make_move_iterator(args.end()));
  return runner_(argv, timeout);
}

Status ServiceManager::listServices(std::vector<ServiceUnit>& out) {
  if (!probe_()) return Status::failure("systemd is not running on this system");
  const CommandResult r =
      run({"list-units", "--type=service", "--all", "--no-legend", "--plain"}, kQueryTimeout);
  if (!r.succeeded()) return Status::failure("systemctl list-units failed: " + failureText(r));
  out = parseListUnits(r.stdoutText);
  return Status::success();
}

Status ServiceManager::status(const std::string& name, ServiceStatus& out) {
  const auto unit = normalizeServiceName(name);
  if (!unit) return Status::failure("invalid service name '" + name + "'");
  if (!probe_()) return Status::failure("systemd is not running on this system");

  const CommandResult r = run({"show", "--property=Id,Description,LoadState,ActiveState,SubState,"
                                       "UnitFileState,MainPID", "--", *unit},
                              kQueryTimeout);
  if (!r.succeeded()) return Status::failure("systemctl show failed: " + failureText(r));

  const std::map<std::string, std::string> v = parseShowOutput(r.stdoutText);
  const auto get = [&v](const char* key) {
    const auto it = v.find(key);
    return it == v.end() ? std::string() : it->second;
  };
  if (get("LoadState") == "not-found") return Status::failure("service '" + *unit + "' not found");
  if (get("LoadState").empty() || get("ActiveState").empty()) {
    return Status::failure("unexpected systemctl output for '" + *unit + "'");
  }

  ServiceStatus s;
  s.name = *unit;
  s.description = get("Description");
  s.loadState = get("LoadState");
  s.activeState = get("ActiveState");
  s.subState = get("SubState");
  s.unitFileState = get("UnitFileState");
  const std::string pidText = get("MainPID");
  int pid = 0;
  const auto [ptr, ec] = std::from_chars(pidText.data(), pidText.data() + pidText.size(), pid);
  if (ec == std::errc() && ptr == pidText.data() + pidText.size() && pid > 0) s.mainPid = pid;
  out = std::move(s);
  return Status::success();
}

Status ServiceManager::control(const char* verb, const char* pastTense, const std::string& name) {
  const auto unit = normalizeServiceName(name);
  if (!unit) return Status::failure("invalid service name '" + name + "'");
  if (!probe_()) return Status::failure("systemd is not running on this system");

  const CommandResult r = run({verb, "--", *unit}, kControlTimeout);
  if (!r.succeeded()) {
    return Status::failure(std::string("systemctl ") + verb + " '" + *unit + "' failed: " + failureText(r));
  }
  if (bus_ != nullptr) bus_->publish(std::string("service.") + pastTense, {{"unit", *unit}});
  return Status::success();
}

Status ServiceManager::start(const std::string& name) { return control("start", "started", name); }
Status ServiceManager::stop(const std::string& name) { return control("stop", "stopped", name); }
Status ServiceManager::restart(const std::string& name) { return control("restart", "restarted", name); }

}  // namespace screw::core
