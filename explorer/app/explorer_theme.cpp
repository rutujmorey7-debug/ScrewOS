#include "explorer_theme.h"

namespace screw::explorer_app {

namespace {
QColor mix(const QColor& a, const QColor& b, qreal t) {
  return QColor::fromRgbF(a.redF() * (1 - t) + b.redF() * t, a.greenF() * (1 - t) + b.greenF() * t, a.blueF() * (1 - t) + b.blueF() * t);
}
}  // namespace

ExplorerTheme ExplorerTheme::make(bool dark, const QColor& accent) {
  ExplorerTheme t;
  t.dark = dark;
  t.accent = accent.isValid() ? accent : QColor(dark ? "#4CC2FF" : "#0067C0");
  if (dark) {
    t.window = mix(QColor("#202020"), t.accent, 0.04);
    t.sidebar = t.window;
    t.content = QColor("#2B2B2B");
    t.card = QColor("#333333");
    t.cardHover = QColor("#3D3D3D");
    t.border = QColor("#3F3F3F");
    t.text = QColor("#F3F3F3");
    t.muted = QColor("#A6A6A6");
    t.field = QColor("#2D2D2D");
    t.accentText = QColor("#000000");
    t.danger = QColor("#FF6B6B");
    t.ok = QColor("#6CCB5F");
    t.selection = mix(t.content, t.accent, 0.28);
    t.hover = QColor(255, 255, 255, 18);
  } else {
    t.window = mix(QColor("#EEF0F4"), t.accent, 0.04);
    t.sidebar = t.window;
    t.content = QColor("#FBFBFC");
    t.card = QColor("#FFFFFF");
    t.cardHover = QColor("#F3F5F9");
    t.border = QColor("#DADDE3");
    t.text = QColor("#1B1B1B");
    t.muted = QColor("#5F6368");
    t.field = QColor("#FFFFFF");
    t.accentText = QColor("#FFFFFF");
    t.danger = QColor("#C42B1C");
    t.ok = QColor("#0F7B0F");
    t.selection = mix(t.content, t.accent, 0.16);
    t.hover = QColor(0, 0, 0, 14);
  }
  return t;
}

QString ExplorerTheme::styleSheet() const {
  const QString bg = window.name(), cn = content.name(), cd = card.name(), ch = cardHover.name(), bd = border.name(), tx = text.name(),
                mu = muted.name(), ac = accent.name(), at = accentText.name(), fl = field.name(), sel = selection.name();
  return QString(R"(
QWidget { background: transparent; }
QDialog { background: %1; color: %5; }
QWidget#explorerRoot { background: %1; color: %5; }
QWidget#contentCard { background: %2; border: 1px solid %4; border-top-left-radius: 8px; border-bottom-left-radius: 0px; }
QStackedWidget, QSplitter, QAbstractScrollArea > QWidget#qt_scrollarea_viewport { background: transparent; }
QToolTip { background: %3; color: %5; border: 1px solid %4; padding: 4px 8px; border-radius: 6px; }
QLabel { background: transparent; color: %5; }
QLabel#muted { color: %6; }
QLabel#title { font-size: 15pt; font-weight: 600; }
QLabel#emptyTitle { font-size: 13pt; font-weight: 600; }
QLineEdit, QComboBox { background: %9; color: %5; border: 1px solid %4; border-radius: 6px; padding: 4px 8px; selection-background-color: %7; selection-color: %8; }
QLineEdit:focus { border: 1px solid %7; }
QPlainTextEdit, QTextEdit { background: %2; color: %5; border: none; selection-background-color: %7; selection-color: %8; }
QPushButton { background: %3; color: %5; border: 1px solid %4; border-radius: 6px; padding: 5px 14px; }
QPushButton:hover { background: %10; }
QPushButton:pressed { background: %4; }
QPushButton:disabled { color: %6; }
QPushButton#accent { background: %7; color: %8; border: 1px solid %7; }
QPushButton#accent:hover { background: %7; }
QToolButton { background: transparent; color: %5; border: 1px solid transparent; border-radius: 6px; padding: 4px 8px; }
QToolButton:hover { background: %10; }
QToolButton:pressed { background: %4; }
QToolButton:checked { background: %11; }
QToolButton:disabled { color: %6; }
QToolButton::menu-indicator { image: none; width: 0px; }
QMenu { background: %3; color: %5; border: 1px solid %4; border-radius: 8px; padding: 5px; }
QMenu::item { padding: 6px 28px 6px 12px; border-radius: 5px; margin: 1px 2px; }
QMenu::item:selected { background: %10; color: %5; }
QMenu::item:disabled { color: %6; }
QMenu::separator { height: 1px; background: %4; margin: 5px 8px; }
QMenu::indicator { width: 14px; height: 14px; }
QScrollBar:vertical { background: transparent; width: 12px; margin: 2px; }
QScrollBar::handle:vertical { background: %12; border-radius: 4px; min-height: 28px; margin: 0 2px; }
QScrollBar::handle:vertical:hover { background: %6; }
QScrollBar:horizontal { background: transparent; height: 12px; margin: 2px; }
QScrollBar::handle:horizontal { background: %12; border-radius: 4px; min-width: 28px; margin: 2px 0; }
QScrollBar::handle:horizontal:hover { background: %6; }
QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, QScrollBar::sub-page { background: none; border: none; width: 0; height: 0; }
QHeaderView { background: %2; border: none; }
QHeaderView::section { background: %2; color: %6; border: none; border-right: 1px solid %4; padding: 5px 8px; }
QTreeView, QListView { background: transparent; border: none; outline: none; color: %5; }
QProgressBar { background: %4; border: none; border-radius: 3px; height: 6px; text-align: center; }
QProgressBar::chunk { background: %7; border-radius: 3px; }
QSlider::groove:horizontal { height: 4px; background: %4; border-radius: 2px; }
QSlider::handle:horizontal { background: %7; width: 12px; height: 12px; margin: -4px 0; border-radius: 6px; }
QSlider::sub-page:horizontal { background: %7; border-radius: 2px; }
QDialog, QMessageBox, QInputDialog { background: %1; color: %5; }
QTabWidget::pane { border: 1px solid %4; border-radius: 6px; background: %2; }
QTabBar::tab { background: transparent; color: %6; padding: 6px 14px; border-radius: 6px; }
QTabBar::tab:selected { background: %3; color: %5; }
QCheckBox { color: %5; spacing: 8px; }
QGroupBox { border: 1px solid %4; border-radius: 6px; margin-top: 10px; padding-top: 8px; }
QGroupBox::title { subcontrol-origin: margin; left: 10px; color: %6; }
)").arg(bg, cn, cd, bd, tx, mu, ac, at, fl).arg(ch).arg(sel).arg(QColor(muted.red(), muted.green(), muted.blue(), 110).name(QColor::HexArgb));
}

}  // namespace screw::explorer_app
