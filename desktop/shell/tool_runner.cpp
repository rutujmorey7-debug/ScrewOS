#include "tool_runner.h"

#include <QProcess>
#include <QTimer>
#include <memory>

namespace screw::shell {

void runTool(QObject* owner, const QString& program, const QStringList& args, int timeoutMs, std::function<void(const ToolResult&)> done) {
  auto* p = new QProcess(owner);
  auto finished = std::make_shared<bool>(false);
  auto timedOutFlag = std::make_shared<bool>(false);
  auto finish = [p, finished, timedOutFlag, done = std::move(done)](bool started, bool, const QString& failReason) {
    const bool timedOut = *timedOutFlag;
    if (*finished) return;
    *finished = true;
    ToolResult r;
    r.started = started;
    if (started) {
      r.exitCode = p->exitCode();
      r.output = QString::fromLocal8Bit(p->readAllStandardOutput());
      r.error = QString::fromLocal8Bit(p->readAllStandardError()).trimmed();
      r.ok = !timedOut && p->exitStatus() == QProcess::NormalExit && r.exitCode == 0;
      if (timedOut) r.error = "timed out";
    } else {
      r.error = failReason;
    }
    p->deleteLater();
    done(r);
  };
  // If the owner goes away, stop the process and never call back into the dead owner.
  QObject::connect(owner, &QObject::destroyed, p, [p, finished] {
    *finished = true;
    if (p->state() != QProcess::NotRunning) {
      p->kill();
      p->waitForFinished(300);
    }
  });
  QObject::connect(p, &QProcess::finished, p, [finish] { finish(true, false, {}); });
  QObject::connect(p, &QProcess::errorOccurred, p, [p, finish](QProcess::ProcessError e) {
    if (e == QProcess::FailedToStart) finish(false, false, p->errorString());
  });
  QTimer::singleShot(timeoutMs, p, [p, finished, timedOutFlag, finish] {
    if (*finished || p->state() == QProcess::NotRunning) return;
    *timedOutFlag = true;
    p->kill();
    p->waitForFinished(500);
    finish(true, true, {});
  });
  p->start(program, args);
}

}  // namespace screw::shell
