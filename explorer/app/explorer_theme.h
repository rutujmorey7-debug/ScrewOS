#pragma once

#include <QColor>
#include <QString>

namespace screw::explorer_app {

/// Colours of the Explorer (Windows 11 style: a tinted "mica" frame around a brighter content card). The shell fills this from the
/// desktop theme; the standalone program derives it from the system palette.
struct ExplorerTheme {
  bool dark = false;
  QColor window;      ///< frame / mica surface
  QColor sidebar;
  QColor content;     ///< the brighter file area
  QColor card;        ///< buttons, fields, panels
  QColor cardHover;
  QColor border;
  QColor text, muted, accent, accentText, field, danger, ok;
  QColor selection;   ///< selected item fill (accent over content)
  QColor hover;       ///< hovered item fill

  static ExplorerTheme make(bool dark, const QColor& accent);
  /// Style sheet for every standard widget the Explorer uses (fields, menus, scroll bars, tool buttons, tool tips, dialogs).
  QString styleSheet() const;
};

}  // namespace screw::explorer_app
