#include "metadata.h"

#include <taglib/attachedpictureframe.h>
#include <taglib/fileref.h>
#include <taglib/flacfile.h>
#include <taglib/id3v2tag.h>
#include <taglib/mp4file.h>
#include <taglib/mp4tag.h>
#include <taglib/mpegfile.h>
#include <taglib/opusfile.h>
#include <taglib/tag.h>
#include <taglib/vorbisfile.h>
#include <taglib/xiphcomment.h>

#include <QDir>
#include <QFileInfo>

namespace screw::media {
namespace {

QString q(const TagLib::String& s) { return QString::fromStdString(s.to8Bit(true)).trimmed(); }

QImage fromBytes(const TagLib::ByteVector& b) {
  QImage img;
  if (!b.isEmpty()) img.loadFromData(reinterpret_cast<const uchar*>(b.data()), static_cast<uint>(b.size()));
  return img;
}

QImage coverFromPictures(const TagLib::List<TagLib::FLAC::Picture*>& pics) {
  QImage fallback;
  for (const auto* p : pics) {
    QImage img = fromBytes(p->data());
    if (img.isNull()) continue;
    if (p->type() == TagLib::FLAC::Picture::FrontCover) return img;
    if (fallback.isNull()) fallback = img;
  }
  return fallback;
}

}  // namespace

bool readMetadata(const QString& path, MediaItem* out) {
  const QFileInfo fi(path);
  if (!fi.isFile() || !fi.isReadable()) return false;
  out->path = fi.absoluteFilePath();
  out->kind = kindForPath(path);
  out->sizeBytes = fi.size();
  out->title = fi.completeBaseName();
  out->artist.clear();
  out->album.clear();
  out->year = out->track = 0;
  out->durationMs = 0;
  TagLib::FileRef f(QFile::encodeName(path).constData(), true, TagLib::AudioProperties::Fast);
  if (!f.isNull()) {
    if (f.tag() != nullptr) {
      const QString t = q(f.tag()->title());
      if (!t.isEmpty()) out->title = t;
      out->artist = q(f.tag()->artist());
      out->album = q(f.tag()->album());
      out->year = static_cast<int>(f.tag()->year());
      out->track = static_cast<int>(f.tag()->track());
    }
    if (f.audioProperties() != nullptr) out->durationMs = f.audioProperties()->lengthInMilliseconds();
  }
  return true;
}

QImage readCover(const QString& path) {
  const QByteArray enc = QFile::encodeName(path);
  const QString ext = QFileInfo(path).suffix().toLower();
  QImage img;
  if (ext == "mp3") {
    TagLib::MPEG::File f(enc.constData());
    if (f.isValid() && f.ID3v2Tag() != nullptr) {
      const auto frames = f.ID3v2Tag()->frameListMap()["APIC"];
      QImage fallback;
      for (auto* fr : frames) {
        auto* pic = dynamic_cast<TagLib::ID3v2::AttachedPictureFrame*>(fr);
        if (pic == nullptr) continue;
        QImage c = fromBytes(pic->picture());
        if (c.isNull()) continue;
        if (pic->type() == TagLib::ID3v2::AttachedPictureFrame::FrontCover) {
          img = c;
          break;
        }
        if (fallback.isNull()) fallback = c;
      }
      if (img.isNull()) img = fallback;
    }
  } else if (ext == "flac") {
    TagLib::FLAC::File f(enc.constData());
    if (f.isValid()) img = coverFromPictures(f.pictureList());
  } else if (ext == "ogg" || ext == "oga") {
    TagLib::Ogg::Vorbis::File f(enc.constData());
    if (f.isValid() && f.tag() != nullptr) img = coverFromPictures(f.tag()->pictureList());
  } else if (ext == "opus") {
    TagLib::Ogg::Opus::File f(enc.constData());
    if (f.isValid() && f.tag() != nullptr) img = coverFromPictures(f.tag()->pictureList());
  } else if (ext == "m4a" || ext == "mp4" || ext == "m4v" || ext == "aac") {
    TagLib::MP4::File f(enc.constData());
    if (f.isValid() && f.tag() != nullptr && f.tag()->contains("covr")) {
      const auto list = f.tag()->item("covr").toCoverArtList();
      if (!list.isEmpty()) img = fromBytes(list.front().data());
    }
  }
  if (!img.isNull()) return img;
  // A cover image sitting next to the files (common for ripped albums).
  const QDir d = QFileInfo(path).absoluteDir();
  for (const char* base : {"cover", "folder", "front", "album", "albumart"})
    for (const char* e : {"jpg", "jpeg", "png"}) {
      const QString p = d.filePath(QString("%1.%2").arg(base, e));
      if (QFileInfo::exists(p)) {
        QImage c(p);
        if (!c.isNull()) return c;
      }
    }
  return {};
}

}  // namespace screw::media
