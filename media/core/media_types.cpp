#include "media_types.h"

#include <QFileInfo>

namespace screw::media {

const QStringList& audioExtensions() {
  static const QStringList e{"mp3", "wav", "flac", "aac", "m4a", "ogg", "oga", "opus", "wma", "aiff", "aif", "ape", "mka", "weba"};
  return e;
}
const QStringList& videoExtensions() {
  static const QStringList e{"mp4", "m4v", "mkv", "avi", "webm", "mov", "wmv", "flv", "mpg", "mpeg", "ogv", "ts", "3gp"};
  return e;
}

Kind kindForPath(const QString& path) {
  const QString s = QFileInfo(path).suffix().toLower();
  if (audioExtensions().contains(s)) return Kind::Audio;
  if (videoExtensions().contains(s)) return Kind::Video;
  return Kind::Unknown;
}

bool isMediaFile(const QString& path) { return kindForPath(path) != Kind::Unknown; }

bool isSubtitleFile(const QString& path) {
  const QString s = QFileInfo(path).suffix().toLower();
  return s == "srt" || s == "vtt";
}

QString formatTime(qint64 ms) {
  if (ms < 0) ms = 0;
  const qint64 s = ms / 1000;
  const qint64 h = s / 3600, m = (s / 60) % 60, sec = s % 60;
  return h > 0 ? QString("%1:%2:%3").arg(h).arg(m, 2, 10, QChar('0')).arg(sec, 2, 10, QChar('0')) : QString("%1:%2").arg(m).arg(sec, 2, 10, QChar('0'));
}

}  // namespace screw::media
