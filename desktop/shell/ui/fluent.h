#pragma once

#include <QColor>
#include <QString>

class QWidget;

namespace screw::desktop {
struct Theme;
}

namespace screw::shell {
class ShellContext;
}

/// SCREW OS application design system (Windows 11 / Fluent-inspired). It only styles the *content* of application windows
/// and the application window frame; the desktop (taskbar, Start menu, wallpaper) keeps its own style.
namespace screw::ui {

inline constexpr int kControlRadius = 6;  ///< buttons, fields
inline constexpr int kCardRadius = 8;     ///< cards, lists, menus
inline constexpr int kFrameRadius = 8;    ///< application window corners

/// Colour tokens. Light and dark follow the desktop theme; the accent follows the theme accent.
struct Tokens {
  bool dark = false;
  QColor window;      ///< "mica" base surface (very slightly tinted by the accent)
  QColor sidebar;     ///< navigation surfaces
  QColor card;        ///< raised surfaces and buttons
  QColor cardHover;
  QColor border;
  QColor text, muted, accent, accentText, field, danger, ok;
  QColor selection;   ///< subtle selected-row fill (accent blended into the card colour)

  static Tokens make(bool dark, const QColor& accent);
  static Tokens forTheme(const desktop::Theme& theme);

  /// Generic style sheet for every common Qt widget (buttons, fields, lists, tabs, menus, scroll bars, ...).
  /// Object-name variants: QPushButton#accent (primary), #danger, QToolButton#nav, QLabel#muted/#pageTitle/#sectionTitle.
  QString baseStyleSheet() const;
};

/// Styles an application's content widget with the design system and keeps it in sync with the desktop theme.
/// Applications never need to call this: the application window frame does it for every app. An app that composes its own
/// sheet from Tokens::baseStyleSheet() sets the dynamic property "screwOwnStyle" to true on its root to opt out.
void applyFluentStyle(QWidget* root, shell::ShellContext& ctx);

}  // namespace screw::ui
