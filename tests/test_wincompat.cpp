// Windows compatibility: file recognition (real mingw-built PE files), validators, hostile backups, and an end-to-end run with REAL Wine
// (prefix creation, running a real Windows console program, settings, Z: isolation, backup, deletion safety, restore).
// Wine-dependent tests report SKIPPED (and say why) when Wine or the mingw compiler is missing; they never pass silently.
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include <functional>

#include "test_framework.h"
#include "win_core.h"

using namespace screw::wincompat;

namespace {
void ensureApp() {
  static int argc = 1;
  static char name[] = "test_wincompat";
  static char* argv[] = {name, nullptr};
  static QCoreApplication* a = new QCoreApplication(argc, argv);
  (void)a;
}
void write(const QString& path, const QByteArray& data) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile f(path);
  f.open(QIODevice::WriteOnly);
  f.write(data);
}
bool sh(const QString& prog, const QStringList& args) {
  QProcess p;
  p.start(prog, args);
  return p.waitForFinished(60000) && p.exitCode() == 0;
}
// Runs an async API until it calls back (or 4 minutes pass).
template <class F>
bool waitFor(F&& start) {
  QEventLoop loop;
  bool done = false;
  QTimer t;
  t.setSingleShot(true);
  QObject::connect(&t, &QTimer::timeout, &loop, &QEventLoop::quit);
  t.start(240000);
  start([&] { done = true; loop.quit(); });
  if (!done) loop.exec();
  return done;
}
bool haveWine() { return !QStandardPaths::findExecutable("wine").isEmpty() && !QStandardPaths::findExecutable("x86_64-w64-mingw32-gcc").isEmpty(); }
QString buildExe(const QString& dir, const QString& name, const QString& body, bool dll = false, bool gui = false) {
  write(dir + "/" + name + ".c", body.toUtf8());
  const QString out = dir + "/" + name + (dll ? ".dll" : ".exe");
  QStringList a{dir + "/" + name + ".c", "-o", out};
  if (dll) a.prepend("-shared");
  if (gui) a << "-mwindows";
  return sh("x86_64-w64-mingw32-gcc", a) ? out : QString();
}
}  // namespace

SCREW_TEST(validators_reject_dangerous_input) {
  ensureApp();
  CHECK(validPrefixName("games-2") && validPrefixName("a.b_c"));
  for (const char* bad : {"", "../x", "a/b", "-x", ".hidden", "a b", "x;rm", "a..b"}) CHECK(!validPrefixName(bad));
  CHECK(validWindowsVersion("win10") && validWindowsVersion("winxp"));
  CHECK(!validWindowsVersion("win95; reboot") && !validWindowsVersion(""));
  CHECK(validExeName("My App.exe") && !validExeName("a/b.exe") && !validExeName("x.exe;id") && !validExeName("run.bat"));
  CHECK(validEnvVar("DXVK_HUD", "fps") && validEnvVar("WINEDLLOVERRIDES", "mscoree=d"));
  for (const char* n : {"LD_PRELOAD", "LD_LIBRARY_PATH", "PATH", "HOME", "WINEPREFIX", "WINESERVER", "MALLOC_ARENA_MAX", "lower", "XDG_DATA_HOME"}) CHECK(!validEnvVar(n, "x"));
  CHECK(!validEnvVar("DXVK_HUD", "a\nb"));
}

SCREW_TEST(file_recognition_by_content_without_running_anything) {
  ensureApp();
  QTemporaryDir d;
  if (!QStandardPaths::findExecutable("x86_64-w64-mingw32-gcc").isEmpty()) {
    const QString exe = buildExe(d.path(), "app", "#include <windows.h>\nint WINAPI WinMain(HINSTANCE a,HINSTANCE b,LPSTR c,int d){return 0;}\n", false, true);
    const QString con = buildExe(d.path(), "con", "int main(void){return 0;}\n");
    const QString dll = buildExe(d.path(), "lib", "int f(void){return 1;}\n", true);
    CHECK(!exe.isEmpty() && !con.isEmpty() && !dll.isEmpty());
    const WinFileInfo a = inspectWinFile(exe, false);
    CHECK(a.kind == WinKind::Exe && a.is64 && a.subsystem == "Windows GUI" && a.canRun && a.blockers.isEmpty());
    CHECK(inspectWinFile(con, false).subsystem == "Windows console");
    const WinFileInfo l = inspectWinFile(dll, false);
    CHECK(l.kind == WinKind::Dll && !l.canRun);
    // Synthetic 32-bit file: the REAL 64-bit PE with its machine field patched to i386. It is only parsed, never run.
    QFile f(exe);
    f.open(QIODevice::ReadOnly);
    QByteArray b = f.readAll();
    f.close();
    const int pe = static_cast<uchar>(b[0x3c]) | (static_cast<uchar>(b[0x3d]) << 8);
    b[pe + 4] = 0x4c; b[pe + 5] = 0x01;
    write(d.path() + "/x86.exe", b);
    const WinFileInfo x = inspectWinFile(d.path() + "/x86.exe", false);
    CHECK(x.machine.contains("x86") && !x.canRun && !x.blockers.isEmpty());  // no 32-bit Wine => blocked, not guessed
    CHECK(inspectWinFile(d.path() + "/x86.exe", true).canRun);
  }
  write(d.path() + "/dos.exe", "MZ\x90\x00 not a pe file at all");
  const WinFileInfo dos = inspectWinFile(d.path() + "/dos.exe", true);
  CHECK(dos.kind == WinKind::Exe && !dos.canRun);
  write(d.path() + "/s.bat", "@echo off\r\necho hi\r\n");
  const WinFileInfo bat = inspectWinFile(d.path() + "/s.bat", true);
  CHECK(bat.kind == WinKind::Bat && bat.canRunScript && bat.preview.contains("echo hi") && !bat.canRun);
  write(d.path() + "/a.reg", "Windows Registry Editor Version 5.00\r\n\r\n[HKEY_CURRENT_USER\\Software\\Test]\r\n\"A\"=\"b\"\r\n");
  const WinFileInfo reg = inspectWinFile(d.path() + "/a.reg", true);
  CHECK(reg.kind == WinKind::Reg && reg.canImportReg);
  QByteArray u16("\xff\xfe");
  for (const QChar c : QString("Windows Registry Editor Version 5.00\n[HKEY_CURRENT_USER\\X]\n")) { u16.append(static_cast<char>(c.unicode())); u16.append('\0'); }
  write(d.path() + "/u.reg", u16);
  CHECK(inspectWinFile(d.path() + "/u.reg", true).kind == WinKind::Reg);  // UTF-16 exports are the normal Windows format
  write(d.path() + "/bad.reg", "this is not a registry file");
  CHECK(!inspectWinFile(d.path() + "/bad.reg", true).canImportReg);
  write(d.path() + "/x.ini", "[a]\nb=c\n");
  CHECK(inspectWinFile(d.path() + "/x.ini", true).kind == WinKind::Ini);
  write(d.path() + "/x.ps1", "Write-Host hi\n");
  const WinFileInfo ps = inspectWinFile(d.path() + "/x.ps1", true);
  CHECK(ps.kind == WinKind::Ps1 && !ps.canRun && !ps.canRunScript);  // Wine has no PowerShell: never offered
  // Synthetic fixtures: only the container magic is real, they are not valid installers/updates.
  write(d.path() + "/x.msi", QByteArray("\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1", 8) + QByteArray(100, '\0'));
  CHECK(inspectWinFile(d.path() + "/x.msi", true).canInstall);
  write(d.path() + "/x.msu", "MSCF\0\0\0\0rest");
  const WinFileInfo msu = inspectWinFile(d.path() + "/x.msu", true);
  CHECK(msu.kind == WinKind::Msu && !msu.canRun && !msu.canInstall);
  write(d.path() + "/note.exe", "plain text pretending to be an exe");
  CHECK(!inspectWinFile(d.path() + "/note.exe", true).canRun);  // content, not extension
  CHECK(!inspectWinFile("/nonexistent.exe", true).error.isEmpty());
}

SCREW_TEST(hostile_backups_are_refused_before_extraction) {
  ensureApp();
  QTemporaryDir d, canary;
  PrefixStore store(d.path() + "/wine");
  const QString py = QStandardPaths::findExecutable("python3");
  write(d.path() + "/mk.py",
        "import tarfile,io,sys\n"
        "d=sys.argv[1]; c=sys.argv[2]\n"
        "def f(t,n):\n"
        "  i=tarfile.TarInfo(n); i.size=1; t.addfile(i,io.BytesIO(b'x'))\n"
        "def lnk(t,n,target):\n"
        "  i=tarfile.TarInfo(n); i.type=tarfile.SYMTYPE; i.linkname=target; t.addfile(i)\n"
        "with tarfile.open(d+'/abs.tar.gz','w:gz') as t: f(t,'/tmp/x')\n"
        "with tarfile.open(d+'/dots.tar.gz','w:gz') as t: f(t,'p/../../x')\n"
        "with tarfile.open(d+'/two.tar.gz','w:gz') as t: f(t,'p1/system.reg'); f(t,'p2/system.reg')\n"
        "with tarfile.open(d+'/badname.tar.gz','w:gz') as t: f(t,'-bad/system.reg')\n"
        "with tarfile.open(d+'/through.tar.gz','w:gz') as t: lnk(t,'evil/out',c); f(t,'evil/out/pwned'); f(t,'evil/system.reg')\n"
        "with tarfile.open(d+'/notprefix.tar.gz','w:gz') as t: f(t,'plain/file.txt')\n");
  CHECK(sh(py, {"-I", d.path() + "/mk.py", d.path(), canary.path()}));
  for (const char* n : {"abs", "dots", "two", "badname", "through", "notprefix"}) {
    bool ok = true;
    QString msg;
    CHECK(waitFor([&](auto done) { store.restore(d.path() + "/" + n + ".tar.gz", [&, done](bool o, QString m) { ok = o; msg = m; done(); }); }));
    CHECK(!ok);
    CHECK(store.names().isEmpty());
  }
  CHECK(!QFile::exists(canary.path() + "/pwned"));  // nothing was written outside the prefix folder
}

SCREW_TEST(wine_end_to_end_prefix_run_settings_isolation_backup_restore) {
  ensureApp();
  if (!haveWine()) { printf("  SKIPPED: wine or x86_64-w64-mingw32-gcc is not installed\n"); return; }
  QTemporaryDir d, outside;
  const QString exe = buildExe(d.path(), "hello", "#include <stdio.h>\n#include <windows.h>\nint main(void){printf(\"HELLO-WIN v=%lu\\n\",(unsigned long)GetVersion());return 7;}\n");
  CHECK(!exe.isEmpty());
  PrefixStore store(d.path() + "/wine");
  const Runtime rt = detectRuntime();
  CHECK(rt.wineFound() && rt.wineVersion.startsWith("wine-"));

  bool ok = false;
  QString msg;
  CHECK(waitFor([&](auto done) { store.create("t1", "win64", "win10", [&, done](bool o, QString m) { ok = o; msg = m; done(); }); }));
  if (!ok) printf("create failed: %s\nfiles: %s\nlog: %s\n", qPrintable(msg), qPrintable(QDir(store.prefixDir("t1")).entryList().join(",")), qPrintable(QString(QFile(store.logDir() + "/create-t1.log").open(QIODevice::ReadOnly) ? "(log exists)" : "(no log)")));
  CHECK(ok);
  CHECK(store.names() == QStringList{"t1"});
  PrefixMeta m;
  CHECK(store.meta("t1", &m) && m.arch == "win64" && m.winVersion == "win10");
  CHECK(QFile::exists(store.prefixDir("t1") + "/system.reg"));
  CHECK(!(waitFor([&](auto done) { store.create("t1", "win64", "win10", [&, done](bool o, QString) { ok = o; done(); }); }) && ok));  // duplicate refused

  // Run a real Windows program: output must be in the log, exit code 7 recorded in history.
  JobResult run;
  CHECK(waitFor([&](auto done) { store.launch("t1", {exe}, exe, "run", [&, done](JobResult r) { run = r; done(); }); }));
  CHECK(run.started && run.exitCode == 7 && run.log.contains("HELLO-WIN"));
  CHECK(QFile::exists(run.logFile));
  const auto hist = store.history();
  CHECK(hist.size() == 1 && hist[0].exitCode == 7 && hist[0].prefix == "t1" && hist[0].action == "run");
  const QString v10 = run.log.section("v=", 1).trimmed();

  // Windows version really changes what the program sees.
  CHECK(waitFor([&](auto done) { store.setWindowsVersion("t1", "winxp", [&, done](bool o, QString) { ok = o; done(); }); }) && ok);
  CHECK(waitFor([&](auto done) { store.launch("t1", {exe}, exe, "run", [&, done](JobResult r) { run = r; done(); }); }));
  CHECK(run.log.contains("HELLO-WIN") && run.log.section("v=", 1).trimmed() != v10);

  // Other settings are accepted by Wine's registry and recorded.
  CHECK(waitFor([&](auto done) { store.setVirtualDesktop("t1", true, "1280x720", [&, done](bool o, QString) { ok = o; done(); }); }) && ok);
  CHECK(waitFor([&](auto done) { store.setDpi("t1", 144, [&, done](bool o, QString) { ok = o; done(); }); }) && ok);
  CHECK(waitFor([&](auto done) { store.setRenderer("t1", "gl", [&, done](bool o, QString) { ok = o; done(); }); }) && ok);
  CHECK(waitFor([&](auto done) { store.setAudioDriver("t1", "pulse", [&, done](bool o, QString) { ok = o; done(); }); }) && ok);
  CHECK(waitFor([&](auto done) { store.setAppWindowsVersion("t1", "hello.exe", "win7", [&, done](bool o, QString) { ok = o; done(); }); }) && ok);
  CHECK(store.meta("t1", &m) && m.settings["dpi"] == "144" && m.settings["desktop"] == "1280x720" && m.settings["appver:hello.exe"] == "win7");
  CHECK(waitFor([&](auto done) { store.setDpi("t1", 5, [&, done](bool o, QString) { ok = o; done(); }); }) && !ok);  // out-of-range refused
  CHECK(waitFor([&](auto done) { store.setRenderer("t1", "x;id", [&, done](bool o, QString) { ok = o; done(); }); }) && !ok);
  JobResult q;
  CHECK(waitFor([&](auto done) { store.launch("t1", {"reg", "query", "HKCU\\Control Panel\\Desktop", "/v", "LogPixels"}, "reg", "query", [&, done](JobResult r) { q = r; done(); }); }));
  CHECK(q.log.contains("0x90"));  // 144 decimal: the value really is in the prefix registry

  // Isolation: the Z: link to the whole Linux filesystem can be removed and the program still runs.
  CHECK(store.zDriveExposed("t1"));
  QString err;
  CHECK(store.setZDrive("t1", false, &err));
  CHECK(!store.zDriveExposed("t1"));
  CHECK(waitFor([&](auto done) { store.launch("t1", {exe}, exe, "run", [&, done](JobResult r) { run = r; done(); }); }));
  CHECK(run.exitCode == 7);
  CHECK(!store.zDriveExposed("t1"));  // Wine did not put it back
  CHECK(store.setZDrive("t1", true, &err) && store.zDriveExposed("t1"));

  // Backup, then delete with a canary link inside the prefix: deletion must not follow links out of it.
  const QString bak = d.path() + "/t1.tar.gz";
  CHECK(waitFor([&](auto done) { store.backup("t1", bak, [&, done](bool o, QString) { ok = o; done(); }); }) && ok);
  CHECK(QFileInfo(bak).size() > 1000);
  CHECK(!(waitFor([&](auto done) { store.backup("t1", bak, [&, done](bool o, QString) { ok = o; done(); }); }) && ok));  // never overwrites
  write(outside.path() + "/precious.txt", "keep me");
  CHECK(QFile::link(outside.path(), store.prefixDir("t1") + "/drive_c/canarylink"));
  CHECK(store.remove("t1", &err));
  CHECK(!QFileInfo::exists(store.prefixDir("t1")));
  CHECK(QFile::exists(outside.path() + "/precious.txt"));  // link target untouched
  CHECK(QFile::exists("/usr/bin/env"));                    // Z: -> / was not traversed
  CHECK(!store.remove("../etc", &err) && !store.remove("t1", &err));

  // Restore from the backup and run again.
  CHECK(waitFor([&](auto done) { store.restore(bak, [&, done](bool o, QString mm) { ok = o; msg = mm; done(); }); }));
  if (!ok) printf("restore failed: %s\n", qPrintable(msg));
  CHECK(ok);
  CHECK(waitFor([&](auto done) { store.launch("t1", {exe}, exe, "run", [&, done](JobResult r) { run = r; done(); }); }));
  CHECK(run.exitCode == 7 && run.log.contains("HELLO-WIN"));
  CHECK(store.meta("t1", &m) && m.settings["dpi"] == "144");  // settings survived the round trip
}

SCREW_TEST(installed_apps_are_found_by_difference_from_a_fresh_prefix) {
  ensureApp();
  QTemporaryDir d;
  PrefixStore store(d.path());
  const QString dir = store.prefixDir("p");
  QDir().mkpath(dir + "/drive_c/Program Files/Windows NT");
  PrefixMeta m;
  m.name = "p";
  m.baselineProgramDirs = {"Program Files/Windows NT"};
  CHECK(store.saveMeta(m, nullptr));
  write(dir + "/drive_c/Program Files/MyGame/game.exe", "x");
  write(dir + "/drive_c/Program Files/MyGame/unins000.exe", "x");
  const auto apps = store.installedApps("p");
  CHECK(apps.size() == 1 && apps[0].name == "MyGame" && apps[0].exes.size() == 1 && apps[0].exes[0].endsWith("game.exe"));
}

SCREW_TEST(environment_is_sanitized) {
  ensureApp();
  QTemporaryDir d;
  qputenv("LD_PRELOAD", "/tmp/evil.so");
  qputenv("MALLOC_MMAP_THRESHOLD_", "67108864");
  qputenv("SECRET_TOKEN", "hunter2");
  PrefixStore store(d.path());
  PrefixMeta m;
  m.name = "p";
  m.env = {{"DXVK_HUD", "fps"}, {"LD_PRELOAD", "/tmp/evil2.so"}};
  QDir().mkpath(store.prefixDir("p"));
  CHECK(store.saveMeta(m, nullptr));
  PrefixMeta back;
  CHECK(store.meta("p", &back) && back.env.contains("DXVK_HUD"));
  const QProcessEnvironment e = store.environmentFor("p");
  CHECK(!e.contains("LD_PRELOAD") && !e.contains("MALLOC_MMAP_THRESHOLD_") && !e.contains("SECRET_TOKEN"));
  CHECK(e.value("WINEPREFIX") == store.prefixDir("p") && e.value("DXVK_HUD") == "fps");
}
