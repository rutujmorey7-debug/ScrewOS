#pragma once
// Developer tools: what is installed (real versions from the tools themselves) and the allow-listed install/remove actions that go
// through screw-admin-helper. Also the code-file associations used to make Visual Studio Code (or another editor) the default.
#include <QList>
#include <QObject>
#include <QProcess>
#include <QString>
#include <QStringList>

#include "app_entries.h"

namespace screw::settings {

struct DevTool {
  QString id;           ///< Same id as the helper's package set.
  QString name, description;
  QString program;      ///< Executable probed for the version ("" = probe the package instead).
  QStringList args;     ///< Version arguments.
  QString package;      ///< dpkg package probed when program is empty.
  bool versionOnStderr = false;
};

const QList<DevTool>& devToolCatalog();
/// Extracts a version number ("13.2.0", "3.28.3") from the tool's own output; empty if none is found.
QString parseVersion(const QString& toolId, const QString& output);

/// Runs `pkexec screw-admin-helper OP [ID]` and streams its output. SCREW_ADMIN_HELPER overrides the program (tests, development);
/// the caller is unprivileged either way, so the override grants nothing.
class AdminClient : public QObject {
  Q_OBJECT
 public:
  explicit AdminClient(QObject* parent = nullptr) : QObject(parent) {}
  bool busy() const { return proc_ != nullptr; }
  bool run(const QString& op, const QString& id = {});  ///< false if already busy
  bool run(const QString& op, const QStringList& args);
 signals:
  void output(const QString& line);
  void finished(bool ok, const QString& message);

 private:
  QProcess* proc_ = nullptr;
};

// ---- code file associations -----------------------------------------------------------------------------------------------------
struct CodeType {
  QString ext;          ///< ".cpp"
  QStringList mimes;    ///< shared-mime-info names
};
const QList<CodeType>& codeTypes();
QStringList codeMimeTypes();  ///< All of them, unique.

/// Makes `desktopId` the default for every code type in `mimeapps.list` (other entries are untouched). Only types the editor says it
/// can open are changed when `onlyDeclared` is set. Returns the number of types written.
int setCodeEditorDefault(MimeDefaults& defaults, const QString& desktopId, const QList<AppEntry>& apps, bool onlyDeclared, QString* error);
/// The editor that is the default for most code types (empty if none is set in the user's file).
QString currentCodeEditor(const MimeDefaults& defaults);
/// Writes ~/.local/share/mime/packages/screw-code.xml so that *.ts is TypeScript text (shared-mime-info maps it to video/mp2t),
/// and runs update-mime-database if present. Returns false with `error` on failure.
bool ensureTypeScriptMime(const QString& dataHome, QString* error);

/// Candidate editors installed on this system (any app declaring text/plain or a code type), VS Code first.
QList<AppEntry> codeEditors(const QList<AppEntry>& apps);

}  // namespace screw::settings
