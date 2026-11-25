#pragma once

#include <chrono>
#include <string>
#include <string_view>
#include <vector>

namespace screw::core {

/// Outcome of runCommand().
struct CommandResult {
  bool started = false;      ///< False if the program could not be launched (see startError).
  bool timedOut = false;     ///< The command was killed (SIGKILL) after exceeding the timeout.
  int exitCode = -1;         ///< Exit status; -N if terminated by signal N; -1 if not started.
  std::string stdoutText;
  std::string stderrText;
  bool outputTruncated = false;  ///< Output exceeded 1 MiB per stream and was cut.
  std::string startError;

  bool succeeded() const noexcept { return started && !timedOut && exitCode == 0; }
};

/// Runs a program and captures its output.
///
/// No shell is involved: `argv[0]` is looked up in PATH and every other element is passed
/// verbatim as one argument, so arguments can never be interpreted as shell syntax.
/// stdin is /dev/null, or the bytes of `input` when it is non-empty (delivered through a socket
/// pair, then end-of-file; a child that exits without reading it does not raise SIGPIPE here).
/// The child runs with LC_ALL=C so parsed output is locale-independent.
/// On timeout only the direct child is killed.
CommandResult runCommand(const std::vector<std::string>& argv,
                         std::chrono::milliseconds timeout = std::chrono::seconds(10),
                         std::string_view input = {});

}  // namespace screw::core
