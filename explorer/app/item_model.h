#pragma once

#include <QAbstractTableModel>
#include <QCache>
#include <QDateTime>
#include <QSet>
#include <QVector>

#include "explorer_state.h"
#include "icon_painter.h"

namespace screw::explorer_app {

enum class ItemKind { Folder, File, Drive, Header, ZipFolder, ZipFile, TrashItem };

enum class Col { Name, Modified, Type, Size, Perms, Owner, Folder, Deleted, Total, Free, Fs };
QString columnTitle(Col c);

enum class Group { None, Name, Type, Size, Modified, Section };  // Section: use Item::group as filled by the loader, in loader order
enum class KindFilter { All, Folders, Documents, Images, Audio, Video, Archives, Code };

/// One row of any location (a file, a folder, a drive, a Recycle Bin item, an entry of a ZIP archive, or a group header).
struct Item {
  ItemKind kind = ItemKind::File;
  QString name;          ///< File name as stored.
  QString path;          ///< Real absolute path; for ZIP entries the path inside the archive; for trash items the stored path.
  QString folder;        ///< Parent folder / original location (search results, recent files, Recycle Bin).
  QString archive;       ///< ZIP entries: the archive file.
  qint64 size = -1;      ///< Bytes, -1 = not applicable (folders).
  QDateTime modified, deleted;
  QString type;          ///< "PNG image", "File folder", ...
  QString mode, owner;
  QString linkTarget;
  bool hidden = false, enterable = false, isLink = false, linkBroken = false, failed = false;
  // drives / network
  qint64 total = -1, free = -1;
  QString fs;
  bool network = false;
  // trash
  QString storedName, originalPath;
  // group header text; for a Header row this is the title and `size` holds the number of items in the group
  QString group;
  icons::FileKind fileKind = icons::FileKind::Generic;
  int emblem = -1;       ///< icons::Glyph shown on a standard folder, or -1
  QString ext;           ///< lower-case extension without dot

  bool isDir() const { return kind == ItemKind::Folder || kind == ItemKind::ZipFolder || (kind == ItemKind::Drive); }
  bool isRealFile() const { return kind == ItemKind::Folder || kind == ItemKind::File; }
};

/// Table model of the current location. Sorting, grouping (with header rows), kind filtering and hidden-file handling happen here;
/// thumbnails are produced on a thread pool and cached, so scrolling never waits for an image decoder.
class ItemModel : public QAbstractTableModel {
  Q_OBJECT
 public:
  explicit ItemModel(QObject* parent = nullptr);
  ~ItemModel() override;

  void setItems(QVector<Item> items, QVector<Col> columns, bool foldersFirst);
  const QVector<Col>& columns() const noexcept { return cols_; }
  int columnOf(Col c) const { return cols_.indexOf(c); }

  void setSort(Col c, Qt::SortOrder o);
  Col sortColumn() const noexcept { return sortCol_; }
  Qt::SortOrder sortOrder() const noexcept { return sortOrder_; }
  void setGroup(Group g);
  Group group() const noexcept { return group_; }
  void setKindFilter(KindFilter f);
  KindFilter kindFilter() const noexcept { return filter_; }
  void setShowHidden(bool on);
  bool showHidden() const noexcept { return showHidden_; }
  void setShowExtensions(bool on);
  bool showExtensions() const noexcept { return showExt_; }
  void setDark(bool dark);
  bool dark() const noexcept { return dark_; }
  void setThumbnails(bool on) { thumbs_on_ = on; }
  /// Group header rows only exist in views that can show them (details / list); icon views just keep the group order.
  void setShowHeaders(bool on);
  bool showHeaders() const noexcept { return headers_; }
  /// Items that were cut (dimmed until pasted or the clipboard changes).
  void setCutPaths(const QSet<QString>& paths);
  bool isCut(const QString& path) const { return cut_.contains(path); }

  const Item& item(int row) const { return rows_[static_cast<std::size_t>(row)]; }
  const Item* itemAt(const QModelIndex& i) const { return i.isValid() && i.row() < rows_.size() ? &rows_[i.row()] : nullptr; }
  bool isHeader(int row) const { return row >= 0 && row < rows_.size() && rows_[row].kind == ItemKind::Header; }
  int itemCount() const noexcept { return itemCount_; }  ///< Without header rows, after filtering.
  int rowOfPath(const QString& path) const { return byPath_.value(path, -1); }
  QString displayName(const Item& it) const;
  /// Real paths of the given rows (headers and non-file rows skipped).
  QStringList realPaths(const QModelIndexList& rows) const;

  /// Icon for the item at `px` logical pixels: a thumbnail for pictures, a folder with a peek for folders holding pictures, otherwise
  /// the type icon. Never blocks: a type icon is returned while the thumbnail loads.
  QPixmap iconFor(const Item& it, int px, qreal dpr) const;

  int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : static_cast<int>(rows_.size()); }
  int columnCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : static_cast<int>(cols_.size()); }
  QVariant data(const QModelIndex& index, int role) const override;
  QVariant headerData(int section, Qt::Orientation o, int role) const override;
  Qt::ItemFlags flags(const QModelIndex& index) const override;
  bool setData(const QModelIndex& index, const QVariant& value, int role) override;
  QStringList mimeTypes() const override;
  QMimeData* mimeData(const QModelIndexList& indexes) const override;
  bool canDropMimeData(const QMimeData*, Qt::DropAction, int, int, const QModelIndex&) const override { return true; }
  bool dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column, const QModelIndex& parent) override;
  Qt::DropActions supportedDragActions() const override { return Qt::CopyAction | Qt::MoveAction; }
  Qt::DropActions supportedDropActions() const override { return Qt::CopyAction | Qt::MoveAction; }

  /// Directory the items of a real-folder location live in (target for drops on the background); empty elsewhere.
  void setDropFolder(const QString& dir) { dropFolder_ = dir; }

  static bool imageThumbnailable(const QString& path, qint64 size);
  static QString groupKey(const Item& it, Group g, const QDateTime& now);

 signals:
  void renameRequested(const QString& path, const QString& newName);  ///< Inline edit finished; the model itself does not change.
  void dropRequested(const QStringList& paths, const QString& destinationFolder, int action);  ///< action: Qt::DropAction
  void thumbnailReady(const QString& path);

 private:
  void rebuild();
  bool passesFilter(const Item& it) const;
  void requestThumb(const QString& path, qint64 mtime, int bucket) const;
  void requestPeek(const QString& dir, qint64 mtime) const;

  QVector<Item> all_, rows_;
  QVector<Col> cols_;
  bool foldersFirst_ = true;
  Col sortCol_ = Col::Name;
  Qt::SortOrder sortOrder_ = Qt::AscendingOrder;
  Group group_ = Group::None;
  KindFilter filter_ = KindFilter::All;
  bool showHidden_ = false, showExt_ = true, dark_ = false, thumbs_on_ = true, headers_ = true;
  QSet<QString> cut_;
  int itemCount_ = 0;
  QHash<QString, int> byPath_;
  QString dropFolder_;
  // thumbnails: raw scaled images by "path|mtime|bucket"; empty image = could not be decoded
  mutable QCache<QString, QImage> thumbCache_;
  mutable QSet<QString> pending_;
  mutable QCache<QString, QImage> peekCache_;
  mutable QSet<QString> noPeek_;
};

}  // namespace screw::explorer_app
