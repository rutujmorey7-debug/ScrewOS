#pragma once

#include <QTreeWidget>
#include <QVariantAnimation>

#include "explorer_state.h"
#include "explorer_theme.h"

namespace screw::explorer_app {

class HoverFader;

/// Navigation pane: Home, Gallery, Quick access (pinned, reorderable), This PC (standard folders + real drives with usage), Network,
/// Linux Files and Recycle Bin.
class Sidebar : public QTreeWidget {
  Q_OBJECT
 public:
  explicit Sidebar(QWidget* parent = nullptr);
  void setTheme(const ExplorerTheme& t);
  /// Rebuilds the tree from the current pins and mounts (keeps the expanded state and the selection).
  void reload();
  /// Highlights the row for `loc` (with the animated indicator). Locations with no row clear the highlight.
  void setCurrentLocation(const Location& loc);
  QStringList pinnedPathsShown() const;
  /// Row lookup for tests: first row whose text equals `title`, in the tree.
  QTreeWidgetItem* findRow(const QString& title) const;
  void activateRow(QTreeWidgetItem* it) { onClicked(it, false); }
  /// Builds the context menu for a row (exposed so tests can inspect it); the caller owns it.
  QMenu* menuFor(QTreeWidgetItem* it);

 signals:
  void locationRequested(const screw::explorer_app::Location& loc, bool newTab);
  void newWindowRequested(const screw::explorer_app::Location& loc);
  void emptyTrashRequested();
  void propertiesRequested(const QString& path);
  /// Files dropped on a folder row: action is a Qt::DropAction.
  void dropRequested(const QStringList& paths, const QString& destinationFolder, int action);
  void pinsChanged();

 protected:
  void paintEvent(QPaintEvent* e) override;
  void mousePressEvent(QMouseEvent* e) override;
  void mouseReleaseEvent(QMouseEvent* e) override;
  void contextMenuEvent(QContextMenuEvent* e) override;
  void dragEnterEvent(QDragEnterEvent* e) override;
  void dragMoveEvent(QDragMoveEvent* e) override;
  void dropEvent(QDropEvent* e) override;
  void startDrag(Qt::DropActions) override;
  void leaveEvent(QEvent* e) override;
  QSize sizeHint() const override { return {260, 400}; }

 private:
  friend class SidebarDelegate;
  void onClicked(QTreeWidgetItem* it, bool middle);
  QTreeWidgetItem* add(QTreeWidgetItem* parent, const QString& title, int glyph, const QString& kind, const QString& loc, const QString& path = {});
  void moveIndicator(bool animate);
  QTreeWidgetItem* itemForLocation(const Location& loc) const;

  ExplorerTheme theme_;
  HoverFader* fader_;
  QVariantAnimation indicator_;
  qreal indY_ = -100, indH_ = 0, indOpacity_ = 0;
  QTreeWidgetItem* current_ = nullptr;
  QTreeWidgetItem *quick_ = nullptr, *pc_ = nullptr;
  QString dragPath_;
  QPoint pressPos_;
  QTreeWidgetItem* dropTarget_ = nullptr;
};

}  // namespace screw::explorer_app
