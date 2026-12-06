#include "time_control.h"

#include <QRegularExpression>
#include <algorithm>

#include "../tool_runner.h"

namespace screw::settings {

namespace {
constexpr int kReadMs = 4000;
constexpr int kWriteMs = 60000;  // includes the authentication dialog
}  // namespace

TimeControl::TimeControl(Tools tools, QObject* parent) : QObject(parent), tools_(std::move(tools)) {}

QMap<QString, QString> TimeControl::parseShow(const QString& text) {
  QMap<QString, QString> m;
  for (const QString& line : text.split('\n')) {
    const int eq = line.indexOf('=');
    if (eq > 0) m.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
  }
  return m;
}

QMap<QString, QString> TimeControl::parseLocaleStatus(const QString& text) {
  QMap<QString, QString> m;
  for (const QString& raw : text.split('\n')) {
    const QString line = raw.trimmed();
    if (line.startsWith("System Locale:")) {
      const QRegularExpression re("LANG=(\\S+)");
      const auto mm = re.match(line);
      m.insert("locale", mm.hasMatch() ? mm.captured(1) : QString());
    } else if (line.startsWith("VC Keymap:")) {
      m.insert("keymap", line.section(':', 1).trimmed());
    } else if (line.startsWith("X11 Layout:")) {
      m.insert("layout", line.section(':', 1).trimmed());
    }
  }
  return m;
}

QStringList TimeControl::parseLocaleList(const QString& text) {
  QStringList out;
  for (QString l : text.split('\n')) {
    l = l.trimmed();
    if (l.isEmpty() || l == "C" || l == "POSIX" || l.startsWith("C.")) continue;
    if (!l.contains(".utf8", Qt::CaseInsensitive) && !l.contains(".utf-8", Qt::CaseInsensitive)) continue;
    l.replace(QRegularExpression("\\.utf-?8$", QRegularExpression::CaseInsensitiveOption), ".UTF-8");
    if (validLocale(l) && !out.contains(l)) out << l;
  }
  out.sort();
  return out;
}

bool TimeControl::validZone(const QString& zone) {
  static const QRegularExpression re("^[A-Za-z0-9_+\\-]+(/[A-Za-z0-9_+\\-]+){0,2}$");
  return zone.size() <= 64 && re.match(zone).hasMatch() && !zone.contains("..");
}

bool TimeControl::validLocale(const QString& locale) {
  static const QRegularExpression re("^[a-z]{2,3}(_[A-Z]{2})?\\.UTF-8(@[a-z]+)?$");
  return re.match(locale).hasMatch();
}

QString TimeControl::authorisationMessage(int exitCode, const QString& error) {
  if (exitCode == 126 || exitCode == 127) return "Administrator authorisation was not granted.";
  return error.trimmed().isEmpty() ? "The change could not be applied." : error.trimmed();
}

void TimeControl::refresh() {
  pending_ = 2;
  auto done = [this] {
    if (--pending_ == 0) emit refreshed();
  };
  shell::runTool(this, tools_.timedatectl, {"show", "-p", "Timezone", "-p", "NTP", "-p", "CanNTP", "-p", "NTPSynchronized"}, kReadMs, [this, done](const shell::ToolResult& r) {
    timeKnown_ = false;
    if (!r.started) {
      timeReason_ = "timedatectl is not installed.";
    } else if (!r.ok) {
      timeReason_ = "The time service (systemd-timedated) could not be reached" + (r.error.isEmpty() ? QString() : ": " + r.error.trimmed().left(160));
    } else {
      const auto m = parseShow(r.output);
      timezone_ = m.value("Timezone");
      canNtp_ = m.value("CanNTP") == "yes";
      ntp_ = m.value("NTP") == "yes";
      ntpSync_ = m.value("NTPSynchronized") == "yes";
      timeKnown_ = !timezone_.isEmpty();
      if (!timeKnown_) timeReason_ = "The time service returned no time zone.";
    }
    if (!timeKnown_) {
      zones_.clear();
      done();
      return;
    }
    shell::runTool(this, tools_.timedatectl, {"list-timezones"}, kReadMs, [this, done](const shell::ToolResult& z) {
      zones_.clear();
      if (z.ok)
        for (const QString& l : z.output.split('\n'))
          if (validZone(l.trimmed())) zones_ << l.trimmed();
      if (!zones_.contains(timezone_) && validZone(timezone_)) zones_.prepend(timezone_);
      done();
    });
  });
  shell::runTool(this, tools_.localectl, {"status"}, kReadMs, [this, done](const shell::ToolResult& r) {
    localeKnown_ = false;
    if (!r.started) {
      localeReason_ = "localectl is not installed.";
    } else if (!r.ok) {
      localeReason_ = "The locale service (systemd-localed) could not be reached" + (r.error.isEmpty() ? QString() : ": " + r.error.trimmed().left(160));
    } else {
      const auto m = parseLocaleStatus(r.output);
      systemLocale_ = m.value("locale");
      keymap_ = m.value("keymap");
      x11Layout_ = m.value("layout");
      localeKnown_ = true;
    }
    shell::runTool(this, tools_.locale, {"-a"}, kReadMs, [this, done](const shell::ToolResult& l) {
      locales_ = l.ok ? parseLocaleList(l.output) : QStringList();
      done();
    });
  });
}

void TimeControl::privileged(const QString& what, const QString& program, const QStringList& args) {
  shell::runTool(this, tools_.pkexec, QStringList{program} + args, kWriteMs, [this, what](const shell::ToolResult& r) {
    if (!r.started) {
      emit failed("pkexec is not installed, so system settings cannot be changed.");
      return;
    }
    if (!r.ok) {
      emit failed(authorisationMessage(r.exitCode, r.error));
      return;
    }
    emit applied(what);
  });
}

void TimeControl::setTimezone(const QString& zone) {
  if (!timeKnown_ || !validZone(zone) || !zones_.contains(zone)) {
    emit failed("Unknown time zone.");
    return;
  }
  privileged("timezone", tools_.timedatectl, {"set-timezone", zone});
}

void TimeControl::setNtp(bool on) {
  if (!timeKnown_ || !canNtp_) {
    emit failed("Automatic time is not available on this system.");
    return;
  }
  privileged("ntp", tools_.timedatectl, {"set-ntp", on ? "true" : "false"});
}

void TimeControl::setSystemLocale(const QString& locale) {
  if (!localeKnown_ || !validLocale(locale) || !locales_.contains(locale)) {
    emit failed("That language is not installed on this system.");
    return;
  }
  privileged("locale", tools_.localectl, {"set-locale", "LANG=" + locale});
}

}  // namespace screw::settings
