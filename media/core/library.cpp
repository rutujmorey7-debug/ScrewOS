#include "library.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

#include "metadata.h"

namespace screw::media {
namespace {
constexpr int kMaxRecents = 50;
constexpr int kBatch = 25;
}  // namespace

QString Library::defaultFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/screw/media/library.json"; }

Library::Library(const QString& file, QObject* parent) : QObject(parent), file_(QDir::cleanPath(file)) {
  saveTimer_.setSingleShot(true);
  saveTimer_.setInterval(600);
  connect(&saveTimer_, &QTimer::timeout, this, &Library::save);
  scanTimer_.setSingleShot(true);
  scanTimer_.setInterval(0);
  connect(&scanTimer_, &QTimer::timeout, this, &Library::scanBatch);
}

Library::~Library() {
  if (saveTimer_.isActive()) save();
}

void Library::scheduleSave() { saveTimer_.start(); }

static MediaItem toMedia(const QJsonObject& o) {
  MediaItem m;
  m.path = o["path"].toString();
  m.kind = o["kind"].toString() == "video" ? Kind::Video : o["kind"].toString() == "audio" ? Kind::Audio : Kind::Unknown;
  m.title = o["title"].toString();
  m.artist = o["artist"].toString();
  m.album = o["album"].toString();
  m.year = o["year"].toInt();
  m.track = o["track"].toInt();
  m.durationMs = static_cast<qint64>(o["duration"].toDouble());
  m.addedMs = static_cast<qint64>(o["added"].toDouble());
  m.sizeBytes = static_cast<qint64>(o["size"].toDouble());
  return m;
}

bool Library::load(QString* error) {
  QFile f(file_);
  if (!f.exists()) return true;
  if (!f.open(QIODevice::ReadOnly)) {
    if (error) *error = "Cannot read the library file: " + f.errorString();
    return false;
  }
  QJsonParseError pe;
  const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &pe);
  f.close();
  if (!d.isObject()) {
    QFile::rename(file_, file_ + ".corrupt");  // keep it for inspection, start clean
    if (error) *error = "The library file was damaged and was moved to library.json.corrupt; starting with an empty library.";
    return false;
  }
  const QJsonObject o = d.object();
  items_.clear();
  for (const QJsonValue& v : o["items"].toArray()) {
    Item it;
    static_cast<MediaItem&>(it) = toMedia(v.toObject());
    it.inLibrary = v.toObject()["lib"].toBool(true);
    if (!it.path.isEmpty()) items_.insert(it.path, it);
  }
  roots_.clear();
  for (const QJsonValue& v : o["roots"].toArray()) roots_ << v.toString();
  favourites_.clear();
  for (const QJsonValue& v : o["favourites"].toArray()) favourites_ << v.toString();
  recents_.clear();
  for (const QJsonValue& v : o["recents"].toArray()) recents_ << v.toString();
  positions_.clear();
  resumeOrder_.clear();
  for (const QJsonValue& v : o["resume"].toArray()) {
    positions_.insert(v.toObject()["path"].toString(), static_cast<qint64>(v.toObject()["pos"].toDouble()));
    resumeOrder_ << v.toObject()["path"].toString();
  }
  playlists_.clear();
  for (const QJsonValue& v : o["playlists"].toArray()) {
    Playlist p;
    p.id = v.toObject()["id"].toString();
    p.name = v.toObject()["name"].toString();
    p.createdMs = static_cast<qint64>(v.toObject()["created"].toDouble());
    for (const QJsonValue& x : v.toObject()["paths"].toArray()) p.paths << x.toString();
    if (!p.id.isEmpty()) playlists_ << p;
  }
  settings_ = o["settings"].toObject().toVariantMap();
  return true;
}

void Library::save() {
  saveTimer_.stop();
  QJsonObject o;
  o["version"] = 1;
  QJsonArray items;
  for (const Item& it : items_) {
    items.append(QJsonObject{{"path", it.path}, {"kind", it.kind == Kind::Video ? "video" : it.kind == Kind::Audio ? "audio" : "unknown"}, {"title", it.title}, {"artist", it.artist},
                             {"album", it.album}, {"year", it.year}, {"track", it.track}, {"duration", static_cast<double>(it.durationMs)}, {"added", static_cast<double>(it.addedMs)},
                             {"size", static_cast<double>(it.sizeBytes)}, {"lib", it.inLibrary}});
  }
  o["items"] = items;
  o["roots"] = QJsonArray::fromStringList(roots_);
  o["favourites"] = QJsonArray::fromStringList(favourites_);
  o["recents"] = QJsonArray::fromStringList(recents_);
  QJsonArray res;
  for (const QString& p : resumeOrder_)
    if (positions_.contains(p)) res.append(QJsonObject{{"path", p}, {"pos", static_cast<double>(positions_[p])}});
  o["resume"] = res;
  QJsonArray pls;
  for (const Playlist& p : playlists_) pls.append(QJsonObject{{"id", p.id}, {"name", p.name}, {"created", static_cast<double>(p.createdMs)}, {"paths", QJsonArray::fromStringList(p.paths)}});
  o["playlists"] = pls;
  o["settings"] = QJsonObject::fromVariantMap(settings_);
  QDir().mkpath(QFileInfo(file_).absolutePath());
  QSaveFile f(file_);
  if (!f.open(QIODevice::WriteOnly)) return;
  f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
  f.commit();
}

int Library::itemCount() const {
  int n = 0;
  for (const Item& it : items_) n += it.inLibrary ? 1 : 0;
  return n;
}

QList<MediaItem> Library::libraryItems(Kind kind) const {
  QList<MediaItem> out;
  for (const Item& it : items_)
    if (it.inLibrary && (kind == Kind::Unknown || it.kind == kind)) out.append(it);
  return out;
}

bool Library::lookup(const QString& pathIn, MediaItem* out) {
  const QString path = QFileInfo(pathIn).absoluteFilePath();
  auto it = items_.find(path);
  if (it == items_.end()) {
    Item n;
    if (!readMetadata(path, &n)) return false;
    n.addedMs = QDateTime::currentMSecsSinceEpoch();
    n.inLibrary = false;
    it = items_.insert(path, n);
  }
  if (out) *out = it.value();
  return true;
}

int Library::addFiles(const QStringList& paths, bool toLibrary) {
  int added = 0;
  for (const QString& pIn : paths) {
    const QString p = QFileInfo(pIn).absoluteFilePath();
    if (!isMediaFile(p)) continue;
    auto it = items_.find(p);
    if (it != items_.end()) {
      if (toLibrary && !it->inLibrary) {
        it->inLibrary = true;
        ++added;
      }
      continue;
    }
    Item n;
    if (!readMetadata(p, &n)) continue;
    n.addedMs = QDateTime::currentMSecsSinceEpoch();
    n.inLibrary = toLibrary;
    items_.insert(p, n);
    if (toLibrary) ++added;
  }
  if (added > 0) {
    scheduleSave();
    emit changed();
  }
  return added;
}

void Library::gc() {
  QSet<QString> ref;
  for (const QString& p : favourites_) ref.insert(p);
  for (const QString& p : recents_) ref.insert(p);
  for (const Playlist& pl : playlists_)
    for (const QString& p : pl.paths) ref.insert(p);
  for (auto it = items_.begin(); it != items_.end();)
    if (!it->inLibrary && !ref.contains(it.key())) it = items_.erase(it);
    else ++it;
}

void Library::removeEntry(const QString& path) {
  auto it = items_.find(path);
  if (it == items_.end()) return;
  it->inLibrary = false;  // the file on disk is never touched
  gc();
  scheduleSave();
  emit changed();
}

void Library::setDuration(const QString& path, qint64 ms) {
  auto it = items_.find(path);
  if (it == items_.end() || ms <= 0 || it->durationMs == ms) return;
  it->durationMs = ms;
  scheduleSave();
}

// ---------------------------------------------------------------- folders & scanning

bool Library::addFolder(const QString& dirIn, QString* error) {
  const QFileInfo fi(dirIn);
  if (!fi.isDir() || !fi.isReadable()) {
    if (error) *error = "Cannot read the folder " + dirIn;
    return false;
  }
  const QString dir = QDir::cleanPath(fi.absoluteFilePath());
  if (!roots_.contains(dir)) roots_ << dir;
  scheduleSave();
  startScan({dir}, false);
  return true;
}

void Library::removeFolder(const QString& dir, bool removeItems) {
  roots_.removeAll(dir);
  if (removeItems) {
    const QString prefix = dir + "/";
    for (auto it = items_.begin(); it != items_.end(); ++it)
      if (it.key().startsWith(prefix)) it->inLibrary = false;
    gc();
  }
  scheduleSave();
  emit changed();
}

void Library::rescan() { startScan(roots_, true); }

void Library::startScan(const QStringList& dirs, bool prune) {
  if (scanning_) {  // fold the new request into the running scan
    for (const QString& d : dirs) {
      QDirIterator it(d, QDir::Files | QDir::Readable | QDir::NoSymLinks, QDirIterator::Subdirectories);
      while (it.hasNext()) {
        const QString p = it.next();
        if (isMediaFile(p)) {
          queue_ << p;
          ++total_;
        }
      }
    }
    pruneAfter_ = pruneAfter_ || prune;
    return;
  }
  queue_.clear();
  seen_.clear();
  for (const QString& d : dirs) {
    QDirIterator it(d, QDir::Files | QDir::Readable | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
      const QString p = it.next();
      if (isMediaFile(p)) queue_ << QFileInfo(p).absoluteFilePath();
    }
  }
  total_ = static_cast<int>(queue_.size());
  processed_ = added_ = 0;
  pruneAfter_ = prune;
  scanning_ = true;
  scanTimer_.start();
}

void Library::scanBatch() {
  int n = 0;
  while (!queue_.isEmpty() && n < kBatch) {
    const QString p = queue_.takeFirst();
    seen_.insert(p);
    ++processed_;
    ++n;
    auto it = items_.find(p);
    if (it != items_.end()) {
      if (!it->inLibrary) {
        it->inLibrary = true;
        ++added_;
      }
      continue;
    }
    Item item;
    if (!readMetadata(p, &item)) continue;
    item.addedMs = QDateTime::currentMSecsSinceEpoch();
    item.inLibrary = true;
    items_.insert(p, item);
    ++added_;
  }
  emit scanProgress(processed_, total_);
  if (!queue_.isEmpty()) {
    scanTimer_.start();
    return;
  }
  int removed = 0;
  if (pruneAfter_) {
    for (auto it = items_.begin(); it != items_.end(); ++it)
      if (it->inLibrary && !QFileInfo::exists(it.key())) {
        it->inLibrary = false;
        ++removed;
      }
    gc();
  }
  scanning_ = false;
  save();
  emit changed();
  emit scanFinished(added_, removed);
}

// ---------------------------------------------------------------- playlists

const Playlist* Library::playlist(const QString& id) const {
  for (const Playlist& p : playlists_)
    if (p.id == id) return &p;
  return nullptr;
}

static bool validName(const QString& nameIn, QString* error) {
  const QString name = nameIn.trimmed();
  if (name.isEmpty()) {
    if (error) *error = "Give the playlist a name.";
    return false;
  }
  if (name.size() > 100) {
    if (error) *error = "The name is too long (100 characters at most).";
    return false;
  }
  return true;
}

QString Library::createPlaylist(const QString& name, QString* error) {
  if (!validName(name, error)) return {};
  for (const Playlist& p : playlists_)
    if (p.name.compare(name.trimmed(), Qt::CaseInsensitive) == 0) {
      if (error) *error = "A playlist with this name already exists.";
      return {};
    }
  Playlist p;
  p.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
  p.name = name.trimmed();
  p.createdMs = QDateTime::currentMSecsSinceEpoch();
  playlists_ << p;
  scheduleSave();
  emit changed();
  return p.id;
}

bool Library::renamePlaylist(const QString& id, const QString& name, QString* error) {
  if (!validName(name, error)) return false;
  for (Playlist& p : playlists_) {
    if (p.id != id && p.name.compare(name.trimmed(), Qt::CaseInsensitive) == 0) {
      if (error) *error = "A playlist with this name already exists.";
      return false;
    }
  }
  for (Playlist& p : playlists_)
    if (p.id == id) {
      p.name = name.trimmed();
      scheduleSave();
      emit changed();
      return true;
    }
  if (error) *error = "That playlist no longer exists.";
  return false;
}

void Library::deletePlaylist(const QString& id) {
  for (int i = 0; i < playlists_.size(); ++i)
    if (playlists_[i].id == id) {
      playlists_.removeAt(i);
      gc();
      scheduleSave();
      emit changed();
      return;
    }
}

int Library::addToPlaylist(const QString& id, const QStringList& paths) {
  for (Playlist& pl : playlists_) {
    if (pl.id != id) continue;
    int n = 0;
    for (const QString& pIn : paths) {
      const QString p = QFileInfo(pIn).absoluteFilePath();
      if (pl.paths.contains(p) || !isMediaFile(p)) continue;
      MediaItem m;
      if (!lookup(p, &m)) continue;
      pl.paths << p;
      ++n;
    }
    if (n > 0) {
      scheduleSave();
      emit changed();
    }
    return n;
  }
  return 0;
}

void Library::removeFromPlaylist(const QString& id, int index) {
  for (Playlist& pl : playlists_)
    if (pl.id == id && index >= 0 && index < pl.paths.size()) {
      pl.paths.removeAt(index);
      gc();
      scheduleSave();
      emit changed();
      return;
    }
}

// ---------------------------------------------------------------- favourites, recents, resume

void Library::setFavourite(const QString& path, bool on) {
  if (on == favourites_.contains(path)) return;
  if (on) favourites_.prepend(path);
  else favourites_.removeAll(path);
  gc();
  scheduleSave();
  emit changed();
}

void Library::noteRecent(const QString& path) {
  recents_.removeAll(path);
  recents_.prepend(path);
  while (recents_.size() > kMaxRecents) recents_.removeLast();
  scheduleSave();
  emit changed();
}

void Library::clearRecents() {
  recents_.clear();
  gc();
  scheduleSave();
  emit changed();
}

void Library::savePosition(const QString& path, qint64 posMs, qint64 durMs) {
  const bool done = durMs > 0 && posMs >= durMs - 5000;
  if (posMs < 5000 || done) {
    if (positions_.remove(path) > 0) {
      resumeOrder_.removeAll(path);
      scheduleSave();
    }
    return;
  }
  positions_[path] = posMs;
  resumeOrder_.removeAll(path);
  resumeOrder_.prepend(path);
  while (resumeOrder_.size() > 200) positions_.remove(resumeOrder_.takeLast());
  scheduleSave();
}

QStringList Library::resumable(Kind kind) const {
  QStringList out;
  for (const QString& p : resumeOrder_)
    if (positions_.contains(p) && (kind == Kind::Unknown || kindForPath(p) == kind) && QFileInfo::exists(p)) out << p;
  return out;
}

void Library::setSetting(const QString& key, const QVariant& v) {
  settings_[key] = v;
  scheduleSave();
}

}  // namespace screw::media
