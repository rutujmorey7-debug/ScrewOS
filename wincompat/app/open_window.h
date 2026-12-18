#pragma once
#include <QWidget>
#include "win_core.h"

class QComboBox;
class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QHBoxLayout;

namespace screw::wincompat::ui {

/// Shown when a Windows file is opened: says what it is and what each possible action would do. Nothing runs until the user chooses
/// a prefix, presses the action button and confirms.
class OpenWindow : public QWidget {
  Q_OBJECT
 public:
  explicit OpenWindow(const QString& file, QWidget* parent = nullptr);
 protected:
  void closeEvent(QCloseEvent* e) override;

 private:
  void refreshPrefixes(const QString& select = {});
  void act(const QString& label, const QStringList& wineArgs, const QString& what);
  void report(bool ok, const QString& text);
  void ensurePrefix(std::function<void(const QString&)> then);
  PrefixStore store_;
  Runtime rt_;
  WinFileInfo info_;
  QComboBox* prefixes_ = nullptr;
  QLabel* result_ = nullptr;
  QPlainTextEdit* log_ = nullptr;
  QProgressBar* bar_ = nullptr;
  QHBoxLayout* buttons_ = nullptr;
  QList<QPushButton*> actions_;
  bool running_ = false;
};

}  // namespace screw::wincompat::ui
