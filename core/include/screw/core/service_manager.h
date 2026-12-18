#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "screw/core/event_bus.h"
#include "screw/core/process_runner.h"
#include "screw/core/status.h"

namespace screw::core {

/// One line of `systemctl list-units --type=service`.
struct ServiceUnit {
  std::string name;         ///< e.g. "ssh.service"
  std::string loadState;    ///< loaded, not-found, masked, ...
  std::string activeState;  ///< active, inactive, failed, activating, ...
  std::string subState;     ///< running, dead, exited, failed, ...
  std::string description;
};

/// Detailed state of one service (from `systemctl show`).
struct ServiceStatus {
  std::string name;
  std::string description;
  std::string loadState;
  std::string activeState;
  std::string subState;
  std::string unitFileState;       ///< enabled, disabled, static, masked, ... (may be empty)
  std::optional<int> mainPid;      ///< Empty when the service has no main process.

  bool isActive() const noexcept { return activeState == "active"; }
};

/// Parses `systemctl list-units --type=service --all --no-legend --plain` output.
/// Lines that are not service rows are skipped.
std::vector<ServiceUnit> parseListUnits(std::string_view text);

/// Parses `systemctl show` output ("Key=Value" lines) into a map.
std::map<std::string, std::string> parseShowOutput(std::string_view text);

/// Validates a service name and returns it with ".service" appended if no unit suffix is
/// present. Accepts letters, digits and ":_.@\-" (1-255 chars, not starting with '-' or '.').
/// Returns nullopt for anything else, which prevents option injection into systemctl.
std::optional<std::string> normalizeServiceName(std::string_view name);

/// True if the system was booted with systemd (the /run/systemd/system directory exists).
bool isSystemdBooted();

/// Reads and controls systemd services through the `systemctl` command.
///
/// SCREW Core never elevates privileges. Query operations work for any user; start/stop/
/// restart need the right privileges, otherwise they fail with systemctl's own message.
/// (Privileged execution is the job of SCREW Root Manager, Phase 3.)
/// On success, control operations publish "service.started" / "service.stopped" /
/// "service.restarted" on the EventBus with data key "unit".
class ServiceManager {
 public:
  using CommandRunner =
      std::function<CommandResult(const std::vector<std::string>& argv, std::chrono::milliseconds timeout)>;

  /// `bus` may be null. `runner` and `systemdProbe` can be replaced for testing.
  explicit ServiceManager(EventBus* bus = nullptr, CommandRunner runner = nullptr,
                          std::function<bool()> systemdProbe = nullptr);

  /// Lists all service units known to systemd (including inactive ones).
  Status listServices(std::vector<ServiceUnit>& out);

  /// Reads the detailed status of one service. Fails if the unit does not exist.
  Status status(const std::string& name, ServiceStatus& out);

  Status start(const std::string& name);
  Status stop(const std::string& name);
  Status restart(const std::string& name);

 private:
  Status control(const char* verb, const char* pastTense, const std::string& name);
  CommandResult run(std::vector<std::string> args, std::chrono::milliseconds timeout);

  EventBus* bus_;
  CommandRunner runner_;
  std::function<bool()> probe_;
};

}  // namespace screw::core
