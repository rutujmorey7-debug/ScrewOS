#pragma once

#include <QPixmap>
#include <QWidget>

#include "screw/desktop/window_manager.h"

class QFileSystemWatcher;

namespace screw::shell {

class ShellContext;
class IconList;

/// The desktop surface: a static wallpaper (solid colour, subtle gradient or image), real icons for
/// the contents of ~/Desktop (drag to rearrange, they snap to a grid; double-click opens), the
/// snap-preview outline and the right-click menu. Application windows are children of this widget.
class DesktopView : public QWidget {
  Q_OBJECT
 public:
  explicit DesktopView(ShellContext& context, QWidget* parent = nullptr);
  void setSnapPreview(desktop::Snap zone);
  int iconCount() const;
  void reloadIcons();
  /// Lines the icons up on the grid in name order.
  void arrangeIcons();
  QString desktopFolder() const { return folder_; }
  /// Creates "New Folder" / "New Text Document.txt" (unique name) on the desktop; returns the path or empty on failure.
  QString createNew(bool folder);
  IconList* iconList() const noexcept { return icons_; }

 protected:
  void paintEvent(QPaintEvent*) override;
  void contextMenuEvent(QContextMenuEvent*) override;
  void resizeEvent(QResizeEvent*) override;

 private:
  ShellContext& ctx_;
  IconList* icons_;
  QFileSystemWatcher* watcher_;
  QString folder_;
  desktop::Snap preview_ = desktop::Snap::None;
  QPixmap image_;
  QString imagePath_;
  QPixmap scaled_;
  QSize scaledFor_;
};

}  // namespace screw::shell
