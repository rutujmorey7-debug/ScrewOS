#pragma once

#include <QString>
#include <QWidget>
#include <vector>

#include "screw/desktop/window_manager.h"

namespace screw::shell {

class ShellContext;

/// Alt+Tab: a centred strip with one tile per window of the current virtual desktop (most recently used first, minimized
/// ones last). Tab / Shift+Tab / arrows move the selection, releasing Alt or pressing Enter activates it, Esc cancels.
class AppSwitcher : public QWidget {
  Q_OBJECT
 public:
  explicit AppSwitcher(ShellContext& ctx, QWidget* shell);
  /// Opens with the window after the active one selected (or the last one when `forward` is false). Does nothing with no windows.
  /// If Alt is not held any more (a quick tap) it switches at once.
  void open(bool forward);
  void step(bool forward);       ///< Moves the selection (opens first if closed).
  void commit();                 ///< Activates the selected window and closes.
  void cancel();
  bool active() const noexcept { return isVisible(); }
  desktop::WindowId selected() const;
  int selectedIndex() const noexcept { return index_; }
  QStringList titles() const;
  /// Window order for a desktop: most recent first (top of the stack), then minimized ones. Pure model code, used by tests.
  static std::vector<desktop::WindowId> order(const desktop::WindowManager& wm);

 signals:
  void windowChosen(desktop::WindowId id);

 protected:
  void paintEvent(QPaintEvent*) override;
  void keyPressEvent(QKeyEvent*) override;
  void keyReleaseEvent(QKeyEvent*) override;
  void mousePressEvent(QMouseEvent*) override;
  void focusOutEvent(QFocusEvent*) override;

 private:
  QRect tileRect(int i) const;
  void layoutStrip();
  ShellContext& ctx_;
  std::vector<desktop::WindowId> ids_;
  int index_ = 0;
};

}  // namespace screw::shell
