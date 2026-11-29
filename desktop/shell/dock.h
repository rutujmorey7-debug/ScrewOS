#pragma once

#include <QStringList>
#include <QWidget>

#include <vector>

class QVariantAnimation;

namespace screw::shell {

class ShellContext;

struct DockEntry {
  QString appId;
  QString name;
  QString glyph;
  bool pinned = false;
  bool running = false;
  bool external = false;  ///< An installed ScrewAppFS app that runs as its own process.
};

/// The dock: icon tiles with pointer-driven magnification (screw::motion::layoutDock), running
/// indicators, launch bounce, pin/unpin and drag-to-reorder. Position (bottom/left/right), size,
/// spacing, opacity and magnification come from the theme; animations follow the motion settings.
class Dock : public QWidget {
  Q_OBJECT
 public:
  explicit Dock(ShellContext& context, QWidget* parent = nullptr);
  void setEntries(std::vector<DockEntry> entries);
  const std::vector<DockEntry>& entries() const noexcept { return entries_; }
  /// Centre of an app's tile at rest, in parent coordinates (target of the minimize animation).
  QPoint tileCenter(const QString& appId) const;
  void bounce(const QString& appId);
  /// Size the dock needs for the current theme and entries (the shell positions it).
  QSize preferredSize() const;
  /// Hover state for tests.
  int hoveredIndex() const noexcept { return hover_; }

 signals:
  void launchRequested(const QString& appId, bool newWindow);  ///< Click: focus or open; menu "Open": new window.
  void pinToggled(const QString& appId);
  void pinnedReordered(const QStringList& pinnedOrder);
  void closeWindowsRequested(const QString& appId);

 protected:
  void paintEvent(QPaintEvent*) override;
  void mousePressEvent(QMouseEvent*) override;
  void mouseMoveEvent(QMouseEvent*) override;
  void mouseReleaseEvent(QMouseEvent*) override;
  void leaveEvent(QEvent*) override;
  void enterEvent(QEnterEvent*) override;

 private:
  struct Geometry;
  bool vertical() const;
  double axisPos(const QPointF& p) const;
  QPointF toWidget(double along, double across) const;
  int indexAt(const QPointF& p) const;
  void layoutFor(double pointerAlong, bool hasPointer, std::vector<double>& centers, std::vector<double>& sizes, double& start, double& length) const;
  void setMagnify(double target);

  ShellContext& ctx_;
  std::vector<DockEntry> entries_;
  int hover_ = -1;
  double pointer_ = 0;
  bool hasPointer_ = false;
  double magnify_ = 0.0;
  QVariantAnimation* magnifyAnim_ = nullptr;
  QString bounceId_;
  double bounceT_ = 0.0;
  int pressIndex_ = -1;
  QPointF pressPos_;
  bool reordering_ = false;
  double dragAlong_ = 0;
};

}  // namespace screw::shell
