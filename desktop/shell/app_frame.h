#pragma once

#include <QPointer>
#include <QPropertyAnimation>
#include <QWidget>

#include "screw/desktop/window_manager.h"

namespace screw::shell {

class ShellContext;

/// The application window frame, drawn in the SCREW OS Windows 11-inspired application style: rounded corners, thin border,
/// soft shadow, title bar with app tile + caption buttons, drag, edge resizing, double-click on the title bar to maximize,
/// snap preview. All geometry decisions are made by desktop::WindowManager; the frame only draws and forwards input.
/// It also applies the shared application style (ui/fluent.h) to the app's content.
class AppFrame : public QWidget {
  Q_OBJECT
 public:
  static constexpr int kBorder = 1;    ///< Border width of a normal window.
  static constexpr int kTitleH = 32;   ///< Title bar height.
  /// Extra size the frame adds around its content (normal window).
  static constexpr int kExtraW = 2 * kBorder;
  static constexpr int kExtraH = 2 * kBorder + kTitleH;

  AppFrame(ShellContext& context, desktop::WindowId id, QWidget* content, QWidget* parent);
  desktop::WindowId windowId() const noexcept { return id_; }
  QWidget* content() const noexcept { return content_; }

  /// Matches the frame (position, size, visibility) to the window model.
  /// `animate`: slide the frame to its new geometry (maximize/restore/snap) and fade it out when minimized.
  void syncFromModel(bool animate = false);
  void closeAndDelete();

 signals:
  void snapPreview(desktop::Snap zone);  ///< While dragging near an edge; Snap::None clears it.
  void activated(desktop::WindowId id);
  void closeRequested(desktop::WindowId id);  ///< The close button was pressed (the shell may ask the app first).

 protected:
  void paintEvent(QPaintEvent*) override;
  void mousePressEvent(QMouseEvent*) override;
  void mouseMoveEvent(QMouseEvent*) override;
  void mouseReleaseEvent(QMouseEvent*) override;
  void mouseDoubleClickEvent(QMouseEvent*) override;
  void resizeEvent(QResizeEvent*) override;
  void leaveEvent(QEvent*) override;
  bool eventFilter(QObject*, QEvent*) override;

 private:
  QPointer<QPropertyAnimation> geomAnim_;
  enum class Hit { None, Title, Close, Minimize, Maximize, Resize };
  Hit hitTest(const QPoint& p, unsigned* edges) const;
  int border() const;
  bool hasChrome() const;
  QRect titleRect() const;
  QRect buttonRect(Hit which) const;
  void layoutContent();
  bool rounded() const;
  void updateCursor(const QPoint& p);

  ShellContext& ctx_;
  desktop::WindowId id_;
  QWidget* content_;
  bool dragging_ = false, resizing_ = false;
  unsigned resizeEdges_ = 0;
  desktop::DragState drag_;
  desktop::Rect resizeStart_;
  QPoint pressGlobal_;
  Hit pressedButton_ = Hit::None;
  Hit hoverButton_ = Hit::None;
};

}  // namespace screw::shell
