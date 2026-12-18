#pragma once

#include <QKeySequence>
#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <vector>

#include "screw/desktop/window_manager.h"

class QWidget;
class QShortcut;

namespace screw::shell {

class ThemeManager;

/// One thing the user can trigger from the keyboard.
struct ShortcutAction {
  QString id;           ///< Stable identifier, e.g. "window.snap.left"; also the settings key suffix.
  QString category;     ///< Settings group: "System", "Windows", "Virtual desktops", "Apps", "Taskbar".
  QString title;
  QString description;
  QStringList defaults; ///< Default key sequences, portable text ("Meta+E"). May be empty.
  std::function<void()> handler;
};

/// The one place where every desktop shortcut is registered. Actions are declared with default keys; the user's
/// changes live in the settings file as "shortcuts.<id>" ("" = default, "none" = disabled, else key sequences joined by "|").
/// The manager creates the QShortcuts (application-wide, so they work in every in-shell app), refuses duplicate
/// assignments and keys that would break typing, and can restore the defaults.
class ShortcutManager : public QObject {
  Q_OBJECT
 public:
  enum class Result { Ok, Unknown, Invalid, Reserved, Conflict };

  explicit ShortcutManager(ThemeManager& themes, QObject* parent = nullptr);

  /// Declares an action. A second declaration of the same id replaces the handler (the defaults of the first win).
  void declare(ShortcutAction action);
  /// Sets or replaces only the handler of an already declared action.
  bool bind(const QString& id, std::function<void()> handler);
  /// Creates the QShortcuts on `owner`. Call again after declaring more actions.
  void attach(QWidget* owner);

  const std::vector<ShortcutAction>& actions() const noexcept { return actions_; }
  const ShortcutAction* find(const QString& id) const;
  QStringList keys(const QString& id) const;          ///< Effective key sequences (portable text).
  QStringList defaultKeys(const QString& id) const;
  bool isCustomized(const QString& id) const;
  QString displayKeys(const QString& id) const;       ///< "Win+E, Ctrl+Esc", or "Not set".

  /// Which other action already uses `sequence`; empty if none.
  QString conflictFor(const QString& id, const QString& sequence) const;
  /// Assigns exactly one sequence. With `takeOver`, an action that held it loses it; without, Result::Conflict is returned and
  /// `*conflictId` names the owner.
  Result setKeys(const QString& id, const QString& sequence, bool takeOver = false, QString* conflictId = nullptr);
  bool disable(const QString& id);
  bool reset(const QString& id);
  void resetAll();

  /// Runs the action's handler as if its keys were pressed. False if unknown, unbound or suspended.
  bool trigger(const QString& id);
  /// While suspended (a key is being recorded) no shortcut fires.
  void setSuspended(bool on) noexcept { suspended_ = on; }
  bool suspended() const noexcept { return suspended_; }
  /// Number of live QShortcut objects (for tests).
  int liveShortcutCount() const noexcept;
  /// Action that currently owns `sequence`, or empty.
  QString ownerOf(const QString& sequence) const;

  /// Whether the sequence is acceptable at all: one chord, a modifier or a function/system key, and not a basic editing key.
  static Result validate(const QString& sequence);
  static QString normalize(const QString& sequence);   ///< Portable text of the parsed sequence, or empty if it does not parse.
  static QString pretty(const QString& sequence);      ///< Meta shown as "Win".

  /// What Win+Arrow does to a window; pure, so it can be tested. `current` is the window state and snap now.
  enum class Arrow { Left, Right, Up, Down };
  struct ArrowResult {
    enum Kind { Snap, Maximize, Restore, Minimize, Nothing } kind = Nothing;
    desktop::Snap snap = desktop::Snap::None;
  };
  static ArrowResult arrowAction(desktop::WindowState state, desktop::Snap snap, Arrow arrow);

 signals:
  void changed();  ///< Any assignment changed.

 private:
  QString settingKey(const QString& id) const { return "shortcuts." + id; }
  void store(const QString& id, const QString& value);
  void rebuild();

  ThemeManager& themes_;
  std::vector<ShortcutAction> actions_;
  QWidget* owner_ = nullptr;
  std::vector<QShortcut*> live_;
  bool suspended_ = false;
};

/// Declares every desktop action with its default keys (no handlers: the shell binds those). Called once by ShellContext.
void declareDefaultShortcuts(ShortcutManager& m);

}  // namespace screw::shell
