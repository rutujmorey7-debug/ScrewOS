#pragma once

#include <QColor>
#include <QPainter>
#include <QPixmap>
#include <app_icons.h>
#include <QFont>
#include <QRegularExpression>
#include <QString>

#include <utility>

namespace screw::shell::style {

/// The taskbar / Start menu look: dark navy and neutral greys, one calm blue accent. Plain rounded rectangles, one
/// level of subtle transparency, no gradients and no animation. `solid` (reduced-graphics mode) removes transparency.
inline constexpr int kBarHeight = 48;
inline constexpr int kRadius = 10;     // panels and flyouts
inline constexpr int kItemRadius = 8;  // buttons and tiles

/// Light or dark chrome. Set by the shell from the "taskbar.theme" setting (auto follows the desktop theme).
inline bool& lightFlag() { static bool v = false; return v; }
inline bool light() { return lightFlag(); }
inline void setLight(bool on) { lightFlag() = on; }

/// Bar background; `alpha` (0-255) is the user's transparency choice, ignored (opaque) in reduced-graphics mode.
inline QColor bar(bool solid, int alpha = 238) {
  const int a = solid ? 255 : alpha;
  return light() ? QColor(243, 246, 251, a) : QColor(15, 23, 42, a);
}
inline QColor panel(bool solid) { return light() ? QColor(250, 251, 254, solid ? 255 : 251) : QColor(20, 30, 52, solid ? 255 : 251); }  // nearly opaque: windows behind must not show through text
inline QColor panelBorder() { return light() ? QColor(201, 211, 227) : QColor(51, 65, 99); }
inline QColor field() { return light() ? QColor(255, 255, 255) : QColor(10, 17, 33); }
inline QColor hover() { return light() ? QColor(221, 230, 244) : QColor(36, 49, 80); }
inline QColor pressed() { return light() ? QColor(203, 216, 238) : QColor(47, 64, 104); }
inline QColor activePlate() { return light() ? QColor(214, 226, 247) : QColor(30, 41, 70); }
inline QColor accent() { return light() ? QColor(37, 99, 235) : QColor(59, 130, 246); }
inline QColor text() { return light() ? QColor(27, 36, 51) : QColor(230, 234, 242); }
inline QColor muted() { return light() ? QColor(91, 107, 130) : QColor(148, 163, 184); }
inline QColor warn() { return light() ? QColor(217, 119, 6) : QColor(245, 158, 11); }
inline QColor danger() { return light() ? QColor(220, 38, 38) : QColor(239, 68, 68); }

/// Style sheets in this file are written with the dark palette; in light mode every known colour is swapped for its light twin.
inline QString themed(QString sheet) {
  if (!light()) return sheet;
  static const std::pair<const char*, const char*> map[] = {
      {"#0A1121", "#FFFFFF"}, {"#101A30", "#E8EDF6"}, {"#14203A", "#FAFBFE"}, {"#1B2A4A", "#E6ECF7"}, {"#243150", "#DDE6F4"}, {"#2563EB", "#2563EB"},
      {"#2F4068", "#CBD8EE"}, {"#334163", "#C9D3E3"}, {"#3B82F6", "#2563EB"}, {"#64748B", "#7B8AA0"}, {"#E6EAF2", "#1B2433"}, {"#94A3B8", "#5B6B82"}};
  static const QRegularExpression hex("#[0-9A-Fa-f]{6}");
  QString out;
  qsizetype last = 0;
  for (auto it = hex.globalMatch(sheet); it.hasNext();) {
    const auto m = it.next();
    out += sheet.mid(last, m.capturedStart() - last);
    QString rep = m.captured();
    for (const auto& [from, to] : map)
      if (rep.compare(from, Qt::CaseInsensitive) == 0) { rep = to; break; }
    out += rep;
    last = m.capturedEnd();
  }
  return out + sheet.mid(last);
}

/// A fixed set of calm blue/slate tile colours; the same app always gets the same one.
inline QColor tileColor(const QString& key) {
  static const QColor c[] = {QColor(37, 99, 235), QColor(2, 132, 199), QColor(79, 70, 229), QColor(71, 85, 105),
                             QColor(13, 148, 136), QColor(100, 116, 139), QColor(30, 64, 175), QColor(14, 116, 144)};
  uint h = 2166136261u;
  for (const QChar ch : key) h = (h ^ ch.unicode()) * 16777619u;
  return c[h % (sizeof(c) / sizeof(c[0]))];
}

/// Draws the bundled SCREW OS logo for an app id / icon name into `r`. Returns false when no logo ships for it, so the
/// caller can draw its letter-tile fallback (only third-party apps without artwork reach that).
inline bool drawLogo(QPainter& p, const QRectF& r, const QString& key, qreal dpr) {
  if (key.isEmpty()) return false;
  const QPixmap px = appicons::pixmap(key, qRound(r.width()), dpr);
  if (px.isNull()) return false;
  p.save();
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);
  p.drawPixmap(r.topLeft(), px);
  p.restore();
  return true;
}

inline QString glyphFor(const QString& glyph, const QString& name) {
  if (!glyph.isEmpty()) return glyph.left(2);
  return name.isEmpty() ? QString("?") : name.left(1).toUpper();
}

inline QFont uiFont(int pointSize, bool bold = false) {
  QFont f;
  f.setFamilies({"Segoe UI", "Noto Sans", "DejaVu Sans"});
  f.setPointSize(pointSize);
  f.setBold(bold);
  return f;
}

/// Style sheet for the child widgets inside flyouts (labels, buttons, fields, sliders, lists). It is set on the flyout, so it
/// overrides the application-wide classic stylesheet for these widgets only.
inline QString flyoutStyleSheet() {
  return themed(QStringLiteral(
      "QWidget{background:transparent;}"
      "QMenu{background:#14203A;color:#E6EAF2;border:1px solid #334163;border-radius:8px;padding:4px;}"
      "QMenu::item{padding:6px 18px;border-radius:6px;}QMenu::item:selected{background:#243150;}"
      "QMenu::separator{height:1px;background:#334163;margin:4px 8px;}"
      "QLabel{color:#E6EAF2;background:transparent;}"
      "QLabel#muted{color:#94A3B8;}"
      "QPushButton,QToolButton{color:#E6EAF2;background:transparent;border:none;border-radius:8px;padding:6px 10px;text-align:left;}"
      "QPushButton:hover,QToolButton:hover{background:#243150;}"
      "QPushButton:pressed,QToolButton:pressed{background:#2F4068;}"
      "QPushButton#tile{background:#1B2A4A;padding:8px 12px;border-radius:8px;}"
      "QPushButton#tile:hover{background:#243150;}QPushButton#tile:checked{background:#2563EB;}"
      "QPushButton#tile:disabled{color:#64748B;background:#101A30;}"
      "QPushButton:disabled{color:#64748B;}"
      "QLineEdit{color:#E6EAF2;background:#0A1121;border:1px solid #334163;border-radius:8px;padding:7px 10px;"
      "selection-background-color:#3B82F6;selection-color:white;}"
      "QLineEdit:focus{border:1px solid #3B82F6;}"
      "QSlider::groove:horizontal{height:4px;background:#334163;border-radius:2px;}"
      "QSlider::sub-page:horizontal{background:#3B82F6;border-radius:2px;}"
      "QSlider::handle:horizontal{background:#E6EAF2;width:14px;height:14px;margin:-5px 0;border-radius:7px;}"
      "QScrollArea{background:transparent;border:none;}"
      "QScrollBar:vertical{background:transparent;width:8px;margin:0;}"
      "QScrollBar::handle:vertical{background:#334163;border-radius:4px;min-height:24px;}"
      "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}"
      "QCalendarWidget QWidget{background:#14203A;color:#E6EAF2;}"
      "QCalendarWidget QAbstractItemView{background:#14203A;color:#E6EAF2;selection-background-color:#3B82F6;selection-color:white;}"
      "QCalendarWidget QToolButton{background:transparent;color:#E6EAF2;}"));
}

}  // namespace screw::shell::style
