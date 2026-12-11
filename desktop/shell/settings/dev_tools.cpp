#include "dev_tools.h"

#include <QDir>
#include <QMap>
#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>

namespace screw::settings {

const QList<DevTool>& devToolCatalog() {
  static const QList<DevTool> t{
      {"vscode", "Visual Studio Code", "Microsoft's code editor (official signed package)", "code", {"--version"}, "code", false},
      {"gcc", "GCC", "GNU C compiler", "gcc", {"--version"}, "gcc", false},
      {"gxx", "G++", "GNU C++ compiler", "g++", {"--version"}, "g++", false},
      {"clang", "Clang", "LLVM C/C++ compiler", "clang", {"--version"}, "clang", false},
      {"cmake", "CMake", "Build system generator", "cmake", {"--version"}, "cmake", false},
      {"ninja", "Ninja", "Fast build tool", "ninja", {"--version"}, "ninja-build", false},
      {"git", "Git", "Version control", "git", {"--version"}, "git", false},
      {"python", "Python 3", "Python interpreter, pip and venv", "python3", {"--version"}, "python3", false},
      {"nodejs", "Node.js", "JavaScript runtime and npm", "node", {"--version"}, "nodejs", false},
      {"java", "Java (OpenJDK)", "Java development kit", "java", {"-version"}, "default-jdk", true},
      {"rust", "Rust", "rustc and cargo", "rustc", {"--version"}, "rustc", false},
      {"go", "Go", "Go toolchain", "go", {"version"}, "golang-go", false},
      {"gdb", "GDB", "GNU debugger", "gdb", {"--version"}, "gdb", false},
      {"build-essential", "Build essentials", "gcc, g++, make and C library headers", {}, {}, "build-essential", false},
      {"sdk-qt6", "Qt 6 SDK", "Qt 6 base development files", {}, {}, "qt6-base-dev", false},
  };
  return t;
}

QString parseVersion(const QString& toolId, const QString& output) {
  Q_UNUSED(toolId);
  static const QRegularExpression re(R"((\d+(?:\.\d+){1,3}))");
  // Look at the first non-empty line only: later lines (licence text, build info) may contain unrelated numbers.
  for (const QString& line : output.split('\n')) {
    const QString l = line.trimmed();
    if (l.isEmpty()) continue;
    const auto m = re.match(l);
    return m.hasMatch() ? m.captured(1) : QString();
  }
  return {};
}

// ---------------------------------------------------------------------------------------------------------------------------------
bool AdminClient::run(const QString& op, const QString& id) { return run(op, id.isEmpty() ? QStringList{} : QStringList{id}); }

bool AdminClient::run(const QString& op, const QStringList& opArgs) {
  if (proc_ != nullptr) return false;
  QString program = qEnvironmentVariable("SCREW_ADMIN_HELPER");
  QStringList args;
  if (program.isEmpty()) {
    program = QStandardPaths::findExecutable("pkexec");
    args << "/usr/libexec/screw-admin-helper";
    if (program.isEmpty()) {
      QTimer::singleShot(0, this, [this] { emit finished(false, "pkexec (Polkit) is not installed, so administrator rights cannot be requested."); });
      return true;
    }
  }
  args << op << opArgs;
  proc_ = new QProcess(this);
  proc_->setProcessChannelMode(QProcess::MergedChannels);
  connect(proc_, &QProcess::readyRead, this, [this] {
    while (proc_ != nullptr && proc_->canReadLine()) emit output(QString::fromUtf8(proc_->readLine()).trimmed());
  });
  connect(proc_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus st) {
    QProcess* p = proc_;
    proc_ = nullptr;
    const QString rest = QString::fromUtf8(p->readAll()).trimmed();
    for (const QString& l : rest.split('\n', Qt::SkipEmptyParts)) emit output(l);
    p->deleteLater();
    QString msg;
    if (st != QProcess::NormalExit) msg = "The helper crashed.";
    else if (code == 126) msg = "Administrator permission was dismissed.";
    else if (code == 127) msg = "The administration helper is not installed.";
    else if (code != 0) msg = "Failed (exit code " + QString::number(code) + "). " + rest.section('\n', -1);
    emit finished(st == QProcess::NormalExit && code == 0, msg);
  });
  connect(proc_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
    if (e != QProcess::FailedToStart || proc_ == nullptr) return;
    QProcess* p = proc_;
    proc_ = nullptr;
    p->deleteLater();
    emit finished(false, "Could not start the administration helper.");
  });
  proc_->start(program, args);
  return true;
}

// ---------------------------------------------------------------------------------------------------------------------------------
const QList<CodeType>& codeTypes() {
  static const QList<CodeType> t{
      {".c", {"text/x-csrc"}},
      {".cpp", {"text/x-c++src"}},
      {".h", {"text/x-chdr"}},
      {".hpp", {"text/x-c++hdr"}},
      {".py", {"text/x-python", "text/x-python3"}},
      {".js", {"text/javascript"}},
      {".ts", {"text/x-typescript"}},
      {".html", {"text/html"}},
      {".css", {"text/css"}},
      {".json", {"application/json"}},
      {".xml", {"application/xml"}},
      {".md", {"text/markdown"}},
      {".java", {"text/x-java"}},
      {".rs", {"text/rust"}},
      {".go", {"text/x-go"}},
      {".sh", {"application/x-shellscript"}},
      {".yaml", {"application/yaml"}},
      {".yml", {"application/yaml"}},
      {".toml", {"application/toml"}},
  };
  return t;
}

QStringList codeMimeTypes() {
  QStringList out;
  for (const CodeType& t : codeTypes())
    for (const QString& m : t.mimes)
      if (!out.contains(m)) out << m;
  return out;
}

int setCodeEditorDefault(MimeDefaults& defaults, const QString& desktopId, const QList<AppEntry>& apps, bool onlyDeclared, QString* error) {
  if (!MimeDefaults::validDesktopId(desktopId)) {
    if (error != nullptr) *error = "Not a valid application id.";
    return -1;
  }
  const AppEntry* app = nullptr;
  for (const AppEntry& a : apps)
    if (a.id == desktopId) app = &a;
  int n = 0;
  for (const QString& mime : codeMimeTypes()) {
    if (onlyDeclared && (app == nullptr || !app->mimeTypes.contains(mime))) continue;
    if (!defaults.setDefault(mime, desktopId, error)) return -1;
    ++n;
  }
  return n;
}

QString currentCodeEditor(const MimeDefaults& defaults) {
  QMap<QString, int> votes;
  for (const QString& m : codeMimeTypes()) {
    const QString d = defaults.defaultFor(m);
    if (!d.isEmpty()) ++votes[d];
  }
  QString best;
  int bestN = 0;
  for (auto it = votes.begin(); it != votes.end(); ++it)
    if (it.value() > bestN) { best = it.key(); bestN = it.value(); }
  return best;
}

bool ensureTypeScriptMime(const QString& dataHome, QString* error) {
  const QString dir = dataHome + "/mime/packages";
  if (!QDir().mkpath(dir)) {
    if (error != nullptr) *error = "Cannot create " + dir;
    return false;
  }
  QSaveFile f(dir + "/screw-code.xml");
  if (!f.open(QIODevice::WriteOnly)) {
    if (error != nullptr) *error = "Cannot write " + f.fileName();
    return false;
  }
  f.write(
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<mime-info xmlns=\"http://www.freedesktop.org/standards/shared-mime-info\">\n"
      "  <mime-type type=\"text/x-typescript\">\n"
      "    <comment>TypeScript source</comment>\n"
      "    <sub-class-of type=\"text/plain\"/>\n"
      "    <glob pattern=\"*.ts\" weight=\"60\"/>\n"
      "    <glob pattern=\"*.tsx\" weight=\"60\"/>\n"
      "  </mime-type>\n"
      "</mime-info>\n");
  if (!f.commit()) {
    if (error != nullptr) *error = "Cannot save " + f.fileName();
    return false;
  }
  const QString up = QStandardPaths::findExecutable("update-mime-database");
  if (!up.isEmpty()) {
    QProcess p;
    p.start(up, {dataHome + "/mime"});
    if (!p.waitForFinished(15000) || p.exitCode() != 0) {
      if (error != nullptr) *error = "update-mime-database failed.";
      return false;
    }
  }
  return true;
}

QList<AppEntry> codeEditors(const QList<AppEntry>& apps) {
  QList<AppEntry> out;
  const QStringList probe{"text/plain", "text/x-csrc", "text/x-python"};
  for (const AppEntry& a : apps) {
    if (a.noDisplay || a.hidden) continue;
    bool ok = false;
    for (const QString& m : probe) ok = ok || a.mimeTypes.contains(m);
    if (ok) out << a;
  }
  std::sort(out.begin(), out.end(), [](const AppEntry& x, const AppEntry& y) {
    const bool xc = x.id == "code.desktop", yc = y.id == "code.desktop";
    if (xc != yc) return xc;
    return x.name.compare(y.name, Qt::CaseInsensitive) < 0;
  });
  return out;
}

}  // namespace screw::settings
