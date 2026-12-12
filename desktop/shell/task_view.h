#pragma once

#include <QPixmap>
#include <QStringList>
#include <QWidget>

#include <functional>

#include "screw/desktop/window_manager.h"

class QHBoxLayout;
class QGridLayout;
class QLineEdit;

namespace screw::shell {

class ShellContext;

/// Task View: every window of the current virtual desktop as a card, plus the list of desktops with create, rename, switch and close.
/// It is a full-screen overlay inside the shell and drives the shell's own window model (desktop::WindowManager workspaces).
class TaskView : public QWidget {
  Q_OBJECT
 public:
  explicit TaskView(ShellContext& ctx, QWidget* parent);
  void open();
  void close();
  void refresh();                       ///< Rebuilds from the window model (cheap; called on window events while visible).
  /// Supplies a picture of a window; without it the cards show only the application tile.
  std::function<QPixmap(desktop::WindowId)> thumbnail;

  QString desktopName(int index) const;  ///< The user's name for the desktop, or "Desktop N".
  bool renameDesktop(int index, const QString& name);  ///< Empty name resets to the default. Saved in the settings file.
  QStringList cardTitles() const;       ///< Window cards currently shown (for tests).
  int desktopCardCount() const;
  QWidget* windowCard(int i) const;
  QWidget* desktopCard(int i) const;
  QWidget* newDesktopButton() const noexcept { return newDesktop_; }

 signals:
  void closeWindowRequested(desktop::WindowId id);
  void closed();

 protected:
  void paintEvent(QPaintEvent*) override;
  void keyPressEvent(QKeyEvent*) override;
  void mousePressEvent(QMouseEvent*) override;

 private:
  void beginRename(int index);
  ShellContext& ctx_;
  QHBoxLayout* desktops_;
  QGridLayout* grid_;
  QWidget* newDesktop_ = nullptr;
  QWidget* gridHost_ = nullptr;
  QLineEdit* editor_ = nullptr;
};

}  // namespace screw::shell
