#pragma once

#include <QPointer>
#include <QStringList>
#include <QWidget>

#include <map>
#include <set>

#include "screw/desktop/window_manager.h"

class QLabel;
class QPropertyAnimation;
class QTimer;

namespace screw::shell {

class AiPanel;
class AiService;
class AppFrame;
class DesktopView;
class Dock;
class ShellContext;
class TopBar;

/// The desktop shell: wallpaper, top bar, dock and the application windows. It connects the pure
/// window model (desktop::WindowManager) to AppFrame widgets, keeps the dock and top bar in sync,
/// launches built-in apps in frames and installed ScrewAppFS apps as their own processes.
class ShellWindow : public QWidget {
  Q_OBJECT
 public:
  explicit ShellWindow(ShellContext& context, QWidget* parent = nullptr);

  /// Opens a built-in app in a new frame (or focuses it if it is single-instance and already open).
  /// Installed ScrewAppFS apps are started as separate processes and return kNoWindow.
  desktop::WindowId openApp(const QString& appId, const QString& argument = {});

  void relayout();
  AppFrame* frameFor(desktop::WindowId id) const;
  DesktopView* desktopView() const noexcept { return desktop_; }
  Dock* dock() const noexcept { return dock_; }
  TopBar* topBar() const noexcept { return top_; }
  int visibleFrameCount() const;
  AiPanel* aiPanel() const noexcept { return aiPanel_; }
  AiService* aiService() const noexcept { return aiService_; }
  bool aiOpen() const noexcept { return aiOpen_; }
  /// Opens or closes the AI side panel (animated; the work area shrinks while it is open).
  void setAiOpen(bool open);
  QStringList notificationHistory() const { return history_; }
  void showNotification(const QString& title, const QString& body);

 protected:
  void resizeEvent(QResizeEvent*) override;

 private:
  void onWindowEvent(const desktop::WindowEvent& e);
  void rebuildDock();
  void launchFromDock(const QString& appId, bool newWindow);
  bool launchExternal(const QString& appId);
  void reapExternal();
  void installShortcuts();
  void updateAmbient();
  QStringList effectivePinned() const;

  ShellContext& ctx_;
  DesktopView* desktop_;
  TopBar* top_;
  Dock* dock_;
  QLabel* toast_;
  QTimer* toastTimer_;
  QTimer* reapTimer_;
  std::map<desktop::WindowId, AppFrame*> frames_;
  QWidget* pendingContent_ = nullptr;
  std::map<QString, int> external_;  // app id -> pid of a process we started
  QStringList history_;
  int cascade_ = 0;
  AiService* aiService_ = nullptr;
  AiPanel* aiPanel_ = nullptr;
  QPointer<QPropertyAnimation> aiAnim_;
  bool aiOpen_ = false;
};

}  // namespace screw::shell
