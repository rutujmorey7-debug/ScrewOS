#include "theme_manager.h"

#include <QApplication>
#include <QFont>
#include <QPalette>

#include <filesystem>

namespace screw::shell {

ThemeManager::ThemeManager(std::string configPath, QObject* parent) : QObject(parent), configPath_(std::move(configPath)) {
  config_ = core::Config::withDefaults();
  if (!configPath_.empty() && std::filesystem::exists(configPath_)) {
    if (auto s = config_.loadFromFile(configPath_); !s.isOk()) lastError_ = QString::fromStdString("cannot read settings: " + s.message());
  }
  theme_ = desktop::themeFromConfig(config_, &warnings_);
  std::string motionWarnings;
  motion_ = motion::MotionSettings::fromConfig(config_, &motionWarnings);
  if (!motionWarnings.empty()) warnings_ += (warnings_.empty() ? "" : "; ") + motionWarnings;
  apply();
}

void ThemeManager::apply() {
  const desktop::Theme t = effective();
  if (auto* app = qApp) {
    app->setStyleSheet(QString::fromStdString(desktop::buildStyleSheet(theme_)));
    QFont f = app->font();
    if (!t.fontFamily.empty()) f.setFamily(QString::fromStdString(t.fontFamily));
    f.setPointSize(t.fontSize);
    app->setFont(f);
  }
}

bool ThemeManager::save() {
  lastError_.clear();
  if (configPath_.empty()) return true;
  if (auto s = desktop::saveTheme(theme_, config_); !s.isOk()) {
    lastError_ = QString::fromStdString(s.message());
    return false;
  }
  if (auto s = motion_.saveTo(config_); !s.isOk()) {
    lastError_ = QString::fromStdString(s.message());
    return false;
  }
  std::error_code ec;
  std::filesystem::create_directories(std::filesystem::path(configPath_).parent_path(), ec);
  if (auto s = config_.saveToFile(configPath_); !s.isOk()) {
    lastError_ = QString::fromStdString("cannot save settings: " + s.message());
    return false;
  }
  return true;
}

bool ThemeManager::setTheme(const desktop::Theme& theme) {
  theme_ = theme;
  apply();
  const bool saved = save();
  emit themeChanged();
  return saved;
}

bool ThemeManager::setMotion(const motion::MotionSettings& motion) {
  motion_ = motion;
  const bool saved = save();
  emit motionChanged();
  return saved;
}

QStringList ThemeManager::dockPinned() const {
  const QString raw = QString::fromStdString(config_.getString("dock.pinned"));
  QStringList out;
  for (const QString& id : raw.split(',', Qt::SkipEmptyParts)) out << id.trimmed();
  return out;
}

bool ThemeManager::setSetting(const std::string& key, const std::string& value) {
  if (!config_.set(key, value).isOk()) return false;
  const bool saved = save();
  emit settingChanged(QString::fromStdString(key));
  return saved;
}

bool ThemeManager::resetAll(QString* error) {
  namespace fs = std::filesystem;
  std::error_code ec;
  if (!configPath_.empty() && fs::exists(configPath_, ec)) {
    fs::copy_file(configPath_, configPath_ + ".bak", fs::copy_options::overwrite_existing, ec);
    if (ec) {
      if (error != nullptr) *error = QString::fromStdString("cannot back up the settings file: " + ec.message());
      return false;
    }
  }
  const std::vector<std::string> oldKeys = config_.keys();
  config_ = core::Config::withDefaults();
  std::string ignored;
  theme_ = desktop::themeFromConfig(config_, &ignored);
  motion_ = motion::MotionSettings{};
  apply();
  const bool saved = save();
  if (!saved && error != nullptr) *error = lastError_;
  emit themeChanged();
  emit motionChanged();
  for (const std::string& k : oldKeys) emit settingChanged(QString::fromStdString(k));
  return saved;
}

bool ThemeManager::setDarkMode(bool dark) {
  if ((theme_.mode == desktop::ThemeMode::Dark) == dark) return true;
  desktop::Theme t;
  if (!desktop::themePreset(dark ? "classic-dark" : "classic", t)) return false;
  t.wallpaper = theme_.wallpaper;
  t.reducedGraphics = theme_.reducedGraphics;
  return setTheme(t);
}

bool ThemeManager::setDockPinned(const QStringList& ids) {
  if (!config_.set("dock.pinned", ids.join(',').toStdString()).isOk()) return false;
  const bool saved = save();
  emit themeChanged();
  return saved;
}

int ThemeManager::animationMs(double baseMs) const {
  if (!motion_.windowMotion()) return 0;
  return static_cast<int>(motion_.effectiveDurationMs(baseMs) + 0.5);
}

bool ThemeManager::ambientMotionAllowed() const {
  return motion_.allowsSpatialMotion() && !theme_.reducedGraphics;
}

}  // namespace screw::shell
