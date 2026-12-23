#include "app_entries.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <algorithm>

namespace screw::settings {

namespace {
QStringList splitList(const QString& v) {
  QStringList out;
  for (const QString& s : v.split(';', Qt::SkipEmptyParts)) out << s.trimmed();
  return out;
}
bool truthy(const QString& v) { return v.trimmed().toLower() == "true"; }
}  // namespace

bool parseDesktopFile(const QString& path, AppEntry* out) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text) || f.size() > 256 * 1024) return false;
  AppEntry e;
  e.path = path;
  e.id = QFileInfo(path).fileName();
  bool inEntry = false, isApp = false;
  while (!f.atEnd()) {
    const QString line = QString::fromUtf8(f.readLine()).trimmed();
    if (line.isEmpty() || line.startsWith('#')) continue;
    if (line.startsWith('[')) {
      inEntry = line == "[Desktop Entry]";
      continue;
    }
    if (!inEntry) continue;
    const int eq = line.indexOf('=');
    if (eq < 0) continue;
    const QString key = line.left(eq).trimmed(), val = line.mid(eq + 1).trimmed();
    if (key == "Type") isApp = val == "Application";
    else if (key == "Name") e.name = val;
    else if (key == "Comment") e.comment = val;
    else if (key == "Exec") e.exec = val;
    else if (key == "TryExec") e.tryExec = val;
    else if (key == "Icon") e.icon = val;
    else if (key == "MimeType") e.mimeTypes = splitList(val);
    else if (key == "Categories") e.categories = splitList(val);
    else if (key == "OnlyShowIn") e.onlyShowIn = splitList(val);
    else if (key == "NotShowIn") e.notShowIn = splitList(val);
    else if (key == "NoDisplay") e.noDisplay = truthy(val);
    else if (key == "Hidden") e.hidden = truthy(val);
    else if (key == "Terminal") e.terminal = truthy(val);
    else if (key == "X-Screw-StartMenu") e.startMenu = truthy(val);
  }
  if (!isApp || e.name.isEmpty() || e.exec.isEmpty()) return false;
  *out = e;
  return true;
}

QString userApplicationsDir() {
  const QByteArray home = qgetenv("XDG_DATA_HOME");
  return (home.isEmpty() ? QDir::homePath() + "/.local/share" : QString::fromLocal8Bit(home)) + "/applications";
}

QStringList defaultApplicationDirs() {
  QStringList dirs{userApplicationsDir()};
  const QByteArray data = qgetenv("XDG_DATA_DIRS");
  const QString list = data.isEmpty() ? QString("/usr/local/share:/usr/share") : QString::fromLocal8Bit(data);
  for (const QString& d : list.split(':', Qt::SkipEmptyParts)) dirs << d + "/applications";
  return dirs;
}

QList<AppEntry> scanApplications(const QStringList& dirs, const QString& userDir) {
  QList<AppEntry> out;
  QSet<QString> seen;
  const QString userClean = QDir::cleanPath(userDir);
  for (const QString& dir : dirs) {
    const QDir d(dir);
    const QStringList files = d.entryList({"*.desktop"}, QDir::Files, QDir::Name);
    for (const QString& fn : files) {
      if (seen.contains(fn)) continue;
      AppEntry e;
      if (!parseDesktopFile(d.filePath(fn), &e)) continue;
      seen.insert(fn);
      e.userOwned = QDir::cleanPath(dir) == userClean;
      out.push_back(e);
    }
  }
  return out;
}

QStringList execArgv(const QString& exec) {
  // Drop field codes first (outside of quotes they are separate tokens or glued to text).
  QString cleaned;
  for (int i = 0; i < exec.size(); ++i) {
    if (exec[i] == '%' && i + 1 < exec.size()) {
      const QChar c = exec[i + 1];
      ++i;
      if (c == '%') cleaned += '%';
      continue;  // %f %F %u %U %i %c %k and the deprecated ones are removed
    }
    cleaned += exec[i];
  }
  QStringList args = QProcess::splitCommand(cleaned);
  args.removeAll(QString());
  return args;
}

// ---- mime defaults --------------------------------------------------------------------------------------

MimeDefaults::MimeDefaults(QString configDir) {
  if (configDir.isEmpty()) {
    const QByteArray c = qgetenv("XDG_CONFIG_HOME");
    configDir = c.isEmpty() ? QDir::homePath() + "/.config" : QString::fromLocal8Bit(c);
  }
  file_ = configDir + "/mimeapps.list";
}

bool MimeDefaults::validMime(const QString& m) {
  static const QRegularExpression re("^[A-Za-z0-9][A-Za-z0-9!#$&^_.+-]*/[A-Za-z0-9][A-Za-z0-9!#$&^_.+-]*$");
  return re.match(m).hasMatch();
}

bool MimeDefaults::validDesktopId(const QString& id) {
  static const QRegularExpression re("^[A-Za-z0-9][A-Za-z0-9._+-]*\\.desktop$");
  return re.match(id).hasMatch();
}

static QStringList readLines(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
  return QString::fromUtf8(f.readAll()).split('\n');
}

QString MimeDefaults::defaultFor(const QString& mime) const {
  bool in = false;
  for (const QString& raw : readLines(file_)) {
    const QString line = raw.trimmed();
    if (line.startsWith('[')) {
      in = line == "[Default Applications]";
      continue;
    }
    if (!in) continue;
    const int eq = line.indexOf('=');
    if (eq > 0 && line.left(eq).trimmed() == mime) {
      const QStringList ids = splitList(line.mid(eq + 1));
      return ids.isEmpty() ? QString() : ids.first();
    }
  }
  return {};
}

bool MimeDefaults::setDefault(const QString& mime, const QString& id, QString* error) {
  auto fail = [&](const QString& m) {
    if (error) *error = m;
    return false;
  };
  if (!validMime(mime)) return fail("Invalid file type.");
  if (!validDesktopId(id)) return fail("Invalid application.");
  QStringList lines = readLines(file_);
  while (!lines.isEmpty() && lines.last().isEmpty()) lines.removeLast();
  int sectionAt = -1, keyAt = -1;
  for (int i = 0; i < lines.size(); ++i) {
    const QString line = lines[i].trimmed();
    if (line.startsWith('[')) {
      if (sectionAt >= 0 && keyAt < 0) {  // end of our section without the key: insert at its end
        keyAt = -2 - i;
        break;
      }
      if (line == "[Default Applications]") sectionAt = i;
      continue;
    }
    if (sectionAt >= 0 && keyAt == -1) {
      const int eq = line.indexOf('=');
      if (eq > 0 && line.left(eq).trimmed() == mime) {
        keyAt = i;
        break;
      }
    }
  }
  const QString newLine = mime + "=" + id + ";";
  if (keyAt >= 0) {
    QStringList rest = splitList(lines[keyAt].mid(lines[keyAt].indexOf('=') + 1));
    rest.removeAll(id);
    lines[keyAt] = mime + "=" + id + ";" + (rest.isEmpty() ? QString() : rest.join(';') + ";");
  } else if (sectionAt >= 0) {
    const int at = keyAt <= -2 ? -(keyAt + 2) : lines.size();
    lines.insert(at, newLine);
  } else {
    if (!lines.isEmpty()) lines << QString();
    lines << "[Default Applications]" << newLine;
  }
  QDir().mkpath(QFileInfo(file_).absolutePath());
  QSaveFile out(file_);
  if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) return fail("Cannot write " + file_);
  out.write((lines.join('\n') + "\n").toUtf8());
  if (!out.commit()) return fail("Cannot save " + file_);
  return true;
}

QList<AppEntry> MimeDefaults::candidates(const QString& mime, const QList<AppEntry>& apps) {
  QList<AppEntry> out;
  for (const AppEntry& a : apps)
    if (!a.hidden && a.mimeTypes.contains(mime)) out.push_back(a);
  std::sort(out.begin(), out.end(), [](const AppEntry& x, const AppEntry& y) { return x.name.toLower() < y.name.toLower(); });
  return out;
}

}  // namespace screw::settings
