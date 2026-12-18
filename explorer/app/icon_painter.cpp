#include "icon_painter.h"

#include <QFileInfo>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>

namespace screw::explorer_app::icons {

namespace {
QPixmap canvas(int px, qreal dpr) {
  QPixmap pm(QSize(px, px) * dpr);
  pm.setDevicePixelRatio(dpr);
  pm.fill(Qt::transparent);
  return pm;
}
QPainterPath line(std::initializer_list<QPointF> pts, bool close = false) {
  QPainterPath p;
  bool first = true;
  for (const QPointF& q : pts) {
    if (first) p.moveTo(q);
    else p.lineTo(q);
    first = false;
  }
  if (close) p.closeSubpath();
  return p;
}
QPainterPath rrect(qreal x, qreal y, qreal w, qreal h, qreal r) {
  QPainterPath p;
  p.addRoundedRect(QRectF(x, y, w, h), r, r);
  return p;
}
QPainterPath circle(qreal cx, qreal cy, qreal r) {
  QPainterPath p;
  p.addEllipse(QPointF(cx, cy), r, r);
  return p;
}
QPainterPath folderPath() {
  QPainterPath p;
  p.moveTo(3, 7);
  p.quadTo(3, 5, 5, 5);
  p.lineTo(9, 5);
  p.lineTo(11, 7.5);
  p.lineTo(19, 7.5);
  p.quadTo(21, 7.5, 21, 9.5);
  p.lineTo(21, 17);
  p.quadTo(21, 19, 19, 19);
  p.lineTo(5, 19);
  p.quadTo(3, 19, 3, 17);
  p.closeSubpath();
  return p;
}
}  // namespace

QPixmap glyph(Glyph g, int px, const QColor& color, qreal dpr) {
  QPixmap pm = canvas(px, dpr);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  p.scale(px / 24.0, px / 24.0);
  QPen pen(color, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  p.setPen(pen);
  p.setBrush(Qt::NoBrush);
  auto fill = [&](const QPainterPath& path) { p.setBrush(color); p.drawPath(path); p.setBrush(Qt::NoBrush); };
  switch (g) {
    case Glyph::Back: p.drawPath(line({{19, 12}, {5, 12}})); p.drawPath(line({{11, 5.5}, {4.5, 12}, {11, 18.5}})); break;
    case Glyph::Forward: p.drawPath(line({{5, 12}, {19, 12}})); p.drawPath(line({{13, 5.5}, {19.5, 12}, {13, 18.5}})); break;
    case Glyph::Up: p.drawPath(line({{12, 19}, {12, 5}})); p.drawPath(line({{5.5, 11}, {12, 4.5}, {18.5, 11}})); break;
    case Glyph::Refresh: {
      QPainterPath a;
      a.arcMoveTo(QRectF(5, 5, 14, 14), 40);
      a.arcTo(QRectF(5, 5, 14, 14), 40, 280);
      p.drawPath(a);
      p.drawPath(line({{18.5, 3.5}, {18.8, 8.2}, {14.2, 8.6}}));
      break;
    }
    case Glyph::New: p.drawPath(line({{12, 5}, {12, 19}})); p.drawPath(line({{5, 12}, {19, 12}})); break;
    case Glyph::Plus: p.drawPath(line({{12, 6}, {12, 18}})); p.drawPath(line({{6, 12}, {18, 12}})); break;
    case Glyph::Cut:
      p.drawPath(circle(7, 17, 2.8)); p.drawPath(circle(17, 17, 2.8)); p.drawPath(line({{8.5, 14.6}, {17, 3.5}})); p.drawPath(line({{15.5, 14.6}, {7, 3.5}}));
      break;
    case Glyph::Copy: p.drawPath(rrect(8.5, 8.5, 11, 11, 2)); p.drawPath(line({{15.5, 8.5}, {15.5, 6.5}, {13.5, 4.5}, {6.5, 4.5}, {4.5, 6.5}, {4.5, 13.5}, {6.5, 15.5}, {8.5, 15.5}})); break;
    case Glyph::Paste: p.drawPath(rrect(5, 5.5, 14, 15, 2)); p.drawPath(rrect(9, 3.5, 6, 4, 1.4)); break;
    case Glyph::Rename: p.drawPath(line({{4, 20}, {4, 16}, {16, 4}, {20, 8}, {8, 20}}, true)); p.drawPath(line({{13, 7}, {17, 11}})); break;
    case Glyph::Share: p.drawPath(line({{12, 15}, {12, 4}})); p.drawPath(line({{7.5, 8}, {12, 3.5}, {16.5, 8}})); p.drawPath(line({{6, 11}, {5, 11}, {5, 19}, {19, 19}, {19, 11}, {18, 11}})); break;
    case Glyph::Delete: p.drawPath(line({{4.5, 7}, {19.5, 7}})); p.drawPath(line({{9, 7}, {9, 4.5}, {15, 4.5}, {15, 7}})); p.drawPath(line({{6.5, 7}, {7.5, 19.5}, {16.5, 19.5}, {17.5, 7}})); p.drawPath(line({{10.2, 10.5}, {10.2, 16}})); p.drawPath(line({{13.8, 10.5}, {13.8, 16}})); break;
    case Glyph::Sort: p.drawPath(line({{7, 4.5}, {7, 19}})); p.drawPath(line({{3.5, 15.5}, {7, 19.5}, {10.5, 15.5}})); p.drawPath(line({{15, 6}, {21, 6}})); p.drawPath(line({{15, 11}, {19, 11}})); p.drawPath(line({{15, 16}, {17.5, 16}})); break;
    case Glyph::View: p.drawPath(rrect(4, 4, 7, 7, 1.5)); p.drawPath(rrect(13, 4, 7, 7, 1.5)); p.drawPath(rrect(4, 13, 7, 7, 1.5)); p.drawPath(rrect(13, 13, 7, 7, 1.5)); break;
    case Glyph::Filter: p.drawPath(line({{4, 5.5}, {20, 5.5}, {14, 12.5}, {14, 19}, {10, 17}, {10, 12.5}}, true)); break;
    case Glyph::More: fill(circle(5.5, 12, 1.7)); fill(circle(12, 12, 1.7)); fill(circle(18.5, 12, 1.7)); break;
    case Glyph::Pin: p.drawPath(line({{9, 4}, {15, 4}, {14.2, 10}, {17.5, 13}, {6.5, 13}, {9.8, 10}}, true)); p.drawPath(line({{12, 13}, {12, 20}})); break;
    case Glyph::Unpin: p.drawPath(line({{9, 4}, {15, 4}, {14.2, 10}, {17.5, 13}, {6.5, 13}, {9.8, 10}}, true)); p.drawPath(line({{12, 13}, {12, 20}})); p.drawPath(line({{4, 4}, {20, 20}})); break;
    case Glyph::Panel: p.drawPath(rrect(3.5, 4.5, 17, 15, 2.5)); p.drawPath(line({{14.5, 4.5}, {14.5, 19.5}})); break;
    case Glyph::Search: p.drawPath(circle(10.5, 10.5, 6)); p.drawPath(line({{15, 15}, {20, 20}})); break;
    case Glyph::ChevronRight: p.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)); p.drawPath(line({{9, 5.5}, {15.5, 12}, {9, 18.5}})); break;
    case Glyph::ChevronDown: p.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)); p.drawPath(line({{5.5, 9}, {12, 15.5}, {18.5, 9}})); break;
    case Glyph::Close: p.drawPath(line({{6, 6}, {18, 18}})); p.drawPath(line({{18, 6}, {6, 18}})); break;
    case Glyph::Home: p.drawPath(line({{3.5, 11.5}, {12, 4}, {20.5, 11.5}})); p.drawPath(line({{6, 10}, {6, 20}, {10.5, 20}, {10.5, 14.5}, {13.5, 14.5}, {13.5, 20}, {18, 20}, {18, 10}})); break;
    case Glyph::Gallery: p.drawPath(rrect(3.5, 4.5, 17, 15, 2.5)); p.drawPath(circle(9, 10, 1.6)); p.drawPath(line({{4, 17.5}, {9.5, 12.5}, {13, 15.5}, {16, 12.5}, {20, 16.5}})); break;
    case Glyph::Desktop: p.drawPath(rrect(3.5, 4.5, 17, 11.5, 2)); p.drawPath(line({{9, 20}, {15, 20}})); p.drawPath(line({{12, 16}, {12, 20}})); break;
    case Glyph::Download: p.drawPath(line({{12, 4}, {12, 15}})); p.drawPath(line({{7.5, 10.5}, {12, 15}, {16.5, 10.5}})); p.drawPath(line({{5, 19.5}, {19, 19.5}})); break;
    case Glyph::Document: p.drawPath(line({{6, 3.5}, {14, 3.5}, {19, 8.5}, {19, 20.5}, {6, 20.5}}, true)); p.drawPath(line({{14, 3.5}, {14, 8.5}, {19, 8.5}})); p.drawPath(line({{9, 13}, {16, 13}})); p.drawPath(line({{9, 16.5}, {14, 16.5}})); break;
    case Glyph::Picture: p.drawPath(rrect(3.5, 4.5, 17, 15, 2.5)); p.drawPath(circle(9, 10, 1.6)); p.drawPath(line({{4, 17.5}, {9.5, 12.5}, {13, 15.5}, {16, 12.5}, {20, 16.5}})); break;
    case Glyph::Music: p.drawPath(line({{9, 17}, {9, 5.5}, {19, 3.5}, {19, 15}})); p.drawPath(circle(6.8, 17.3, 2.5)); p.drawPath(circle(16.8, 15.3, 2.5)); break;
    case Glyph::Video: p.drawPath(rrect(3.5, 5.5, 17, 13, 2.5)); fill(line({{10.5, 9}, {15.5, 12}, {10.5, 15}}, true)); break;
    case Glyph::Pc: p.drawPath(rrect(3.5, 4.5, 17, 11.5, 2)); p.drawPath(line({{8, 20}, {16, 20}})); p.drawPath(line({{12, 16}, {12, 20}})); break;
    case Glyph::Drive: p.drawPath(rrect(3.5, 8, 17, 9, 2.5)); fill(circle(17, 12.5, 1.1)); p.drawPath(line({{6.5, 12.5}, {11.5, 12.5}})); break;
    case Glyph::Network: p.drawPath(circle(12, 12, 8)); p.drawPath(line({{4, 12}, {20, 12}})); { QPainterPath e; e.addEllipse(QPointF(12, 12), 3.6, 8); p.drawPath(e); } break;
    case Glyph::Linux: p.drawPath(rrect(3.5, 4.5, 17, 15, 2.5)); p.drawPath(line({{7, 9.5}, {10.5, 12}, {7, 14.5}})); p.drawPath(line({{12.5, 15}, {17, 15}})); break;
    case Glyph::Terminal: p.drawPath(rrect(3.5, 4.5, 17, 15, 2.5)); p.drawPath(line({{7, 9.5}, {10.5, 12}, {7, 14.5}})); p.drawPath(line({{12.5, 15}, {17, 15}})); break;
    case Glyph::Trash: p.drawPath(line({{4.5, 7}, {19.5, 7}})); p.drawPath(line({{9, 7}, {9, 4.5}, {15, 4.5}, {15, 7}})); p.drawPath(line({{6.5, 7}, {7.5, 19.5}, {16.5, 19.5}, {17.5, 7}})); break;
    case Glyph::Star: p.drawPath(line({{12, 3.8}, {14.5, 9.2}, {20.4, 9.9}, {16, 13.9}, {17.3, 19.7}, {12, 16.7}, {6.7, 19.7}, {8, 13.9}, {3.6, 9.9}, {9.5, 9.2}}, true)); break;
    case Glyph::Extract: p.drawPath(rrect(4, 4, 16, 16, 2.5)); p.drawPath(line({{12, 8}, {12, 16}})); p.drawPath(line({{8.5, 12.5}, {12, 16}, {15.5, 12.5}})); break;
    case Glyph::Compress: p.drawPath(rrect(4, 4, 16, 16, 2.5)); p.drawPath(line({{12, 4}, {12, 9}})); p.drawPath(line({{10, 11}, {14, 11}})); p.drawPath(line({{10, 14}, {14, 14}})); p.drawPath(line({{10, 17}, {14, 17}})); break;
    case Glyph::Restore: p.drawPath(line({{4.5, 9}, {4.5, 4.5}, {9, 4.5}})); { QPainterPath a; a.arcMoveTo(QRectF(4.5, 4.5, 15, 15), 130); a.arcTo(QRectF(4.5, 4.5, 15, 15), 130, 230); p.drawPath(a); } break;
    case Glyph::Properties: p.drawPath(rrect(4, 4, 16, 16, 3)); p.drawPath(line({{8, 9}, {16, 9}})); p.drawPath(line({{8, 12.5}, {16, 12.5}})); p.drawPath(line({{8, 16}, {12.5, 16}})); break;
    case Glyph::OpenNew: p.drawPath(line({{13, 4.5}, {19.5, 4.5}, {19.5, 11}})); p.drawPath(line({{19.5, 4.5}, {11, 13}})); p.drawPath(line({{16.5, 14.5}, {16.5, 19.5}, {4.5, 19.5}, {4.5, 7.5}, {9.5, 7.5}})); break;
    case Glyph::Info: p.drawPath(circle(12, 12, 8.5)); p.drawPath(line({{12, 11}, {12, 16.5}})); fill(circle(12, 7.8, 1.1)); break;
    case Glyph::Check: p.setPen(QPen(color, 2.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)); p.drawPath(line({{5, 12.5}, {10, 17.5}, {19, 7}})); break;
    case Glyph::Folder: p.drawPath(folderPath()); break;
    case Glyph::Warning: p.drawPath(line({{12, 4}, {21, 19.5}, {3, 19.5}}, true)); p.drawPath(line({{12, 10}, {12, 14.5}})); fill(circle(12, 17, 0.9)); break;
    case Glyph::Cloud: { QPainterPath c; c.moveTo(7, 18.5); c.cubicTo(3, 18.5, 3, 12, 8, 12); c.cubicTo(8.5, 7, 16, 6.5, 16.5, 12); c.cubicTo(21.5, 12, 21.5, 18.5, 17, 18.5); c.closeSubpath(); p.drawPath(c); break; }
  }
  return pm;
}

Glyph glyphForKey(const QString& k) {
  if (k == "desktop") return Glyph::Desktop;
  if (k == "downloads") return Glyph::Download;
  if (k == "documents") return Glyph::Document;
  if (k == "pictures") return Glyph::Picture;
  if (k == "music") return Glyph::Music;
  if (k == "videos") return Glyph::Video;
  return Glyph::Folder;
}

QColor glyphColor(Glyph g, bool dark) {
  auto c = [&](const char* light, const char* darkc) { return QColor(dark ? darkc : light); };
  switch (g) {
    case Glyph::Home: return c("#B8740A", "#F5B94C");
    case Glyph::Gallery: case Glyph::Picture: return c("#0B7A75", "#4FD1C5");
    case Glyph::Desktop: return c("#0067C0", "#60CDFF");
    case Glyph::Download: return c("#107C10", "#6CCB5F");
    case Glyph::Document: return c("#5B6B7F", "#9FB3C8");
    case Glyph::Music: return c("#C2410C", "#FB923C");
    case Glyph::Video: return c("#7E22CE", "#C084FC");
    case Glyph::Pc: case Glyph::Drive: return c("#0067C0", "#60CDFF");
    case Glyph::Network: return c("#0891B2", "#22D3EE");
    case Glyph::Linux: return c("#374151", "#D1D5DB");
    case Glyph::Trash: return c("#5F6368", "#A6A6A6");
    case Glyph::Star: return c("#B8740A", "#F5B94C");
    case Glyph::Folder: return c("#B8740A", "#F5B94C");
    default: return c("#444444", "#DDDDDD");
  }
}

FileKind classify(const QString& name, bool isDir) {
  if (isDir) return FileKind::Folder;
  const QString ext = QFileInfo(name).suffix().toLower();
  static const QStringList image = {"png", "jpg", "jpeg", "gif", "bmp", "webp", "svg", "ico", "tif", "tiff", "avif", "heic", "xpm", "ppm", "pgm", "pbm"};
  static const QStringList audio = {"mp3", "wav", "flac", "ogg", "oga", "opus", "m4a", "aac", "wma", "mid", "midi"};
  static const QStringList video = {"mp4", "mkv", "webm", "avi", "mov", "wmv", "flv", "m4v", "mpg", "mpeg", "ogv"};
  static const QStringList arc = {"zip", "tar", "gz", "tgz", "bz2", "xz", "7z", "rar", "zst", "deb", "rpm", "iso", "jar", "apk", "cab"};
  static const QStringList code = {"c", "cpp", "cc", "cxx", "h", "hpp", "py", "js", "ts", "tsx", "jsx", "java", "rs", "go", "sh", "bash", "html", "htm", "css", "json", "xml",
                                   "yml", "yaml", "toml", "cmake", "lua", "php", "rb", "sql", "qml", "ui", "md", "ini", "conf", "service"};
  static const QStringList doc = {"doc", "docx", "odt", "rtf", "pages"};
  static const QStringList sheet = {"xls", "xlsx", "ods", "csv", "tsv"};
  static const QStringList slides = {"ppt", "pptx", "odp", "key"};
  static const QStringList font = {"ttf", "otf", "woff", "woff2"};
  if (image.contains(ext)) return FileKind::Image;
  if (audio.contains(ext)) return FileKind::Audio;
  if (video.contains(ext)) return FileKind::Video;
  if (arc.contains(ext)) return FileKind::Archive;
  if (ext == "pdf") return FileKind::Pdf;
  if (ext == "txt" || ext == "log" || ext == "text") return FileKind::Text;
  if (code.contains(ext)) return FileKind::Code;
  if (doc.contains(ext)) return FileKind::Document;
  if (sheet.contains(ext)) return FileKind::Sheet;
  if (slides.contains(ext)) return FileKind::Slides;
  if (font.contains(ext)) return FileKind::Font;
  if (ext == "exe" || ext == "msi" || ext == "appimage" || ext == "run" || ext == "bin") return FileKind::Executable;
  return FileKind::Generic;
}

QString kindName(FileKind k) {
  switch (k) {
    case FileKind::Folder: return "File folder";
    case FileKind::Text: return "Text";
    case FileKind::Image: return "Image";
    case FileKind::Audio: return "Audio";
    case FileKind::Video: return "Video";
    case FileKind::Archive: return "Archive";
    case FileKind::Pdf: return "PDF document";
    case FileKind::Code: return "Source / markup";
    case FileKind::Document: return "Document";
    case FileKind::Sheet: return "Spreadsheet";
    case FileKind::Slides: return "Presentation";
    case FileKind::Executable: return "Application";
    case FileKind::Font: return "Font";
    case FileKind::Disk: return "Drive";
    case FileKind::Link: return "Link";
    case FileKind::Generic: return "File";
  }
  return "File";
}

namespace {
QColor kindColor(FileKind k) {
  switch (k) {
    case FileKind::Text: return QColor("#6B7A90");
    case FileKind::Image: return QColor("#12A594");
    case FileKind::Audio: return QColor("#EA7A2A");
    case FileKind::Video: return QColor("#8E4EC6");
    case FileKind::Archive: return QColor("#C99A1C");
    case FileKind::Pdf: return QColor("#D93D3D");
    case FileKind::Code: return QColor("#3E63DD");
    case FileKind::Document: return QColor("#2B6CD4");
    case FileKind::Sheet: return QColor("#2E9E4F");
    case FileKind::Slides: return QColor("#E5632A");
    case FileKind::Executable: return QColor("#4B5563");
    case FileKind::Font: return QColor("#9B5DE5");
    default: return QColor("#8B95A5");
  }
}
void drawFolder(QPainter& p, bool dark, int emblem) {
  const QColor back = dark ? QColor("#C9922B") : QColor("#E8A93A"), front1 = dark ? QColor("#F7CB6B") : QColor("#FFD36E"), front2 = dark ? QColor("#E5A93B") : QColor("#F6B73C");
  QPainterPath bp;
  bp.moveTo(2.2, 6.2); bp.quadTo(2.2, 4.4, 4, 4.4); bp.lineTo(9.3, 4.4); bp.lineTo(11.3, 6.6); bp.lineTo(20, 6.6); bp.quadTo(21.8, 6.6, 21.8, 8.4); bp.lineTo(21.8, 18); bp.quadTo(21.8, 19.6, 20.2, 19.6); bp.lineTo(3.8, 19.6); bp.quadTo(2.2, 19.6, 2.2, 18); bp.closeSubpath();
  p.setPen(Qt::NoPen);
  p.setBrush(back);
  p.drawPath(bp);
  QLinearGradient g(0, 8, 0, 19.6);
  g.setColorAt(0, front1);
  g.setColorAt(1, front2);
  p.setBrush(g);
  p.drawRoundedRect(QRectF(2.2, 8.6, 19.6, 11), 1.8, 1.8);
  if (emblem >= 0) {
    // Standard folders carry a small white line glyph on the front.
    QPixmap e = glyph(static_cast<Glyph>(emblem), 24, QColor(255, 255, 255, 235), 3.0);
    p.drawPixmap(QRectF(7.5, 9.8, 9, 9), e, QRectF(0, 0, e.width(), e.height()));
  }
}
}  // namespace

QPixmap fileIcon(FileKind kind, const QString& ext, int px, bool dark, qreal dpr, int emblem) {
  QPixmap pm = canvas(px, dpr);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  p.setRenderHint(QPainter::TextAntialiasing);
  p.scale(px / 24.0, px / 24.0);
  if (kind == FileKind::Folder) {
    drawFolder(p, dark, emblem);
    return pm;
  }
  if (kind == FileKind::Disk) {
    p.setPen(Qt::NoPen);
    p.setBrush(dark ? QColor("#4B5563") : QColor("#9AA3B2"));
    p.drawRoundedRect(QRectF(2.5, 8, 19, 9.5), 2.4, 2.4);
    p.setBrush(dark ? QColor("#6B7280") : QColor("#C3CAD6"));
    p.drawRoundedRect(QRectF(2.5, 8, 19, 4.6), 2.4, 2.4);
    p.setBrush(QColor("#34D399"));
    p.drawEllipse(QPointF(18.2, 14.8), 1, 1);
    return pm;
  }
  // Page with a folded corner and a coloured band.
  const QColor accent = kindColor(kind);
  QPainterPath page;
  page.moveTo(5.5, 2.8); page.lineTo(14.2, 2.8); page.lineTo(19.2, 7.8); page.lineTo(19.2, 20.2); page.quadTo(19.2, 21.2, 18.2, 21.2); page.lineTo(5.5, 21.2);
  page.quadTo(4.5, 21.2, 4.5, 20.2); page.lineTo(4.5, 3.8); page.quadTo(4.5, 2.8, 5.5, 2.8); page.closeSubpath();
  p.setPen(QPen(dark ? QColor("#555B66") : QColor("#C9CFD9"), 0.8));
  p.setBrush(dark ? QColor("#3A3F49") : QColor("#FFFFFF"));
  p.drawPath(page);
  p.setPen(Qt::NoPen);
  p.setBrush(dark ? QColor("#4A505C") : QColor("#E3E7EE"));
  p.drawPath(line({{14.2, 2.8}, {14.2, 6.8}, {15.2, 7.8}, {19.2, 7.8}}, true));
  p.setBrush(accent);
  p.drawRoundedRect(QRectF(4.5, 13.2, 14.7, 6.4), 1.2, 1.2);
  if (px >= 40 && kind != FileKind::Generic) {
    p.setPen(Qt::white);
    QFont f;
    f.setBold(true);
    f.setPixelSize(4);
    p.setFont(f);
    const QString label = ext.isEmpty() ? kindName(kind).left(4).toUpper() : ext.left(4).toUpper();
    p.drawText(QRectF(4.5, 13.2, 14.7, 6.4), Qt::AlignCenter, label);
  } else if (kind != FileKind::Generic) {
    p.setPen(QPen(Qt::white, 0.9, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(7.5, 16.4), QPointF(16.2, 16.4));
  }
  if (px >= 56) {  // upper area of the page: a few text lines
    p.setPen(QPen(dark ? QColor("#6B7280") : QColor("#CBD2DC"), 0.9, Qt::SolidLine, Qt::RoundCap));
    for (int i = 0; i < 3; ++i) p.drawLine(QPointF(7.2, 9.2 + i * 1.6), QPointF(i == 2 ? 11.5 : 12.8, 9.2 + i * 1.6));
  }
  return pm;
}

QPixmap folderWithPeek(const QImage& thumb, int px, bool dark, qreal dpr) {
  QPixmap pm = fileIcon(FileKind::Folder, {}, px, dark, dpr);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  p.setRenderHint(QPainter::SmoothPixmapTransform);
  // Redraw the front panel over a picture that rises out of the folder.
  const qreal s = px / 24.0;
  p.save();
  p.scale(s, s);
  QPainterPath clip;
  clip.addRoundedRect(QRectF(5.2, 4.2, 13.6, 10), 1.2, 1.2);
  p.setClipPath(clip);
  const QSize target(static_cast<int>(13.6 * s * dpr), static_cast<int>(10 * s * dpr));
  QImage scaled = thumb.scaled(target, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
  QImage cropped = scaled.copy((scaled.width() - target.width()) / 2, (scaled.height() - target.height()) / 2, target.width(), target.height());
  cropped.setDevicePixelRatio(dpr);
  p.drawImage(QRectF(5.2, 4.2, 13.6, 10), cropped);
  p.restore();
  // Front of the folder again.
  p.save();
  p.scale(s, s);
  p.setPen(Qt::NoPen);
  QLinearGradient g(0, 9.6, 0, 19.6);
  g.setColorAt(0, dark ? QColor("#F7CB6B") : QColor("#FFD36E"));
  g.setColorAt(1, dark ? QColor("#E5A93B") : QColor("#F6B73C"));
  p.setBrush(g);
  p.drawRoundedRect(QRectF(2.2, 10, 19.6, 9.6), 1.8, 1.8);
  p.restore();
  return pm;
}

QPixmap thumbnailCard(const QImage& img, int px, bool dark, qreal dpr) {
  QPixmap pm = canvas(px, dpr);
  if (img.isNull()) return pm;
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  p.setRenderHint(QPainter::SmoothPixmapTransform);
  const QSizeF box(px - 2, px - 2);
  QSizeF sz = QSizeF(img.size()).scaled(box, Qt::KeepAspectRatio);
  const QRectF r((px - sz.width()) / 2, (px - sz.height()) / 2, sz.width(), sz.height());
  QPainterPath clip;
  clip.addRoundedRect(r, 5, 5);
  p.setClipPath(clip);
  p.drawImage(r, img);
  p.setClipping(false);
  p.setPen(QPen(dark ? QColor(255, 255, 255, 40) : QColor(0, 0, 0, 40), 1));
  p.setBrush(Qt::NoBrush);
  p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 5, 5);
  return pm;
}

}  // namespace screw::explorer_app::icons
