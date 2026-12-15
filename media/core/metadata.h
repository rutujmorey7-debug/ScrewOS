#pragma once
#include <QImage>

#include "media_types.h"

namespace screw::media {

/// Reads tags and duration with TagLib. Returns false only when the file cannot be opened at all; files TagLib does not
/// understand (e.g. Matroska, AVI) still yield a usable item (file name as title, unknown duration).
bool readMetadata(const QString& path, MediaItem* out);

/// Embedded cover art (ID3 APIC, FLAC/Vorbis/Opus pictures, MP4 covr) or a cover/folder/front image next to the file. Null if none.
QImage readCover(const QString& path);

}  // namespace screw::media
