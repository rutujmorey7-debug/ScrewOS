// Developer tools: version parsing (real tool output), code associations in mimeapps.list, TypeScript mime file, AdminClient protocol.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <chrono>
#include <functional>
#include <thread>

#include "settings/dev_tools.h"
#include "test_framework.h"
#include "tool_runner.h"

using namespace screw::settings;

namespace {
void ensureApp() {
  static int argc = 1;
  static char name[] = "test_dev_tools";
  static char* argv[] = {name, nullptr};
  static QCoreApplication* a = new QCoreApplication(argc, argv);
  (void)a;
}
bool waitFor(const std::function<bool()>& pred, int ms = 8000) {
  ensureApp();
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < end) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    if (pred()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
  }
  return pred();
}
}  // namespace

SCREW_TEST(parse_version_from_typical_tool_output) {
  CHECK(parseVersion("gcc", "gcc (Ubuntu 13.3.0-6ubuntu2~24.04) 13.3.0\nCopyright (C) 2023 Free Software Foundation") == "13.3.0");
  CHECK(parseVersion("git", "git version 2.43.0\n") == "2.43.0");
  CHECK(parseVersion("cmake", "cmake version 3.28.3\n\nCMake suite maintained and supported by Kitware") == "3.28.3");
  CHECK(parseVersion("node", "v18.19.1\n") == "18.19.1");
  CHECK(parseVersion("java", "openjdk version \"21.0.5\" 2024-10-15\nOpenJDK Runtime Environment") == "21.0.5");
  CHECK(parseVersion("go", "go version go1.22.2 linux/amd64") == "1.22.2");
  CHECK(parseVersion("vscode", "1.96.2\nabcdef0123\nx64\n") == "1.96.2");
  CHECK(parseVersion("x", "no digits here").isEmpty());
  CHECK(parseVersion("x", "").isEmpty());
  CHECK(parseVersion("x", "\n\nversion 7.1 then later 9.9.9").startsWith("7.1"));
}

SCREW_TEST(catalog_matches_helper_allow_list) {
  // Every catalogue id must be a package set known to screw-admin-helper (run `list-sets`).
  const QString helper = qEnvironmentVariable("SCREW_ADMIN_HELPER_BIN");
  if (helper.isEmpty()) return;  // only checked when ctest passes the helper path
  QProcess p;
  p.start(helper, {"list-sets"});
  CHECK(p.waitForFinished(5000));
  const QString out = QString::fromUtf8(p.readAllStandardOutput());
  for (const DevTool& t : devToolCatalog()) CHECK(out.contains(t.id + "\t"));
}

SCREW_TEST(real_installed_tools_report_a_version) {
  ensureApp();
  // gcc and git exist in this environment; if the tool is missing the check is skipped, never faked.
  int checked = 0;
  for (const DevTool& t : devToolCatalog()) {
    if (t.program.isEmpty()) continue;
    const QString exe = QStandardPaths::findExecutable(t.program);
    if (exe.isEmpty()) continue;
    bool done = false;
    QString version;
    QObject owner;
    screw::shell::runTool(&owner, exe, t.args, 15000, [&](const screw::shell::ToolResult& r) {
      version = parseVersion(t.id, t.versionOnStderr ? r.error + "\n" + r.output : r.output);
      done = true;
    });
    CHECK(waitFor([&] { return done; }, 20000));
    CHECK(!version.isEmpty());
    ++checked;
  }
  CHECK(checked >= 1);
}

SCREW_TEST(code_editor_default_is_written_and_other_entries_survive) {
  ensureApp();
  QTemporaryDir dir;
  QFile f(dir.path() + "/mimeapps.list");
  f.open(QIODevice::WriteOnly);
  f.write("[Default Applications]\ntext/html=firefox.desktop\nimage/png=viewer.desktop\n\n[Added Associations]\ntext/plain=gedit.desktop;\n");
  f.close();
  MimeDefaults d(dir.path());
  QList<AppEntry> apps;
  AppEntry code;
  code.id = "code.desktop";
  code.name = "Visual Studio Code";
  code.mimeTypes = {"text/plain", "text/x-csrc", "text/x-python"};
  apps << code;
  QString err;
  CHECK(setCodeEditorDefault(d, "code.desktop", apps, true, &err) == 2);  // only declared code types (text/x-csrc, text/x-python); text/plain is not a code type
  CHECK(d.defaultFor("text/x-csrc") == "code.desktop");
  CHECK(d.defaultFor("text/x-java").isEmpty());  // not declared, untouched
  CHECK(d.defaultFor("image/png") == "viewer.desktop");
  CHECK(d.defaultFor("text/html") == "firefox.desktop");
  QFile r(dir.path() + "/mimeapps.list");
  r.open(QIODevice::ReadOnly);
  const QString text = QString::fromUtf8(r.readAll());
  CHECK(text.contains("[Added Associations]") && text.contains("text/plain=gedit.desktop;"));
  CHECK(currentCodeEditor(d) == "code.desktop");
  // all types, then change to another editor (the user's choice is preserved)
  CHECK(setCodeEditorDefault(d, "code.desktop", apps, false, &err) == codeMimeTypes().size());
  CHECK(setCodeEditorDefault(d, "kate.desktop", apps, false, &err) == codeMimeTypes().size());
  CHECK(d.defaultFor("application/toml") == "kate.desktop");
  CHECK(setCodeEditorDefault(d, "../evil", apps, false, &err) == -1);
  CHECK(!err.isEmpty());
}

SCREW_TEST(code_types_cover_the_requested_extensions) {
  const QStringList want{".c", ".cpp", ".h", ".hpp", ".py", ".js", ".ts", ".html", ".css", ".json", ".xml", ".md", ".java", ".rs", ".go", ".sh", ".yaml", ".yml", ".toml"};
  for (const QString& e : want) {
    bool found = false;
    for (const CodeType& t : codeTypes()) found = found || t.ext == e;
    CHECK(found);
  }
  for (const QString& m : codeMimeTypes()) CHECK(MimeDefaults::validMime(m));
}

SCREW_TEST(typescript_mime_file_is_written) {
  ensureApp();
  QTemporaryDir dir;
  QString err;
  CHECK(ensureTypeScriptMime(dir.path(), &err));
  QFile f(dir.path() + "/mime/packages/screw-code.xml");
  CHECK(f.open(QIODevice::ReadOnly));
  CHECK(f.readAll().contains("*.ts"));
  // when update-mime-database exists the type must now resolve
  if (!QStandardPaths::findExecutable("update-mime-database").isEmpty()) CHECK(QFile::exists(dir.path() + "/mime/mime.cache"));
}

SCREW_TEST(editor_list_puts_vscode_first_and_skips_hidden) {
  AppEntry a, b, c, d;
  a.id = "gedit.desktop"; a.name = "Aedit"; a.mimeTypes = {"text/plain"};
  b.id = "code.desktop"; b.name = "Visual Studio Code"; b.mimeTypes = {"text/plain"};
  c.id = "hidden.desktop"; c.name = "Hidden"; c.mimeTypes = {"text/plain"}; c.noDisplay = true;
  d.id = "viewer.desktop"; d.name = "Viewer"; d.mimeTypes = {"image/png"};
  const auto list = codeEditors({a, b, c, d});
  CHECK(list.size() == 2);
  CHECK(list.front().id == "code.desktop");
}

SCREW_TEST(admin_client_runs_helper_streams_output_and_reports_failure) {
  ensureApp();
  QTemporaryDir dir;
  const QString script = dir.path() + "/fake-helper";
  QFile f(script);
  f.open(QIODevice::WriteOnly);
  f.write("#!/bin/sh\necho \"op=$1 id=$2\"\n[ \"$1\" = fail ] && { echo boom >&2; exit 3; }\nexit 0\n");
  f.close();
  QFile::setPermissions(script, QFile::permissions(script) | QFileDevice::ExeOwner);
  qputenv("SCREW_ADMIN_HELPER", script.toUtf8());
  AdminClient c;
  QStringList lines;
  bool done = false, ok = false;
  QString msg;
  QObject::connect(&c, &AdminClient::output, [&](const QString& l) { lines << l; });
  QObject::connect(&c, &AdminClient::finished, [&](bool o, const QString& m) { done = true; ok = o; msg = m; });
  CHECK(c.run("pkg-install", "git"));
  CHECK(!c.run("pkg-install", "git"));  // busy
  CHECK(waitFor([&] { return done; }));
  CHECK(ok);
  CHECK(lines.contains("op=pkg-install id=git"));
  done = false; lines.clear();
  CHECK(c.run("fail"));
  CHECK(waitFor([&] { return done; }));
  CHECK(!ok);
  CHECK(msg.contains("exit code 3"));
  qunsetenv("SCREW_ADMIN_HELPER");
}
