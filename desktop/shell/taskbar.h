#pragma once

#include <QElapsedTimer>
#include <QString>
#include <QWidget>

#include <map>
#include <vector>

#include "screw/desktop/window_manager.h"
#include "system_controls.h"

class QAbstractButton;
class QTimer;
class QVBoxLayout;

namespace screw::shell {

class AppButton;
class Flyout;
class ShellContext;
class TrayButton;
class VolumeControl;
class SystemControls;
class ClipboardHistory;

/// The bottom taskbar (Windows 11 inspired): Start button on the left, pinned and running applications as icon buttons
/// (one per application; several windows of an app share a button), and on the right Wi-Fi/network, volume, battery,
/// notifications and the clock. Network, volume and clock open small flyouts. Only indicators the hardware really provides
/// are shown (no battery on a desktop PC, no volume button without a sound card).
class Taskbar : public QWidget {
  Q_OBJECT
 public:
  enum class Position { Bottom, Top };
  explicit Taskbar(ShellContext& context, QWidget* parent = nullptr);
  ~Taskbar() override;

  /// Rebuilds the buttons from the window model and the pinned list.
  void refresh();
  void setNotificationCount(int count);
  void setStartActive(bool active);
  QPoint startAnchor() const;  ///< Global position of the Start button's top-left corner.
  QRect startRect() const;     ///< Start button rectangle in taskbar coordinates.
  QString clockText() const;
  QString networkText() const;  ///< Empty when no network interface exists (indicator hidden).
  bool soundIndicatorVisible() const;
  bool batteryIndicatorVisible() const;
  QStringList pinnedAppIds() const;
  /// Win+1..9: starts or switches to the n-th (0-based) taskbar app. False if there is no such button.
  bool activateAppAt(int index);
  QStringList runningAppIds() const;
  /// One button per application shown (pinned or running).
  int taskButtonCount() const noexcept { return static_cast<int>(apps_.size()); }
  /// Number of windows that are represented by those buttons.
  int windowCount() const noexcept { return windowCount_; }
  QAbstractButton* buttonFor(desktop::WindowId id) const;  ///< The button of the app that owns this window.
  QAbstractButton* buttonForApp(const QString& appId) const;
  QAbstractButton* startButton() const noexcept;
  VolumeControl* volume() const noexcept { return volume_; }
  SystemControls* controls() const noexcept { return controls_; }
  ClipboardHistory* clipboardHistory() const noexcept { return clipboard_; }
  /// Opens a flyout from code (used by tests and shortcuts): "network", "volume" or "calendar".
  void openFlyout(const QString& which);
  Flyout* activeFlyout() const noexcept { return flyout_; }
  void closeFlyout();
  void reload();                 ///< "Restart taskbar": closes flyouts and re-reads windows, tray state and settings.
  void setLocked(bool locked);   ///< Locked: no pin changes from the taskbar.
  bool locked() const noexcept { return locked_; }
  QRect notifyAnchor() const;    ///< Bell button rectangle in taskbar coordinates.
  Position position() const noexcept { return position_; }
  bool atTop() const noexcept { return position_ == Position::Top; }
  int thickness() const noexcept { return thickness_; }  ///< Bar height in pixels (taskbar.height).
  bool autoHide() const;                                  ///< taskbar.autohide
  /// Re-reads every taskbar.* setting (height, icon size, position, alignment, search style, transparency, item visibility).
  void applyMetrics();
  QAbstractButton* taskViewButton() const noexcept;
  QAbstractButton* showDesktopButton() const noexcept;
  QAbstractButton* searchButton() const noexcept;
  bool searchIsBox() const;
  QAbstractButton* keyboardButton() const noexcept;
  QAbstractButton* bluetoothButton() const noexcept;
  QString keyboardText() const;

 signals:
  void startClicked();
  void taskViewClicked();
  void showDesktopClicked();
  void searchClicked();
  void taskClicked(desktop::WindowId id);      ///< Toggle/focus a window (single-window apps, or the next window of a group).
  void launchRequested(const QString& appId);  ///< A pinned app that is not running was clicked.
  void appContextMenu(const QString& appId, const QPoint& globalPos);
  void notificationsClicked();
  void barContextMenu(const QPoint& globalPos);
  void closeRequested(const QString& appId);  ///< Middle-click on an app button.

 protected:
  void paintEvent(QPaintEvent*) override;
  void resizeEvent(QResizeEvent*) override;
  void contextMenuEvent(QContextMenuEvent*) override;

 private:
  void updateTray();
  bool showItem(const char* name) const;
  void layoutItems();
  void appClicked(const QString& appId);
  void openFlyoutImpl(const QString& which, TrayButton* anchor);
  void buildQuickPanel(Flyout* f, QVBoxLayout* col);
  void buildClipboardPanel(Flyout* f, QVBoxLayout* col);
  void toggleFlyout(const QString& which, TrayButton* anchor);

  struct AppItem {
    QString appId;
    bool pinned = false;
    std::vector<desktop::WindowId> windows;
    AppButton* button = nullptr;
  };

  ShellContext& ctx_;
  AppButton* start_;
  TrayButton* net_;
  TrayButton* snd_;
  TrayButton* bat_;
  TrayButton* notify_;
  TrayButton* clip_;
  AppButton* search_;
  AppButton* taskview_;
  AppButton* desk_;
  TrayButton* kbd_;
  TrayButton* bt_;
  Position position_ = Position::Bottom;
  int thickness_ = 46;
  int itemW_ = 44, itemH_ = 40, tile_ = 26;
  int cfgInt(const char* key, int def, int lo, int hi) const;
  ClipboardHistory* clipboard_;
  TrayButton* clock_;
  QTimer* timer_;
  VolumeControl* volume_;
  SystemControls* controls_;
  BrightnessControl brightness_;
  Flyout* flyout_ = nullptr;
  QString flyoutKind_;
  QString closedKind_;
  QElapsedTimer closedTimer_;
  std::vector<AppItem> apps_;
  int windowCount_ = 0;
  QString clockText_;
  bool locked_ = false;
};

}  // namespace screw::shell
