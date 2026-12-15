#include "mime_defaults.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

namespace screw::media_ui {

const QStringList& handledMimeTypes() {
  static const QStringList m{"audio/mpeg", "audio/x-wav", "audio/wav", "audio/flac", "audio/x-flac", "audio/aac", "audio/mp4", "audio/x-m4a", "audio/ogg", "audio/x-vorbis+ogg", "audio/opus", "audio/x-opus+ogg",
                             "audio/x-ms-wma", "audio/x-aiff", "audio/webm", "audio/x-matroska", "video/mp4", "video/x-m4v", "video/x-matroska", "video/x-msvideo", "video/webm", "video/quicktime",
                             "video/x-ms-wmv", "video/x-flv", "video/mpeg", "video/ogg", "video/mp2t", "video/3gpp"};
  return m;
}

QString userMimeAppsFile() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/mimeapps.list"; }

static QString valueIn(const QString& file, const QString& mime) {
  QFile f(file);
  if (!f.open(QIODevice::ReadOnly)) return {};
  bool inDefaults = false;
  const QString prefix = mime + "=";
  while (!f.atEnd()) {
    const QString line = QString::fromUtf8(f.readLine()).trimmed();
    if (line.startsWith('[')) inDefaults = line == "[Default Applications]";
    else if (inDefaults && line.startsWith(prefix)) return line.mid(prefix.size()).section(';', 0, 0);
  }
  return {};
}

QString currentDefault(const QString& mime, const QString& systemFile) {
  const QString u = valueIn(userMimeAppsFile(), mime);
  return u.isEmpty() ? valueIn(systemFile, mime) : u;
}

bool isDefaultPlayer(const QString& id) {
  for (const QString& m : {QString("audio/mpeg"), QString("audio/flac"), QString("video/mp4"), QString("video/x-matroska")})
    if (currentDefault(m) != id) return false;
  return true;
}

bool makeDefaultPlayer(const QString& id, QString* error) {
  const QString path = userMimeAppsFile();
  QStringList lines;
  QFile in(path);
  if (in.open(QIODevice::ReadOnly)) {
    while (!in.atEnd()) lines << QString::fromUtf8(in.readLine()).remove('\n');
    in.close();
  }
  // drop existing entries for our types from [Default Applications] and remember where that section is
  int sec = -1;
  QStringList out;
  bool inDefaults = false;
  for (const QString& l : lines) {
    const QString t = l.trimmed();
    if (t.startsWith('[')) {
      inDefaults = t == "[Default Applications]";
      if (inDefaults) sec = static_cast<int>(out.size());
      out << l;
      continue;
    }
    if (inDefaults) {
      const QString key = t.section('=', 0, 0);
      if (handledMimeTypes().contains(key)) continue;
    }
    out << l;
  }
  QStringList entries;
  for (const QString& m : handledMimeTypes()) entries << m + "=" + id;
  if (sec < 0) {
    if (!out.isEmpty() && !out.last().trimmed().isEmpty()) out << QString();
    out << "[Default Applications]";
    sec = static_cast<int>(out.size()) - 1;
  }
  for (int i = 0; i < entries.size(); ++i) out.insert(sec + 1 + i, entries[i]);
  QDir().mkpath(QFileInfo(path).absolutePath());
  QSaveFile f(path);
  if (!f.open(QIODevice::WriteOnly)) {
    if (error) *error = "Cannot write " + path + ": " + f.errorString();
    return false;
  }
  f.write(out.join('\n').toUtf8() + "\n");
  if (!f.commit()) {
    if (error) *error = "Cannot save " + path + ": " + f.errorString();
    return false;
  }
  return true;
}

}  // namespace screw::media_ui
