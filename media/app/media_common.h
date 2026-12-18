#pragma once
// Shared look, glyph icons, cover/thumbnail providers for the SCREW Media Player UI.
#include <QCache>
#include <QIcon>
#include <QLabel>
#include <QMediaPlayer>
#include <QObject>
#include <QPixmap>
#include <QQueue>
#include <QSet>
#include <QTimer>
#include <QVideoSink>

#include "media_types.h"

namespace screw::media_ui {

enum class Glyph { Play, Pause, Stop, Prev, Next, Shuffle, Repeat, RepeatOne, Volume, VolumeLow, Mute, Queue, Fullscreen, ExitFullscreen, More, Heart, HeartFilled, Add, Search, Folder, Trash, Note, Film, Home, Playlist, Gear, Mini, Close, Up, Down, Subtitle, Audio };

QIcon glyphIcon(Glyph g, const QColor& color, int px = 20);
QString styleSheet(bool dark);
QColor accent();

QLabel* heading(const QString& text, int px = 20);
QLabel* muted(const QString& text);
QWidget* emptyState(const QString& title, const QString& detail, QWidget* actions = nullptr);

/// Cover art for audio (embedded picture or folder image), with a generated placeholder; cached.
class CoverCache {
 public:
  static CoverCache& instance();
  /// `key` identifies the album (shared by its tracks); `anyPath` is a file to read the cover from.
  QPixmap cover(const QString& key, const QString& anyPath, const QString& title, int size, qreal dpr);
  static QPixmap placeholder(const QString& seed, const QString& label, int size, qreal dpr, bool video);

 private:
  QCache<QString, QPixmap> cache_{200};
  QSet<QString> none_;  // keys known to have no embedded art
};

/// Video thumbnails: grabs one real frame per video (hidden decoder), stores it in the cache folder.
class Thumbnailer : public QObject {
  Q_OBJECT
 public:
  explicit Thumbnailer(QObject* parent = nullptr);
  ~Thumbnailer() override;
  /// Returns the cached thumbnail, or a null pixmap and queues generation (ready() fires when it exists).
  QPixmap get(const QString& path, int width, qreal dpr);
  static QString cacheDir();

 signals:
  void ready(const QString& path);

 private:
  QQueue<QString> queue_;
  QSet<QString> queued_, failed_;
  QMediaPlayer* player_ = nullptr;
  QVideoSink* sink_ = nullptr;
  QTimer timeout_;
  QString current_;
  bool busy_ = false, seeked_ = false;
  QCache<QString, QPixmap> mem_{150};
  void next();
  void finish(bool ok, const QImage& img);
  QString fileFor(const QString& path) const;
};

}  // namespace screw::media_ui
