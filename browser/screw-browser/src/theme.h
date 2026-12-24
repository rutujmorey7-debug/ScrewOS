#pragma once
#include <QColor>
#include <QIcon>
#include <QString>

namespace screwb {

struct Palette {
  QColor bg, surface, surface2, border, text, muted, accent, accentText, danger;
};

/// Light/dark colour tokens shared by the Qt interface and the kry:// pages, plus tinted SVG icons.
class Theme {
 public:
  static const Palette& light();
  static const Palette& dark();
  static bool systemIsDark();  // from the application palette (the SCREW shell sets it)
  static QString styleSheet(const Palette& p, bool reduceMotion);
  static QIcon icon(const QString& name, const QColor& color, int size = 20);  // names: back forward reload stop home star star-fill download menu lock warn close plus search up down
  static QString cssVars(const Palette& p);  // ":root{--bg:#..;...}" for pages
};

}  // namespace screwb
