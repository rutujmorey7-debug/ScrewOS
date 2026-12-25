#include "theme.h"

#include <QApplication>
#include <QHash>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QSvgRenderer>

namespace screwb {

const Palette& Theme::light() {
  static const Palette p{"#F4F2EC", "#FFFFFF", "#EAE6DC", "#D9D4C7", "#1F1E1B", "#6B665B", "#2F6FE4", "#FFFFFF", "#C0392B"};
  return p;
}
const Palette& Theme::dark() {
  static const Palette p{"#1B1A18", "#262522", "#33312D", "#3F3C36", "#ECE9E1", "#A39D90", "#6B9BFF", "#0E1A33", "#FF7A6B"};
  return p;
}
bool Theme::systemIsDark() { return qApp->palette().color(QPalette::Window).lightness() < 128; }

QString Theme::cssVars(const Palette& p) {
  return QString(":root{--bg:%1;--surface:%2;--surface2:%3;--border:%4;--text:%5;--muted:%6;--accent:%7;--accent-text:%8;--danger:%9}")
      .arg(p.bg.name(), p.surface.name(), p.surface2.name(), p.border.name(), p.text.name(), p.muted.name(), p.accent.name(), p.accentText.name(), p.danger.name());
}

QString Theme::styleSheet(const Palette& p, bool) {
  const QString a = QStringLiteral(R"(
    QMainWindow, QWidget#root { background: %1; }
    QWidget { color: %5; font-size: 13px; }
    QToolTip { background: %2; color: %5; border: 1px solid %4; border-radius: 6px; padding: 4px 8px; }
    QTabBar { background: transparent; qproperty-drawBase: 0; }
    QTabBar::tab { background: transparent; color: %6; padding: 7px 12px; margin: 5px 2px 0 2px; min-width: 90px; max-width: 220px;
                   border-top-left-radius: 9px; border-top-right-radius: 9px; border-bottom-left-radius: 0; border-bottom-right-radius: 0; }
    QTabBar::tab:hover { background: %3; color: %5; }
    QTabBar::tab:selected { background: %2; color: %5; }
    QTabBar::close-button { subcontrol-position: right; border-radius: 4px; margin: 2px; }
    QTabBar::close-button:hover { background: %4; }
    QWidget#toolbar { background: %2; border: none; border-top: 1px solid %4; }
    QToolButton { background: transparent; border: none; border-radius: 8px; padding: 5px; }
    QToolButton:hover { background: %3; }
    QToolButton:pressed { background: %4; }
    QToolButton:disabled { opacity: 0.4; }
    QToolButton::menu-indicator { image: none; }
    QFrame#addressFrame { background: %3; border: 1px solid transparent; border-radius: 17px; }
    QFrame#addressFrame[focused="true"] { background: %2; border: 2px solid %7; }
    QLineEdit#address { background: transparent; border: none; selection-background-color: %7; selection-color: %8; padding: 5px 2px; font-size: 14px; }
    QLineEdit#find { background: %3; border: 1px solid %4; border-radius: 8px; padding: 5px 8px; }
    QLineEdit#find:focus { border: 1px solid %7; }
    QWidget#findbar { background: %2; border-top: 1px solid %4; }
    QPushButton { background: %3; border: 1px solid %4; border-radius: 8px; padding: 5px 14px; }
    QPushButton:hover { background: %4; }
    QPushButton:default { background: %7; color: %8; border: none; }
    QProgressBar#progress { background: transparent; border: none; max-height: 3px; min-height: 3px; }
    QProgressBar#progress::chunk { background: %7; border-radius: 1px; }
    QMenu { background: %2; border: 1px solid %4; border-radius: 10px; padding: 6px; }
    QMenu::item { padding: 7px 26px 7px 14px; border-radius: 6px; }
    QMenu::item:selected { background: %3; }
    QMenu::separator { height: 1px; background: %4; margin: 5px 8px; }
    QListView#suggest { background: %2; border: 1px solid %4; border-radius: 10px; padding: 4px; outline: none; }
    QListView#suggest::item { padding: 7px 10px; border-radius: 6px; }
    QListView#suggest::item:selected { background: %3; color: %5; }
    QLabel#privateBadge { background: %7; color: %8; border-radius: 9px; padding: 2px 10px; font-weight: 600; }
    QDialog, QMessageBox { background: %2; }
  )");
  return a.arg(p.bg.name(), p.surface.name(), p.surface2.name(), p.border.name(), p.text.name(), p.muted.name(), p.accent.name(), p.accentText.name());
}

namespace {
const QHash<QString, QString>& paths() {
  static const QHash<QString, QString> h{
      {"back", "<path d='M19 12H5M12 19l-7-7 7-7'/>"},
      {"forward", "<path d='M5 12h14M12 5l7 7-7 7'/>"},
      {"reload", "<path d='M21 12a9 9 0 1 1-2.64-6.36'/><path d='M21 3v6h-6'/>"},
      {"stop", "<path d='M18 6 6 18M6 6l12 12'/>"},
      {"home", "<path d='M3 11.5 12 4l9 7.5'/><path d='M5 10v10h5v-6h4v6h5V10'/>"},
      {"star", "<path d='M12 3l2.7 5.6 6.1.9-4.4 4.3 1 6.1L12 17l-5.4 2.9 1-6.1L3.2 9.5l6.1-.9z'/>"},
      {"star-fill", "<path fill='currentColor' d='M12 3l2.7 5.6 6.1.9-4.4 4.3 1 6.1L12 17l-5.4 2.9 1-6.1L3.2 9.5l6.1-.9z'/>"},
      {"download", "<path d='M12 4v11M7 11l5 5 5-5M5 20h14'/>"},
      {"menu", "<path d='M4 7h16M4 12h16M4 17h16'/>"},
      {"lock", "<rect x='5' y='11' width='14' height='9' rx='2'/><path d='M8 11V8a4 4 0 0 1 8 0v3'/>"},
      {"warn", "<path d='M12 4 2.5 20h19z'/><path d='M12 10v5M12 18v.5'/>"},
      {"close", "<path d='M18 6 6 18M6 6l12 12'/>"},
      {"plus", "<path d='M12 5v14M5 12h14'/>"},
      {"search", "<circle cx='11' cy='11' r='7'/><path d='m20 20-3.5-3.5'/>"},
      {"up", "<path d='m6 15 6-6 6 6'/>"},
      {"down", "<path d='m6 9 6 6 6-6'/>"},
  };
  return h;
}
}  // namespace

QIcon Theme::icon(const QString& name, const QColor& color, int size) {
  const QString body = paths().value(name);
  if (body.isEmpty()) return QIcon();
  const QString svg = QString("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='%1' color='%1' stroke-width='2' stroke-linecap='round' stroke-linejoin='round'>%2</svg>")
                          .arg(color.name(), body);
  QSvgRenderer r(svg.toUtf8());
  QIcon icon;
  for (const int s : {size, size * 2}) {
    QPixmap pm(s, s);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    r.render(&p);
    pm.setDevicePixelRatio(s / double(size));
    icon.addPixmap(pm);
  }
  return icon;
}

}  // namespace screwb
