#include "media_common.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <QVideoFrame>

#include "metadata.h"

namespace screw::media_ui {

QColor accent() { return QColor("#5b8cff"); }

// ---------------------------------------------------------------- glyphs

QIcon glyphIcon(Glyph g, const QColor& color, int px) {
  const int S = px * 2;
  QPixmap pm(S, S);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  p.scale(S / 24.0, S / 24.0);
  QPen pen(color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  p.setPen(Qt::NoPen);
  p.setBrush(color);
  auto stroke = [&] {
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
  };
  auto fill = [&] {
    p.setPen(Qt::NoPen);
    p.setBrush(color);
  };
  auto tri = [&](qreal x0, qreal x1, qreal y0, qreal y1, bool left) {
    QPainterPath t;
    if (left) {
      t.moveTo(x1, y0);
      t.lineTo(x0, (y0 + y1) / 2);
      t.lineTo(x1, y1);
    } else {
      t.moveTo(x0, y0);
      t.lineTo(x1, (y0 + y1) / 2);
      t.lineTo(x0, y1);
    }
    t.closeSubpath();
    p.drawPath(t);
  };
  switch (g) {
    case Glyph::Play: fill(); tri(7, 19, 4.5, 19.5, false); break;
    case Glyph::Pause: fill(); p.drawRoundedRect(QRectF(6.5, 5, 4, 14), 1.2, 1.2); p.drawRoundedRect(QRectF(13.5, 5, 4, 14), 1.2, 1.2); break;
    case Glyph::Stop: fill(); p.drawRoundedRect(QRectF(6, 6, 12, 12), 2, 2); break;
    case Glyph::Prev: fill(); p.drawRect(QRectF(5.5, 5.5, 2.2, 13)); tri(8, 19, 5.5, 18.5, true); break;
    case Glyph::Next: fill(); p.drawRect(QRectF(16.3, 5.5, 2.2, 13)); tri(5, 16, 5.5, 18.5, false); break;
    case Glyph::Shuffle:
      stroke();
      p.drawPolyline(QPolygonF{QPointF(3, 7), QPointF(7, 7), QPointF(15, 17), QPointF(20, 17)});
      p.drawPolyline(QPolygonF{QPointF(3, 17), QPointF(7, 17), QPointF(10, 13.5)});
      p.drawPolyline(QPolygonF{QPointF(13, 10.5), QPointF(15, 7), QPointF(20, 7)});
      p.drawPolyline(QPolygonF{QPointF(17.5, 4.5), QPointF(20, 7), QPointF(17.5, 9.5)});
      p.drawPolyline(QPolygonF{QPointF(17.5, 14.5), QPointF(20, 17), QPointF(17.5, 19.5)});
      break;
    case Glyph::Repeat:
    case Glyph::RepeatOne:
      stroke();
      p.drawPolyline(QPolygonF{QPointF(4, 11), QPointF(4, 8), QPointF(7, 6), QPointF(19, 6)});
      p.drawPolyline(QPolygonF{QPointF(16.5, 3.5), QPointF(19, 6), QPointF(16.5, 8.5)});
      p.drawPolyline(QPolygonF{QPointF(20, 13), QPointF(20, 16), QPointF(17, 18), QPointF(5, 18)});
      p.drawPolyline(QPolygonF{QPointF(7.5, 15.5), QPointF(5, 18), QPointF(7.5, 20.5)});
      if (g == Glyph::RepeatOne) {
        QFont f;
        f.setPixelSize(9);
        f.setBold(true);
        p.setFont(f);
        p.setPen(color);
        p.drawText(QRectF(8, 8.2, 8, 8), Qt::AlignCenter, "1");
      }
      break;
    case Glyph::Volume:
    case Glyph::VolumeLow:
    case Glyph::Mute: {
      fill();
      QPainterPath s;
      s.moveTo(4, 9.5);
      s.lineTo(8, 9.5);
      s.lineTo(12.5, 5.5);
      s.lineTo(12.5, 18.5);
      s.lineTo(8, 14.5);
      s.lineTo(4, 14.5);
      s.closeSubpath();
      p.drawPath(s);
      stroke();
      if (g == Glyph::Mute) {
        p.drawLine(QPointF(15.5, 9.5), QPointF(20.5, 14.5));
        p.drawLine(QPointF(20.5, 9.5), QPointF(15.5, 14.5));
      } else {
        p.drawArc(QRectF(9, 8, 9, 8), -50 * 16, 100 * 16);
        if (g == Glyph::Volume) p.drawArc(QRectF(7, 5, 14, 14), -50 * 16, 100 * 16);
      }
      break;
    }
    case Glyph::Queue:
      stroke();
      p.drawLine(QPointF(4, 7), QPointF(15, 7));
      p.drawLine(QPointF(4, 12), QPointF(15, 12));
      p.drawLine(QPointF(4, 17), QPointF(10, 17));
      fill();
      tri(14, 21, 13.5, 20.5, false);
      break;
    case Glyph::Fullscreen:
      stroke();
      p.drawPolyline(QPolygonF{QPointF(4, 9), QPointF(4, 4), QPointF(9, 4)});
      p.drawPolyline(QPolygonF{QPointF(15, 4), QPointF(20, 4), QPointF(20, 9)});
      p.drawPolyline(QPolygonF{QPointF(20, 15), QPointF(20, 20), QPointF(15, 20)});
      p.drawPolyline(QPolygonF{QPointF(9, 20), QPointF(4, 20), QPointF(4, 15)});
      break;
    case Glyph::ExitFullscreen:
      stroke();
      p.drawPolyline(QPolygonF{QPointF(9, 4), QPointF(9, 9), QPointF(4, 9)});
      p.drawPolyline(QPolygonF{QPointF(20, 9), QPointF(15, 9), QPointF(15, 4)});
      p.drawPolyline(QPolygonF{QPointF(15, 20), QPointF(15, 15), QPointF(20, 15)});
      p.drawPolyline(QPolygonF{QPointF(4, 15), QPointF(9, 15), QPointF(9, 20)});
      break;
    case Glyph::More:
      fill();
      for (int i = 0; i < 3; ++i) p.drawEllipse(QPointF(5.5 + i * 6.5, 12), 1.8, 1.8);
      break;
    case Glyph::Heart:
    case Glyph::HeartFilled: {
      QPainterPath h;
      h.moveTo(12, 20);
      h.cubicTo(3, 14, 3, 7, 7.5, 5.5);
      h.cubicTo(10, 4.7, 11.6, 6.2, 12, 7.5);
      h.cubicTo(12.4, 6.2, 14, 4.7, 16.5, 5.5);
      h.cubicTo(21, 7, 21, 14, 12, 20);
      if (g == Glyph::HeartFilled) {
        fill();
        p.drawPath(h);
      } else {
        stroke();
        p.drawPath(h);
      }
      break;
    }
    case Glyph::Add:
      stroke();
      p.drawLine(QPointF(12, 5), QPointF(12, 19));
      p.drawLine(QPointF(5, 12), QPointF(19, 12));
      break;
    case Glyph::Search:
      stroke();
      p.drawEllipse(QPointF(10.5, 10.5), 5.5, 5.5);
      p.drawLine(QPointF(14.6, 14.6), QPointF(19.5, 19.5));
      break;
    case Glyph::Folder: {
      stroke();
      QPainterPath f;
      f.moveTo(3.5, 7);
      f.lineTo(9, 7);
      f.lineTo(11, 9);
      f.lineTo(20.5, 9);
      f.lineTo(20.5, 18.5);
      f.lineTo(3.5, 18.5);
      f.closeSubpath();
      p.drawPath(f);
      break;
    }
    case Glyph::Trash:
      stroke();
      p.drawLine(QPointF(4.5, 7), QPointF(19.5, 7));
      p.drawPolyline(QPolygonF{QPointF(9, 7), QPointF(9, 4.5), QPointF(15, 4.5), QPointF(15, 7)});
      p.drawPolyline(QPolygonF{QPointF(6.5, 7), QPointF(7.5, 19.5), QPointF(16.5, 19.5), QPointF(17.5, 7)});
      break;
    case Glyph::Note:
      fill();
      p.drawEllipse(QPointF(8, 17.5), 3.4, 2.8);
      p.drawRect(QRectF(10.5, 5, 2, 12.5));
      {
        QPainterPath fl;
        fl.moveTo(12.5, 5);
        fl.cubicTo(15, 6, 18, 7, 18, 11);
        fl.cubicTo(16.5, 9, 14.5, 8.8, 12.5, 8.8);
        fl.closeSubpath();
        p.drawPath(fl);
      }
      break;
    case Glyph::Film:
      stroke();
      p.drawRoundedRect(QRectF(4, 5, 16, 14), 2, 2);
      p.drawLine(QPointF(8, 5), QPointF(8, 19));
      p.drawLine(QPointF(16, 5), QPointF(16, 19));
      fill();
      tri(10.3, 14, 9.5, 14.5, false);
      break;
    case Glyph::Home:
      stroke();
      p.drawPolyline(QPolygonF{QPointF(3.5, 11.5), QPointF(12, 4), QPointF(20.5, 11.5)});
      p.drawPolyline(QPolygonF{QPointF(6, 10), QPointF(6, 19.5), QPointF(18, 19.5), QPointF(18, 10)});
      break;
    case Glyph::Playlist:
      stroke();
      p.drawLine(QPointF(4, 7), QPointF(16, 7));
      p.drawLine(QPointF(4, 12), QPointF(16, 12));
      p.drawLine(QPointF(4, 17), QPointF(11, 17));
      fill();
      p.drawEllipse(QPointF(17.5, 16.5), 2.6, 2.2);
      p.drawRect(QRectF(19.1, 8.5, 1.6, 8));
      break;
    case Glyph::Gear:
      stroke();
      p.drawEllipse(QPointF(12, 12), 3.2, 3.2);
      for (int i = 0; i < 8; ++i) {
        p.save();
        p.translate(12, 12);
        p.rotate(i * 45.0);
        p.drawLine(QPointF(0, -6.3), QPointF(0, -9));
        p.restore();
      }
      p.drawEllipse(QPointF(12, 12), 6.3, 6.3);
      break;
    case Glyph::Mini:
      stroke();
      p.drawRoundedRect(QRectF(3.5, 5.5, 17, 13), 2, 2);
      fill();
      p.drawRoundedRect(QRectF(11.5, 11, 7, 5), 1, 1);
      break;
    case Glyph::Close:
      stroke();
      p.drawLine(QPointF(6, 6), QPointF(18, 18));
      p.drawLine(QPointF(18, 6), QPointF(6, 18));
      break;
    case Glyph::Up:
      stroke();
      p.drawPolyline(QPolygonF{QPointF(6, 14.5), QPointF(12, 8.5), QPointF(18, 14.5)});
      break;
    case Glyph::Down:
      stroke();
      p.drawPolyline(QPolygonF{QPointF(6, 9.5), QPointF(12, 15.5), QPointF(18, 9.5)});
      break;
    case Glyph::Subtitle:
      stroke();
      p.drawRoundedRect(QRectF(3.5, 5.5, 17, 13), 2.5, 2.5);
      p.drawLine(QPointF(7, 12), QPointF(11, 12));
      p.drawLine(QPointF(13, 12), QPointF(17, 12));
      p.drawLine(QPointF(7, 15), QPointF(9.5, 15));
      p.drawLine(QPointF(11.5, 15), QPointF(17, 15));
      break;
    case Glyph::Audio:
      stroke();
      p.drawArc(QRectF(4.5, 4.5, 15, 15), 0, 180 * 16);
      p.drawLine(QPointF(4.5, 12), QPointF(4.5, 16));
      p.drawLine(QPointF(19.5, 12), QPointF(19.5, 16));
      p.drawRoundedRect(QRectF(3.5, 13, 4, 6), 1.5, 1.5);
      p.drawRoundedRect(QRectF(16.5, 13, 4, 6), 1.5, 1.5);
      break;
  }
  p.end();
  pm.setDevicePixelRatio(2.0);
  return QIcon(pm);
}

// ---------------------------------------------------------------- style

QString styleSheet(bool dark) {
  const QString bg = dark ? "#1b1c1f" : "#f3f4f7", pane = dark ? "#232428" : "#ffffff", bar = dark ? "#26272c" : "#fbfbfd", text = dark ? "#f2f3f5" : "#1c1e22",
                sub = dark ? "#a4a8b0" : "#5d636d", border = dark ? "#34363c" : "#dfe2e8", hover = dark ? "#2f3137" : "#eceef3", acc = "#5b8cff", input = dark ? "#2a2b30" : "#ffffff";
  return QString(R"(
QWidget { color: %1; background: transparent; font-size: 13px; }
QWidget#mediaRoot, QWidget#page { background: %2; }
QDialog, QMessageBox, QInputDialog, QFileDialog { background: %2; }
QScrollArea { border: none; }
QScrollArea > QWidget { background: %2; }
QScrollArea > QWidget > QWidget { background: %2; }
QListWidget#nav { background: %3; border: none; border-right: 1px solid %5; outline: 0; padding: 10px 8px; }
QListWidget#nav::item { padding: 10px 12px; border-radius: 8px; margin: 1px 0; }
QListWidget#nav::item:hover { background: %6; }
QListWidget#nav::item:selected { background: %6; color: %7; font-weight: 600; }
QFrame#bar { background: %4; border-top: 1px solid %5; }
QFrame#card { background: %3; border: 1px solid %5; border-radius: 12px; }
QLineEdit, QComboBox, QSpinBox { background: %8; border: 1px solid %5; border-radius: 8px; padding: 6px 10px; selection-background-color: %7; }
QLineEdit:focus, QComboBox:focus { border: 1px solid %7; }
QComboBox { padding-right: 26px; }
QComboBox::drop-down { border: none; width: 24px; background: transparent; }
QComboBox QAbstractItemView { background: %3; border: 1px solid %5; selection-background-color: %6; selection-color: %1; }
QPushButton { background: %3; border: 1px solid %5; border-radius: 8px; padding: 7px 16px; }
QPushButton:hover { background: %6; }
QPushButton:disabled { color: %9; }
QPushButton#primary { background: %7; color: white; border: 1px solid %7; font-weight: 600; }
QPushButton#primary:hover { background: #4676f0; }
QPushButton#chip { border-radius: 14px; padding: 5px 14px; }
QPushButton#chip:checked { background: %7; color: white; border-color: %7; }
QToolButton { background: transparent; border: none; border-radius: 8px; padding: 6px; }
QToolButton:hover { background: %6; }
QToolButton:checked { background: %6; }
QToolButton#play { background: %7; border-radius: 20px; padding: 8px; }
QToolButton#play:hover { background: #4676f0; }
QToolButton::menu-indicator { image: none; }
QTableWidget, QListView, QListWidget#plain { background: %3; border: 1px solid %5; border-radius: 10px; gridline-color: transparent; outline: 0; alternate-background-color: %3; }
QListView#grid { background: transparent; border: none; }
QHeaderView::section { background: %3; border: none; border-bottom: 1px solid %5; padding: 6px; color: %9; }
QTableWidget::item { padding: 4px 6px; border: none; }
QTableWidget::item:selected, QListView::item:selected, QListWidget::item:selected { background: %6; color: %1; }
QSlider::groove:horizontal { height: 4px; background: %5; border-radius: 2px; }
QSlider::sub-page:horizontal { background: %7; border-radius: 2px; }
QSlider::handle:horizontal { background: %7; width: 12px; height: 12px; margin: -4px 0; border-radius: 6px; }
QSlider::handle:horizontal:hover { width: 14px; height: 14px; margin: -5px 0; border-radius: 7px; }
QProgressBar { background: %5; border: none; border-radius: 2px; max-height: 4px; text-align: center; }
QProgressBar::chunk { background: %7; border-radius: 2px; }
QScrollBar:vertical { background: transparent; width: 10px; } QScrollBar::handle:vertical { background: %5; border-radius: 5px; min-height: 30px; }
QScrollBar:horizontal { background: transparent; height: 10px; } QScrollBar::handle:horizontal { background: %5; border-radius: 5px; min-width: 30px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QCheckBox { spacing: 8px; }
QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid %9; border-radius: 4px; background: %8; }
QCheckBox::indicator:checked { background: %7; border-color: %7; }
QLabel#muted { color: %9; }
QLabel#toast { background: #323232; color: white; border-radius: 10px; padding: 10px 16px; }
QLabel#subtitle { background: rgba(0,0,0,150); color: white; border-radius: 6px; padding: 4px 10px; font-size: 20px; }
QMenu { background: %3; border: 1px solid %5; border-radius: 8px; padding: 4px; }
QMenu::item { padding: 6px 18px; border-radius: 6px; } QMenu::item:selected { background: %6; }
QMenu::separator { height: 1px; background: %5; margin: 4px 8px; }
QToolTip { background: %3; color: %1; border: 1px solid %5; }
)").arg(text, bg, pane, bar, border, hover, acc, input, sub);
}

QLabel* heading(const QString& text, int px) {
  auto* l = new QLabel(text);
  l->setStyleSheet(QString("font-size: %1px; font-weight: 600;").arg(px));
  return l;
}

QLabel* muted(const QString& text) {
  auto* l = new QLabel(text);
  l->setObjectName("muted");
  l->setWordWrap(true);
  return l;
}

QWidget* emptyState(const QString& title, const QString& detail, QWidget* actions) {
  auto* w = new QWidget;
  auto* col = new QVBoxLayout(w);
  col->setAlignment(Qt::AlignCenter);
  col->setSpacing(8);
  auto* t = heading(title, 18);
  t->setAlignment(Qt::AlignCenter);
  col->addWidget(t);
  auto* d = muted(detail);
  d->setAlignment(Qt::AlignCenter);
  // Word-wrapped labels get no height-for-width inside a centred layout, so reserve the wrapped height explicitly.
  d->setWordWrap(true);
  d->setFixedWidth(480);
  d->setMinimumHeight(d->fontMetrics().boundingRect(QRect(0, 0, 480, 4000), Qt::TextWordWrap, detail).height() + 6);
  col->addWidget(d, 0, Qt::AlignHCenter);
  if (actions) col->addWidget(actions, 0, Qt::AlignHCenter);
  return w;
}

// ---------------------------------------------------------------- covers

CoverCache& CoverCache::instance() {
  static CoverCache c;
  return c;
}

QPixmap CoverCache::placeholder(const QString& seed, const QString& label, int size, qreal dpr, bool video) {
  const int S = qRound(size * dpr);
  QPixmap pm(S, S * (video ? 9 : 16) / (video ? 16 : 16));
  if (video) pm = QPixmap(S, S * 9 / 16);
  const uint h = qHash(seed);
  const QColor a = QColor::fromHsv(static_cast<int>(h % 360), 140, 190), b = QColor::fromHsv(static_cast<int>((h / 7) % 360), 180, 110);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);
  QLinearGradient g(0, 0, pm.width(), pm.height());
  g.setColorAt(0, a);
  g.setColorAt(1, b);
  p.setBrush(g);
  p.setPen(Qt::NoPen);
  p.drawRoundedRect(pm.rect(), 10 * dpr, 10 * dpr);
  const QIcon ic = glyphIcon(video ? Glyph::Film : Glyph::Note, QColor(255, 255, 255, 220), qRound(std::min(pm.width(), pm.height()) / dpr * 0.42));
  const QPixmap gp = ic.pixmap(QSize(qRound(std::min(pm.width(), pm.height()) * 0.42), qRound(std::min(pm.width(), pm.height()) * 0.42)));
  p.drawPixmap((pm.width() - gp.width()) / 2, (pm.height() - gp.height()) / 2, gp);
  (void)label;
  p.end();
  pm.setDevicePixelRatio(dpr);
  return pm;
}

QPixmap CoverCache::cover(const QString& key, const QString& anyPath, const QString& title, int size, qreal dpr) {
  const QString ck = key + "@" + QString::number(size);
  if (QPixmap* c = cache_.object(ck)) return *c;
  QPixmap result;
  if (!none_.contains(key)) {
    const QImage img = media::readCover(anyPath);
    if (img.isNull()) {
      none_.insert(key);
    } else {
      const int S = qRound(size * dpr);
      const QImage sq = img.scaled(S, S, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
      QImage crop = sq.copy((sq.width() - S) / 2, (sq.height() - S) / 2, S, S);
      QPixmap pm(S, S);
      pm.fill(Qt::transparent);
      QPainter p(&pm);
      p.setRenderHint(QPainter::Antialiasing);
      QPainterPath path;
      path.addRoundedRect(QRectF(0, 0, S, S), 10 * dpr, 10 * dpr);
      p.setClipPath(path);
      p.drawImage(0, 0, crop);
      p.end();
      pm.setDevicePixelRatio(dpr);
      result = pm;
    }
  }
  if (result.isNull()) result = placeholder(key, title, size, dpr, false);
  cache_.insert(ck, new QPixmap(result));
  return result;
}

// ---------------------------------------------------------------- thumbnails

QString Thumbnailer::cacheDir() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/screw/media/thumbs"; }

QString Thumbnailer::fileFor(const QString& path) const {
  const QFileInfo fi(path);
  const QByteArray key = (path + "|" + QString::number(fi.size()) + "|" + QString::number(fi.lastModified().toSecsSinceEpoch())).toUtf8();
  return cacheDir() + "/" + QCryptographicHash::hash(key, QCryptographicHash::Sha1).toHex() + ".jpg";
}

Thumbnailer::Thumbnailer(QObject* parent) : QObject(parent) {
  timeout_.setSingleShot(true);
  timeout_.setInterval(12000);
  connect(&timeout_, &QTimer::timeout, this, [this] { finish(false, {}); });
}

Thumbnailer::~Thumbnailer() {
  if (player_) {
    player_->stop();
    player_->setVideoSink(nullptr);
  }
}

QPixmap Thumbnailer::get(const QString& path, int width, qreal dpr) {
  const QString mk = path + "@" + QString::number(width);
  if (QPixmap* c = mem_.object(mk)) return *c;
  const QString f = fileFor(path);
  if (QFileInfo::exists(f)) {
    QImage img(f);
    if (!img.isNull()) {
      // Uniform 16:9 card art: scale to cover, centre-crop (keeps the grid aligned for any source aspect).
      const int tw = qRound(width * dpr), th = tw * 9 / 16;
      const QImage cover = img.scaled(tw, th, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
      const QImage s = cover.copy((cover.width() - tw) / 2, (cover.height() - th) / 2, tw, th);
      QPixmap pm = QPixmap::fromImage(s);
      pm.setDevicePixelRatio(dpr);
      mem_.insert(mk, new QPixmap(pm));
      return pm;
    }
  }
  if (!failed_.contains(path) && !queued_.contains(path)) {
    queued_.insert(path);
    queue_.enqueue(path);
    if (!busy_) QTimer::singleShot(0, this, [this] { next(); });
  }
  return {};
}

void Thumbnailer::next() {
  if (busy_ || queue_.isEmpty()) return;
  busy_ = true;
  current_ = queue_.dequeue();
  seeked_ = false;
  if (!player_) {
    player_ = new QMediaPlayer(this);
    sink_ = new QVideoSink(this);
    player_->setVideoSink(sink_);
    connect(player_, &QMediaPlayer::errorOccurred, this, [this] { finish(false, {}); });
    connect(player_, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus s) {
      if (!busy_ || seeked_) return;
      if (s == QMediaPlayer::LoadedMedia || s == QMediaPlayer::BufferedMedia) {
        seeked_ = true;
        const qint64 d = player_->duration();
        player_->setPosition(d > 0 ? std::min<qint64>(d / 10, 10000) : 0);
        player_->pause();
      } else if (s == QMediaPlayer::InvalidMedia) {
        finish(false, {});
      }
    });
    connect(sink_, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame& fr) {
      if (!busy_ || !seeked_ || !fr.isValid()) return;
      const QImage img = fr.toImage();
      if (!img.isNull()) finish(true, img);
    });
  }
  timeout_.start();
  player_->setSource(QUrl::fromLocalFile(current_));
}

void Thumbnailer::finish(bool ok, const QImage& img) {
  if (!busy_) return;
  timeout_.stop();
  busy_ = false;
  const QString path = current_;
  queued_.remove(path);
  player_->stop();
  player_->setSource({});
  if (ok) {
    QDir().mkpath(cacheDir());
    const QImage s = img.width() > 640 ? img.scaledToWidth(640, Qt::SmoothTransformation) : img;
    if (s.save(fileFor(path), "JPG", 82)) emit ready(path);
    else failed_.insert(path);
  } else {
    failed_.insert(path);
  }
  QTimer::singleShot(0, this, [this] { next(); });
}

}  // namespace screw::media_ui
