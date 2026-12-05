#pragma once

#include <QColor>
#include <QFont>
#include <QString>

namespace screw::settings {

/// Design tokens for the Settings app (Fluent-inspired, neutral surfaces, one accent). Light and dark follow the desktop theme.
struct Tokens {
  bool dark = true;
  QColor window, sidebar, card, cardHover, border, text, muted, accent, accentText, field, danger, ok;
  static Tokens make(bool dark, const QColor& accent) {
    Tokens t;
    t.dark = dark;
    t.accent = accent;
    t.accentText = Qt::white;
    if (dark) {
      t.window = QColor(24, 28, 38);
      t.sidebar = QColor(30, 35, 48);
      t.card = QColor(38, 44, 60);
      t.cardHover = QColor(45, 52, 71);
      t.border = QColor(58, 66, 88);
      t.text = QColor(235, 238, 245);
      t.muted = QColor(150, 160, 180);
      t.field = QColor(28, 33, 46);
    } else {
      t.window = QColor(243, 245, 249);
      t.sidebar = QColor(235, 238, 244);
      t.card = QColor(255, 255, 255);
      t.cardHover = QColor(246, 248, 252);
      t.border = QColor(214, 219, 229);
      t.text = QColor(28, 32, 42);
      t.muted = QColor(100, 110, 128);
      t.field = QColor(250, 251, 253);
    }
    t.danger = QColor(220, 60, 60);
    t.ok = QColor(46, 160, 100);
    return t;
  }
  /// Style sheet for everything inside the Settings window.
  QString styleSheet() const {
    const auto c = [](const QColor& q) { return q.name(); };
    return QString(
               "#settingsRoot,#settingsMain{background:%1;}"
               "QWidget{color:%2;font-family:'Segoe UI','Noto Sans','DejaVu Sans';font-size:10pt;}"
               "QScrollArea,QScrollArea>QWidget>QWidget,QStackedWidget,QWidget#pageHost{background:transparent;}"
               "QFrame#sidebar{background:%3;border:none;}"
               "QFrame#settingsCard{background:%4;border:1px solid %5;border-radius:8px;}"
               "QFrame#settingsCard[hover=\"true\"]{background:%6;}"
               "QLabel{background:transparent;}QLabel#muted{color:%7;}QLabel#pageTitle{font-size:20pt;font-weight:600;}"
               "QLabel#sectionTitle{font-size:11pt;font-weight:600;}QLabel#crumb{color:%7;}"
               "QPushButton{background:%4;border:1px solid %5;border-radius:6px;padding:6px 14px;}"
               "QPushButton:hover{background:%6;}QPushButton:pressed{background:%5;}QPushButton:disabled{color:%7;}"
               "QPushButton#accent{background:%8;color:white;border:1px solid %8;}"
               "QPushButton#danger{background:%9;color:white;border:1px solid %9;}"
               "QPushButton#nav{background:transparent;border:none;padding:6px 10px;font-size:12pt;}"
               "QPushButton#nav:hover{background:%6;}QPushButton#nav:disabled{color:%7;}"
               "QLineEdit{background:%10;border:1px solid %5;border-radius:6px;padding:6px 10px;selection-background-color:%8;selection-color:white;}"
               "QLineEdit:focus{border:1px solid %8;}"
               "QComboBox{background:%10;border:1px solid %5;border-radius:6px;padding:5px 10px;min-width:150px;}"
               "QComboBox::drop-down{border:none;width:26px;background:transparent;}QComboBox::down-arrow{image:none;}"
               "QComboBox QAbstractItemView{background:%4;color:%2;selection-background-color:%8;border:1px solid %5;}"
               "QSlider::groove:horizontal{height:4px;background:%5;border-radius:2px;}"
               "QSlider::sub-page:horizontal{background:%8;border-radius:2px;}"
               "QSlider::handle:horizontal{background:%2;width:16px;height:16px;margin:-6px 0;border-radius:8px;}"
               "QProgressBar{background:%5;border:none;border-radius:3px;max-height:6px;text-visible:false;}"
               "QProgressBar::chunk{background:%8;border-radius:3px;}"
               "QTreeWidget{background:transparent;border:none;outline:0;}"
               "QTreeWidget::item{padding:6px 4px;border-radius:6px;}QTreeWidget::item:hover{background:%6;}"
               "QTreeWidget::item:selected{background:%6;color:%2;border-left:3px solid %8;}"
               "QListWidget{background:%4;border:1px solid %5;border-radius:8px;outline:0;}"
               "QListWidget::item{padding:6px 10px;}QListWidget::item:selected{background:%8;color:white;}"
               "QScrollBar:vertical{background:transparent;width:10px;}"
               "QScrollBar::handle:vertical{background:%5;border-radius:5px;min-height:30px;}"
               "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}")
        .arg(c(window), c(text), c(sidebar), c(card), c(border), c(cardHover), c(muted), c(accent), c(danger), c(field));
  }
};

}  // namespace screw::settings
