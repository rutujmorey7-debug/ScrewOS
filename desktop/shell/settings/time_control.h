#pragma once

#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>

namespace screw::settings {

/// Date/time and language settings through `timedatectl` / `localectl` (systemd). Reads run directly; changes go through
/// `pkexec` so the shell never runs as root. Without systemd (or the tool) `known()` is false and nothing is invented.
class TimeControl : public QObject {
  Q_OBJECT
 public:
  struct Tools {
    QString timedatectl = "timedatectl", localectl = "localectl", locale = "locale", pkexec = "pkexec";
  };
  explicit TimeControl(QObject* parent = nullptr) : TimeControl(Tools(), parent) {}
  TimeControl(Tools tools, QObject* parent);

  // Date & time
  bool timeKnown() const noexcept { return timeKnown_; }
  QString timeReason() const { return timeReason_; }
  QString timezone() const { return timezone_; }
  QStringList timezones() const { return zones_; }
  bool canNtp() const noexcept { return canNtp_; }
  bool ntp() const noexcept { return ntp_; }
  bool ntpSynchronized() const noexcept { return ntpSync_; }
  // Language
  bool localeKnown() const noexcept { return localeKnown_; }
  QString localeReason() const { return localeReason_; }
  QString systemLocale() const { return systemLocale_; }  ///< e.g. "en_US.UTF-8" (LANG)
  QString keymap() const { return keymap_; }
  QString x11Layout() const { return x11Layout_; }
  QStringList installedLocales() const { return locales_; }  ///< UTF-8 locales that are generated on this system

  void refresh();
  void setTimezone(const QString& zone);  ///< Validated against timezones().
  void setNtp(bool on);
  void setSystemLocale(const QString& locale);  ///< Validated against installedLocales().

  /// "Key=Value" lines (timedatectl show) -> map.
  static QMap<QString, QString> parseShow(const QString& text);
  /// localectl status -> {"locale": "...", "keymap": "...", "layout": "..."}.
  static QMap<QString, QString> parseLocaleStatus(const QString& text);
  /// `locale -a` output -> sorted UTF-8 locales (C/POSIX excluded, "utf8" normalised to "UTF-8").
  static QStringList parseLocaleList(const QString& text);
  static bool validZone(const QString& zone);
  static bool validLocale(const QString& locale);
  static QString authorisationMessage(int exitCode, const QString& error);

 signals:
  void refreshed();
  void applied(const QString& what);
  void failed(const QString& message);

 private:
  void privileged(const QString& what, const QString& program, const QStringList& args);
  Tools tools_;
  bool timeKnown_ = false, localeKnown_ = false, canNtp_ = false, ntp_ = false, ntpSync_ = false;
  QString timeReason_ = "Not read yet", localeReason_ = "Not read yet", timezone_, systemLocale_, keymap_, x11Layout_;
  QStringList zones_, locales_;
  int pending_ = 0;
};

}  // namespace screw::settings
