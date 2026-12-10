// Linux package handling: detection by content, read-only inspection, hostile tarballs, AppImage install, launcher quoting.
// Fixtures are built with the real tools (dpkg-deb, tar, mksquashfs). The "AppImage" is a REAL ELF copy with the AppImage type-2 magic
// bytes patched into the padding (synthetic: it has no payload and is never run).
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

#include "pkg_core.h"
#include "settings/app_entries.h"
#include "test_framework.h"

using namespace screw::linuxpkg;

namespace {
void ensureApp() {
  static int argc = 1;
  static char name[] = "test_linuxpkg";
  static char* argv[] = {name, nullptr};
  static QCoreApplication* a = new QCoreApplication(argc, argv);
  (void)a;
}
bool sh(const QString& prog, const QStringList& args, const QString& cwd = {}) {
  QProcess p;
  if (!cwd.isEmpty()) p.setWorkingDirectory(cwd);
  p.start(prog, args);
  return p.waitForFinished(30000) && p.exitCode() == 0;
}
void write(const QString& path, const QByteArray& data) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile f(path);
  f.open(QIODevice::WriteOnly);
  f.write(data);
}
QString makeDeb(const QString& dir, const QString& arch, bool withPostinst) {
  const QString root = dir + "/debroot-" + arch;
  write(root + "/DEBIAN/control", "Package: screw-test-pkg\nVersion: 1.2.3\nArchitecture: " + arch.toUtf8() + "\nMaintainer: Tester <t@example.invalid>\nDepends: libc6\nDescription: A test package\n long text\n");
  if (withPostinst) {
    write(root + "/DEBIAN/postinst", "#!/bin/sh\nexit 0\n");
    QFile::setPermissions(root + "/DEBIAN/postinst", QFile::Permissions(0x7555));
  }
  const QString out = dir + "/" + arch + ".deb";
  return sh("dpkg-deb", {"--build", root, out}) ? out : QString();
}
QString makeAppImage(const QString& dir, const QString& name) {
  QFile src("/bin/ls");
  src.open(QIODevice::ReadOnly);
  QByteArray b = src.readAll();
  b[8] = 'A'; b[9] = 'I'; b[10] = 2;
  const QString p = dir + "/" + name;
  write(p, b);
  return p;
}
}  // namespace

SCREW_TEST(detect_kinds_by_content) {
  ensureApp();
  QTemporaryDir d;
  const QString deb = makeDeb(d.path(), "all", false);
  CHECK(!deb.isEmpty());
  CHECK(detectKind(deb) == Kind::Deb);
  CHECK(detectKind(makeAppImage(d.path(), "Tool-x86_64.AppImage")) == Kind::AppImage);
  CHECK(detectKind("/bin/ls") == Kind::Elf);
  write(d.path() + "/note.deb", "this is not a package");
  CHECK(detectKind(d.path() + "/note.deb") == Kind::Unknown);  // extension alone is not trusted
  write(d.path() + "/a.txt", "hello");
  CHECK(sh("tar", {"-czf", d.path() + "/src.tar.gz", "a.txt"}, d.path()));
  CHECK(detectKind(d.path() + "/src.tar.gz") == Kind::SourceTarball);
  write(d.path() + "/x.flatpakref", "[Flatpak Ref]\nName=org.example.App\nBranch=stable\nUrl=https://example.invalid/repo\n");
  CHECK(detectKind(d.path() + "/x.flatpakref") == Kind::FlatpakRef);
  if (!QStandardPaths::findExecutable("mksquashfs").isEmpty()) {
    QDir().mkpath(d.path() + "/sq/meta");
    write(d.path() + "/sq/meta/snap.yaml", "name: demo\nversion: 9.9\nsummary: Demo snap\nconfinement: classic\n");
    CHECK(sh("mksquashfs", {d.path() + "/sq", d.path() + "/demo.snap", "-quiet", "-no-progress"}));
    CHECK(detectKind(d.path() + "/demo.snap") == Kind::Snap);
    const Inspection s = inspect(d.path() + "/demo.snap");
    if (!QStandardPaths::findExecutable("unsquashfs").isEmpty()) {
      CHECK(s.name == "demo");
      CHECK(s.version == "9.9");
      bool classic = false;
      for (const QString& w : s.warnings) classic |= w.contains("Classic confinement");
      CHECK(classic);
    }
  }
}

SCREW_TEST(deb_inspection_reports_real_fields_and_warnings) {
  ensureApp();
  QTemporaryDir d;
  const Inspection i = inspect(makeDeb(d.path(), "all", true));
  CHECK(i.error.isEmpty());
  CHECK(i.name == "screw-test-pkg");
  CHECK(i.version == "1.2.3");
  CHECK(i.summary == "A test package");
  bool scripts = false;
  for (const QString& w : i.warnings) scripts |= w.contains("postinst");
  CHECK(scripts);
  CHECK(i.blockers.isEmpty());
  CHECK(i.sha256.size() == 64);
  QProcess p;
  p.start("sha256sum", {i.path});
  p.waitForFinished();
  CHECK(QString::fromUtf8(p.readAll()).startsWith(i.sha256));
  const Inspection foreign = inspect(makeDeb(d.path(), "s390x", false));
  CHECK(!foreign.blockers.isEmpty());  // wrong architecture is a blocker, not a warning
}

SCREW_TEST(elf_header_is_read_without_executing) {
  ensureApp();
  const ElfInfo e = readElf("/bin/ls");
  CHECK(e.valid);
  CHECK(e.bits == 64);
  CHECK(!e.arch.isEmpty());
  CHECK(!readElf("/etc/hostname").valid);
}

SCREW_TEST(hostile_tarballs_are_refused_and_good_ones_extract_to_new_folders) {
  ensureApp();
  QTemporaryDir d;
  const QString py = QStandardPaths::findExecutable("python3");
  CHECK(!py.isEmpty());
  const QString script = d.path() + "/mk.py";
  write(script,
        "import tarfile,io,sys\n"
        "d=sys.argv[1]\n"
        "def mk(name,fn):\n"
        "  t=tarfile.open(d+'/'+name,'w:gz'); fn(t); t.close()\n"
        "def f(t,n,data=b'x'):\n"
        "  i=tarfile.TarInfo(n); i.size=len(data); t.addfile(i,io.BytesIO(data))\n"
        "mk('abs.tar.gz',lambda t:f(t,'/tmp/evil'))\n"
        "mk('dots.tar.gz',lambda t:f(t,'../evil'))\n"
        "def link(t):\n"
        "  i=tarfile.TarInfo('l'); i.type=tarfile.SYMTYPE; i.linkname='/etc'; t.addfile(i)\n"
        "mk('link.tar.gz',link)\n"
        "def dev(t):\n"
        "  i=tarfile.TarInfo('null'); i.type=tarfile.CHRTYPE; t.addfile(i)\n"
        "mk('dev.tar.gz',dev)\n"
        "def good(t):\n"
        "  f(t,'proj/CMakeLists.txt'); f(t,'proj/src/main.c')\n"
        "mk('proj-1.0.tar.gz',good)\n");
  CHECK(sh(py, {"-I", script, d.path()}));
  for (const char* n : {"abs", "dots", "link", "dev"}) {
    const QString f = d.path() + "/" + n + ".tar.gz";
    QString why;
    CHECK(!checkTarballSafe(f, nullptr, &why));
    CHECK(!why.isEmpty());
    const StepResult r = extractTarball(f, d.path() + "/out");
    CHECK(!r.ok);
    CHECK(!QFileInfo::exists("/tmp/evil"));
  }
  const Inspection i = inspect(d.path() + "/proj-1.0.tar.gz");
  CHECK(i.kind == Kind::SourceTarball);
  bool cmake = false;
  for (const auto& kv : i.details) cmake |= kv.first == "Build system" && kv.second.contains("CMake");
  CHECK(cmake);
  const StepResult a = extractTarball(d.path() + "/proj-1.0.tar.gz", d.path() + "/out");
  const StepResult b = extractTarball(d.path() + "/proj-1.0.tar.gz", d.path() + "/out");
  CHECK(a.ok && b.ok);
  CHECK(a.path != b.path);  // never reuses or overwrites an existing folder
  CHECK(QFileInfo::exists(a.path + "/proj/src/main.c"));
}

SCREW_TEST(appimage_install_copies_marks_executable_adds_launcher_and_never_runs_it) {
  ensureApp();
  QTemporaryDir d;
  const QString img = makeAppImage(d.path(), "My App v1.AppImage");
  QFile::setPermissions(img, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  const StepResult r = installAppImage(img, d.path() + "/Applications", d.path() + "/share");
  CHECK(r.ok);
  CHECK(QFileInfo(r.path).isExecutable());
  CHECK(QFileInfo(img).isFile());  // the original is untouched
  const StepResult r2 = installAppImage(img, d.path() + "/Applications", d.path() + "/share");
  CHECK(r2.ok && r2.path != r.path);  // second install does not overwrite
  screw::settings::AppEntry e;
  const QDir apps(d.path() + "/share/applications");
  const QStringList files = apps.entryList({"*.desktop"});
  CHECK(files.size() == 2);
  CHECK(screw::settings::parseDesktopFile(apps.filePath(files[0]), &e));
  const QStringList argv = screw::settings::execArgv(e.exec);
  CHECK(argv.size() == 1);
  CHECK(argv[0].startsWith(d.path() + "/Applications/"));
  CHECK(!installAppImage("/bin/ls", d.path() + "/Applications", d.path() + "/share").ok);  // a plain ELF is not an AppImage
}

SCREW_TEST(launcher_exec_handles_spaces_and_refuses_unquotable_paths) {
  ensureApp();
  QTemporaryDir d;
  const QString spaced = "/opt/My App 1/run me";
  const QString text = launcherText("Weird\nName", spaced, "c");
  CHECK(!text.isEmpty());
  CHECK(!text.contains("Weird\nName"));  // control characters never reach the file
  write(d.path() + "/w.desktop", text.toUtf8());
  screw::settings::AppEntry e;
  CHECK(screw::settings::parseDesktopFile(d.path() + "/w.desktop", &e));
  const QStringList argv = screw::settings::execArgv(e.exec);
  CHECK(argv.size() == 1);
  CHECK(argv[0] == spaced);
  for (const char* bad : {"/opt/a\"b", "/opt/a$b", "/opt/a`b", "/opt/a\\b", "/opt/100%", "/opt/a\nb"}) CHECK(launcherText("x", bad, "c").isEmpty());
}

SCREW_TEST(flatpakref_is_parsed_and_http_is_flagged) {
  ensureApp();
  QTemporaryDir d;
  write(d.path() + "/a.flatpakref", "[Flatpak Ref]\nName=org.example.App\nBranch=stable\nUrl=http://example.invalid/repo\n");
  const Inspection i = inspect(d.path() + "/a.flatpakref");
  CHECK(i.name == "org.example.App");
  CHECK(i.version == "stable");
  bool http = false;
  for (const QString& w : i.warnings) http |= w.contains("not HTTPS");
  CHECK(http);
}

SCREW_TEST(unknown_and_missing_files_are_reported_not_guessed) {
  ensureApp();
  CHECK(!inspect("/nonexistent/file.deb").error.isEmpty());
  const Inspection i = inspect("/etc/hostname");
  CHECK(i.kind == Kind::Unknown);
  CHECK(!i.blockers.isEmpty());
}
