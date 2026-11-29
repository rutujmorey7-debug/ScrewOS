#pragma once

#include <QWidget>

#include "screw/desktop/window_manager.h"

class QListWidget;
class QFileSystemWatcher;
class QTimer;

namespace screw::shell {

class ShellContext;

/// The desktop surface: wallpaper (static or gently animated), real icons for the contents of
/// ~/Desktop (drag to arrange, double-click to open), the snap-preview overlay and the right-click
/// menu. Application windows are children of this widget.
class DesktopView : public QWidget {
  Q_OBJECT
 public:
  explicit DesktopView(ShellContext& context, QWidget* parent = nullptr);
  void setSnapPreview(desktop::Snap zone);
  /// Starts/stops the ambient wallpaper animation according to settings and `allowed`.
  void setAmbientAllowed(bool allowed);
  int iconCount() const;
  void reloadIcons();
  QString desktopFolder() const { return folder_; }

 protected:
  void paintEvent(QPaintEvent*) override;
  void contextMenuEvent(QContextMenuEvent*) override;
  void resizeEvent(QResizeEvent*) override;

 private:
  void updateTimer();
  void drawGradient(QPainter& p, const QString& name);

  ShellContext& ctx_;
  QListWidget* icons_;
  QFileSystemWatcher* watcher_;
  QTimer* ambient_;
  QString folder_;
  desktop::Snap preview_ = desktop::Snap::None;
  bool ambientAllowed_ = true;
  double phase_ = 0.0;
  QPixmap image_;
  QString imagePath_;
};

}  // namespace screw::shell
