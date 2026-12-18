#pragma once

#include <QColor>
#include <QPixmap>
#include <QString>

namespace screw::explorer_app::icons {

enum class Glyph {
  Back, Forward, Up, Refresh, New, Cut, Copy, Paste, Rename, Share, Delete, Sort, View, Filter, More, Pin, Unpin, Panel, Search, ChevronRight,
  ChevronDown, Close, Plus, Home, Gallery, Desktop, Download, Document, Picture, Music, Video, Pc, Drive, Network, Linux, Trash, Star, Extract,
  Compress, Restore, Properties, OpenNew, Terminal, Info, Check, Folder, Warning, Cloud
};

enum class FileKind { Folder, Generic, Text, Image, Audio, Video, Archive, Pdf, Code, Document, Sheet, Slides, Executable, Font, Disk, Link };

/// Monochrome line icon, drawn with QPainter (no icon theme and no image files needed). `px` is the logical size.
QPixmap glyph(Glyph g, int px, const QColor& color, qreal dpr = 1.0);

FileKind classify(const QString& fileName, bool isDirectory);
QString kindName(FileKind k);  ///< "Image", "Archive", ...

/// Coloured file/folder icon. `ext` is the upper-cased extension printed on documents when large enough. `emblem` puts a glyph on a
/// folder (standard folders).
QPixmap fileIcon(FileKind kind, const QString& ext, int px, bool dark, qreal dpr = 1.0, int emblem = -1);
/// Folder icon with a thumbnail peeking out of it (a folder that contains pictures).
QPixmap folderWithPeek(const QImage& thumb, int px, bool dark, qreal dpr = 1.0);
/// A picture thumbnail on a rounded card with a soft border, centred in a px x px square.
QPixmap thumbnailCard(const QImage& img, int px, bool dark, qreal dpr = 1.0);

/// Glyph for a standard place, by the key returned from places::iconKeyFor().
Glyph glyphForKey(const QString& key);
QColor glyphColor(Glyph g, bool dark);

}  // namespace screw::explorer_app::icons
