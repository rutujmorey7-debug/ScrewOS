#pragma once
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariant>

#include "media_types.h"

namespace screw::media {

struct Playlist {
  QString id;
  QString name;
  QStringList paths;
  qint64 createdMs = 0;
};

/// The media library: files, watched folders, playlists, favourites, recently played, resume positions and player settings,
/// persisted as one JSON file (written atomically). Removing an entry never touches the original file.
class Library : public QObject {
  Q_OBJECT
 public:
  explicit Library(const QString& file, QObject* parent = nullptr);
  ~Library() override;
  static QString defaultFile();

  bool load(QString* error = nullptr);  ///< a missing file is fine (empty library); a corrupt one is moved aside to *.corrupt
  void save();                          ///< immediate
  void scheduleSave();

  // ---- items
  QList<MediaItem> libraryItems(Kind kind = Kind::Unknown) const;  ///< only entries that are in the library, optionally by kind
  bool contains(const QString& path) const { return items_.contains(path) && items_[path].inLibrary; }
  /// Metadata for any known file (library entry or merely played/queued). Reads the file's tags on demand if it is new.
  bool lookup(const QString& path, MediaItem* out);
  bool known(const QString& path) const { return items_.contains(path); }
  int addFiles(const QStringList& paths, bool toLibrary = true);  ///< returns how many new library entries were created
  void removeEntry(const QString& path);                          ///< library only; the file stays on disk
  void setDuration(const QString& path, qint64 ms);
  int itemCount() const;

  // ---- watched folders and scanning
  QStringList roots() const { return roots_; }
  /// Adds `dir` to the watched folders and scans it (and subfolders) in small batches so the UI stays responsive.
  bool addFolder(const QString& dir, QString* error = nullptr);
  void removeFolder(const QString& dir, bool removeItems);
  void rescan();  ///< re-scans all watched folders, adds new files and drops entries whose file is gone
  bool scanning() const { return scanning_; }

  // ---- playlists
  QList<Playlist> playlists() const { return playlists_; }
  const Playlist* playlist(const QString& id) const;
  QString createPlaylist(const QString& name, QString* error = nullptr);  ///< returns the id, empty on error
  bool renamePlaylist(const QString& id, const QString& name, QString* error = nullptr);
  void deletePlaylist(const QString& id);
  int addToPlaylist(const QString& id, const QStringList& paths);  ///< returns how many were added (duplicates allowed? no: skipped)
  void removeFromPlaylist(const QString& id, int index);

  // ---- favourites, recents, resume
  bool isFavourite(const QString& path) const { return favourites_.contains(path); }
  void setFavourite(const QString& path, bool on);
  QStringList favourites() const { return favourites_; }
  void noteRecent(const QString& path);
  QStringList recents() const { return recents_; }
  void clearRecents();
  void savePosition(const QString& path, qint64 posMs, qint64 durMs);
  qint64 position(const QString& path) const { return positions_.value(path, 0); }
  QStringList resumable(Kind kind) const;  ///< files with a saved position, most recently saved first

  // ---- settings
  QVariant setting(const QString& key, const QVariant& def = {}) const { return settings_.value(key, def); }
  void setSetting(const QString& key, const QVariant& v);

 signals:
  void changed();
  void scanProgress(int processed, int total);
  void scanFinished(int added, int removed);

 private:
  struct Item : MediaItem {
    bool inLibrary = true;
  };
  QString file_;
  QHash<QString, Item> items_;
  QStringList roots_, favourites_, recents_, resumeOrder_;
  QList<Playlist> playlists_;
  QHash<QString, qint64> positions_;
  QVariantMap settings_;
  QTimer saveTimer_;
  // scanning state
  bool scanning_ = false;
  QStringList queue_;
  int total_ = 0, processed_ = 0, added_ = 0;
  QSet<QString> seen_;
  bool pruneAfter_ = false;
  QTimer scanTimer_;
  void startScan(const QStringList& dirs, bool prune);
  void scanBatch();
  void gc();
};

}  // namespace screw::media
