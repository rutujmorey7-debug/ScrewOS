#include "autostart.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

namespace screw::settings {

namespace {
struct Raw {
  AppEntry app;  // parsed (may be partial for override files)
  bool hidden = false, gnomeDisabled = false, override = false, added = false;
  bool valid = false;
};

QString val(const QString& line) { return line.mid(line.indexOf('=') + 1).trimmed(); }

Raw readRaw(const QString& path) {
  Raw r;
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text) || f.size() > 256 * 1024) return r;
  r.app.path = path;
  r.app.id = QFileInfo(path).fileName();
  bool in = false;
  while (!f.atEnd()) {
    const QString line = QString::fromUtf8(f.readLine()).trimmed();
    if (line.startsWith('[')) {
      in = line == "[Desktop Entry]";
      continue;
    }
    if (!in || line.isEmpty() || line.startsWith('#')) continue;
    const QString key = line.left(line.indexOf('=')).trimmed();
    if (key == "Name") r.app.name = val(line);
    else if (key == "Exec") r.app.exec = val(line);
    else if (key == "TryExec") r.app.tryExec = val(line);
    else if (key == "Hidden") r.hidden = val(line).toLower() == "true";
    else if (key == "X-GNOME-Autostart-enabled") r.gnomeDisabled = val(line).toLower() == "false";
    else if (key == "OnlyShowIn") r.app.onlyShowIn = val(line).split(';', Qt::SkipEmptyParts);
    else if (key == "NotShowIn") r.app.notShowIn = val(line).split(';', Qt::SkipEmptyParts);
    else if (key == "X-SCREW-Override") r.override = val(line).toLower() == "true";
    else if (key == "X-SCREW-Added") r.added = val(line).toLower() == "true";
    else if (key == "Type") r.valid = val(line) == "Application";
  }
  return r;
}

bool writeFile(const QString& path, const QString& text) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QSaveFile f(path);
  if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
  f.write(text.toUtf8());
  return f.commit();
}
}  // namespace

QString Autostart::defaultUserDir() {
  const QByteArray c = qgetenv("XDG_CONFIG_HOME");
  return (c.isEmpty() ? QDir::homePath() + "/.config" : QString::fromLocal8Bit(c)) + "/autostart";
}

Autostart::Autostart(QString userDir, QStringList systemDirs, QStringList desktops)
    : userDir_(userDir.isEmpty() ? defaultUserDir() : std::move(userDir)), systemDirs_(std::move(systemDirs)), desktops_(std::move(desktops)) {
  if (systemDirs_.isEmpty()) {
    const QByteArray c = qgetenv("XDG_CONFIG_DIRS");
    const QString list = c.isEmpty() ? QString("/etc/xdg") : QString::fromLocal8Bit(c);
    for (const QString& d : list.split(':', Qt::SkipEmptyParts)) systemDirs_ << d + "/autostart";
  }
  if (desktops_.isEmpty()) {
    desktops_ << "SCREW";
    for (const QString& d : QString::fromLocal8Bit(qgetenv("XDG_CURRENT_DESKTOP")).split(':', Qt::SkipEmptyParts)) desktops_ << d;
  }
}

bool Autostart::validId(const QString& id) {
  static const QRegularExpression re("^[A-Za-z0-9][A-Za-z0-9._+-]*\\.desktop$");
  return re.match(id).hasMatch();
}

QList<AutostartEntry> Autostart::list() const {
  // Merge by id: the user's file overrides the system one.
  QMap<QString, AutostartEntry> byId;
  QMap<QString, Raw> sysRaw;
  for (const QString& dir : systemDirs_) {
    for (const QString& fn : QDir(dir).entryList({"*.desktop"}, QDir::Files, QDir::Name)) {
      if (!validId(fn) || sysRaw.contains(fn)) continue;
      const Raw r = readRaw(dir + "/" + fn);
      if (!r.valid || r.app.name.isEmpty() || r.app.exec.isEmpty()) continue;
      sysRaw.insert(fn, r);
    }
  }
  for (auto it = sysRaw.begin(); it != sysRaw.end(); ++it) {
    AutostartEntry e{it.key(), it->app.path, it->app.name, it->app.exec, !(it->hidden || it->gnomeDisabled), true, false};
    byId.insert(it.key(), e);
  }
  for (const QString& fn : QDir(userDir_).entryList({"*.desktop"}, QDir::Files, QDir::Name)) {
    if (!validId(fn)) continue;
    const Raw r = readRaw(userDir_ + "/" + fn);
    if (!r.valid) continue;
    const bool disabled = r.hidden || r.gnomeDisabled;
    if (sysRaw.contains(fn)) {
      AutostartEntry e = byId.value(fn);
      e.enabled = !disabled;
      e.path = userDir_ + "/" + fn;
      if (!r.override && !r.app.exec.isEmpty()) {  // a complete user file replaces the system entry
        e.name = r.app.name.isEmpty() ? e.name : r.app.name;
        e.exec = r.app.exec;
      }
      byId.insert(fn, e);
    } else if (!r.app.name.isEmpty() && !r.app.exec.isEmpty()) {
      byId.insert(fn, {fn, userDir_ + "/" + fn, r.app.name, r.app.exec, !disabled, false, true});
    }
  }
  QList<AutostartEntry> out = byId.values();
  std::sort(out.begin(), out.end(), [](const AutostartEntry& a, const AutostartEntry& b) { return a.name.toLower() < b.name.toLower(); });
  return out;
}

QString Autostart::setEnabled(const QString& id, bool on) {
  if (!validId(id)) return "Invalid startup entry.";
  const QList<AutostartEntry> all = list();
  const AutostartEntry* cur = nullptr;
  for (const AutostartEntry& e : all)
    if (e.id == id) cur = &e;
  if (!cur) return "Unknown startup entry.";
  const QString userFile = userDir_ + "/" + id;
  const bool userExists = QFileInfo::exists(userFile);
  if (on) {
    if (!userExists) return {};  // the system entry is already on
    const Raw r = readRaw(userFile);
    if (r.override) {
      if (!QFile::remove(userFile)) return "Cannot update " + userFile;
      return {};
    }
    // Complete user file: drop the disabling keys.
    QFile f(userFile);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return "Cannot read " + userFile;
    QStringList kept;
    for (const QString& line : QString::fromUtf8(f.readAll()).split('\n')) {
      const QString key = line.left(line.indexOf('=')).trimmed();
      if (key == "Hidden" || key == "X-GNOME-Autostart-enabled") continue;
      kept << line;
    }
    f.close();
    return writeFile(userFile, kept.join('\n')) ? QString() : "Cannot update " + userFile;
  }
  if (userExists) {
    QFile f(userFile);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return "Cannot read " + userFile;
    QStringList lines;
    bool done = false;
    for (QString line : QString::fromUtf8(f.readAll()).split('\n')) {
      const QString key = line.left(line.indexOf('=')).trimmed();
      if (key == "Hidden") {
        line = "Hidden=true";
        done = true;
      }
      lines << line;
    }
    f.close();
    if (!done) {
      int at = lines.indexOf("[Desktop Entry]");
      lines.insert(at < 0 ? lines.size() : at + 1, "Hidden=true");
    }
    return writeFile(userFile, lines.join('\n')) ? QString() : "Cannot update " + userFile;
  }
  const QString text = QString("[Desktop Entry]\nType=Application\nName=%1\nHidden=true\nX-SCREW-Override=true\n").arg(cur->name);
  return writeFile(userFile, text) ? QString() : "Cannot write " + userFile;
}

QString Autostart::add(const AppEntry& app) {
  if (!validId(app.id)) return "Invalid application.";
  if (app.exec.isEmpty() || app.name.isEmpty()) return "The application has no command.";
  QString text = QString("[Desktop Entry]\nType=Application\nName=%1\nExec=%2\n").arg(app.name, app.exec);
  if (!app.icon.isEmpty()) text += "Icon=" + app.icon + "\n";
  if (app.terminal) text += "Terminal=true\n";
  text += "X-SCREW-Added=true\n";
  return writeFile(userDir_ + "/" + app.id, text) ? QString() : "Cannot write " + userDir_ + "/" + app.id;
}

QString Autostart::remove(const QString& id) {
  if (!validId(id)) return "Invalid startup entry.";
  for (const AutostartEntry& e : list())
    if (e.id == id) {
      if (e.system) return "System startup entries cannot be removed; turn them off instead.";
      return QFile::remove(userDir_ + "/" + id) ? QString() : "Cannot remove " + userDir_ + "/" + id;
    }
  return "Unknown startup entry.";
}

QList<Autostart::Command> Autostart::commandsToRun() const {
  QList<Command> out;
  QMap<QString, Raw> raw;
  for (const AutostartEntry& e : list()) {
    if (!e.enabled) continue;
    const Raw r = readRaw(e.path);
    // Show-in rules of the file that actually provides the command.
    bool applies = true;
    if (!r.app.onlyShowIn.isEmpty()) {
      applies = false;
      for (const QString& d : r.app.onlyShowIn) applies = applies || desktops_.contains(d);
    }
    for (const QString& d : r.app.notShowIn) applies = applies && !desktops_.contains(d);
    if (!applies) continue;
    if (!r.app.tryExec.isEmpty() && QStandardPaths::findExecutable(r.app.tryExec).isEmpty() && !QFileInfo(r.app.tryExec).isExecutable()) continue;
    const QStringList argv = execArgv(e.exec);
    if (argv.isEmpty()) continue;
    out.push_back({e.name, argv});
  }
  return out;
}

int runAutostart(const Autostart& autostart, std::function<bool(const QStringList&)> launcher) {
  if (!launcher) {
    launcher = [](const QStringList& argv) { return QProcess::startDetached(argv.first(), argv.mid(1)); };
  }
  int started = 0;
  for (const Autostart::Command& c : autostart.commandsToRun())
    if (!c.argv.isEmpty() && launcher(c.argv)) ++started;
  return started;
}

}  // namespace screw::settings
