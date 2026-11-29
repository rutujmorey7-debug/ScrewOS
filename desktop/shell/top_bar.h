#pragma once

#include <QFrame>
#include <QWidget>

#include <functional>
#include <vector>

class QCheckBox;
class QLabel;
class QToolButton;
class QTimer;
class QHBoxLayout;

namespace screw::shell {

class ShellContext;

/// Flyout with the switches that really work (theme mode, motion, graphics level) and read-only
/// status of hardware the OS reports (network, battery, backlight). It never pretends to control
/// Wi-Fi, Bluetooth or brightness: those need privileged helpers that do not exist yet.
class QuickSettings : public QFrame {
  Q_OBJECT
 public:
  explicit QuickSettings(ShellContext& context, QWidget* parent = nullptr);
  void refresh();
  void showBelow(const QPoint& globalPoint);

 private:
  ShellContext& ctx_;
  QLabel* network_;
  QLabel* battery_;
  QLabel* backlight_;
  QWidget* toggles_;
  std::vector<std::pair<QCheckBox*, std::function<bool()>>> sync_;
};

class TopBar : public QWidget {
  Q_OBJECT
 public:
  explicit TopBar(ShellContext& context, QWidget* parent = nullptr);
  /// Rebuilds menus, workspace buttons and the app name from the window model.
  void refreshFromModel();
  void setNotifications(const QStringList& history);
  void setAiActive(bool active);  ///< Shows the AI button as pressed while the panel is open.
  QString appName() const;
  QString clockText() const;
  void refreshIndicators();

 signals:
  void notificationsRequested();
  void aiRequested();

 protected:
  void paintEvent(QPaintEvent*) override;

 private:
  void rebuildWindowMenu();
  void updateClock();

  ShellContext& ctx_;
  QToolButton* logo_;
  QLabel* appName_;
  QToolButton* windowMenu_;
  QHBoxLayout* workspaceRow_;
  QWidget* workspaceHost_;
  QLabel* battery_;
  QLabel* network_;
  QToolButton* ai_;
  QToolButton* bell_;
  QToolButton* controls_;
  QLabel* clock_;
  QTimer* clockTimer_;
  QTimer* statusTimer_;
  QuickSettings* quick_;
};

}  // namespace screw::shell
