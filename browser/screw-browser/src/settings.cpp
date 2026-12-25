#include "settings.h"

#include <QDir>
#include <QStandardPaths>

#include "urlutil.h"

namespace screwb {

namespace {
QString defaultFile() {
  return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/screw-browser/preferences.ini";
}
const char* kEngines[] = {"duckduckgo", "google", "bing", "custom"};
}  // namespace

Settings::Settings(const QString& file, QObject* parent) : QObject(parent), s_(file.isEmpty() ? defaultFile() : file, QSettings::IniFormat) {}

QStringList Settings::keys() { return {"searchEngine", "customSearch", "homepage", "theme", "wallpaper", "reduceMotion"}; }

QString Settings::searchEngine() const {
  const QString v = s_.value("searchEngine", "duckduckgo").toString();
  for (const char* e : kEngines)
    if (v == e) return v;
  return "duckduckgo";
}
QString Settings::customSearchTemplate() const { return s_.value("customSearch").toString(); }
QString Settings::searchTemplate() const {
  const QString e = searchEngine();
  if (e == "google") return "https://www.google.com/search?q=%s";
  if (e == "bing") return "https://www.bing.com/search?q=%s";
  if (e == "custom" && isValidSearchTemplate(customSearchTemplate())) return customSearchTemplate();
  return "https://duckduckgo.com/?q=%s";
}
QString Settings::homepage() const {
  const QString h = s_.value("homepage", "kry://home").toString();
  const auto c = classify(h, searchTemplate());
  return c.kind == Classified::Search ? QStringLiteral("kry://home") : c.url.toString();
}
Settings::Theme Settings::theme() const {
  const QString v = s_.value("theme", "system").toString();
  return v == "light" ? Light : v == "dark" ? Dark : System;
}
QString Settings::themeName(Theme t) { return t == Light ? "light" : t == Dark ? "dark" : "system"; }
QString Settings::wallpaper() const {
  const QString w = s_.value("wallpaper").toString();
  return availableWallpapers().contains(w) ? w : QString();
}
bool Settings::reduceMotion() const { return s_.value("reduceMotion", false).toBool(); }
QString Settings::newsFeedsPath() const {
  return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/screw-browser/news-feeds.json";
}

QString Settings::wallpaperDir() {
  const QByteArray e = qgetenv("SCREW_BROWSER_WALLPAPERS");
  return e.isEmpty() ? QStringLiteral("/usr/share/backgrounds/screw") : QString::fromLocal8Bit(e);
}
QStringList Settings::availableWallpapers() {
  QStringList out;
  for (const QString& f : QDir(wallpaperDir()).entryList({"*.jpg", "*.jpeg", "*.png"}, QDir::Files, QDir::Name)) out << f;
  return out;
}

QString Settings::get(const QString& key) const {
  if (key == "searchEngine") return searchEngine();
  if (key == "customSearch") return customSearchTemplate();
  if (key == "homepage") return homepage();
  if (key == "theme") return themeName(theme());
  if (key == "wallpaper") return wallpaper();
  if (key == "reduceMotion") return reduceMotion() ? "true" : "false";
  return {};
}

bool Settings::set(const QString& key, const QString& value, QString* error) {
  auto fail = [&](const QString& m) {
    if (error) *error = m;
    return false;
  };
  if (value.size() > 600) return fail("value too long");
  if (key == "searchEngine") {
    bool ok = false;
    for (const char* e : kEngines) ok = ok || value == e;
    if (!ok) return fail("unknown search engine");
    if (value == "custom" && !isValidSearchTemplate(customSearchTemplate())) return fail("set a valid custom search URL first");
  } else if (key == "customSearch") {
    if (!value.isEmpty() && !isValidSearchTemplate(value)) return fail("custom search URL must be http(s) and contain %s exactly once");
  } else if (key == "homepage") {
    const auto c = classify(value, QString());
    if (c.kind == Classified::Search) return fail("homepage must be a kry:// page or an http(s) address");
    s_.setValue(key, c.url.toString());
    s_.sync();
    emit changed(key);
    return true;
  } else if (key == "theme") {
    if (value != "system" && value != "light" && value != "dark") return fail("theme must be system, light or dark");
  } else if (key == "wallpaper") {
    if (!value.isEmpty() && !availableWallpapers().contains(value)) return fail("unknown wallpaper");
  } else if (key == "reduceMotion") {
    if (value != "true" && value != "false") return fail("expected true or false");
    s_.setValue(key, value == "true");
    s_.sync();
    emit changed(key);
    return true;
  } else {
    return fail("unknown setting");
  }
  s_.setValue(key, value);
  s_.sync();
  emit changed(key);
  return true;
}

}  // namespace screwb
