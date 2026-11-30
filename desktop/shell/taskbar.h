#pragma once

#include <QWidget>

#include <map>

#include "screw/desktop/window_manager.h"

class QFrame;
class QLabel;
class QPushButton;
class QTimer;
class QToolButton;

namespace screw::shell {

class ShellContext;

/// The classic bottom taskbar: Start button, one button per window of the current desktop, and a
/// tray with the clock and the indicators the hardware really provides (network, sound card).
class Taskbar : public QWidget {
  Q_OBJECT
 public:
  explicit Taskbar(ShellContext& context, QWidget* parent = nullptr);

  /// Rebuilds the window buttons from the window model.
  void refresh();
  void setNotificationCount(int count);
  QPoint startAnchor() const;  ///< Global position of the Start button's top-left corner.
  QString clockText() const;
  QString networkText() const;  ///< Empty when no network interface exists (indicator hidden).
  bool soundIndicatorVisible() const;
  int taskButtonCount() const noexcept { return static_cast<int>(buttons_.size()); }
  QPushButton* buttonFor(desktop::WindowId id) const;
  QPushButton* startButton() const noexcept { return start_; }

 signals:
  void startClicked();
  void taskClicked(desktop::WindowId id);
  void taskContextMenu(desktop::WindowId id, const QPoint& globalPos);
  void notificationsClicked();

 protected:
  void paintEvent(QPaintEvent*) override;
  void resizeEvent(QResizeEvent*) override;

 private:
  void updateTray();
  void layoutButtons();

  ShellContext& ctx_;
  QPushButton* start_;
  QWidget* tasks_;
  QFrame* tray_;
  QLabel* net_;
  QLabel* snd_;
  QToolButton* notify_;
  QLabel* clock_;
  QTimer* timer_;
  std::map<desktop::WindowId, QPushButton*> buttons_;
  std::vector<desktop::WindowId> order_;
};

}  // namespace screw::shell
