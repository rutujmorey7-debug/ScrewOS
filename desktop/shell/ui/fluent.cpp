#include "fluent.h"

#include <QDir>
#include <QFile>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QStandardPaths>
#include <QWidget>

#include "../shell_context.h"

namespace screw::ui {

namespace {

QColor blend(const QColor& a, const QColor& b, double t) {
  return QColor(qRound(a.red() * (1 - t) + b.red() * t), qRound(a.green() * (1 - t) + b.green() * t), qRound(a.blue() * (1 - t) + b.blue() * t));
}

/// Style sheets can only reference images by file, so the two small glyphs (combo chevron, check mark) are rendered once per
/// colour into the user's cache directory. Returns "" if the file cannot be written (the control then simply has no glyph).
QString glyphFile(const QString& kind, const QColor& color) {
  const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/ui";
  const QString path = dir + "/" + kind + "-" + color.name().mid(1) + ".png";
  if (QFile::exists(path)) return path;
  if (!QDir().mkpath(dir)) return {};
  QPixmap pm(32, 32);
  pm.fill(Qt::transparent);
  {
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QPen pen(color, 3.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    if (kind == "chevron") {
      p.drawPolyline(QPolygonF({QPointF(8, 12), QPointF(16, 20), QPointF(24, 12)}));
    } else {
      p.drawPolyline(QPolygonF({QPointF(7, 17), QPointF(13.5, 23), QPointF(25, 9)}));
    }
  }
  return pm.save(path) ? path : QString();
}

QString img(const QString& path) { return path.isEmpty() ? QStringLiteral("image:none;") : "image:url(" + path + ");"; }

}  // namespace

Tokens Tokens::make(bool dark, const QColor& accentIn) {
  Tokens t;
  t.dark = dark;
  t.accent = accentIn.isValid() ? accentIn : QColor("#0067C0");
  t.accentText = Qt::white;
  if (dark) {
    // Very dark accents vanish on dark surfaces; lift them for contrast only.
    if (t.accent.lightness() < 90) t.accent = t.accent.lighter(190);
    t.window = blend(QColor(32, 32, 32), t.accent, 0.04);
    t.sidebar = blend(QColor(39, 39, 39), t.accent, 0.04);
    t.card = QColor(43, 43, 43);
    t.cardHover = QColor(55, 55, 55);
    t.border = QColor(66, 66, 66);
    t.text = QColor(255, 255, 255);
    t.muted = QColor(171, 171, 171);
    t.field = QColor(45, 45, 45);
  } else {
    t.window = blend(QColor(243, 243, 243), t.accent, 0.03);
    t.sidebar = blend(QColor(238, 238, 238), t.accent, 0.03);
    t.card = QColor(255, 255, 255);
    t.cardHover = QColor(246, 246, 246);
    t.border = QColor(224, 224, 224);
    t.text = QColor(27, 27, 27);
    t.muted = QColor(96, 96, 96);
    t.field = QColor(255, 255, 255);
  }
  t.selection = blend(t.card, t.accent, dark ? 0.28 : 0.16);
  t.danger = QColor(196, 43, 28);
  t.ok = QColor(15, 123, 15);
  return t;
}

Tokens Tokens::forTheme(const desktop::Theme& theme) {
  return make(theme.mode == desktop::ThemeMode::Dark, QColor(QString::fromStdString(theme.accent)));
}

QString Tokens::baseStyleSheet() const {
  const auto c = [](const QColor& q) { return q.name(); };
  const QString chevron = glyphFile("chevron", muted);
  const QString check = glyphFile("check", Qt::white);
  const QString r6 = QString::number(kControlRadius), r8 = QString::number(kCardRadius);
  QString s;
  s += QString("QWidget{background:%1;color:%2;}").arg(c(window), c(text));
  s += "QLabel,QCheckBox,QRadioButton,QGroupBox,QAbstractScrollArea>QWidget>QWidget{background:transparent;}";
  s += QString("QLabel#muted{color:%1;}QLabel#pageTitle{font-size:20pt;font-weight:600;}QLabel#sectionTitle{font-size:11pt;font-weight:600;}").arg(c(muted));
  // Buttons
  s += QString("QPushButton{background:%1;border:1px solid %2;border-radius:%3px;padding:5px 14px;min-height:18px;}"
               "QPushButton:hover{background:%4;}QPushButton:pressed{background:%2;}"
               "QPushButton:disabled{color:%5;background:%6;}QPushButton:focus{border:1px solid %7;}"
               "QPushButton:default{border:1px solid %7;}"
               "QPushButton#accent{background:%7;color:white;border:1px solid %7;}QPushButton#accent:hover{background:%8;}"
               "QPushButton#accent:disabled{background:%2;color:%5;border:1px solid %2;}"
               "QPushButton#danger{background:%9;color:white;border:1px solid %9;}")
           .arg(c(card), c(border), r6, c(cardHover), c(muted), c(window), c(accent), c(accent.lighter(115)), c(danger));
  s += QString("QToolButton{background:transparent;border:1px solid transparent;border-radius:%1px;padding:4px 8px;}"
               "QToolButton:hover{background:%2;}QToolButton:pressed{background:%3;}QToolButton:checked{background:%4;}"
               "QToolButton:disabled{color:%5;}QToolButton#nav{padding:6px 10px;font-size:12pt;}")
           .arg(r6, c(cardHover), c(border), c(selection), c(muted));
  // Fields
  s += QString("QLineEdit,QTextEdit,QPlainTextEdit,QTextBrowser,QSpinBox,QDoubleSpinBox{background:%1;border:1px solid %2;border-radius:%3px;"
               "padding:5px 8px;selection-background-color:%4;selection-color:white;}"
               "QLineEdit:focus,QTextEdit:focus,QPlainTextEdit:focus,QSpinBox:focus,QDoubleSpinBox:focus{border:1px solid %2;border-bottom:2px solid %4;}"
               "QLineEdit:disabled,QSpinBox:disabled{color:%5;background:%6;}")
           .arg(c(field), c(border), r6, c(accent), c(muted), c(window));
  s += QString("QComboBox{background:%1;border:1px solid %2;border-radius:%3px;padding:5px 10px;min-width:60px;}"
               "QComboBox:hover{background:%4;}QComboBox:disabled{color:%5;}"
               "QComboBox::drop-down{border:none;width:26px;background:transparent;}QComboBox::down-arrow{%6width:12px;height:12px;}"
               "QComboBox QAbstractItemView{background:%7;color:%8;border:1px solid %2;border-radius:%9px;padding:4px;outline:0;"
               "selection-background-color:%10;selection-color:%8;}")
           .arg(c(field), c(border), r6, c(cardHover), c(muted), img(chevron), c(card), c(text), r8, c(selection));
  // Check boxes, radio buttons, sliders, progress
  s += QString("QCheckBox::indicator,QRadioButton::indicator{width:16px;height:16px;background:%1;border:1px solid %2;border-radius:4px;}"
               "QCheckBox::indicator:hover,QRadioButton::indicator:hover{border:1px solid %3;}"
               "QCheckBox::indicator:checked{background:%3;border:1px solid %3;%4}"
               "QRadioButton::indicator{border-radius:9px;}"
               "QRadioButton::indicator:checked{background:%1;border:5px solid %3;}"
               "QCheckBox:disabled,QRadioButton:disabled{color:%5;}")
           .arg(c(field), c(muted), c(accent), img(check), c(muted));
  s += QString("QSlider::groove:horizontal{height:4px;background:%1;border-radius:2px;}"
               "QSlider::sub-page:horizontal{background:%2;border-radius:2px;}"
               "QSlider::handle:horizontal{background:%2;border:4px solid %3;width:8px;height:8px;margin:-8px 0;border-radius:8px;}")
           .arg(c(border), c(accent), c(card));
  s += QString("QProgressBar{background:%1;border:none;border-radius:3px;min-height:6px;max-height:14px;text-align:center;}"
               "QProgressBar::chunk{background:%2;border-radius:3px;}")
           .arg(c(border), c(accent));
  // Lists, tables, trees
  s += QString("QTableView,QTreeView,QListView,QListWidget,QTreeWidget,QTableWidget{background:%1;alternate-background-color:%1;border:1px solid %2;"
               "border-radius:%3px;outline:0;gridline-color:%2;selection-background-color:%4;selection-color:%5;}"
               "QTreeView::item,QListView::item,QTableView::item{padding:4px 4px;}"
               "QTreeView::item:hover,QListView::item:hover{background:%6;}"
               "QTreeView::item:selected,QListView::item:selected,QTableView::item:selected{background:%4;color:%5;}"
               "QHeaderView{background:transparent;}"
               "QHeaderView::section{background:%1;color:%7;border:none;border-bottom:1px solid %2;padding:6px 8px;}"
               "QTableCornerButton::section{background:%1;border:none;}")
           .arg(c(card), c(border), r8, c(selection), c(text), c(cardHover), c(muted));
  // Menus
  s += QString("QMenuBar{background:transparent;}QMenuBar::item{background:transparent;padding:5px 10px;border-radius:4px;}"
               "QMenuBar::item:selected{background:%1;}")
           .arg(c(cardHover));
  s += QString("QMenu{background:%1;border:1px solid %2;border-radius:%3px;padding:4px;}"
               "QMenu::item{padding:6px 28px 6px 14px;border-radius:4px;margin:1px 2px;}"
               "QMenu::item:selected{background:%4;color:%5;}QMenu::item:disabled{color:%6;background:transparent;}"
               "QMenu::separator{height:1px;background:%2;margin:4px 8px;}")
           .arg(c(card), c(border), r8, c(cardHover), c(text), c(muted));
  // Tabs
  s += QString("QTabWidget::pane{border:none;border-top:1px solid %1;top:-1px;background:transparent;}"
               "QTabBar{background:transparent;}"
               "QTabBar::tab{background:transparent;color:%2;padding:7px 14px;margin:2px 2px 0 0;border:none;"
               "border-top-left-radius:%3px;border-top-right-radius:%3px;border-bottom:2px solid transparent;}"
               "QTabBar::tab:hover{background:%4;}"
               "QTabBar::tab:selected{background:%5;color:%6;border-bottom:2px solid %7;}")
           .arg(c(border), c(muted), r6, c(cardHover), c(card), c(text), c(accent));
  // Scroll bars: thin, rounded, no arrows
  s += QString("QScrollBar:vertical{background:transparent;width:12px;margin:2px;}QScrollBar:horizontal{background:transparent;height:12px;margin:2px;}"
               "QScrollBar::handle{background:%1;border-radius:4px;min-height:28px;min-width:28px;}"
               "QScrollBar::handle:hover{background:%2;}"
               "QScrollBar::add-line,QScrollBar::sub-line{background:none;border:none;height:0;width:0;}"
               "QScrollBar::add-page,QScrollBar::sub-page{background:none;}")
           .arg(c(blend(card, muted, 0.45)), c(muted));
  // Misc
  s += QString("QToolBar{background:transparent;border:none;spacing:4px;padding:2px;}"
               "QStatusBar{background:transparent;color:%1;border-top:1px solid %2;}QStatusBar::item{border:none;}"
               "QGroupBox{border:1px solid %2;border-radius:%3px;margin-top:10px;padding:10px 8px 8px 8px;}"
               "QGroupBox::title{subcontrol-origin:margin;left:10px;padding:0 4px;}"
               "QSplitter::handle{background:%2;}QSplitter::handle:horizontal{width:1px;}QSplitter::handle:vertical{height:1px;}"
               "QToolTip{background:%4;color:%5;border:1px solid %2;padding:4px 8px;}"
               "QFrame[frameShape=\"4\"],QFrame[frameShape=\"5\"]{color:%2;}")
           .arg(c(muted), c(border), r8, c(card), c(text));
  return s;
}

void applyFluentStyle(QWidget* root, shell::ShellContext& ctx) {
  if (root == nullptr || root->property("screwOwnStyle").toBool()) return;  // e.g. Settings builds on baseStyleSheet() itself
  const auto apply = [root, &ctx] {
    root->setAttribute(Qt::WA_StyledBackground, true);
    root->setStyleSheet(Tokens::forTheme(ctx.themes().effective()).baseStyleSheet());
  };
  apply();
  QObject::connect(&ctx.themes(), &shell::ThemeManager::themeChanged, root, apply);
}

}  // namespace screw::ui
