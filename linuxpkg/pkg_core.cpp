#include "pkg_core.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QUrl>

namespace screw::linuxpkg {
namespace {

// Runs a fixed program with an argument list (never a shell). Output is capped so a hostile archive cannot exhaust memory.
bool runCapture(const QString& program, const QStringList& args, QString* out, int timeoutMs = 20000, qint64 cap = 8 << 20) {
  const QString exe = QStandardPaths::findExecutable(program);
  if (exe.isEmpty()) return false;
  QProcess p;
  p.setProcessChannelMode(QProcess::MergedChannels);
  p.setProgram(exe);
  p.setArguments(args);
  p.start();
  if (!p.waitForStarted(5000)) return false;
  QByteArray buf;
  while (p.state() != QProcess::NotRunning) {
    p.waitForReadyRead(timeoutMs);
    buf += p.readAll();
    if (buf.size() > cap) { p.kill(); break; }
    if (p.state() != QProcess::NotRunning && !p.waitForFinished(50)) continue;
  }
  buf += p.readAll();
  if (out != nullptr) *out = QString::fromUtf8(buf.left(cap));
  return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

bool hasSuffixCI(const QString& n, const QString& s) { return n.endsWith(s, Qt::CaseInsensitive); }

bool isTarballName(const QString& n) {
  static const QStringList ext{".tar.gz", ".tgz", ".tar.xz", ".txz", ".tar.bz2", ".tbz2", ".tar.zst", ".tar"};
  for (const QString& e : ext)
    if (hasSuffixCI(n, e)) return true;
  return false;
}

QString stripTarSuffix(QString n) {
  static const QStringList ext{".tar.gz", ".tgz", ".tar.xz", ".txz", ".tar.bz2", ".tbz2", ".tar.zst", ".tar"};
  for (const QString& e : ext)
    if (hasSuffixCI(n, e)) return n.left(n.size() - e.size());
  return n;
}

bool safeEntryPath(const QString& p) {
  if (p.isEmpty() || p.startsWith('/') || p.contains(QChar(0))) return false;
  for (const QString& part : p.split('/'))
    if (part == "..") return false;
  return true;
}

QString uniquePath(const QString& dir, const QString& base, const QString& suffix) {
  QString cand = dir + "/" + base + suffix;
  for (int i = 2; QFileInfo::exists(cand) || QFileInfo(cand).isSymLink(); ++i) cand = dir + "/" + base + "-" + QString::number(i) + suffix;
  return cand;
}

QString humanSize(qint64 n) {
  const char* u[] = {"B", "KiB", "MiB", "GiB"};
  double v = static_cast<double>(n);
  int i = 0;
  while (v >= 1024 && i < 3) { v /= 1024; ++i; }
  return QString::number(v, 'f', i == 0 ? 0 : 1) + " " + u[i];
}

}  // namespace

QString kindName(Kind k) {
  switch (k) {
    case Kind::Deb: return "Debian package (.deb)";
    case Kind::AppImage: return "AppImage";
    case Kind::FlatpakBundle: return "Flatpak bundle";
    case Kind::FlatpakRef: return "Flatpak reference (.flatpakref)";
    case Kind::Snap: return "Snap package";
    case Kind::SourceTarball: return "Source archive (tarball)";
    case Kind::Elf: return "Native Linux executable (ELF)";
    case Kind::Unknown: break;
  }
  return "Unknown file type";
}

QString safeSlug(const QString& s) {
  QString o;
  for (const QChar c : s) o += (c.isLetterOrNumber() && c.unicode() < 128) || c == '.' || c == '_' || c == '-' ? c : QChar('-');
  while (o.startsWith('.') || o.startsWith('-')) o.remove(0, 1);
  return o.isEmpty() ? QStringLiteral("app") : o.left(80);
}

QString hostDebArch() {
  const QString a = QSysInfo::currentCpuArchitecture();
  if (a == "x86_64") return "amd64";
  if (a == "arm64") return "arm64";
  if (a == "i386") return "i386";
  return a;
}

ElfInfo readElf(const QString& path) {
  ElfInfo e;
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return e;
  const QByteArray h = f.read(64);
  if (h.size() < 20 || h.left(4) != QByteArray("\x7f" "ELF", 4)) return e;
  e.valid = true;
  e.bits = h[4] == 2 ? 64 : (h[4] == 1 ? 32 : 0);
  const bool le = h[5] == 1;
  auto u16 = [&](int o) { return le ? (static_cast<uchar>(h[o]) | (static_cast<uchar>(h[o + 1]) << 8)) : ((static_cast<uchar>(h[o]) << 8) | static_cast<uchar>(h[o + 1])); };
  const int type = u16(16), mach = u16(18);
  switch (mach) {
    case 3: e.arch = "i386"; break;
    case 62: e.arch = "x86-64"; break;
    case 183: e.arch = "aarch64"; break;
    case 40: e.arch = "arm"; break;
    case 243: e.arch = "riscv"; break;
    default: e.arch = "machine " + QString::number(mach);
  }
  e.type = type == 2 ? "executable" : type == 3 ? "executable / shared object (PIE)" : type == 1 ? "relocatable object" : "other";
  e.appImageMagic = h.size() >= 11 && h[8] == 'A' && h[9] == 'I' && (h[10] == 1 || h[10] == 2);
  return e;
}

Kind detectKind(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return Kind::Unknown;
  const QByteArray h = f.read(64);
  const QString name = QFileInfo(path).fileName();
  if (h.startsWith("!<arch>\n") && h.mid(8, 13) == "debian-binary") return Kind::Deb;
  if (h.startsWith("\x7f" "ELF")) {
    const ElfInfo e = readElf(path);
    return (e.appImageMagic || hasSuffixCI(name, ".appimage")) ? Kind::AppImage : Kind::Elf;
  }
  if (h.startsWith("hsqs") && hasSuffixCI(name, ".snap")) return Kind::Snap;
  const bool compressed = h.startsWith("\x1f\x8b") || h.startsWith("\xfd" "7zXZ") || h.startsWith("BZh") || h.startsWith("\x28\xb5\x2f\xfd");
  if (isTarballName(name) && (compressed || hasSuffixCI(name, ".tar"))) return Kind::SourceTarball;
  if (hasSuffixCI(name, ".flatpakref") && h.startsWith("[Flatpak Ref]")) return Kind::FlatpakRef;
  if (hasSuffixCI(name, ".flatpak")) return Kind::FlatpakBundle;
  return Kind::Unknown;
}

QString sha256File(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return {};
  QCryptographicHash h(QCryptographicHash::Sha256);
  if (!h.addData(&f)) return {};
  return QString::fromLatin1(h.result().toHex());
}

static void inspectDeb(Inspection& r) {
  QString out;
  if (QStandardPaths::findExecutable("dpkg-deb").isEmpty()) { r.blockers << "dpkg-deb is not installed, so the package cannot be read."; return; }
  if (!runCapture("dpkg-deb", {"--field", r.path, "Package", "Version", "Architecture", "Maintainer", "Installed-Size", "Depends", "Description"}, &out)) {
    r.blockers << "This file is not a readable Debian package (dpkg-deb refused it).";
    return;
  }
  QMap<QString, QString> f;
  QString key;
  for (const QString& line : out.split('\n')) {
    if (line.startsWith(' ') && !key.isEmpty()) { f[key] += "\n" + line.trimmed(); continue; }
    const int c = line.indexOf(':');
    if (c > 0) { key = line.left(c); f[key] = line.mid(c + 1).trimmed(); }
  }
  r.name = f["Package"];
  r.version = f["Version"];
  r.arch = f["Architecture"];
  r.summary = f["Description"].section('\n', 0, 0);
  if (!f["Maintainer"].isEmpty()) r.details << qMakePair(QString("Maintainer"), f["Maintainer"]);
  if (!f["Installed-Size"].isEmpty()) r.details << qMakePair(QString("Installed size"), f["Installed-Size"] + " KiB");
  if (!f["Depends"].isEmpty()) r.details << qMakePair(QString("Depends on"), f["Depends"]);
  if (!r.arch.isEmpty() && r.arch != "all" && r.arch != hostDebArch())
    r.blockers << "Built for " + r.arch + ", this computer is " + hostDebArch() + ".";
  QString ctl;
  runCapture("dpkg-deb", {"--info", r.path}, &ctl);
  QStringList scripts;
  for (const char* s : {"preinst", "postinst", "prerm", "postrm"})
    if (QRegularExpression(QString("^\\s*\\d+ bytes,\\s+\\d+ lines\\s+\\*?\\s+%1\\b").arg(s), QRegularExpression::MultilineOption).match(ctl).hasMatch()) scripts << s;
  if (!scripts.isEmpty()) r.warnings << "Contains maintainer scripts (" + scripts.join(", ") + ") that run as root during installation.";
  r.warnings << "Installing a .deb runs as administrator and can add or replace system files. Packages from files are not signature-checked by SCREW OS: install only from sources you trust.";
  if (!r.name.isEmpty() && QStandardPaths::findExecutable("dpkg-query") != QString()) {
    QString v;
    if (runCapture("dpkg-query", {"-W", "-f=${Version}", r.name}, &v) && !v.trimmed().isEmpty())
      r.details << qMakePair(QString("Already installed"), "version " + v.trimmed() + (v.trimmed() == r.version ? " (same version)" : " (will be replaced)"));
  }
}

static void inspectElfLike(Inspection& r) {
  const ElfInfo e = readElf(r.path);
  if (!e.valid) { r.blockers << "Not a valid ELF file."; return; }
  r.arch = e.arch;
  r.details << qMakePair(QString("Architecture"), e.arch + ", " + QString::number(e.bits) + "-bit");
  r.details << qMakePair(QString("ELF type"), e.type);
  const QString host = hostDebArch();
  const bool match = (host == "amd64" && e.arch == "x86-64") || (host == "arm64" && e.arch == "aarch64") || (host == "i386" && e.arch == "i386");
  if (!match) r.blockers << "Built for " + e.arch + "; this computer is " + host + ", so it cannot run here.";
  r.warnings << "This program runs with your user's full permissions (it can read and change your files and use the network).";
  if (!r.executable) r.warnings << "The file is not marked executable; it has to be made executable before it can run.";
}

static void inspectTarball(Inspection& r) {
  QStringList entries;
  QString why;
  if (!checkTarballSafe(r.path, &entries, &why)) { r.blockers << why; return; }
  r.details << qMakePair(QString("Entries"), QString::number(entries.size()));
  QStringList hints;
  const QList<QPair<QString, QString>> marks{{"CMakeLists.txt", "CMake"}, {"configure", "autotools"}, {"Makefile", "Make"}, {"meson.build", "Meson"}, {"Cargo.toml", "Cargo (Rust)"}, {"setup.py", "Python (setup.py)"}, {"pyproject.toml", "Python (pyproject)"}, {"package.json", "Node.js"}, {"go.mod", "Go"}};
  for (const QString& e : entries) {
    const QString base = e.section('/', -1);
    if (e.count('/') > 2) continue;
    for (const auto& m : marks)
      if (base == m.first && !hints.contains(m.second)) hints << m.second;
  }
  if (!hints.isEmpty()) r.details << qMakePair(QString("Build system"), hints.join(", "));
  r.details << qMakePair(QString("Contents"), entries.mid(0, 12).join("\n") + (entries.size() > 12 ? "\n… " + QString::number(entries.size() - 12) + " more" : ""));
  r.warnings << "Extracting only unpacks the files into a new folder. Nothing is compiled or run; build scripts in source archives can do anything, so read them first.";
}

static void inspectFlatpakRef(Inspection& r) {
  QSettings s(r.path, QSettings::IniFormat);
  s.beginGroup("Flatpak Ref");
  r.name = s.value("Name").toString();
  r.version = s.value("Branch").toString();
  r.summary = s.value("Title").toString();
  const QString url = s.value("Url").toString();
  if (r.name.isEmpty() || url.isEmpty()) r.blockers << "The .flatpakref has no Name or Url.";
  r.details << qMakePair(QString("Application ID"), r.name) << qMakePair(QString("Download from"), url);
  if (!s.value("RuntimeRepo").toString().isEmpty()) r.details << qMakePair(QString("Runtime repository"), s.value("RuntimeRepo").toString());
  if (!url.isEmpty() && QUrl(url).scheme() != "https") r.warnings << "The download address is not HTTPS.";
  r.warnings << "Flatpak apps run in a sandbox with the permissions their manifest requests, and are installed for your user only. This downloads from the address above.";
  if (QStandardPaths::findExecutable("flatpak").isEmpty()) r.blockers << "Flatpak is not installed on this system.";
}

static void inspectFlatpakBundle(Inspection& r) {
  r.warnings << "Flatpak apps run in a sandbox and are installed for your user only.";
  if (QStandardPaths::findExecutable("flatpak").isEmpty()) r.blockers << "Flatpak is not installed on this system.";
}

static void inspectSnap(Inspection& r) {
  QString yaml;
  if (QStandardPaths::findExecutable("unsquashfs").isEmpty()) r.warnings << "unsquashfs is not installed, so the snap's metadata cannot be shown.";
  else if (runCapture("unsquashfs", {"-cat", r.path, "meta/snap.yaml"}, &yaml, 20000, 1 << 20)) {
    for (const QString& l : yaml.split('\n')) {
      const int c = l.indexOf(':');
      if (c <= 0 || l.startsWith(' ')) continue;
      const QString k = l.left(c), v = l.mid(c + 1).trimmed();
      if (k == "name") r.name = v;
      else if (k == "version") r.version = v;
      else if (k == "summary") r.summary = v;
      else if (k == "architectures") r.arch = v;
      else if (k == "base" || k == "confinement" || k == "grade") r.details << qMakePair(k, v);
      if (k == "confinement" && v == "classic") r.warnings << "Classic confinement: this snap is NOT sandboxed and has full access to your system.";
      if (k == "confinement" && v == "devmode") r.warnings << "Devmode: this snap is not confined.";
    }
  }
  r.warnings << "A local .snap is not signed by the Snap Store, so it is installed with --dangerous. Install only from sources you trust.";
  if (QStandardPaths::findExecutable("snap").isEmpty()) r.blockers << "Snap (snapd) is not installed on this system.";
}

Inspection inspect(const QString& path) {
  Inspection r;
  const QFileInfo fi(path);
  r.path = fi.canonicalFilePath();
  if (r.path.isEmpty() || !fi.isFile()) { r.error = "Not a regular file: " + path; return r; }
  if (!fi.isReadable()) { r.error = "Permission denied reading " + path; return r; }
  r.size = fi.size();
  r.executable = fi.permission(QFileDevice::ExeOwner);
  r.sha256 = sha256File(r.path);
  r.kind = detectKind(r.path);
  r.name = fi.completeBaseName();
  switch (r.kind) {
    case Kind::Deb: inspectDeb(r); break;
    case Kind::AppImage:
      inspectElfLike(r);
      r.warnings << "AppImages are not sandboxed. \"Add to launcher\" copies the file to your Applications folder and does not run it.";
      break;
    case Kind::Elf: inspectElfLike(r); break;
    case Kind::SourceTarball: inspectTarball(r); break;
    case Kind::FlatpakRef: inspectFlatpakRef(r); break;
    case Kind::FlatpakBundle: inspectFlatpakBundle(r); break;
    case Kind::Snap: inspectSnap(r); break;
    case Kind::Unknown: r.blockers << "SCREW OS does not recognise this file as a Linux package."; break;
  }
  r.details.prepend(qMakePair(QString("Size"), humanSize(r.size)));
  r.details.prepend(qMakePair(QString("Location"), fi.absolutePath()));
  return r;
}

bool checkTarballSafe(const QString& file, QStringList* entries, QString* why) {
  QString out;
  if (!runCapture("tar", {"-tvf", file}, &out, 60000, 32 << 20)) { if (why) *why = "The archive could not be listed (corrupt or unsupported compression)."; return false; }
  QStringList names;
  for (const QString& line : out.split('\n', Qt::SkipEmptyParts)) {
    const QChar type = line[0];
    if (type != '-' && type != 'd' && type != 'l' && type != 'h') { if (why) *why = "The archive contains a special file (device/pipe): " + line.left(60); return false; }
    // perms owner size date time name...
    static const QRegularExpression re(R"(^\S+\s+\S+\s+\S+\s+\S+\s+\S+\s+(.*)$)");
    const auto m = re.match(line);
    if (!m.hasMatch()) { if (why) *why = "Unrecognised archive listing."; return false; }
    QString rest = m.captured(1), target;
    if (type == 'l' || type == 'h') {
      const QString sep = type == 'l' ? " -> " : " link to ";
      const int i = rest.indexOf(sep);
      if (i >= 0) { target = rest.mid(i + sep.size()); rest = rest.left(i); }
      if (!target.isEmpty() && (target.startsWith('/') || !safeEntryPath(target) )) { if (why) *why = "The archive contains a link that points outside itself: " + rest; return false; }
    }
    if (!safeEntryPath(rest)) { if (why) *why = "The archive contains an unsafe path (absolute or '..'): " + rest; return false; }
    names << rest;
  }
  if (names.isEmpty()) { if (why) *why = "The archive is empty."; return false; }
  if (entries != nullptr) *entries = names;
  return true;
}

StepResult extractTarball(const QString& file, const QString& destParent) {
  StepResult r;
  QStringList entries;
  QString why;
  if (!checkTarballSafe(file, &entries, &why)) { r.message = why; return r; }
  if (!QDir().mkpath(destParent)) { r.message = "Cannot create " + destParent; return r; }
  const QString base = safeSlug(stripTarSuffix(QFileInfo(file).fileName()));
  QString dest = uniquePath(destParent, base, QString());
  if (!QDir().mkdir(dest)) { r.message = "Cannot create " + dest; return r; }
  QString out;
  if (!runCapture("tar", {"-xf", file, "-C", dest, "--no-same-owner", "--no-same-permissions", "--no-overwrite-dir"}, &out, 600000)) {
    r.message = "Extraction failed: " + out.left(400);
    return r;
  }
  r.ok = true;
  r.path = dest;
  r.message = "Extracted " + QString::number(entries.size()) + " entries to " + dest + ". Nothing was built or run.";
  return r;
}

QString launcherText(const QString& name, const QString& execPath, const QString& comment) {
  auto clean = [](QString s) { s.replace(QRegularExpression("[\\x00-\\x1f\\x7f]"), " "); return s.trimmed(); };
  // Characters that need layered escaping in Exec= are refused instead of escaped: the shell's launcher parser (execArgv) and the
  // freedesktop spec disagree about them, and a mis-escaped path could run something else. Spaces are fine inside the quotes.
  if (execPath.contains(QRegularExpression("[\"`$\\\\%\\x00-\\x1f]"))) return {};
  const QString exec = execPath;
  return "[Desktop Entry]\nType=Application\nName=" + clean(name) + "\nComment=" + clean(comment) + "\nExec=\"" + exec +
         "\"\nTerminal=false\nCategories=Utility;\nX-SCREW-Source=linux-package-installer\n";
}

static StepResult writeLauncher(const QString& displayName, const QString& execPath, const QString& dataHome, const QString& comment) {
  StepResult r;
  const QString dir = dataHome + "/applications";
  if (!QDir().mkpath(dir)) { r.message = "Cannot create " + dir; return r; }
  const QString path = uniquePath(dir, "screw-" + safeSlug(displayName), ".desktop");
  const QString text = launcherText(displayName, execPath, comment);
  if (text.isEmpty()) { r.message = "The file's path contains characters (quotes, $, `, \\, %) that launchers cannot represent safely. Rename or move the file first."; return r; }
  QSaveFile f(path);
  if (!f.open(QIODevice::WriteOnly)) { r.message = "Cannot write " + path; return r; }
  f.write(text.toUtf8());
  if (!f.commit()) { r.message = "Cannot write " + path; return r; }
  r.ok = true;
  r.path = path;
  r.message = "Added \"" + displayName + "\" to the launcher.";
  return r;
}

StepResult installAppImage(const QString& file, const QString& appsDir, const QString& dataHome) {
  StepResult r;
  if (detectKind(file) != Kind::AppImage) { r.message = "Not an AppImage."; return r; }
  if (!QDir().mkpath(appsDir)) { r.message = "Cannot create " + appsDir; return r; }
  const QString stem = QFileInfo(file).completeBaseName();
  const QString target = uniquePath(appsDir, safeSlug(stem), ".AppImage");
  if (!QFile::copy(file, target)) { r.message = "Could not copy the file to " + target; return r; }
  QFile::setPermissions(target, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadGroup | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::ExeOther);
  StepResult l = writeLauncher(stem, target, dataHome, "AppImage (added by the Linux Package Installer)");
  if (!l.ok) { QFile::remove(target); return l; }
  l.path = target;
  l.message = "Copied to " + target + " and added to the launcher. It was not run.";
  return l;
}

StepResult addExecutableLauncher(const QString& file, const QString& displayName, const QString& dataHome) {
  StepResult r;
  const QFileInfo fi(file);
  if (!fi.isFile() || !fi.isExecutable()) { r.message = "The file must exist and be executable."; return r; }
  return writeLauncher(displayName.isEmpty() ? fi.completeBaseName() : displayName, fi.canonicalFilePath(), dataHome, "Native program (added by the Linux Package Installer)");
}

StepResult makeExecutable(const QString& file) {
  StepResult r;
  const QFileInfo fi(file);
  if (!fi.isFile()) { r.message = "Not a file."; return r; }
  r.ok = QFile::setPermissions(file, fi.permissions() | QFileDevice::ExeOwner);
  r.message = r.ok ? "Made executable for your user." : "Could not change permissions.";
  return r;
}

StepResult runExecutable(const QString& file) {
  StepResult r;
  const QFileInfo fi(file);
  if (!fi.isFile() || !fi.isExecutable()) { r.message = "The file is not executable."; return r; }
  r.ok = QProcess::startDetached(fi.canonicalFilePath(), {}, fi.absolutePath());
  r.message = r.ok ? "Started." : "The program could not be started.";
  return r;
}

}  // namespace screw::linuxpkg
