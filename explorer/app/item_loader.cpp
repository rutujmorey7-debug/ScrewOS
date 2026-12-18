#include "item_loader.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QStorageInfo>
#include <QStandardPaths>

#include "screw/explorer/directory_listing.h"
#include "screw/explorer/file_search.h"
#include "screw/explorer/trash_bin.h"
#include "screw/explorer/zip_archive.h"

namespace screw::explorer_app {
namespace ex = screw::explorer;

namespace {
QString q(const std::string& s) { return QString::fromStdString(s); }
QDateTime fromTt(std::int64_t secs) { return secs > 0 ? QDateTime::fromSecsSinceEpoch(secs) : QDateTime(); }
QDateTime fromTp(std::chrono::system_clock::time_point tp) { return QDateTime::fromSecsSinceEpoch(std::chrono::duration_cast<std::chrono::seconds>(tp.time_since_epoch()).count()); }

Item fromEntry(const ex::FileEntry& e) {
  Item it;
  it.name = q(e.name);
  it.path = q(e.path);
  it.hidden = e.isHidden;
  it.enterable = e.isEnterable();
  it.kind = it.enterable ? ItemKind::Folder : ItemKind::File;
  it.isLink = e.type == screw::core::FileType::Symlink;
  it.linkBroken = e.symlinkBroken;
  it.linkTarget = q(e.symlinkTarget);
  it.failed = e.inspectFailed;
  it.size = (it.enterable || !e.sizeIsMeaningful) ? -1 : static_cast<qint64>(e.sizeBytes);
  if (!e.inspectFailed) it.modified = fromTp(e.modified);
  it.mode = q(e.modeString);
  it.owner = q(e.owner);
  it.ext = QFileInfo(it.name).suffix().toLower();
  it.fileKind = icons::classify(it.name, it.enterable);
  if (it.isLink && !it.enterable && it.fileKind == icons::FileKind::Generic) it.fileKind = icons::FileKind::Link;
  it.type = typeText(it.name, it.enterable, it.ext);
  if (it.enterable) {
    const QString key = places::iconKeyFor(it.path);
    if (key != "folder") it.emblem = static_cast<int>(icons::glyphForKey(key));
  }
  return it;
}

const QVector<Col> kFolderCols = {Col::Name, Col::Modified, Col::Type, Col::Size};
}  // namespace

QString typeText(const QString& name, bool isDir, const QString& ext) {
  if (isDir) return "File folder";
  const icons::FileKind k = icons::classify(name, false);
  if (ext.isEmpty()) return k == icons::FileKind::Generic ? QString("File") : icons::kindName(k);
  if (k == icons::FileKind::Generic) return ext.toUpper() + " file";
  return ext.toUpper() + " " + icons::kindName(k).toLower();
}

Item itemForPath(const QString& path) {
  Item it;
  it.path = path;
  it.name = QFileInfo(path).fileName();
  const QFileInfo fi(path);
  it.enterable = fi.isDir();
  it.kind = it.enterable ? ItemKind::Folder : ItemKind::File;
  it.size = it.enterable ? -1 : fi.size();
  it.modified = fi.lastModified();
  it.hidden = it.name.startsWith('.');
  it.ext = fi.suffix().toLower();
  it.fileKind = icons::classify(it.name, it.enterable);
  it.type = typeText(it.name, it.enterable, it.ext);
  it.folder = QFileInfo(path).absolutePath();
  return it;
}

static void volumeInfo(const QString& path, LoadResult& r) {
  const QStorageInfo si(path);
  if (si.isValid() && si.isReady()) {
    r.freeBytes = si.bytesAvailable();
    r.totalBytes = si.bytesTotal();
  }
}

LoadResult loadLocation(const Location& loc, bool showHidden, const std::atomic<bool>* cancel) {
  LoadResult r;
  r.columns = kFolderCols;
  switch (loc.kind) {
    case Location::Path: {
      ex::ListOptions o;
      o.showHidden = true;  // hidden entries are flagged and filtered by the model, so the toggle is instant
      o.directoriesFirst = false;
      ex::Listing l;
      const auto st = ex::listDirectory(loc.path.toStdString(), o, l);
      if (!st.isOk()) {
        r.error = q(st.message());
        return r;
      }
      r.items.reserve(static_cast<qsizetype>(l.entries.size()));
      for (const auto& e : l.entries) r.items.append(fromEntry(e));
      if (l.truncated) r.note = "Only the first " + QString::number(l.entries.size()) + " items are shown.";
      if (l.virtualFilesystem) r.note = "This is a kernel interface, not stored files; sizes are not shown.";
      r.emptyTitle = "This folder is empty";
      r.emptyHint = "Drop files here or use New to create something.";
      volumeInfo(loc.path, r);
      break;
    }
    case Location::Home: {
      r.columns = {Col::Name, Col::Folder, Col::Modified, Col::Type};
      r.foldersFirst = false;
      r.defaultGroup = Group::Section;
      for (const QString& p : places::pinned()) {
        if (!QFileInfo(p).isDir()) continue;
        Item it = itemForPath(p);
        it.name = places::titleFor(p);
        it.group = "Quick access";
        const QString key = places::iconKeyFor(p);
        if (key != "folder") it.emblem = static_cast<int>(icons::glyphForKey(key));
        it.hidden = false;
        r.items.append(it);
      }
      int n = 0;
      for (const auto& rf : places::recentFiles(30)) {
        Item it = itemForPath(rf.path);
        it.group = "Recent";
        it.modified = rf.when.isValid() ? rf.when : it.modified;
        it.hidden = false;
        r.items.append(it);
        if (++n >= 30) break;
      }
      r.emptyTitle = "Nothing here yet";
      r.emptyHint = "Pin folders to Quick access and open files to see them here.";
      break;
    }
    case Location::Recent: {
      r.columns = {Col::Name, Col::Folder, Col::Modified, Col::Type, Col::Size};
      r.foldersFirst = false;
      r.defaultGroup = Group::None;
      for (const auto& rf : places::recentFiles(100)) {
        Item it = itemForPath(rf.path);
        it.modified = rf.when.isValid() ? rf.when : it.modified;
        it.hidden = false;
        r.items.append(it);
      }
      r.emptyTitle = "No recent files";
      r.emptyHint = "Files you open from the Explorer appear here.";
      break;
    }
    case Location::Gallery: {
      r.columns = {Col::Name, Col::Folder, Col::Modified, Col::Size};
      r.foldersFirst = false;
      QStringList roots;
      for (const auto& p : places::standardFolders())
        if (p.iconKey == "pictures") roots << p.path;
      if (roots.isEmpty()) roots << QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
      int budget = 3000;
      for (const QString& root : roots) {
        if (!QFileInfo(root).isDir()) continue;
        QDirIterator it(root, QDir::Files | QDir::Readable | QDir::NoSymLinks, QDirIterator::Subdirectories);
        int depthGuard = 0;
        while (it.hasNext() && budget > 0) {
          if (cancel && cancel->load()) return r;
          if (++depthGuard > 100000) break;
          const QString p = it.next();
          if (icons::classify(p, false) != icons::FileKind::Image) continue;
          if (QFileInfo(p).absolutePath().mid(root.size()).count('/') > 6) continue;
          Item item = itemForPath(p);
          if (item.hidden || p.contains("/.")) continue;
          r.items.append(item);
          --budget;
        }
      }
      if (budget <= 0) r.note = "Showing the first 3000 pictures.";
      r.emptyTitle = "No pictures found";
      r.emptyHint = "Pictures from your Pictures folder show up here.";
      break;
    }
    case Location::ThisPC: {
      r.columns = {Col::Name, Col::Type, Col::Total, Col::Free, Col::Fs};
      r.foldersFirst = false;
      r.defaultGroup = Group::Section;
      auto add = [&](const DriveInfo& d, const QString& section) {
        Item it;
        it.kind = ItemKind::Drive;
        it.name = d.title();
        it.path = d.root;
        it.enterable = true;
        it.total = d.total;
        it.free = d.free;
        it.fs = d.fsType;
        it.network = d.network;
        it.type = d.network ? "Network location" : (d.readOnly ? "Local disk (read-only)" : "Local disk");
        it.group = section;
        it.fileKind = icons::FileKind::Disk;
        r.items.append(it);
      };
      for (const auto& d : places::drives()) add(d, "Devices and drives");
      for (const auto& d : places::networkLocations()) add(d, "Network locations");
      r.emptyTitle = "No drives found";
      break;
    }
    case Location::Network: {
      r.columns = {Col::Name, Col::Type, Col::Total, Col::Free, Col::Fs};
      r.foldersFirst = false;
      for (const auto& d : places::networkLocations()) {
        Item it;
        it.kind = ItemKind::Drive;
        it.name = d.title();
        it.path = d.root;
        it.enterable = true;
        it.total = d.total;
        it.free = d.free;
        it.fs = d.fsType;
        it.network = true;
        it.type = "Network location";
        it.fileKind = icons::FileKind::Disk;
        r.items.append(it);
      }
      r.emptyTitle = "No network locations are mounted";
      r.emptyHint = "Mount a share (NFS, SMB, SFTP) with your file system tools and it will appear here.";
      break;
    }
    case Location::Trash: {
      r.columns = {Col::Name, Col::Folder, Col::Deleted, Col::Size, Col::Type};
      r.foldersFirst = false;
      for (const auto& t : ex::listTrash()) {
        Item it;
        it.kind = ItemKind::TrashItem;
        it.name = q(t.originalName.empty() ? t.storedName : t.originalName);
        it.path = q(t.storedPath);
        it.storedName = q(t.storedName);
        it.originalPath = q(t.originalPath);
        it.folder = t.originalPath.empty() ? QString("(unknown)") : QFileInfo(q(t.originalPath)).absolutePath();
        it.deleted = fromTt(t.deletedAt);
        it.modified = it.deleted;
        it.enterable = false;
        it.size = t.isDirectory ? -1 : static_cast<qint64>(t.sizeBytes);
        it.ext = QFileInfo(it.name).suffix().toLower();
        it.fileKind = icons::classify(it.name, t.isDirectory);
        it.type = typeText(it.name, t.isDirectory, it.ext);
        it.hidden = false;
        r.items.append(it);
      }
      r.emptyTitle = "Recycle Bin is empty";
      r.emptyHint = "Deleted items wait here until you empty it.";
      break;
    }
    case Location::Zip: {
      ex::ZipArchive z;
      const auto st = ex::ZipArchive::open(loc.path.toStdString(), z);
      if (!st.isOk()) {
        r.error = q(st.message());
        return r;
      }
      r.columns = {Col::Name, Col::Modified, Col::Type, Col::Size};
      for (const auto& c : z.list(loc.inner.toStdString())) {
        Item it;
        it.archive = loc.path;
        it.name = q(c.name);
        it.path = q(c.path);
        it.enterable = c.isDirectory;
        it.kind = c.isDirectory ? ItemKind::ZipFolder : ItemKind::ZipFile;
        it.size = c.isDirectory ? -1 : static_cast<qint64>(c.size);
        it.modified = fromTt(c.modified);
        it.ext = QFileInfo(it.name).suffix().toLower();
        it.fileKind = icons::classify(it.name, c.isDirectory);
        it.type = typeText(it.name, c.isDirectory, it.ext);
        it.hidden = false;
        it.folder = loc.path;
        r.items.append(it);
      }
      r.emptyTitle = "This archive folder is empty";
      break;
    }
    case Location::Search: {
      r.columns = {Col::Name, Col::Folder, Col::Modified, Col::Type, Col::Size};
      r.foldersFirst = false;
      ex::SearchOptions so;
      so.root = loc.path.toStdString();
      so.query = loc.query.toStdString();
      so.includeHidden = showHidden;
      so.maxResults = 5000;
      std::vector<ex::SearchHit> hits;
      ex::SearchSummary sum;
      static const std::atomic<bool> never{false};
      const auto st = ex::searchFiles(so, cancel ? *cancel : never, hits, sum);
      if (!st.isOk()) {
        r.error = q(st.message());
        return r;
      }
      for (const auto& h : hits) {
        Item it = itemForPath(q(h.path));
        it.hidden = false;
        r.items.append(it);
      }
      if (sum.truncated) r.note = "Showing the first 5000 matches; refine the search to see others.";
      else if (sum.skippedUnreadable) r.note = QString::number(sum.skippedUnreadable) + " folder(s) could not be read.";
      r.emptyTitle = "No matches for \"" + loc.query + "\"";
      r.emptyHint = "Check the spelling or search a bigger folder.";
      break;
    }
  }
  return r;
}

}  // namespace screw::explorer_app
