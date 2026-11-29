#pragma once

#include <QWidget>

#include "screw/desktop/window_manager.h"

class QVariantAnimation;

namespace screw::shell {

class ShellContext;

/// The reusable window component: title bar with close/minimize/maximize, drag, edge resizing,
/// double-click to maximize, snap preview, and open/close/minimize/maximize animations. All
/// geometry decisions are made by desktop::WindowManager; the frame only draws and forwards input.
class AppFrame : public QWidget {
  Q_OBJECT
 public:
  AppFrame(ShellContext& context, desktop::WindowId id, QWidget* content, QWidget* parent);
  desktop::WindowId windowId() const noexcept { return id_; }
  QWidget* content() const noexcept { return content_; }

  /// Matches the frame to the model. `animate` uses the animation settings (instant if disabled).
  void syncFromModel(bool animate);
  /// Plays the close animation and then deletes the frame (the model entry is already gone).
  void playCloseAndDelete();
  /// Animates towards `dockTarget` (parent coordinates) and hides.
  void playMinimize(const QPoint& dockTarget);
  void playOpen();
  bool isAnimating() const;

 signals:
  void snapPreview(desktop::Snap zone);  ///< While dragging near an edge; Snap::None clears it.
  void activated(desktop::WindowId id);

 protected:
  void paintEvent(QPaintEvent*) override;
  void mousePressEvent(QMouseEvent*) override;
  void mouseMoveEvent(QMouseEvent*) override;
  void mouseReleaseEvent(QMouseEvent*) override;
  void mouseDoubleClickEvent(QMouseEvent*) override;
  void resizeEvent(QResizeEvent*) override;
  bool eventFilter(QObject*, QEvent*) override;

 private:
  enum class Hit { None, Title, Close, Minimize, Maximize, Resize };
  Hit hitTest(const QPoint& p, unsigned* edges) const;
  QRect buttonRect(int index) const;
  void updateCursor(const QPoint& p);
  void animateGeometry(const QRect& to);
  void applyShape();
  void stopAnimation();

  ShellContext& ctx_;
  desktop::WindowId id_;
  QWidget* content_;
  QVariantAnimation* anim_ = nullptr;
  bool dragging_ = false, resizing_ = false;
  unsigned resizeEdges_ = 0;
  desktop::DragState drag_;
  desktop::Rect resizeStart_;
  QPoint pressGlobal_;
  int hoverButton_ = -1;
  bool closing_ = false;
};

}  // namespace screw::shell
