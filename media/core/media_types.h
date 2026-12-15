#pragma once
// Shared media types for SCREW Media Player (no GUI dependencies).
#include <QDateTime>
#include <QString>
#include <QStringList>

namespace screw::media {

enum class Kind { Audio, Video, Unknown };

struct MediaItem {
  QString path;  ///< absolute file path (the key of the library)
  Kind kind = Kind::Unknown;
  QString title;  ///< from tags, else the file name without extension
  QString artist, album;
  int year = 0, track = 0;
  qint64 durationMs = 0;  ///< 0 = not known yet (filled in on first playback for containers TagLib cannot read)
  qint64 addedMs = 0;     ///< when it entered the library (ms since epoch)
  qint64 sizeBytes = 0;
};

/// Extensions the player offers. Whether a given file really plays depends on the installed multimedia backend; unsupported or
/// damaged files produce a clear error at playback time.
const QStringList& audioExtensions();
const QStringList& videoExtensions();
Kind kindForPath(const QString& path);
bool isMediaFile(const QString& path);
bool isSubtitleFile(const QString& path);

/// "3:07" or "1:02:09".
QString formatTime(qint64 ms);

}  // namespace screw::media
