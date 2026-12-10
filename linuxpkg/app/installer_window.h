#pragma once
#include <QWidget>
#include <functional>
#include "pkg_core.h"

class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QHBoxLayout;
class QFormLayout;
class QProcess;
namespace screw::settings { class AdminClient; }

namespace screw::linuxpkg {

/// Shows what a downloaded Linux package is, what installing it would do, and offers only the steps that can actually work.
/// Nothing runs until the user presses a button and confirms.
class InstallerWindow : public QWidget {
  Q_OBJECT
 public:
  explicit InstallerWindow(const QString& file, bool launcherMode, QWidget* parent = nullptr);
  const Inspection& inspection() const { return info_; }
  /// Replaceable so tests can answer confirmations without a person; the real one is a modal dialog.
  std::function<bool(const QString& title, const QString& text)> confirm;

 private:
  void build();
  void addAction(const QString& text, bool accent, std::function<void()> fn);
  void setBusy(bool busy);
  void report(bool ok, const QString& message);
  void runProcess(const QString& program, const QStringList& args, const QString& doneMessage);
  QString warningText() const;
  bool ask(const QString& title, const QString& extra);

  Inspection info_;
  bool launcherMode_;
  QLabel* result_ = nullptr;
  QPlainTextEdit* log_ = nullptr;
  QProgressBar* bar_ = nullptr;
  QHBoxLayout* buttons_ = nullptr;
  QList<QPushButton*> actionButtons_;
  settings::AdminClient* admin_ = nullptr;
  QProcess* proc_ = nullptr;
};

}  // namespace screw::linuxpkg
