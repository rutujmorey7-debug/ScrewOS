#pragma once
#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>

namespace screwb {

/// User preferences (QSettings, INI under ~/.config/screw-browser). All values are validated on write.
class Settings : public QObject {
  Q_OBJECT
 public:
  explicit Settings(const QString& file = QString(), QObject* parent = nullptr);

  enum Theme { System, Light, Dark };

  QString searchEngine() const;  // "duckduckgo" | "google" | "bing" | "custom"
  QString customSearchTemplate() const;
  QString searchTemplate() const;  // resolved template for the active engine
  QString homepage() const;        // kry://home or an http(s) URL
  Theme theme() const;
  QString wallpaper() const;  // file name inside the wallpaper directory, or "" for the plain gradient
  bool reduceMotion() const;
  QString newsFeedsPath() const;

  /// Sets a preference by key. Returns false (and leaves everything unchanged) when the key is unknown or the value invalid.
  bool set(const QString& key, const QString& value, QString* error = nullptr);
  QString get(const QString& key) const;
  static QStringList keys();
  static QString themeName(Theme t);

  static QString wallpaperDir();  // overridable with SCREW_BROWSER_WALLPAPERS (tests)
  static QStringList availableWallpapers();

 signals:
  void changed(const QString& key);

 private:
  QSettings s_;
};

}  // namespace screwb
