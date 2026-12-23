#pragma once

#include <QElapsedTimer>
#include <QStringList>
#include <vector>
#include <QWidget>

#include <map>

#include "screw/desktop/window_manager.h"

class QLabel;
class QMenu;
class QTimer;

namespace screw::shell {

class AiControlBar;
class AiCursor;
class AppFrame;
class AppSwitcher;
class RunDialog;
class DesktopControl;
class ShellDesktopHost;
class DesktopView;
class ShellContext;
class StartMenu;
class NotificationModel;
class NotificationCenter;
class Taskbar;
class TaskView;

enum class PowerAction { ExitDesktop, Restart, ShutDown, Suspend, Lock, LogOut };

/// The desktop shell: wallpaper with icons, the taskbar and the application windows. It connects the
/// pure window model (desktop::WindowManager) to AppFrame widgets, keeps the taskbar in sync, builds
/// the Start menu, and launches built-in apps in frames and installed ScrewAppFS apps as processes.
class ShellWindow : public QWidget {
  Q_OBJECT
 public:
  explicit ShellWindow(ShellContext& context, QWidget* parent = nullptr);

  /// Fades the desktop in from black (the login-to-desktop transition). No-op when animations are off. Call once after show().
  void playStartupFade();

  /// Opens a built-in app in a new frame (or focuses it if it is single-instance and already open).
  /// Installed ScrewAppFS apps are started as separate processes and return kNoWindow.
  desktop::WindowId openApp(const QString& appId, const QString& argument = {});

  /// Closes a window, first asking the app (ClosableApp) whether it has unsaved work. Returns false if the app refused.
  bool closeWindow(desktop::WindowId id);
  void relayout();
  AppFrame* frameFor(desktop::WindowId id) const;
  DesktopView* desktopView() const noexcept { return desktop_; }
  Taskbar* taskbar() const noexcept { return taskbar_; }
  DesktopControl* aiControl() const noexcept { return aiControl_; }
  AiCursor* aiCursor() const noexcept { return aiCursor_; }
  AiControlBar* aiControlBar() const noexcept { return aiBar_; }
  int visibleFrameCount() const;
  QStringList notificationHistory() const;
  void showNotification(const QString& title, const QString& body, const QString& app = "SCREW OS");
  NotificationModel* notifications() const noexcept { return notifications_; }
  NotificationCenter* notificationCenter() const noexcept { return center_; }
  void showNotificationCenter();
  void runCommand(const QString& commandId);  ///< Fixed commands from search (shutdown, dark mode, ...).
  void openPath(const QString& path, bool isDir);
  void showTaskView();
  void toggleTaskView();
  TaskView* taskView() const noexcept { return taskView_; }
  bool taskbarShown() const noexcept { return barShown_; }
  void pollAutoHide();  ///< Called by a timer; public so tests can drive it.
  void applyChromeTheme();
  void showDesktop();  ///< Minimizes every window; calling it again restores them.
  bool taskbarLocked() const;

  void showStartMenu();
  void showRunDialog();
  void showQuickMenu();  ///< Win+X menu above the Start button.
  AppSwitcher* appSwitcher() const noexcept { return switcher_; }
  RunDialog* runDialog() const noexcept { return run_; }
  void snapActiveWindow(int arrow);  ///< 0 left, 1 right, 2 up, 3 down (ShortcutManager::Arrow).
  StartMenu* startMenu() const noexcept { return startMenu_; }
  /// Command line for a power action ("systemctl reboot" / "poweroff"); empty for ExitDesktop.
  static QStringList powerCommand(PowerAction action);
  /// Asks for confirmation, then performs the action. With SCREW_POWER_DRY_RUN=1 nothing is executed.
  void requestPower(PowerAction action);

 protected:
  void resizeEvent(QResizeEvent*) override;

 private:
  void onWindowEvent(const desktop::WindowEvent& e);
  void launchExternal(const QString& appId);
  void reapExternal();
  void installShortcuts();
  void showTaskMenu(desktop::WindowId id, const QPoint& globalPos);
  void showNotificationsMenu();
  void showAppMenu(const QString& appId, const QPoint& globalPos);

  ShellContext& ctx_;
  ShellDesktopHost* aiHost_ = nullptr;
  DesktopControl* aiControl_ = nullptr;
  AiCursor* aiCursor_ = nullptr;
  AiControlBar* aiBar_ = nullptr;
  DesktopView* desktop_;
  Taskbar* taskbar_;
  StartMenu* startMenu_ = nullptr;
  QLabel* toast_;
  QTimer* toastTimer_;
  QTimer* reapTimer_;
  std::map<desktop::WindowId, AppFrame*> frames_;
  QWidget* pendingContent_ = nullptr;
  std::map<QString, int> external_;  // app id -> pid of a process we started
  NotificationModel* notifications_ = nullptr;
  NotificationCenter* center_ = nullptr;
  std::vector<desktop::WindowId> hiddenByShowDesktop_;
  void showBarMenu(const QPoint& globalPos);
  QRect barRect(bool shown) const;
  TaskView* taskView_ = nullptr;
  AppSwitcher* switcher_ = nullptr;
  RunDialog* run_ = nullptr;
  QTimer* autoHideTimer_ = nullptr;
  QElapsedTimer shownTimer_;
  bool barShown_ = true;
  int cascade_ = 0;
};

}  // namespace screw::shell
