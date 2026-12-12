#pragma once

#include <QString>
#include <QStringList>

#include "flyout.h"

class QLineEdit;
class QLabel;

namespace screw::shell {

class AppRegistry;
class ShellContext;

/// What a Run command means. Resolution is separate from the dialog so it can be tested without a window.
struct RunTarget {
  enum Kind { Invalid, App, Folder, File, Program } kind = Invalid;
  QString target;     ///< App id, absolute path, or program path.
  QStringList args;   ///< For Program.
  QString error;      ///< Why it is Invalid (shown in the dialog).
};

/// "settings", "calc", "~/Documents", "/etc/hosts", "firefox --private-window"... Names of built-in apps (and the usual Windows
/// names such as explorer, notepad, taskmgr, cmd) open the SCREW app; folders open in Explorer; other paths and commands are
/// found on PATH and started directly (no shell, so nothing is interpreted beyond the quoting that splits the arguments).
RunTarget resolveRunCommand(const QString& text, const AppRegistry& apps, const QString& home = QString());

/// The Win+R box: a single input with history, OK, Cancel and Browse.
class RunDialog : public Flyout {
  Q_OBJECT
 public:
  RunDialog(ShellContext& ctx, QWidget* shell);
  void openBox(const QRect& anchor, bool below);
  QLineEdit* input() const noexcept { return input_; }
  QStringList history() const;
  /// Resolves and runs the text; returns false (and shows the reason in the box) if it cannot run. Emits the matching signal.
  bool submit(const QString& text);

 signals:
  void openApp(const QString& appId);
  void openPath(const QString& path, bool isDir);
  void startProgram(const QString& program, const QStringList& args);

 private:
  void pushHistory(const QString& text);
  ShellContext& ctx_;
  QLineEdit* input_;
  QLabel* message_;
};

}  // namespace screw::shell
