#pragma once

#include <QObject>
#include <QString>

#include <memory>

#include "app_registry.h"
#include "screw/appfs/screw_appfs.h"
#include "screw/desktop/window_manager.h"
#include "shortcut_manager.h"
#include "theme_manager.h"

namespace screw::shell {
class AiService;
}

namespace screw::shell {

/// What built-in applications and shell widgets share. Owned by the ShellWindow.
class DesktopControl;

class SoundPlayer;

class ShellContext : public QObject {
  Q_OBJECT
 public:
  ShellContext(ThemeManager& themes, QObject* parent = nullptr) : QObject(parent), themes_(themes), shortcuts_(themes) {
    declareDefaultShortcuts(shortcuts_);
  }
  /// The one registry of keyboard shortcuts (declared here, bound to actions by the ShellWindow).
  ShortcutManager& shortcuts() { return shortcuts_; }
  ThemeManager& themes() { return themes_; }
  desktop::WindowManager& windows() { return windows_; }
  AppRegistry& registry() { return registry_; }
  /// Lazily initialised application filesystem (only touches the disk when first needed).
  appfs::ScrewAppFS* appfs();
  /// The shared AI service (engine, models, chats). Created on first use so desktops that never open
  /// SCREW AI pay nothing; it outlives the AI window, so a loaded model stays loaded.
  AiService* ai();
  /// Interface sounds (volume, unmute, devices, notifications); created on first use. Honours "sound.ui.enabled".
  SoundPlayer* sounds();
  /// Replaces the sound player (tests inject a fake player); the context takes ownership.
  void setSoundPlayer(SoundPlayer* p);
  const QString& appfsError() const noexcept { return appfsError_; }
  /// Optional start argument for the app being created (e.g. a folder for Finder); set by the shell.
  QString pendingArgument;
  /// The controlled interface the AI may use on this desktop (owned by the ShellWindow; null in tests without one).
  DesktopControl* aiControl() const noexcept { return aiControl_; }
  void setAiControl(DesktopControl* c) noexcept { aiControl_ = c; }

 signals:
  /// Asks the shell to open an application (by registry id); optional start argument (e.g. a folder).
  void openRequested(const QString& appId, const QString& argument);
  void quitRequested();
  void notify(const QString& title, const QString& body);
  /// Settings asks the shell to forget notification history / clipboard history.
  void notificationsClearRequested();
  void clipboardClearRequested();

 private:
  ThemeManager& themes_;
  ShortcutManager shortcuts_;
  desktop::WindowManager windows_;
  AppRegistry registry_;
  std::unique_ptr<appfs::ScrewAppFS> appfs_;
  QString appfsError_;
  AiService* ai_ = nullptr;
  SoundPlayer* sounds_ = nullptr;
  DesktopControl* aiControl_ = nullptr;
};

}  // namespace screw::shell
