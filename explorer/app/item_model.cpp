#include "item_model.h"

#include <QCollator>
#include <QDir>
#include <QMap>
#include <QFileInfo>
#include <QImageReader>
#include <QMimeData>
#include <QPixmapCache>
#include <QPointer>
#include <QThreadPool>
#include <QUrl>

#include <algorithm>

#include "screw/explorer/directory_listing.h"

namespace screw::explorer_app {

QString columnTitle(Col c) {
  switch (c) {
    case Col::Name: return "Name";
    case Col::Modified: return "Date modified";
    case Col::Type: return "Type";
    case Col::Size: return "Size";
    case Col::Perms: return "Permissions";
    case Col::Owner: return "Owner";
    case Col::Folder: return "Folder";
    case Col::Deleted: return "Date deleted";
    case Col::Total: return "Total size";
    case Col::Free: return "Free space";
    case Col::Fs: return "File system";
  }
  return {};
}

namespace {
QThreadPool& pool() {
  static QThreadPool* p = [] {
    auto* t = new QThreadPool;
    t->setMaxThreadCount(2);  // thumbnails must never starve the UI on a small machine
    return t;
  }();
  return *p;
}
QStringList supportedExt() {
  static const QStringList l = [] {
    QStringList r;
    for (const QByteArray& f : QImageReader::supportedImageFormats()) r << QString::fromLatin1(f).toLower();
    return r;
  }();
  return l;
}
QImage loadScaled(const QString& path, int px) {
  QImageReader r(path);
  r.setAutoTransform(true);
  r.setAllocationLimit(128);  // MiB: a decompression bomb must not take the machine down
  const QSize s = r.size();
  if (s.isValid() && (s.width() > px || s.height() > px)) r.setScaledSize(s.scaled(px, px, Qt::KeepAspectRatio));
  return r.read();
}
int bucketFor(int px) { return px <= 64 ? 64 : (px <= 128 ? 128 : 256); }
}  // namespace

ItemModel::ItemModel(QObject* parent) : QAbstractTableModel(parent), thumbCache_(48 * 1024), peekCache_(8 * 1024) {}
ItemModel::~ItemModel() = default;

bool ItemModel::imageThumbnailable(const QString& path, qint64 size) {
  if (size > 48 * 1024 * 1024) return false;
  return supportedExt().contains(QFileInfo(path).suffix().toLower());
}

void ItemModel::setItems(QVector<Item> items, QVector<Col> columns, bool foldersFirst) {
  beginResetModel();
  all_ = std::move(items);
  cols_ = std::move(columns);
  foldersFirst_ = foldersFirst;
  rows_.clear();
  endResetModel();
  rebuild();
}

void ItemModel::setSort(Col c, Qt::SortOrder o) { sortCol_ = c; sortOrder_ = o; rebuild(); }
void ItemModel::setGroup(Group g) { group_ = g; rebuild(); }
void ItemModel::setKindFilter(KindFilter f) { filter_ = f; rebuild(); }
void ItemModel::setShowHidden(bool on) { showHidden_ = on; rebuild(); }
void ItemModel::setShowExtensions(bool on) { showExt_ = on; rebuild(); }
void ItemModel::setShowHeaders(bool on) {
  if (headers_ == on) return;
  headers_ = on;
  if (group_ != Group::None) rebuild();
}

void ItemModel::setCutPaths(const QSet<QString>& paths) {
  cut_ = paths;
  if (!rows_.isEmpty()) emit dataChanged(index(0, 0), index(static_cast<int>(rows_.size()) - 1, static_cast<int>(cols_.size()) - 1));
}

bool ItemModel::setData(const QModelIndex& index, const QVariant& value, int role) {
  if (role != Qt::EditRole || !index.isValid() || index.row() >= rows_.size()) return false;
  const Item& it = rows_[index.row()];
  if (!it.isRealFile()) return false;
  const QString name = value.toString();
  if (name != it.name) emit renameRequested(it.path, name);
  return false;  // the window renames on disk and reloads; the model never shows an unconfirmed name
}

void ItemModel::setDark(bool d) {
  if (dark_ == d) return;
  dark_ = d;
  if (!rows_.isEmpty()) emit dataChanged(index(0, 0), index(static_cast<int>(rows_.size()) - 1, 0));
}

QString ItemModel::displayName(const Item& it) const {
  if (showExt_ || it.isDir() || it.ext.isEmpty() || it.kind == ItemKind::Header) return it.name;
  return it.name.left(it.name.size() - it.ext.size() - 1);
}

bool ItemModel::passesFilter(const Item& it) const {
  if (it.kind == ItemKind::Header) return true;
  if (it.hidden && !showHidden_) return false;
  if (filter_ == KindFilter::All) return true;
  if (it.kind == ItemKind::Drive) return true;
  if (filter_ == KindFilter::Folders) return it.enterable || it.isDir();
  if (it.enterable || it.isDir()) return true;  // folders stay visible so the user can keep navigating
  using FK = icons::FileKind;
  switch (filter_) {
    case KindFilter::Documents: return it.fileKind == FK::Text || it.fileKind == FK::Pdf || it.fileKind == FK::Document || it.fileKind == FK::Sheet || it.fileKind == FK::Slides;
    case KindFilter::Images: return it.fileKind == FK::Image;
    case KindFilter::Audio: return it.fileKind == FK::Audio;
    case KindFilter::Video: return it.fileKind == FK::Video;
    case KindFilter::Archives: return it.fileKind == FK::Archive;
    case KindFilter::Code: return it.fileKind == FK::Code;
    default: return true;
  }
}

QString ItemModel::groupKey(const Item& it, Group g, const QDateTime& now) {
  switch (g) {
    case Group::None: return {};
    case Group::Section: return it.group;
    case Group::Name: {
      const QString n = it.name.trimmed();
      if (n.isEmpty()) return "#";
      const QChar c = n.at(0).toUpper();
      return c.isLetter() ? QString(c) : (c.isDigit() ? QString("0 - 9") : QString("&"));
    }
    case Group::Type: return it.enterable || it.isDir() ? QString("File folder") : (it.type.isEmpty() ? QString("File") : it.type);
    case Group::Size: {
      if (it.enterable || it.isDir() || it.size < 0) return "Unspecified";
      if (it.size == 0) return "Empty (0 KB)";
      if (it.size <= 16 * 1024) return "Tiny (0 - 16 KB)";
      if (it.size <= 1024 * 1024) return "Small (16 KB - 1 MB)";
      if (it.size <= 128LL * 1024 * 1024) return "Medium (1 - 128 MB)";
      if (it.size <= 1024LL * 1024 * 1024) return "Large (128 MB - 1 GB)";
      return "Huge (over 1 GB)";
    }
    case Group::Modified: {
      if (!it.modified.isValid()) return "Unspecified";
      const qint64 days = it.modified.date().daysTo(now.date());
      if (days <= 0) return "Today";
      if (days == 1) return "Yesterday";
      if (days < 7 && it.modified.date().dayOfWeek() <= now.date().dayOfWeek()) return "Earlier this week";
      if (days < 14) return "Last week";
      if (it.modified.date().year() == now.date().year() && it.modified.date().month() == now.date().month()) return "Earlier this month";
      const QDate prevMonth = now.date().addMonths(-1);
      if (it.modified.date().year() == prevMonth.year() && it.modified.date().month() == prevMonth.month()) return "Last month";
      if (it.modified.date().year() == now.date().year()) return "Earlier this year";
      return "A long time ago";
    }
  }
  return {};
}

namespace {
int groupRank(const QString& k, Group g) {
  if (g == Group::Size) {
    static const QStringList order = {"Unspecified", "Empty (0 KB)", "Tiny (0 - 16 KB)", "Small (16 KB - 1 MB)", "Medium (1 - 128 MB)", "Large (128 MB - 1 GB)", "Huge (over 1 GB)"};
    return static_cast<int>(order.indexOf(k));
  }
  if (g == Group::Modified) {
    static const QStringList order = {"Today", "Yesterday", "Earlier this week", "Last week", "Earlier this month", "Last month", "Earlier this year", "A long time ago", "Unspecified"};
    return static_cast<int>(order.indexOf(k));
  }
  return 0;
}
}  // namespace

void ItemModel::rebuild() {
  QCollator coll;
  coll.setNumericMode(true);
  coll.setCaseSensitivity(Qt::CaseInsensitive);
  QVector<Item> list;
  for (const Item& it : all_)
    if (passesFilter(it)) list.append(it);
  const Col sc = sortCol_;
  const bool asc = sortOrder_ == Qt::AscendingOrder;
  auto less = [&](const Item& a, const Item& b) {
    if (foldersFirst_ && (a.enterable || a.isDir()) != (b.enterable || b.isDir())) return a.enterable || a.isDir();
    int c = 0;
    switch (sc) {
      case Col::Modified: c = a.modified < b.modified ? -1 : (a.modified > b.modified ? 1 : 0); break;
      case Col::Deleted: c = a.deleted < b.deleted ? -1 : (a.deleted > b.deleted ? 1 : 0); break;
      case Col::Size: c = a.size < b.size ? -1 : (a.size > b.size ? 1 : 0); break;
      case Col::Total: c = a.total < b.total ? -1 : (a.total > b.total ? 1 : 0); break;
      case Col::Free: c = a.free < b.free ? -1 : (a.free > b.free ? 1 : 0); break;
      case Col::Type: c = coll.compare(a.type, b.type); break;
      case Col::Perms: c = coll.compare(a.mode, b.mode); break;
      case Col::Owner: c = coll.compare(a.owner, b.owner); break;
      case Col::Folder: c = coll.compare(a.folder, b.folder); break;
      case Col::Fs: c = coll.compare(a.fs, b.fs); break;
      case Col::Name: break;
    }
    if (c == 0) c = coll.compare(a.name, b.name);
    const bool dirKeep = foldersFirst_ && (a.enterable || a.isDir()) && (b.enterable || b.isDir()) && sc == Col::Size;
    if (dirKeep) c = coll.compare(a.name, b.name), (void)0;
    return asc ? c < 0 : c > 0;
  };
  std::stable_sort(list.begin(), list.end(), less);
  QVector<Item> out;
  const QDateTime now = QDateTime::currentDateTime();
  itemCount_ = static_cast<int>(list.size());
  if (group_ == Group::None) {
    out = list;
  } else {
    QMap<QString, QVector<Item>> groups;
    for (const Item& it : list) groups[groupKey(it, group_, now)].append(it);
    QStringList keys = groups.keys();
    QStringList sectionOrder;  // Section: loader order
    for (const Item& it : all_)
      if (!sectionOrder.contains(it.group)) sectionOrder << it.group;
    std::stable_sort(keys.begin(), keys.end(), [&](const QString& a, const QString& b) {
      if (group_ == Group::Section) return sectionOrder.indexOf(a) < sectionOrder.indexOf(b);
      if (group_ == Group::Size || group_ == Group::Modified) {
        const int ra = groupRank(a, group_), rb = groupRank(b, group_);
        if (group_ == Group::Modified) return asc ? ra < rb : ra > rb;  // newest group first when ascending by "date"
        return asc ? ra < rb : ra > rb;
      }
      const int c = coll.compare(a, b);
      return asc ? c < 0 : c > 0;
    });
    for (const QString& k : keys) {
      Item h;
      h.kind = ItemKind::Header;
      h.name = k;
      h.group = k;
      h.size = groups[k].size();
      if (headers_) out.append(h);
      out += groups[k];
    }
  }
  beginResetModel();
  rows_ = std::move(out);
  byPath_.clear();
  for (int i = 0; i < rows_.size(); ++i)
    if (rows_[i].kind != ItemKind::Header) byPath_.insert(rows_[i].path, i);
  endResetModel();
}

QStringList ItemModel::realPaths(const QModelIndexList& idx) const {
  QStringList out;
  QSet<int> seen;
  for (const QModelIndex& i : idx) {
    if (!i.isValid() || seen.contains(i.row())) continue;
    seen.insert(i.row());
    const Item& it = rows_[i.row()];
    if (it.isRealFile()) out << it.path;
  }
  return out;
}

QVariant ItemModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() >= rows_.size() || index.column() >= cols_.size()) return {};
  const Item& it = rows_[index.row()];
  if (it.kind == ItemKind::Header) {
    if (role == Qt::DisplayRole && index.column() == 0) return it.name + "  (" + QString::number(it.size) + ")";
    return {};
  }
  const Col c = cols_[index.column()];
  if (role == Qt::UserRole) return it.path;
  if (role == Qt::UserRole + 2) return cut_.contains(it.path);
  if (role == Qt::ToolTipRole) {
    QString t = it.name;
    if (!it.type.isEmpty()) t += "\n" + it.type;
    if (it.size >= 0 && !it.isDir()) t += "\nSize: " + QString::fromStdString(screw::explorer::formatSize(static_cast<std::uint64_t>(it.size)));
    if (it.modified.isValid()) t += "\nModified: " + QLocale().toString(it.modified, QLocale::ShortFormat);
    if (!it.linkTarget.isEmpty()) t += "\nLink to: " + it.linkTarget;
    return t;
  }
  if (role == Qt::TextAlignmentRole) {
    if (c == Col::Size || c == Col::Total || c == Col::Free) return static_cast<int>(Qt::AlignRight | Qt::AlignVCenter);
    return static_cast<int>(Qt::AlignLeft | Qt::AlignVCenter);
  }
  if (role == Qt::EditRole && c == Col::Name) return it.name;
  if (role != Qt::DisplayRole) return {};
  auto bytes = [](qint64 n) { return n < 0 ? QString() : QString::fromStdString(screw::explorer::formatSize(static_cast<std::uint64_t>(n))); };
  switch (c) {
    case Col::Name: return displayName(it);
    case Col::Modified: return it.modified.isValid() ? QLocale().toString(it.modified, QLocale::ShortFormat) : QString();
    case Col::Deleted: return it.deleted.isValid() ? QLocale().toString(it.deleted, QLocale::ShortFormat) : QString();
    case Col::Type: return it.type;
    case Col::Size: return it.isDir() ? QString() : bytes(it.size);
    case Col::Perms: return it.mode;
    case Col::Owner: return it.owner;
    case Col::Folder: return it.folder;
    case Col::Total: return bytes(it.total);
    case Col::Free: return bytes(it.free);
    case Col::Fs: return it.fs;
  }
  return {};
}

QVariant ItemModel::headerData(int section, Qt::Orientation o, int role) const {
  if (o == Qt::Horizontal && role == Qt::TextAlignmentRole && section >= 0 && section < cols_.size()) {
    const Col c = cols_[section];
    return static_cast<int>((c == Col::Size || c == Col::Total || c == Col::Free ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
  }
  if (o == Qt::Horizontal && role == Qt::DisplayRole && section >= 0 && section < cols_.size()) return columnTitle(cols_[section]);
  return {};
}

Qt::ItemFlags ItemModel::flags(const QModelIndex& index) const {
  if (!index.isValid() || index.row() >= rows_.size()) return Qt::ItemIsDropEnabled;
  const Item& it = rows_[index.row()];
  if (it.kind == ItemKind::Header) return Qt::ItemIsEnabled;
  Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
  if (it.isRealFile()) {
    f |= Qt::ItemIsDragEnabled | Qt::ItemIsEditable;
    if (it.enterable) f |= Qt::ItemIsDropEnabled;
  }
  return f;
}

QStringList ItemModel::mimeTypes() const { return {"text/uri-list"}; }

QMimeData* ItemModel::mimeData(const QModelIndexList& indexes) const {
  auto* m = new QMimeData;
  QList<QUrl> urls;
  for (const QString& p : realPaths(indexes)) urls << QUrl::fromLocalFile(p);
  m->setUrls(urls);
  return m;
}

bool ItemModel::dropMimeData(const QMimeData* data, Qt::DropAction action, int, int, const QModelIndex& parent) {
  if (!data->hasUrls()) return false;
  QString dest = dropFolder_;
  if (parent.isValid() && parent.row() < rows_.size()) {
    const Item& it = rows_[parent.row()];
    if (it.isRealFile() && it.enterable) dest = it.path;
  }
  if (dest.isEmpty()) return false;
  QStringList paths;
  for (const QUrl& u : data->urls())
    if (u.isLocalFile()) paths << u.toLocalFile();
  if (paths.isEmpty()) return false;
  emit dropRequested(paths, dest, static_cast<int>(action));
  return true;
}

// ---------------------------------------------------------------- icons & thumbnails
QPixmap ItemModel::iconFor(const Item& it, int px, qreal dpr) const {
  const QString base = QString("ic|%1|%2|%3|%4|%5|%6").arg(static_cast<int>(it.fileKind)).arg(it.ext).arg(px).arg(dark_).arg(dpr).arg(it.emblem);
  const bool thumbable = thumbs_on_ && px >= 40 && it.kind == ItemKind::File && it.fileKind == icons::FileKind::Image && imageThumbnailable(it.path, it.size);
  if (thumbable) {
    const qint64 mt = it.modified.toSecsSinceEpoch();
    const int bucket = bucketFor(static_cast<int>(px * dpr));
    const QString key = it.path + "|" + QString::number(mt) + "|" + QString::number(bucket);
    const QString pkey = "th|" + key + "|" + QString::number(px) + "|" + QString::number(dark_) + "|" + QString::number(dpr);
    QPixmap pm;
    if (QPixmapCache::find(pkey, &pm)) return pm;
    if (const QImage* img = thumbCache_.object(key)) {
      if (!img->isNull()) {
        pm = icons::thumbnailCard(*img, px, dark_, dpr);
        QPixmapCache::insert(pkey, pm);
        return pm;
      }
    } else {
      requestThumb(it.path, mt, bucket);
    }
  }
  if (it.kind == ItemKind::Folder && px >= 56 && it.emblem < 0 && !it.isLink) {
    const qint64 mt = it.modified.toSecsSinceEpoch();
    const QString key = it.path + "|" + QString::number(mt);
    if (const QImage* img = peekCache_.object(key)) {
      if (!img->isNull()) {
        const QString pkey = "pk|" + key + "|" + QString::number(px) + "|" + QString::number(dark_) + "|" + QString::number(dpr);
        QPixmap pm;
        if (!QPixmapCache::find(pkey, &pm)) {
          pm = icons::folderWithPeek(*img, px, dark_, dpr);
          QPixmapCache::insert(pkey, pm);
        }
        return pm;
      }
    } else if (!noPeek_.contains(key)) {
      requestPeek(it.path, mt);
    }
  }
  QPixmap pm;
  if (!QPixmapCache::find(base, &pm)) {
    pm = it.kind == ItemKind::Drive ? icons::fileIcon(icons::FileKind::Disk, {}, px, dark_, dpr) : icons::fileIcon(it.fileKind, it.ext.toUpper(), px, dark_, dpr, it.emblem);
    QPixmapCache::insert(base, pm);
  }
  return pm;
}

void ItemModel::requestThumb(const QString& path, qint64 mtime, int bucket) const {
  const QString key = path + "|" + QString::number(mtime) + "|" + QString::number(bucket);
  if (pending_.contains(key)) return;
  pending_.insert(key);
  QPointer<const ItemModel> self(this);
  pool().start([self, path, key, bucket] {
    QImage img = loadScaled(path, bucket);
    QMetaObject::invokeMethod(const_cast<ItemModel*>(self.data()), [self, key, path, img] {
      if (!self) return;
      self->pending_.remove(key);
      self->thumbCache_.insert(key, new QImage(img), static_cast<int>(img.sizeInBytes() / 1024) + 1);
      emit const_cast<ItemModel*>(self.data())->thumbnailReady(path);
      const int r = self->byPath_.value(path, -1);
      if (r >= 0) emit const_cast<ItemModel*>(self.data())->dataChanged(self->index(r, 0), self->index(r, 0));
    }, Qt::QueuedConnection);
  });
}

void ItemModel::requestPeek(const QString& dir, qint64 mtime) const {
  const QString key = dir + "|" + QString::number(mtime);
  const QString pend = "peek|" + key;
  if (pending_.contains(pend)) return;
  pending_.insert(pend);
  QPointer<const ItemModel> self(this);
  pool().start([self, dir, key, pend] {
    QImage img;
    QDir d(dir);
    int looked = 0;
    for (const QFileInfo& fi : d.entryInfoList(QDir::Files | QDir::Readable | QDir::NoDotAndDotDot, QDir::Name)) {
      if (++looked > 40) break;
      if (imageThumbnailable(fi.absoluteFilePath(), fi.size()) && fi.size() < 8 * 1024 * 1024) {
        img = loadScaled(fi.absoluteFilePath(), 128);
        if (!img.isNull()) break;
      }
    }
    QMetaObject::invokeMethod(const_cast<ItemModel*>(self.data()), [self, key, pend, img] {
      if (!self) return;
      self->pending_.remove(pend);
      if (img.isNull()) {
        self->noPeek_.insert(key);
        return;
      }
      self->peekCache_.insert(key, new QImage(img), static_cast<int>(img.sizeInBytes() / 1024) + 1);
      const QString path = key.left(key.lastIndexOf('|'));
      const int r = self->byPath_.value(path, -1);
      if (r >= 0) emit const_cast<ItemModel*>(self.data())->dataChanged(self->index(r, 0), self->index(r, 0));
    }, Qt::QueuedConnection);
  });
}

}  // namespace screw::explorer_app
