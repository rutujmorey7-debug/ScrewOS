#pragma once

#include <QColor>
#include <QFont>
#include <QString>

#include "../ui/fluent.h"

namespace screw::settings {

/// Design tokens for the Settings app: the shared application design system (ui/fluent.h) plus Settings-only rules.
/// Light and dark follow the desktop theme.
struct Tokens : ui::Tokens {
  static Tokens make(bool dark, const QColor& accent) {
    Tokens t;
    static_cast<ui::Tokens&>(t) = ui::Tokens::make(dark, accent);
    return t;
  }
  /// Style sheet for everything inside the Settings window.
  QString styleSheet() const {
    const auto c = [](const QColor& q) { return q.name(); };
    return baseStyleSheet() +
           QString(
               "#settingsRoot,#settingsMain{background:%1;}"
               "QWidget{font-family:'Segoe UI','Noto Sans','DejaVu Sans';font-size:10pt;}"
               "QScrollArea,QScrollArea>QWidget>QWidget,QStackedWidget,QWidget#pageHost{background:transparent;}"
               "QFrame#sidebar{background:%2;border:none;}"
               "QFrame#settingsCard{background:%3;border:1px solid %4;border-radius:8px;}"
               "QFrame#settingsCard[hover=\"true\"]{background:%5;}"
               "QLabel#crumb{color:%6;}"
               "QPushButton#nav{background:transparent;border:none;padding:6px 10px;font-size:12pt;}"
               "QPushButton#nav:hover{background:%5;}QPushButton#nav:disabled{color:%6;}"
               "QComboBox{min-width:150px;}QComboBox::down-arrow{image:none;}"
               "QProgressBar{max-height:6px;text-visible:false;}"
               "QTreeWidget{background:transparent;border:none;outline:0;}"
               "QTreeWidget::item{padding:6px 4px;border-radius:6px;}QTreeWidget::item:hover{background:%5;}"
               "QTreeWidget::item:selected{background:%5;color:%7;border-left:3px solid %8;}"
               "QListWidget{background:%3;}QListWidget::item{padding:6px 10px;}QListWidget::item:selected{background:%8;color:white;}")
               .arg(c(window), c(sidebar), c(card), c(border), c(cardHover), c(muted), c(text), c(accent));
  }
};

}  // namespace screw::settings
