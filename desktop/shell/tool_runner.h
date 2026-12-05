#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>

namespace screw::shell {

struct ToolResult {
  bool started = false;  ///< The program could be launched.
  bool ok = false;       ///< Started, finished in time and exited with code 0.
  int exitCode = -1;
  QString output;  ///< Standard output.
  QString error;   ///< Standard error, or a short reason ("not found", "timed out").
};

/// Runs `program args...` without blocking the UI. `done` is called exactly once (on the owner's thread) unless `owner`
/// is destroyed first, in which case the process is killed and `done` is not called.
void runTool(QObject* owner, const QString& program, const QStringList& args, int timeoutMs, std::function<void(const ToolResult&)> done);

}  // namespace screw::shell
