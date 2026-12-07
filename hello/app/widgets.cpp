#include "widgets.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <algorithm>
#include <cmath>

namespace screw::hello {

QString Look::styleSheet() const {
  const QColor bg = dark ? QColor(0x1c, 0x1c, 0x1e) : QColor(0xf5, 0xf5, 0xf7);
  const QColor field = dark ? QColor(0x3a, 0x3a, 0x3c) : QColor(0xff, 0xff, 0xff);
  const QColor border = dark ? QColor(0x48, 0x48, 0x4a) : QColor(0xd2, 0xd2, 0xd7);
  const QColor btn = dark ? QColor(0x48, 0x48, 0x4a) : QColor(0xe8, 0xe8, 0xed);
  const QColor btnHover = dark ? QColor(0x58, 0x58, 0x5a) : QColor(0xdc, 0xdc, 0xe2);
  const QColor accentHover = accent.lighter(112);
  const QString t = text().name(), m = muted().name(), a = accent.name();
  const int pt = basePt;
  return QString(
             "* { font-size: %1pt; color: %2; }"
             "QWidget#root { background: %3; }"
             "QLabel { background: transparent; }"
             "QLabel#title { font-size: %4pt; font-weight: 700; }"
             "QLabel#subtitle, QLabel#muted { color: %5; }"
             "QLabel#error { color: #d13438; }"
             "QLabel#ok { color: #2e8b57; }"
             "QFrame#card { background: %6; border: 1px solid %7; border-radius: 14px; }"
             "QLineEdit, QComboBox, QSpinBox { background: %8; border: 1px solid %7; border-radius: 10px; padding: 9px 12px; min-height: 24px; selection-background-color: %9; }"
             "QLineEdit:focus, QComboBox:focus { border: 2px solid %9; padding: 8px 11px; }"
             "QComboBox::drop-down { border: none; width: 28px; }"
             "QComboBox QAbstractItemView { background: %8; border: 1px solid %7; selection-background-color: %9; selection-color: white; outline: none; }"
             "QPushButton { background: %10; border: none; border-radius: 12px; padding: 10px 26px; min-height: 24px; }"
             "QPushButton:hover { background: %11; }"
             "QPushButton:focus { border: 2px solid %9; padding: 8px 24px; }"
             "QPushButton:disabled { color: %5; }"
             "QPushButton:checked { background: %9; color: white; font-weight: 600; }"
             "QPushButton#primary { background: %9; color: white; font-weight: 600; }"
             "QPushButton#primary:hover { background: %12; }"
             "QPushButton#primary:disabled { background: %7; color: %5; }"
             "QPushButton#link { background: transparent; color: %9; padding: 8px 12px; }"
             "QPushButton#link:hover { background: %10; }"
             "QCheckBox { spacing: 10px; background: transparent; }"
             "QCheckBox::indicator { width: 22px; height: 22px; border-radius: 7px; border: 1px solid %7; background: %8; }"
             "QCheckBox::indicator:checked { background: %9; border-color: %9; }"
             "QListWidget { background: %8; border: 1px solid %7; border-radius: 12px; padding: 4px; outline: none; }"
             "QListWidget::item { padding: 10px 12px; border-radius: 8px; }"
             "QListWidget::item:selected { background: %9; color: white; }"
             "QListWidget::item:hover:!selected { background: %10; }"
             "QScrollBar:vertical { background: transparent; width: 10px; }"
             "QScrollBar::handle:vertical { background: %7; border-radius: 5px; min-height: 30px; }"
             "QScrollBar::add-line, QScrollBar::sub-line { height: 0; }"
             "QToolTip { background: %8; color: %2; border: 1px solid %7; }")
      .arg(pt)
      .arg(t, bg.name())
      .arg(pt + 11)
      .arg(m, card().name(), border.name(), field.name(), a, btn.name())
      .arg(btnHover.name(), accentHover.name());
}

// ---------------------------------------------------------------------------------------------------------------------

Backdrop::Backdrop(QWidget* parent) : QWidget(parent) {
  setAttribute(Qt::WA_TransparentForMouseEvents);
  timer_.setInterval(40);
  connect(&timer_, &QTimer::timeout, this, [this] {
    phase_ += 0.012;
    update();
  });
}

void Backdrop::setLook(const Look& look) {
  look_ = look;
  if (look_.animations && isVisible()) timer_.start();
  else timer_.stop();
  update();
}

void Backdrop::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  const bool dark = look_.dark;
  p.fillRect(rect(), dark ? QColor(0x14, 0x14, 0x16) : QColor(0xf5, 0xf5, 0xf7));
  QColor c1 = look_.accent, c2, c3;
  if (look_.wallpaper == "gradient:ember") { c2 = QColor(0xff, 0x8a, 0x3d); c3 = QColor(0xe0, 0x3e, 0x52); }
  else if (look_.wallpaper == "gradient:graphite") { c2 = QColor(0x8e, 0x95, 0xa3); c3 = QColor(0x4a, 0x50, 0x5c); }
  else if (look_.wallpaper.startsWith("solid:")) { c2 = c3 = QColor(look_.wallpaper.mid(6)); }
  else { c2 = QColor(0x30, 0xd1, 0xb0); c3 = QColor(0x7a, 0x5c, 0xff); }
  const double w = width(), h = height();
  struct Blob { QColor c; double fx, fy, r, sp; };
  const Blob blobs[] = {{c1, 0.2, 0.25, 0.55, 1.0}, {c2, 0.8, 0.3, 0.5, 1.3}, {c3, 0.5, 0.85, 0.6, 0.8}};
  const double ph = look_.animations ? phase_ : 0.0;
  for (const Blob& b : blobs) {
    const double x = w * (b.fx + 0.08 * std::sin(ph * b.sp * 3 + b.fx * 9));
    const double y = h * (b.fy + 0.08 * std::cos(ph * b.sp * 2.4 + b.fy * 7));
    QRadialGradient g(QPointF(x, y), std::max(w, h) * b.r);
    QColor in = b.c, out = b.c;
    in.setAlphaF(dark ? 0.38 : 0.30);
    out.setAlpha(0);
    g.setColorAt(0, in);
    g.setColorAt(1, out);
    p.fillRect(rect(), g);
  }
}

// ---------------------------------------------------------------------------------------------------------------------

IconBadge::IconBadge(Kind kind, QWidget* parent) : QWidget(parent), kind_(kind) { setFixedSize(112, 112); }

void IconBadge::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  const QRectF r(4, 4, width() - 8, height() - 8);
  QLinearGradient g(r.topLeft(), r.bottomRight());
  g.setColorAt(0, accent_.lighter(125));
  g.setColorAt(1, accent_.darker(120));
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0, 0, 0, 40));
  p.drawRoundedRect(r.translated(0, 5), 26, 26);  // soft shadow
  p.setBrush(g);
  p.drawRoundedRect(r, 26, 26);
  QPen pen(Qt::white, 5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  p.setPen(pen);
  p.setBrush(Qt::NoBrush);
  const QPointF c = r.center();
  switch (kind_) {
    case Kind::Globe:
    case Kind::Region:
      p.drawEllipse(c, 26, 26);
      p.drawEllipse(c, 11, 26);
      p.drawLine(QPointF(c.x() - 26, c.y()), QPointF(c.x() + 26, c.y()));
      if (kind_ == Kind::Region) p.drawArc(QRectF(c.x() - 26, c.y() - 14, 52, 28), 0, 16 * 180);
      break;
    case Kind::Wifi:
      for (int i = 1; i <= 3; ++i) p.drawArc(QRectF(c.x() - 11 * i, c.y() + 14 - 11 * i, 22 * i, 22 * i), 45 * 16, 90 * 16);
      p.setBrush(Qt::white);
      p.drawEllipse(QPointF(c.x(), c.y() + 17), 3, 3);
      break;
    case Kind::Person:
      p.drawEllipse(QPointF(c.x(), c.y() - 10), 12, 12);
      p.drawArc(QRectF(c.x() - 23, c.y() + 6, 46, 46), 30 * 16, 120 * 16);
      break;
    case Kind::Shield: {
      QPainterPath s;
      s.moveTo(c.x(), c.y() - 28);
      s.lineTo(c.x() + 24, c.y() - 18);
      s.lineTo(c.x() + 22, c.y() + 6);
      s.quadTo(c.x() + 16, c.y() + 22, c.x(), c.y() + 30);
      s.quadTo(c.x() - 16, c.y() + 22, c.x() - 22, c.y() + 6);
      s.lineTo(c.x() - 24, c.y() - 18);
      s.closeSubpath();
      p.drawPath(s);
      p.drawLine(QPointF(c.x() - 9, c.y() + 2), QPointF(c.x() - 2, c.y() + 10));
      p.drawLine(QPointF(c.x() - 2, c.y() + 10), QPointF(c.x() + 11, c.y() - 8));
      break;
    }
    case Kind::Hand:  // eye = privacy
      p.drawArc(QRectF(c.x() - 28, c.y() - 20, 56, 40), 0, 16 * 180);
      p.drawArc(QRectF(c.x() - 28, c.y() - 20, 56, 40), 16 * 180, 16 * 180);
      p.drawEllipse(c, 8, 8);
      break;
    case Kind::Access:
      p.drawEllipse(c, 28, 28);
      p.drawEllipse(QPointF(c.x(), c.y() - 14), 3, 3);
      p.drawLine(QPointF(c.x() - 16, c.y() - 6), QPointF(c.x() + 16, c.y() - 6));
      p.drawLine(QPointF(c.x(), c.y() - 6), QPointF(c.x(), c.y() + 6));
      p.drawLine(QPointF(c.x(), c.y() + 6), QPointF(c.x() - 9, c.y() + 20));
      p.drawLine(QPointF(c.x(), c.y() + 6), QPointF(c.x() + 9, c.y() + 20));
      break;
    case Kind::Palette:
      p.drawEllipse(c, 28, 28);
      p.setBrush(Qt::white);
      for (const QPointF d : {QPointF(-12, -8), QPointF(0, -16), QPointF(12, -8), QPointF(-10, 10)}) p.drawEllipse(c + d, 4, 4);
      break;
    case Kind::Apps:
      for (int ix = 0; ix < 2; ++ix)
        for (int iy = 0; iy < 2; ++iy) p.drawRoundedRect(QRectF(c.x() - 25 + ix * 28, c.y() - 25 + iy * 28, 22, 22), 6, 6);
      break;
    case Kind::Check:
      p.drawEllipse(c, 28, 28);
      p.drawLine(QPointF(c.x() - 12, c.y() + 1), QPointF(c.x() - 3, c.y() + 11));
      p.drawLine(QPointF(c.x() - 3, c.y() + 11), QPointF(c.x() + 14, c.y() - 10));
      break;
    case Kind::Logo: {  // a stylised Phillips screw head
      p.drawEllipse(c, 28, 28);
      p.save();
      p.translate(c);
      p.rotate(20);
      p.drawLine(QPointF(-14, 0), QPointF(14, 0));
      p.drawLine(QPointF(0, -14), QPointF(0, 14));
      p.restore();
      break;
    }
  }
}

// ---------------------------------------------------------------------------------------------------------------------

StrengthMeter::StrengthMeter(QWidget* parent) : QWidget(parent) { setFixedHeight(8); }

void StrengthMeter::setLevel(int level) {
  level_ = std::clamp(level, 0, 4);
  update();
}

void StrengthMeter::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  static const QColor cols[] = {QColor(0xd1, 0x34, 0x38), QColor(0xf0, 0x8a, 0x24), QColor(0xe5, 0xc0, 0x1f), QColor(0x2e, 0x8b, 0x57)};
  const double gap = 6, segW = (width() - 3 * gap) / 4;
  p.setPen(Qt::NoPen);
  for (int i = 0; i < 4; ++i) {
    p.setBrush(i < level_ ? cols[std::max(0, level_ - 1)] : QColor(128, 128, 128, 60));
    p.drawRoundedRect(QRectF(i * (segW + gap), 0, segW, height()), 4, 4);
  }
}

}  // namespace screw::hello
