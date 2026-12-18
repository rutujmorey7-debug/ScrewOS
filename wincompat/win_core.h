#pragma once
// SCREW Windows Compatibility: file recognition, Wine runtime/prefix management, sanitized launching, history and logs.
// Wine is the compatibility layer; nothing here claims that any given Windows program works. Nothing is executed unless a caller
// explicitly asks (and the UI asks the user first).
#include <QMap>
#include <QObject>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <functional>

namespace screw::wincompat {

enum class WinKind { Exe, Dll, Msi, Bat, Cmd, Reg, Ini, Cab, Msu, Ps1, Unknown };
QString winKindName(WinKind k);

struct WinFileInfo {
  WinKind kind = WinKind::Unknown;
  QString path, sha256, machine, subsystem, preview, error;
  qint64 size = 0;
  bool is64 = false, dotnet = false, hasPe = false;
  QStringList notes;     ///< facts and cautions to show before any action
  QStringList blockers;  ///< why it cannot be handled (e.g. 32-bit EXE without 32-bit Wine)
  bool canRun = false;       ///< EXE
  bool canInstall = false;   ///< MSI
  bool canRunScript = false; ///< BAT/CMD (only after showing the content)
  bool canImportReg = false; ///< REG
};
/// Reads at most the header and the first 8 KiB; never executes. `runtimeHas32` lets 32-bit executables be flagged.
WinFileInfo inspectWinFile(const QString& path, bool runtimeHas32);

struct ProtonTool { QString name, path; };
struct Runtime {
  QString winePath, wineVersion;
  bool wine32 = false, winetricks = false, cabextract = false;
  QList<ProtonTool> proton;  ///< detected only (no launching through Proton in this release)
  bool wineFound() const { return !winePath.isEmpty(); }
};
Runtime detectRuntime();

struct PrefixMeta {
  QString name, arch = "win64", winVersion = "win10", created, notes;
  QMap<QString, QString> env;       ///< extra environment (validated)
  QMap<QString, QString> settings;  ///< what the Compatibility Center applied (desktop, dpi, renderer, audio, appver:<exe>)
  QStringList baselineProgramDirs;  ///< what a fresh prefix already contains, to tell installed apps apart
};

bool validPrefixName(const QString& n);
bool validWindowsVersion(const QString& v);  ///< win11 win10 win81 win8 win7 vista winxp win2k
bool validExeName(const QString& n);
bool validEnvVar(const QString& name, const QString& value);

/// Result of one Wine invocation.
struct JobResult { bool started = false, ok = false; int exitCode = -1; QString log; QString logFile; };

/// Runs Wine tools with a sanitized environment, appending to a log file, without blocking the event loop.
class WineJob : public QObject {
  Q_OBJECT
 public:
  WineJob(const QString& wine, const QProcessEnvironment& env, QObject* parent = nullptr) : QObject(parent), wine_(wine), env_(env) {}
  /// Starts `wine ARGS…`. `logFile` receives the output; cb is called once.
  /// `program` overrides the Wine launcher (used for wineserver); timeoutMs 0 = none (user programs may run for hours).
  void start(const QStringList& args, const QString& workDir, const QString& logFile, std::function<void(JobResult)> cb, const QString& program = {}, int timeoutMs = 0);
 signals:
  void output(const QString& text);

 private:
  QString wine_;
  QProcessEnvironment env_;
};

class PrefixStore : public QObject {
  Q_OBJECT
 public:
  /// `root` holds prefixes/, logs/ and history.jsonl (default ~/.local/share/screw/wine).
  explicit PrefixStore(QString root = {}, QObject* parent = nullptr);
  QString root() const { return root_; }
  QString prefixDir(const QString& name) const { return root_ + "/prefixes/" + name; }
  QString logDir() const { return root_ + "/logs"; }
  QStringList names() const;
  bool meta(const QString& name, PrefixMeta* out) const;
  bool saveMeta(const PrefixMeta& m, QString* err) const;

  QProcessEnvironment environmentFor(const QString& prefix, bool verbose = false) const;
  /// Creates a prefix (wineboot), applies the Windows version, records meta. cb(ok, message).
  void create(const QString& name, const QString& arch, const QString& winVersion, std::function<void(bool, QString)> cb);
  /// Deletes a prefix folder. Drive links (including Z: → /) are unlinked first and never followed.
  bool remove(const QString& name, QString* err);
  /// Tar.gz backup of one prefix into `file` (not overwritten if it exists).
  void backup(const QString& name, const QString& file, std::function<void(bool, QString)> cb);
  /// Restores a backup as a new prefix (never replaces an existing one). Archive is checked for unsafe paths first.
  void restore(const QString& file, std::function<void(bool, QString)> cb);

  /// Waits for the prefix's Wine session to finish so the registry is on disk (needed after creation and before a backup).
  /// Fails ("programs still running") after 45 s.
  void flush(const QString& prefix, std::function<void(bool, QString)> cb);

  // Settings: each is a sequence of `wine reg` calls; cb(ok, message).
  void setWindowsVersion(const QString& prefix, const QString& ver, std::function<void(bool, QString)> cb);
  void setAppWindowsVersion(const QString& prefix, const QString& exeName, const QString& ver, std::function<void(bool, QString)> cb);
  void setVirtualDesktop(const QString& prefix, bool on, const QString& size, std::function<void(bool, QString)> cb);
  void setDpi(const QString& prefix, int dpi, std::function<void(bool, QString)> cb);
  void setRenderer(const QString& prefix, const QString& renderer, std::function<void(bool, QString)> cb);
  void setAudioDriver(const QString& prefix, const QString& driver, std::function<void(bool, QString)> cb);
  /// Isolation: removes (or restores) the Z: link that exposes the whole Linux filesystem to Windows programs.
  bool setZDrive(const QString& prefix, bool exposed, QString* err);
  bool zDriveExposed(const QString& prefix) const;

  /// Runs a program/script/tool in a prefix and records it in the history. kindLabel e.g. "run", "install".
  void launch(const QString& prefix, const QStringList& wineArgs, const QString& target, const QString& kindLabel, std::function<void(JobResult)> cb);
  struct Entry { QString time, prefix, target, action, logFile; int exitCode = 0; };
  QList<Entry> history(int limit = 200) const;
  /// Installed applications = program folders that were not in the fresh prefix. Each has the .exe files found inside.
  struct App { QString name, dir; QStringList exes; };
  QList<App> installedApps(const QString& prefix) const;
  QString wine() const { return wine_; }
  void setWine(const QString& w) { wine_ = w; }

 private:
  void runRegSeq(const QString& prefix, const QList<QStringList>& cmds, const QString& what, std::function<void(bool, QString)> cb);
  QStringList programDirs(const QString& prefix) const;
  QString root_, wine_;
};

}  // namespace screw::wincompat
