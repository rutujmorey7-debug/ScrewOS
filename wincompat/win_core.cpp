#include "win_core.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>
#include <cstdio>
#include <memory>

namespace screw::wincompat {
namespace {

QString hexSha(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return {};
  QCryptographicHash h(QCryptographicHash::Sha256);
  h.addData(&f);
  return QString::fromLatin1(h.result().toHex());
}
quint16 u16(const QByteArray& b, int o) { return o + 2 <= b.size() ? static_cast<quint16>(static_cast<uchar>(b[o]) | (static_cast<uchar>(b[o + 1]) << 8)) : 0; }
quint32 u32(const QByteArray& b, int o) { return o + 4 <= b.size() ? static_cast<quint32>(u16(b, o)) | (static_cast<quint32>(u16(b, o + 2)) << 16) : 0; }

QString decodeText(const QByteArray& b) {
  if (b.startsWith("\xff\xfe")) return QString::fromUtf16(reinterpret_cast<const char16_t*>(b.constData() + 2), (b.size() - 2) / 2);
  if (b.startsWith("\xef\xbb\xbf")) return QString::fromUtf8(b.mid(3));
  return QString::fromUtf8(b);
}

bool isHostX86_64() { return QSysInfo::currentCpuArchitecture() == "x86_64"; }

QString nowIso() { return QDateTime::currentDateTimeUtc().toString("yyyy-MM-ddTHH:mm:ssZ"); }

QString slug(const QString& s) {
  QString o;
  for (const QChar c : s) o += (c.isLetterOrNumber() && c.unicode() < 128) || c == '.' || c == '_' || c == '-' ? c : QChar('-');
  return o.left(50);
}

QString tail(const QString& s, int n = 1500) { return s.size() > n ? "…" + s.right(n) : s; }

// Runs a plain tool (tar …) asynchronously; cb(ok, output).
void runTool(QObject* owner, const QString& program, const QStringList& args, std::function<void(bool, QString)> cb) {
  const QString exe = QStandardPaths::findExecutable(program);
  if (exe.isEmpty()) { cb(false, program + " is not installed"); return; }
  auto* p = new QProcess(owner);
  p->setProcessChannelMode(QProcess::MergedChannels);
  QObject::connect(p, &QProcess::finished, owner, [p, cb](int code, QProcess::ExitStatus st) {
    const QString out = QString::fromUtf8(p->readAll());
    p->deleteLater();
    cb(st == QProcess::NormalExit && code == 0, out);
  });
  QObject::connect(p, &QProcess::errorOccurred, owner, [p, cb](QProcess::ProcessError e) {
    if (e == QProcess::FailedToStart) { p->deleteLater(); cb(false, "could not start the program"); }
  });
  p->start(exe, args);
}

}  // namespace

QString winKindName(WinKind k) {
  switch (k) {
    case WinKind::Exe: return "Windows program (EXE)";
    case WinKind::Dll: return "Windows library (DLL)";
    case WinKind::Msi: return "Windows Installer package (MSI)";
    case WinKind::Bat: return "Batch script (BAT)";
    case WinKind::Cmd: return "Command script (CMD)";
    case WinKind::Reg: return "Registry file (REG)";
    case WinKind::Ini: return "Configuration file (INI)";
    case WinKind::Cab: return "Cabinet archive (CAB)";
    case WinKind::Msu: return "Windows Update package (MSU)";
    case WinKind::Ps1: return "PowerShell script (PS1)";
    case WinKind::Unknown: break;
  }
  return "Unknown file type";
}

bool validPrefixName(const QString& n) { return QRegularExpression("^[A-Za-z0-9][A-Za-z0-9._-]{0,39}$").match(n).hasMatch() && !n.contains(".."); }
bool validWindowsVersion(const QString& v) { return QStringList{"win11", "win10", "win81", "win8", "win7", "vista", "winxp", "win2k"}.contains(v); }
bool validExeName(const QString& n) { return QRegularExpression("^[A-Za-z0-9][A-Za-z0-9._ -]{0,100}\\.exe$", QRegularExpression::CaseInsensitiveOption).match(n).hasMatch(); }
bool validEnvVar(const QString& name, const QString& value) {
  if (!QRegularExpression("^[A-Z][A-Z0-9_]{0,39}$").match(name).hasMatch()) return false;
  if (name.startsWith("LD_") || name.startsWith("MALLOC") || name == "PATH" || name == "HOME" || name == "USER" || name == "DISPLAY" || name.startsWith("XDG_")) return false;
  if (name.startsWith("WINE") && !QStringList{"WINEDLLOVERRIDES", "WINEESYNC", "WINEFSYNC", "WINEDEBUG"}.contains(name)) return false;
  if (value.size() > 500) return false;
  for (const QChar c : value)
    if (c.unicode() < 32 || c.unicode() == 127) return false;
  return true;
}

// ---- file recognition -------------------------------------------------------------------------------------------------------------

WinFileInfo inspectWinFile(const QString& path, bool runtimeHas32) {
  WinFileInfo r;
  const QFileInfo fi(path);
  r.path = fi.canonicalFilePath();
  if (r.path.isEmpty() || !fi.isFile()) { r.error = "Not a regular file: " + path; return r; }
  QFile f(r.path);
  if (!f.open(QIODevice::ReadOnly)) { r.error = "Permission denied reading " + path; return r; }
  r.size = fi.size();
  const QString ext = fi.suffix().toLower();
  QByteArray head = f.read(8192);
  r.sha256 = hexSha(r.path);

  if (head.startsWith("MZ")) {
    const quint32 pe = u32(head, 0x3c);
    if (pe > 0 && pe + 256 > static_cast<quint32>(head.size()) && pe < 1u << 20) {
      f.seek(0);
      head = f.read(static_cast<qint64>(pe) + 512);
    }
    if (pe > 0 && static_cast<int>(pe) + 24 < head.size() && head.mid(static_cast<int>(pe), 4) == QByteArray("PE\0\0", 4)) {
      const int c = static_cast<int>(pe) + 4;
      const quint16 machine = u16(head, c), chars = u16(head, c + 18), optMagic = u16(head, c + 20);
      const int opt = c + 20;
      r.hasPe = true;
      r.kind = (chars & 0x2000) ? WinKind::Dll : WinKind::Exe;
      r.machine = machine == 0x8664 ? "x64 (64-bit)" : machine == 0x14c ? "x86 (32-bit)" : machine == 0xaa64 ? "ARM64" : "machine 0x" + QString::number(machine, 16);
      r.is64 = machine == 0x8664 || machine == 0xaa64;
      const quint16 sub = u16(head, opt + 68);
      r.subsystem = sub == 2 ? "Windows GUI" : sub == 3 ? "Windows console" : "subsystem " + QString::number(sub);
      const int ddOff = opt + (optMagic == 0x20b ? 112 : 96) + 14 * 8;
      r.dotnet = u32(head, ddOff) != 0 && u32(head, ddOff + 4) != 0;
      if (r.dotnet) r.notes << ".NET program: needs Wine Mono or a .NET runtime in the prefix; compatibility varies.";
      const bool hostOk = isHostX86_64();
      if (machine == 0xaa64 || (machine == 0x8664 && !hostOk)) r.blockers << "Built for " + r.machine + "; this computer cannot run it.";
      if (machine == 0x14c && !runtimeHas32) r.blockers << "This is a 32-bit program. 32-bit Wine (wine32:i386) is not installed on this system.";
    } else {
      r.kind = WinKind::Exe;
      r.blockers << "This is a DOS or 16-bit Windows program (no PE header); 64-bit Wine cannot run it.";
    }
    if (r.kind == WinKind::Exe) {
      r.canRun = r.blockers.isEmpty();
      r.notes << "Unfamiliar Windows programs run with your user's permissions. By default Wine shows your whole Linux filesystem as the Z: drive and the program can use the network.";
    } else {
      r.notes << "A DLL is a library, not a program, so there is nothing to run. It is shown for information only.";
    }
    return r;
  }
  if (head.startsWith("\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1") && ext == "msi") {
    r.kind = WinKind::Msi;
    r.canInstall = true;
    r.notes << "Installs through msiexec inside the Wine prefix you choose. Installers can run custom actions; install only from sources you trust.";
    return r;
  }
  if (head.startsWith("MSCF")) {
    r.kind = ext == "msu" ? WinKind::Msu : WinKind::Cab;
    r.notes << (r.kind == WinKind::Msu ? "Windows Update packages are not supported by Wine, so this cannot be installed." : "Cabinet archives can be unpacked with cabextract. No action is offered in this release.");
    return r;
  }
  if (ext == "bat" || ext == "cmd" || ext == "reg" || ext == "ini" || ext == "ps1") {
    const QString text = decodeText(head);
    r.preview = text.left(4000);
    if (ext == "reg") {
      if (!text.startsWith("Windows Registry Editor Version 5.00") && !text.startsWith("REGEDIT4")) { r.blockers << "Not a valid registry export (missing header)."; return r; }
      r.kind = WinKind::Reg;
      r.canImportReg = true;
      int keys = 0;
      for (const QString& l : text.split('\n')) keys += l.trimmed().startsWith('[');
      r.notes << "Registry import changes the registry of the Wine prefix you choose (about " + QString::number(keys) + " key lines in the first part of the file), never the Linux system.";
    } else if (ext == "bat" || ext == "cmd") {
      r.kind = ext == "bat" ? WinKind::Bat : WinKind::Cmd;
      r.canRunScript = true;
      r.notes << "Opening a script only shows it. Running it is a separate step, executed by Wine's cmd.exe, and can change files in the prefix and (through Z:) your Linux files.";
    } else if (ext == "ini") {
      r.kind = WinKind::Ini;
      r.notes << "Configuration files are shown, not run.";
    } else {
      r.kind = WinKind::Ps1;
      r.notes << "Wine has no PowerShell, so this script cannot be run. It is shown as text.";
    }
    return r;
  }
  r.blockers << "SCREW OS does not recognise this as a Windows file.";
  return r;
}

// ---- runtime -----------------------------------------------------------------------------------------------------------------------

Runtime detectRuntime() {
  Runtime rt;
  rt.winePath = QStandardPaths::findExecutable("wine");
  if (!rt.winePath.isEmpty()) {
    QProcess p;
    p.setProcessEnvironment(QProcessEnvironment());  // empty: the host's tuning variables must not reach Wine
    p.setProgram(rt.winePath);
    p.setArguments({"--version"});
    p.start();
    if (p.waitForFinished(15000)) rt.wineVersion = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
  }
  rt.wine32 = QFile::exists("/usr/lib/wine/wine") || QDir("/usr/lib/i386-linux-gnu/wine").exists();
  rt.winetricks = !QStandardPaths::findExecutable("winetricks").isEmpty();
  rt.cabextract = !QStandardPaths::findExecutable("cabextract").isEmpty();
  const QString home = QDir::homePath();
  QStringList dirs{home + "/.steam/steam/compatibilitytools.d", home + "/.steam/root/compatibilitytools.d", home + "/.local/share/Steam/compatibilitytools.d",
                   "/usr/share/steam/compatibilitytools.d", home + "/.steam/steam/steamapps/common", home + "/.local/share/Steam/steamapps/common"};
  QStringList seen;
  for (const QString& d : dirs)
    for (const QFileInfo& e : QDir(d).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
      if (QFileInfo::exists(e.absoluteFilePath() + "/proton") && (e.fileName().contains("roton") || QFileInfo::exists(e.absoluteFilePath() + "/toolmanifest.vdf"))) {
        const QString c = e.canonicalFilePath();
        if (seen.contains(c)) continue;
        seen << c;
        rt.proton.append({e.fileName(), c});
      }
  return rt;
}

// ---- jobs --------------------------------------------------------------------------------------------------------------------------

void WineJob::start(const QStringList& args, const QString& workDir, const QString& logFile, std::function<void(JobResult)> cb, const QString& program, int timeoutMs) {
  auto* p = new QProcess(this);
  p->setProcessChannelMode(QProcess::MergedChannels);
  p->setProcessEnvironment(env_);
  if (!workDir.isEmpty() && QDir(workDir).exists()) p->setWorkingDirectory(workDir);
  auto log = std::make_shared<QFile>(logFile);
  QDir().mkpath(QFileInfo(logFile).absolutePath());
  if (log->open(QIODevice::WriteOnly | QIODevice::Append)) log->write(("$ wine " + args.join(' ') + "  [" + nowIso() + "]\n").toUtf8());
  auto captured = std::make_shared<QByteArray>();
  connect(p, &QProcess::readyRead, this, [this, p, log, captured] {
    const QByteArray d = p->readAll();
    if (log->isOpen()) log->write(d);
    if (captured->size() < 65536) captured->append(d);
    emit output(QString::fromUtf8(d));
  });
  connect(p, &QProcess::errorOccurred, this, [this, cb, logFile, log](QProcess::ProcessError e) {
    if (e != QProcess::FailedToStart) return;
    JobResult r;
    r.logFile = logFile;
    r.log = "Wine could not be started.";
    cb(r);
    deleteLater();
  });
  connect(p, &QProcess::finished, this, [this, p, cb, logFile, log, captured](int code, QProcess::ExitStatus st) {
    *captured += p->readAll();
    if (log->isOpen()) { log->write(QString("[exit %1]\n").arg(code).toUtf8()); log->close(); }
    JobResult r;
    r.started = true;
    r.exitCode = code;
    r.ok = st == QProcess::NormalExit && code == 0;
    r.log = QString::fromUtf8(*captured);
    r.logFile = logFile;
    cb(r);
    deleteLater();
  });
  if (timeoutMs > 0) QTimer::singleShot(timeoutMs, p, [p] { if (p->state() != QProcess::NotRunning) p->kill(); });
  p->start(program.isEmpty() ? wine_ : program, args);
}

// ---- prefixes -----------------------------------------------------------------------------------------------------------------------

PrefixStore::PrefixStore(QString root, QObject* parent) : QObject(parent) {
  root_ = root.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/screw/wine" : root;
  QDir().mkpath(root_ + "/prefixes");
  wine_ = QStandardPaths::findExecutable("wine");
}

QStringList PrefixStore::names() const {
  QStringList out;
  for (const QFileInfo& e : QDir(root_ + "/prefixes").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
    if (validPrefixName(e.fileName()) && !e.isSymLink()) out << e.fileName();
  return out;
}

bool PrefixStore::meta(const QString& name, PrefixMeta* out) const {
  if (!validPrefixName(name)) return false;
  QFile f(prefixDir(name) + "/screw-prefix.json");
  if (!f.open(QIODevice::ReadOnly)) return false;
  const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
  if (o.isEmpty()) return false;
  PrefixMeta m;
  m.name = name;
  m.arch = o["arch"].toString("win64");
  m.winVersion = o["winVersion"].toString("win10");
  m.created = o["created"].toString();
  m.notes = o["notes"].toString();
  const QJsonObject envObj = o["env"].toObject();
  for (auto it = envObj.begin(); it != envObj.end(); ++it)
    if (validEnvVar(it.key(), it.value().toString())) m.env[it.key()] = it.value().toString();
  const QJsonObject s = o["settings"].toObject();
  for (auto it = s.begin(); it != s.end(); ++it) m.settings[it.key()] = it.value().toString();
  for (const QJsonValue& v : o["baseline"].toArray()) m.baselineProgramDirs << v.toString();
  if (m.arch != "win32" && m.arch != "win64") m.arch = "win64";
  if (!validWindowsVersion(m.winVersion)) m.winVersion = "win10";
  *out = m;
  return true;
}

bool PrefixStore::saveMeta(const PrefixMeta& m, QString* err) const {
  QJsonObject o, env, set;
  o["arch"] = m.arch;
  o["winVersion"] = m.winVersion;
  o["created"] = m.created;
  o["notes"] = m.notes;
  for (auto it = m.env.begin(); it != m.env.end(); ++it) env[it.key()] = it.value();
  for (auto it = m.settings.begin(); it != m.settings.end(); ++it) set[it.key()] = it.value();
  o["env"] = env;
  o["settings"] = set;
  o["baseline"] = QJsonArray::fromStringList(m.baselineProgramDirs);
  QSaveFile f(prefixDir(m.name) + "/screw-prefix.json");
  if (!f.open(QIODevice::WriteOnly)) { if (err) *err = "Cannot write the prefix settings"; return false; }
  f.write(QJsonDocument(o).toJson());
  if (!f.commit()) { if (err) *err = "Cannot write the prefix settings"; return false; }
  return true;
}

QProcessEnvironment PrefixStore::environmentFor(const QString& prefix, bool verbose) const {
  const QProcessEnvironment host = QProcessEnvironment::systemEnvironment();
  QProcessEnvironment e;
  for (const char* k : {"PATH", "HOME", "USER", "LOGNAME", "LANG", "DISPLAY", "WAYLAND_DISPLAY", "XDG_RUNTIME_DIR", "XAUTHORITY", "DBUS_SESSION_BUS_ADDRESS",
                        "PULSE_SERVER", "XDG_SESSION_TYPE", "XDG_DATA_DIRS", "XDG_DATA_HOME", "XDG_CONFIG_HOME"})
    if (host.contains(k)) e.insert(k, host.value(k));
  if (!e.contains("PATH")) e.insert("PATH", "/usr/local/bin:/usr/bin:/bin");
  e.insert("WINEPREFIX", prefixDir(prefix));
  e.insert("WINEDEBUG", verbose ? "err+all,fixme-all" : "-all");
  PrefixMeta m;
  if (meta(prefix, &m)) {
    for (auto it = m.env.begin(); it != m.env.end(); ++it)
      if (validEnvVar(it.key(), it.value())) e.insert(it.key(), it.value());
    e.insert("WINEARCH", m.arch);
  }
  return e;
}

QStringList PrefixStore::programDirs(const QString& prefix) const {
  QStringList out;
  for (const char* p : {"/drive_c/Program Files", "/drive_c/Program Files (x86)"})
    for (const QFileInfo& e : QDir(prefixDir(prefix) + p).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) out << QString(p).mid(9) + "/" + e.fileName();
  return out;
}

void PrefixStore::runRegSeq(const QString& prefix, const QList<QStringList>& cmds, const QString& what, std::function<void(bool, QString)> cb) {
  if (wine_.isEmpty()) { cb(false, "Wine is not installed."); return; }
  auto idx = std::make_shared<int>(0);
  auto step = std::make_shared<std::function<void()>>();
  *step = [this, prefix, cmds, what, cb, idx, step] {
    if (*idx >= cmds.size()) { cb(true, what); return; }
    auto* job = new WineJob(wine_, environmentFor(prefix), this);
    job->start(cmds[*idx], QString(), logDir() + "/settings-" + slug(prefix) + ".log", [cb, idx, step, what](JobResult r) {
      if (!r.ok) { cb(false, "Could not apply: " + what + " — " + tail(r.log, 300)); return; }
      ++*idx;
      (*step)();
    });
  };
  (*step)();
}

static QStringList regAdd(const QString& key, const QString& name, const QString& value, const QString& type = "REG_SZ") {
  return {"reg", "add", key, "/v", name, "/t", type, "/d", value, "/f"};
}

static void storeSetting(PrefixStore* s, const QString& prefix, const QString& key, const QString& value, const QString& winVersion = {}) {
  PrefixMeta m;
  if (!s->meta(prefix, &m)) return;
  if (value.isNull()) m.settings.remove(key);
  else m.settings[key] = value;
  if (!winVersion.isEmpty()) m.winVersion = winVersion;
  s->saveMeta(m, nullptr);
}

void PrefixStore::setWindowsVersion(const QString& prefix, const QString& ver, std::function<void(bool, QString)> cb) {
  if (!validPrefixName(prefix) || !validWindowsVersion(ver)) { cb(false, "Invalid prefix or Windows version."); return; }
  runRegSeq(prefix, {regAdd("HKCU\\Software\\Wine", "Version", ver)}, "Windows version " + ver, [this, prefix, ver, cb](bool ok, QString m) {
    if (ok) storeSetting(this, prefix, "winVersion", ver, ver);
    cb(ok, m);
  });
}

void PrefixStore::setAppWindowsVersion(const QString& prefix, const QString& exeName, const QString& ver, std::function<void(bool, QString)> cb) {
  if (!validPrefixName(prefix) || !validExeName(exeName) || !validWindowsVersion(ver)) { cb(false, "Invalid prefix, program name or Windows version."); return; }
  runRegSeq(prefix, {regAdd("HKCU\\Software\\Wine\\AppDefaults\\" + exeName, "Version", ver)}, exeName + " reports Windows " + ver, [this, prefix, exeName, ver, cb](bool ok, QString m) {
    if (ok) storeSetting(this, prefix, "appver:" + exeName, ver);
    cb(ok, m);
  });
}

void PrefixStore::setVirtualDesktop(const QString& prefix, bool on, const QString& size, std::function<void(bool, QString)> cb) {
  if (!validPrefixName(prefix) || (on && !QRegularExpression("^\\d{3,4}x\\d{3,4}$").match(size).hasMatch())) { cb(false, "Invalid desktop size (use e.g. 1280x720)."); return; }
  QList<QStringList> cmds;
  if (on) cmds << regAdd("HKCU\\Software\\Wine\\Explorer", "Desktop", "Default") << regAdd("HKCU\\Software\\Wine\\Explorer\\Desktops", "Default", size);
  else cmds << QStringList{"reg", "delete", "HKCU\\Software\\Wine\\Explorer", "/v", "Desktop", "/f"};
  runRegSeq(prefix, cmds, on ? "Virtual desktop " + size : "Virtual desktop off", [this, prefix, on, size, cb](bool ok, QString m) {
    if (ok) storeSetting(this, prefix, "desktop", on ? size : QString());
    // Deleting a value that never existed makes reg fail; that is not an error for "off".
    cb(ok, m);
  });
}

void PrefixStore::setDpi(const QString& prefix, int dpi, std::function<void(bool, QString)> cb) {
  if (!validPrefixName(prefix) || dpi < 96 || dpi > 480) { cb(false, "DPI must be between 96 and 480."); return; }
  runRegSeq(prefix, {regAdd("HKCU\\Control Panel\\Desktop", "LogPixels", QString::number(dpi), "REG_DWORD")}, "Scaling " + QString::number(dpi) + " DPI", [this, prefix, dpi, cb](bool ok, QString m) {
    if (ok) storeSetting(this, prefix, "dpi", QString::number(dpi));
    cb(ok, m);
  });
}

void PrefixStore::setRenderer(const QString& prefix, const QString& renderer, std::function<void(bool, QString)> cb) {
  if (!validPrefixName(prefix) || !QStringList{"gl", "vulkan", "gdi", "no3d"}.contains(renderer)) { cb(false, "Unknown graphics renderer."); return; }
  runRegSeq(prefix, {regAdd("HKCU\\Software\\Wine\\Direct3D", "renderer", renderer)}, "Graphics renderer " + renderer, [this, prefix, renderer, cb](bool ok, QString m) {
    if (ok) storeSetting(this, prefix, "renderer", renderer);
    cb(ok, m);
  });
}

void PrefixStore::setAudioDriver(const QString& prefix, const QString& driver, std::function<void(bool, QString)> cb) {
  if (!validPrefixName(prefix) || !QStringList{"pulse", "alsa", "oss"}.contains(driver)) { cb(false, "Unknown audio driver."); return; }
  runRegSeq(prefix, {regAdd("HKCU\\Software\\Wine\\Drivers", "Audio", driver)}, "Audio driver " + driver, [this, prefix, driver, cb](bool ok, QString m) {
    if (ok) storeSetting(this, prefix, "audio", driver);
    cb(ok, m);
  });
}

bool PrefixStore::zDriveExposed(const QString& prefix) const { return QFileInfo(prefixDir(prefix) + "/dosdevices/z:").isSymLink(); }

bool PrefixStore::setZDrive(const QString& prefix, bool exposed, QString* err) {
  if (!validPrefixName(prefix) || !QDir(prefixDir(prefix) + "/dosdevices").exists()) { if (err) *err = "Prefix not found."; return false; }
  const QString z = prefixDir(prefix) + "/dosdevices/z:";
  if (exposed) {
    if (QFileInfo(z).isSymLink()) return true;
    if (!QFile::link("/", z)) { if (err) *err = "Could not create the Z: drive link."; return false; }
  } else if (QFileInfo(z).isSymLink() && !QFile::remove(z)) {
    if (err) *err = "Could not remove the Z: drive link.";
    return false;
  }
  storeSetting(this, prefix, "zdrive", exposed ? "exposed" : "hidden");
  return true;
}

void PrefixStore::create(const QString& name, const QString& arch, const QString& winVersion, std::function<void(bool, QString)> cb) {
  if (!validPrefixName(name)) { cb(false, "Use letters, digits, '.', '_' or '-' for the prefix name."); return; }
  if (arch != "win32" && arch != "win64") { cb(false, "Architecture must be win32 or win64."); return; }
  if (!validWindowsVersion(winVersion)) { cb(false, "Unknown Windows version."); return; }
  if (wine_.isEmpty()) { cb(false, "Wine is not installed."); return; }
  if (arch == "win32" && !QFile::exists("/usr/lib/wine/wine") && !QDir("/usr/lib/i386-linux-gnu/wine").exists()) { cb(false, "32-bit prefixes need 32-bit Wine (wine32:i386), which is not installed."); return; }
  const QString dir = prefixDir(name);
  if (QFileInfo::exists(dir) || QFileInfo(dir).isSymLink()) { cb(false, "A prefix named '" + name + "' already exists."); return; }
  if (!QDir().mkpath(dir)) { cb(false, "Cannot create " + dir); return; }
  QProcessEnvironment env = environmentFor(name);
  env.insert("WINEARCH", arch);
  auto* job = new WineJob(wine_, env, this);
  job->start({"wineboot", "-u"}, QString(), logDir() + "/create-" + slug(name) + ".log", [this, name, arch, winVersion, cb, dir](JobResult r) {
    if (!r.started) {
      QString e;
      remove(name, &e);
      cb(false, "Wine could not be started: " + tail(r.log, 400));
      return;
    }
    flush(name, [this, name, arch, winVersion, cb, dir, r](bool, QString) {
    if (!QFile::exists(dir + "/system.reg")) {
      if (qEnvironmentVariableIsSet("SCREW_WINE_DEBUG")) fprintf(stderr, "DEBUG dir=%s entries=%s flush-log=%s\n", qPrintable(dir), qPrintable(QDir(dir).entryList().join(",")), qPrintable(r.log));
      QString e;
      remove(name, &e);
      cb(false, "Wine could not create the prefix: " + tail(r.log, 400));
      return;
    }
    PrefixMeta m;
    m.name = name;
    m.arch = arch;
    m.winVersion = winVersion;
    m.created = nowIso();
    m.baselineProgramDirs = programDirs(name);
    QString err;
    if (!saveMeta(m, &err)) { cb(false, err); return; }
    setWindowsVersion(name, winVersion, [cb, name](bool ok, QString msg) { cb(ok, ok ? "Prefix '" + name + "' created." : msg); });
    });
  });
}

void PrefixStore::flush(const QString& prefix, std::function<void(bool, QString)> cb) {
  if (wine_.isEmpty() || !validPrefixName(prefix)) { cb(false, "Wine is not available."); return; }
  auto* job = new WineJob(wine_, environmentFor(prefix), this);
  const QString ws = QStandardPaths::findExecutable("wineserver");
  if (ws.isEmpty()) { job->deleteLater(); cb(false, "wineserver not found"); return; }
  job->start({"-w"}, QString(), logDir() + "/flush-" + slug(prefix) + ".log",
             [cb](JobResult r) { cb(r.ok, r.ok ? QString() : "Windows programs are still running in this prefix; close them and try again."); }, ws, 45000);
}

bool PrefixStore::remove(const QString& name, QString* err) {
  if (!validPrefixName(name)) { if (err) *err = "Invalid prefix name."; return false; }
  const QString dir = prefixDir(name);
  const QFileInfo fi(dir);
  if (fi.isSymLink() || !fi.isDir()) { if (err) *err = "Not a prefix folder."; return false; }
  const QString canon = fi.canonicalFilePath();
  const QString rootCanon = QFileInfo(root_ + "/prefixes").canonicalFilePath();
  if (canon.isEmpty() || !canon.startsWith(rootCanon + "/")) { if (err) *err = "Refusing to delete outside the prefix folder."; return false; }
  // Drive letters are links (Z: points at "/"). Unlink them first so nothing outside the prefix can ever be reached.
  for (const QFileInfo& l : QDir(dir + "/dosdevices").entryInfoList(QDir::AllEntries | QDir::System | QDir::Hidden | QDir::NoDotAndDotDot))
    if (l.isSymLink()) QFile::remove(l.absoluteFilePath());
  if (!QDir(dir).removeRecursively()) { if (err) *err = "Could not remove every file in the prefix."; return false; }
  return true;
}

void PrefixStore::backup(const QString& name, const QString& file, std::function<void(bool, QString)> cb) {
  if (!validPrefixName(name) || !QDir(prefixDir(name)).exists()) { cb(false, "Prefix not found."); return; }
  if (QFileInfo::exists(file)) { cb(false, "The backup file already exists; choose another name."); return; }
  flush(name, [this, name, file, cb](bool flushed, QString why) {
    if (!flushed) { cb(false, why); return; }
    runTool(this, "tar", {"-czf", file, "-C", root_ + "/prefixes", "--", name}, [cb, file](bool ok, QString out) {
      if (!ok) QFile::remove(file);
      cb(ok, ok ? "Backup saved to " + file : "Backup failed: " + tail(out, 300));
    });
  });
}

void PrefixStore::restore(const QString& file, std::function<void(bool, QString)> cb) {
  const QString exe = QStandardPaths::findExecutable("tar");
  if (exe.isEmpty()) { cb(false, "tar is not installed."); return; }
  QProcess p;
  p.setProcessChannelMode(QProcess::MergedChannels);
  p.start(exe, {"-tvf", file});
  if (!p.waitForFinished(120000) || p.exitCode() != 0) { cb(false, "The backup could not be read."); return; }
  const QStringList lines = QString::fromUtf8(p.readAll()).split('\n', Qt::SkipEmptyParts);
  QString top;
  QStringList linkPaths;
  static const QRegularExpression re(R"(^(\S)\S*\s+\S+\s+\S+\s+\S+\s+\S+\s+(.*)$)");
  for (const QString& l : lines) {
    const auto m = re.match(l);
    if (!m.hasMatch()) { cb(false, "Unrecognised archive listing."); return; }
    const QChar type = m.captured(1)[0];
    QString name = m.captured(2);
    if (type == 'l' || type == 'h') {
      const int cut = type == 'l' ? name.indexOf(" -> ") : name.indexOf(" link to ");
      if (cut >= 0) name = name.left(cut);
    }
    if (type != '-' && type != 'd' && type != 'l' && type != 'h') { cb(false, "The backup contains a special file; refusing."); return; }
    if (name.startsWith('/') || name.contains(QChar(0))) { cb(false, "The backup contains an absolute path; refusing."); return; }
    for (const QString& part : name.split('/'))
      if (part == "..") { cb(false, "The backup contains a '..' path; refusing."); return; }
    for (const QString& lp : linkPaths)
      if (name == lp || name.startsWith(lp + "/")) { cb(false, "The backup writes through a symbolic link (" + lp + "); refusing."); return; }
    if (type == 'l' || type == 'h') linkPaths << name;
    const QString first = name.section('/', 0, 0);
    if (top.isEmpty()) top = first;
    if (first != top) { cb(false, "The backup does not contain exactly one prefix; refusing."); return; }
  }
  if (!validPrefixName(top)) { cb(false, "The prefix name inside the backup is not valid."); return; }
  if (QFileInfo::exists(prefixDir(top)) || QFileInfo(prefixDir(top)).isSymLink()) { cb(false, "A prefix named '" + top + "' already exists; remove or rename it first."); return; }
  runTool(this, "tar", {"-xzf", file, "-C", root_ + "/prefixes", "--no-same-owner", "--no-same-permissions"}, [this, top, cb](bool ok, QString out) {
    if (!ok || !QFile::exists(prefixDir(top) + "/system.reg")) {
      QString e;
      remove(top, &e);
      cb(false, "Restore failed: " + (ok ? QString("the archive is not a Wine prefix") : tail(out, 300)));
      return;
    }
    cb(true, "Restored prefix '" + top + "'.");
  });
}

void PrefixStore::launch(const QString& prefix, const QStringList& wineArgs, const QString& target, const QString& kindLabel, std::function<void(JobResult)> cb) {
  if (!validPrefixName(prefix) || !QDir(prefixDir(prefix)).exists()) { JobResult r; r.log = "Prefix not found."; cb(r); return; }
  if (wine_.isEmpty()) { JobResult r; r.log = "Wine is not installed."; cb(r); return; }
  const QString logFile = logDir() + "/" + QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss") + "-" + slug(kindLabel) + "-" + slug(prefix) + "-" + slug(QFileInfo(target).fileName()) + ".log";
  auto* job = new WineJob(wine_, environmentFor(prefix), this);
  job->start(wineArgs, QFileInfo(target).isFile() ? QFileInfo(target).absolutePath() : QString(), logFile, [this, prefix, target, kindLabel, logFile, cb](JobResult r) {
    QJsonObject o;
    o["time"] = nowIso();
    o["prefix"] = prefix;
    o["target"] = target;
    o["action"] = kindLabel;
    o["exit"] = r.started ? r.exitCode : -1;
    o["log"] = logFile;
    QFile h(root_ + "/history.jsonl");
    if (h.open(QIODevice::WriteOnly | QIODevice::Append)) h.write(QJsonDocument(o).toJson(QJsonDocument::Compact) + "\n");
    cb(r);
  });
}

QList<PrefixStore::Entry> PrefixStore::history(int limit) const {
  QList<Entry> out;
  QFile f(root_ + "/history.jsonl");
  if (!f.open(QIODevice::ReadOnly)) return out;
  for (const QByteArray& line : f.readAll().split('\n')) {
    const QJsonObject o = QJsonDocument::fromJson(line).object();
    if (o.isEmpty()) continue;
    out.prepend({o["time"].toString(), o["prefix"].toString(), o["target"].toString(), o["action"].toString(), o["log"].toString(), o["exit"].toInt()});
  }
  return out.mid(0, limit);
}

QList<PrefixStore::App> PrefixStore::installedApps(const QString& prefix) const {
  QList<App> out;
  PrefixMeta m;
  if (!meta(prefix, &m)) return out;
  for (const QString& rel : programDirs(prefix)) {
    if (m.baselineProgramDirs.contains(rel)) continue;
    App a;
    a.name = rel.section('/', -1);
    a.dir = prefixDir(prefix) + "/drive_c/" + rel;
    QDirIterator it(a.dir, {"*.exe"}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext() && a.exes.size() < 50) {
      const QString p = it.next();
      const QString base = QFileInfo(p).fileName().toLower();
      if (base.startsWith("unins") || base.contains("uninstall") || base.contains("crashpad") || base.contains("update")) continue;
      if (p.mid(a.dir.size() + 1).count('/') > 3) continue;
      a.exes << p;
    }
    out << a;
  }
  return out;
}

}  // namespace screw::wincompat
