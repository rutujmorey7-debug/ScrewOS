#pragma once

#include <QObject>
#include <QStringList>

#include <string>

#include "screw/core/config.h"
#include "screw/desktop/theme.h"
#include "screw/motion/motion_settings.h"

namespace screw::shell {

/// Owns the user's theme and motion settings, applies them to the whole application and saves them.
/// Every visible customization goes through here, so the Appearance panel, the quick settings and
/// the desktop context menu all change the same state.
class ThemeManager : public QObject {
  Q_OBJECT
 public:
  /// `configPath` empty = do not persist. A missing file simply means defaults.
  ThemeManager(std::string configPath, QObject* parent = nullptr);

  const desktop::Theme& theme() const noexcept { return theme_; }
  desktop::Theme effective() const { return desktop::effectiveTheme(theme_); }
  const motion::MotionSettings& motion() const noexcept { return motion_; }
  const std::string& configPath() const noexcept { return configPath_; }
  const std::string& loadWarnings() const noexcept { return warnings_; }
  const core::Config& config() const noexcept { return config_; }

  /// Applies, saves and announces. Returns false (and keeps the old theme) if saving fails; the
  /// theme is still applied for this session in that case, and `lastError()` says why.
  bool setTheme(const desktop::Theme& theme);
  bool setMotion(const motion::MotionSettings& motion);
  const QString& lastError() const noexcept { return lastError_; }

  /// Dock pinning, persisted as "dock.pinned" (comma separated app ids).
  QStringList dockPinned() const;
  bool setDockPinned(const QStringList& ids);
  /// Persists one arbitrary setting (for shell features such as the AI panel). Does not touch the theme.
  bool setSetting(const std::string& key, const std::string& value);
  /// Settings -> Recovery: copies the settings file to "<file>.bak" (replacing an older backup), then returns every setting, the theme and
  /// the motion settings to their defaults. Returns false (nothing changed) if the backup or the save fails; `error` says why.
  bool resetAll(QString* error = nullptr);
  /// Light/dark switch that keeps the wallpaper and low-end mode.
  bool setDarkMode(bool dark);

  /// Duration for window/dock effects honouring the animation settings; 0 = do not animate.
  int animationMs(double baseMs) const;
  /// True if decorative continuous animation (animated wallpaper) is allowed.
  bool ambientMotionAllowed() const;

 signals:
  void themeChanged();
  void settingChanged(const QString& key);  ///< After setSetting() succeeded (not emitted for theme changes).
  void motionChanged();

 private:
  bool save();
  void apply();

  std::string configPath_;
  core::Config config_;
  desktop::Theme theme_;
  motion::MotionSettings motion_;
  std::string warnings_;
  QString lastError_;
};

}  // namespace screw::shell
