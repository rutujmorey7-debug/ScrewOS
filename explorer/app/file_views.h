#pragma once

#include <QListView>
#include <QStyledItemDelegate>
#include <QTreeView>
#include <QVariantAnimation>

#include "explorer_theme.h"

namespace screw::explorer_app {

class HoverFader;
class ItemModel;

enum class ViewMode { Details, List, Tiles, Icons };

/// Paints rows and icons in all view modes: rounded hover/selection fills with fades, type icons or thumbnails, drive usage bars, group
/// headers, dimmed cut items.
class FileDelegate : public QStyledItemDelegate {
  Q_OBJECT
 public:
  FileDelegate(QAbstractItemView* view, HoverFader* fader);
  void setTheme(const ExplorerTheme& t) { theme_ = t; }
  void setMode(ViewMode m, int iconPx);
  ViewMode mode() const { return mode_; }
  int iconPx() const { return iconPx_; }
  QSize cellSize() const;
  void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override;
  QSize sizeHint(const QStyleOptionViewItem& opt, const QModelIndex& idx) const override;
  void setEditorData(QWidget* editor, const QModelIndex& idx) const override;
  void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override;
  /// Rows that became selected fade their fill in; call from the selection model's selectionChanged.
  void noteSelection(const QModelIndexList& newlySelected);
  void resetSelectionFade() { fresh_.clear(); }

 private:
  qreal selAlpha(const QModelIndex& idx) const;
  QAbstractItemView* view_;
  HoverFader* fader_;
  ExplorerTheme theme_;
  ViewMode mode_ = ViewMode::Details;
  int iconPx_ = 20;
  QSet<int> fresh_;
  QVariantAnimation selAnim_;
};

/// Details view. Emits zoom steps for Ctrl+wheel.
class FileTree : public QTreeView {
  Q_OBJECT
 public:
  using QTreeView::QTreeView;
 signals:
  void zoomRequested(int steps);
  void backgroundContext(const QPoint& globalPos);
  void emptyClicked();
 protected:
  void wheelEvent(QWheelEvent* e) override;
  void contextMenuEvent(QContextMenuEvent* e) override;
  void mousePressEvent(QMouseEvent* e) override;
};

/// List / Tiles / Icons views.
class FileList : public QListView {
  Q_OBJECT
 public:
  using QListView::QListView;
 signals:
  void zoomRequested(int steps);
  void backgroundContext(const QPoint& globalPos);
  void emptyClicked();
 protected:
  void wheelEvent(QWheelEvent* e) override;
  void contextMenuEvent(QContextMenuEvent* e) override;
  void mousePressEvent(QMouseEvent* e) override;
};

}  // namespace screw::explorer_app
