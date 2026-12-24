#pragma once

#include <QElapsedTimer>
#include <QWidget>
#include <functional>

namespace screw::shell {

/// A rounded, subtly translucent panel drawn as a *child* of the shell window (no extra top-level window, so it behaves the
/// same under every Wayland compositor and costs almost nothing). It closes on Esc and on any click outside it.
/// Used by the Start menu and the taskbar flyouts (network, volume, calendar).
class Flyout : public QWidget {
  Q_OBJECT
 public:
  explicit Flyout(QWidget* shell, bool solid);
  ~Flyout() override;

  /// Shows the panel just above `anchor` (shell coordinates), left- or right-aligned to it, kept inside the shell window.
  void openAbove(const QRect& anchor, bool alignRight);
  /// Opens next to `anchor`: above it (taskbar at the bottom) or below it (taskbar at the top); align 0 = left edges, 1 = right edges,
  /// 2 = centred on the parent window (the Start menu).
  void openNear(const QRect& anchor, int align, bool below);
  void close();
  /// Supplies the open-animation length (ms, 0 = none) from the desktop's Motion setting; set once by the shell.
  static void setMotionProvider(std::function<int(double)> provider);
  /// True for a moment after the panel was closed by an outside click: the opener uses it so clicking its own button
  /// toggles the panel instead of closing and instantly reopening it.
  bool justClosed() const { return sinceClosed_.isValid() && sinceClosed_.elapsed() < 300; }

 signals:
  void closed();

 protected:
  void paintEvent(QPaintEvent*) override;
  bool eventFilter(QObject* watched, QEvent* e) override;

 private:
  bool solid_;
  QElapsedTimer sinceClosed_;
};

}  // namespace screw::shell
