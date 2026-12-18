// Settings > Developer: toolchain overview with real versions and allow-listed installs (via screw-admin-helper),
// and Visual Studio Code management (official Microsoft repository, `code` command, default editor).
#include <QDir>
#include <QFileDialog>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>

#include "../app_registry.h"
#include "../shell_context.h"
#include "../tool_runner.h"
#include "dev_tools.h"
#include "page_helpers.h"
#include "settings_catalog.h"
#include "settings_pages.h"

namespace screw::settings {
using shell::ShellContext;
namespace {

QString dataHome() {
  const QString x = qEnvironmentVariable("XDG_DATA_HOME");
  return x.isEmpty() ? QDir::homePath() + "/.local/share" : x;
}

/// Small scrolling log shown while an administrative action runs.
class ActionLog : public QPlainTextEdit {
 public:
  explicit ActionLog(QWidget* parent) : QPlainTextEdit(parent) {
    setReadOnly(true);
    setMaximumBlockCount(400);
    setMinimumHeight(110);
    setMaximumHeight(160);
    setObjectName("actionLog");
    hide();
  }
  void begin(const QString& title) {
    clear();
    appendPlainText(title);
    show();
  }
};

class DevToolsPage : public RebuildPage {
 public:
  explicit DevToolsPage(ShellContext& ctx) : RebuildPage("Developer tools", "Compilers, build tools and runtimes. Versions come from the tools themselves; installs use the system package manager."), ctx_(ctx) {
    (void)ctx_;
    admin_ = new AdminClient(this);
    connect(admin_, &AdminClient::output, this, [this](const QString& l) { if (log_) log_->appendPlainText(l); });
    connect(admin_, &AdminClient::finished, this, [this](bool ok, const QString& msg) {
      if (log_) log_->appendPlainText(ok ? "Done." : "Failed: " + msg);
      if (!ok) SettingsDialog::error(this, "Developer tools", msg);
      rebuild();
    });
    rebuild();
  }
  void refresh() override {
    if (!admin_->busy()) rebuild();
  }

 private:
  void rebuild() {
    clearContent();
    log_ = new ActionLog(host_);
    layout_->addWidget(log_);
    addNote("About installs", "Installing asks for administrator permission and uses apt from Ubuntu's own repositories. Every action is written to /var/log/screw/admin.log.");
    for (const DevTool& t : devToolCatalog()) {
      if (t.id == "vscode") continue;  // has its own page
      auto* b = new QPushButton("Checking…", host_);
      b->setEnabled(false);
      SettingsCard* card = addRow(t.name, t.description, b);
      probe(t, card, b);
    }
  }

  void probe(const DevTool& t, SettingsCard* card, QPushButton* b) {
    auto show = [this, t, card, b](const QString& version) {
      const bool installed = !version.isNull();
      card->setDescription(t.description + (installed ? "  •  " + (version.isEmpty() ? QString("installed") : "version " + version) : "  •  not installed"));
      b->setText(installed ? "Remove" : "Install");
      b->setEnabled(true);
      connect(b, &QPushButton::clicked, this, [this, t, installed, b] {
        if (admin_->busy()) return;
        const QString verb = installed ? "Remove" : "Install";
        if (!SettingsDialog::confirm(this, verb + " " + t.name,
                                     (installed ? "Remove " : "Install ") + t.name + " with the system package manager? You will be asked for your password.", verb, installed)) return;
        log_->begin(verb + " " + t.name + "…");
        b->setEnabled(false);
        admin_->run(installed ? "pkg-remove" : "pkg-install", t.id);
      });
    };
    if (t.program.isEmpty()) {
      const QString dq = QStandardPaths::findExecutable("dpkg-query");
      if (dq.isEmpty()) { show(QString()); return; }
      shell::runTool(this, dq, {"-W", "-f", "${db:Status-Abbrev} ${Version}", t.package}, 5000, [show](const shell::ToolResult& r) {
        show(r.ok && r.output.startsWith("ii") ? parseVersion("pkg", r.output.mid(3)) : QString());
      });
      return;
    }
    const QString exe = QStandardPaths::findExecutable(t.program);
    if (exe.isEmpty()) { show(QString()); return; }
    shell::runTool(this, exe, t.args, 8000, [show, t](const shell::ToolResult& r) {
      const QString text = t.versionOnStderr ? r.error + "\n" + r.output : r.output;
      show(r.started ? parseVersion(t.id, text) : QString());
    });
  }

  ShellContext& ctx_;
  AdminClient* admin_;
  ActionLog* log_ = nullptr;
};

class VsCodePage : public RebuildPage {
 public:
  explicit VsCodePage(ShellContext& ctx) : RebuildPage("Visual Studio Code", "Microsoft's official editor, installed from Microsoft's signed package repository."), ctx_(ctx) {
    (void)ctx_;
    admin_ = new AdminClient(this);
    connect(admin_, &AdminClient::output, this, [this](const QString& l) { if (log_) log_->appendPlainText(l); });
    connect(admin_, &AdminClient::finished, this, [this](bool ok, const QString& msg) {
      if (!ok) {
        if (log_) log_->appendPlainText("Failed: " + msg);
        SettingsDialog::error(this, "Visual Studio Code", msg);
        step_ = 0;
        rebuild();
        return;
      }
      if (step_ == 1) {  // repository ready -> install the package
        step_ = 2;
        if (log_) log_->appendPlainText("Installing the package…");
        admin_->run("pkg-install", "vscode");
        return;
      }
      if (log_) log_->appendPlainText("Done.");
      step_ = 0;
      rebuild();
    });
    rebuild();
  }
  void refresh() override {
    if (!admin_->busy()) rebuild();
  }

 private:
  void rebuild() {
    clearContent();
    log_ = new ActionLog(host_);
    layout_->addWidget(log_);
    const QString code = QStandardPaths::findExecutable("code");
    auto* statusBtn = new QPushButton(code.isEmpty() ? "Install" : "Uninstall", host_);
    SettingsCard* status = addRow("Visual Studio Code", code.isEmpty() ? "Not installed." : "Checking version…", statusBtn);
    if (!code.isEmpty()) {
      shell::runTool(this, code, {"--version"}, 20000, [status](const shell::ToolResult& r) {
        const QString v = r.output.section('\n', 0, 0).trimmed();
        status->setDescription(r.ok && !v.isEmpty() ? "Installed, version " + v : "Installed (its version could not be read: " + (r.error.isEmpty() ? QString("unknown") : r.error) + ")");
      });
    }
    connect(statusBtn, &QPushButton::clicked, this, [this, code] {
      if (admin_->busy()) return;
      if (code.isEmpty()) {
        if (!SettingsDialog::confirm(this, "Install Visual Studio Code",
                                     "This adds Microsoft's package repository (its signing key is checked against a pinned fingerprint) and installs the official “code” package with apt. "
                                     "Visual Studio Code is Microsoft software under Microsoft's own licence; SCREW OS does not include or redistribute it. You will be asked for your password.",
                                     "Install")) return;
        log_->begin("Setting up Microsoft's repository…");
        step_ = 1;
        admin_->run("vscode-setup");
      } else {
        if (!SettingsDialog::confirm(this, "Uninstall Visual Studio Code", "Remove the Visual Studio Code package? Your settings in ~/.config/Code are kept.", "Uninstall", true)) return;
        log_->begin("Removing Visual Studio Code…");
        step_ = 2;
        admin_->run("pkg-remove", "vscode");
      }
    });

    addRow("“code” command", code.isEmpty() ? "Available after installation (provided by the package as /usr/bin/code)." : "Available: " + code + ". Use “code .” in a terminal to open the current folder.", nullptr);

    // Default editor for code files
    const QList<AppEntry> apps = scanApplications(defaultApplicationDirs(), userApplicationsDir());
    const QList<AppEntry> editors = codeEditors(apps);
    MimeDefaults defaults;
    if (editors.isEmpty()) {
      addNote("Default code editor", "No installed editor declares support for code files.");
    } else {
      auto* box = new SettingsDropdown(host_);
      box->setObjectName("codeEditorChoice");
      const QString cur = currentCodeEditor(defaults);
      bool known = false;
      for (const AppEntry& e : editors) { box->addChoice(e.name, e.id); known = known || e.id == cur; }
      if (known) box->setValueSilently(cur);
      addRow("Default code editor", QString("Opens .c .cpp .h .hpp .py .js .ts .html .css .json .xml .md .java .rs .go .sh .yaml .yml .toml files. Currently: %1.")
                                        .arg(known ? "set" : "not chosen by you (system decides)"), box);
      auto* apply = new QPushButton("Use for all code files", host_);
      addRow("Apply choice", "Writes " + defaults.file() + " (other associations stay as they are). TypeScript files get their own file type, because the system otherwise treats .ts as video.", apply);
      connect(apply, &QPushButton::clicked, this, [this, box, apps, defaults]() mutable {
        const QString id = box->value();
        QString err;
        if (!ensureTypeScriptMime(dataHome(), &err)) { SettingsDialog::error(this, "Default code editor", err); return; }
        const int n = setCodeEditorDefault(defaults, id, apps, false, &err);
        if (n < 0) { SettingsDialog::error(this, "Default code editor", err); return; }
        QString name = id;
        for (const AppEntry& a : apps) if (a.id == id) name = a.name;
        addNote("Saved", name + " is now the default for " + QString::number(n) + " code file types. You can choose another editor here at any time.");
      });
    }

    // Open a folder
    auto* open = new QPushButton("Choose folder…", host_);
    open->setEnabled(!code.isEmpty());
    addRow("Open a folder in Visual Studio Code", code.isEmpty() ? "Install Visual Studio Code first." : "Starts a new editor window on the folder you pick.", open);
    connect(open, &QPushButton::clicked, this, [this, code] {
      const QString dir = QFileDialog::getExistingDirectory(this, "Open folder in Visual Studio Code", QDir::homePath());
      if (!dir.isEmpty() && !QProcess::startDetached(code, {dir})) SettingsDialog::error(this, "Visual Studio Code", "Could not start " + code);
    });
  }

  ShellContext& ctx_;
  AdminClient* admin_;
  ActionLog* log_ = nullptr;
  int step_ = 0;
};

}  // namespace

void registerDeveloperPages(Catalog& c) {
  c.add({"developer.tools", "Developer", "Developer tools", "Compilers, build tools, runtimes and their versions", {"gcc", "g++", "clang", "cmake", "ninja", "git", "python", "node", "java", "rust", "go", "gdb", "sdk", "compiler", "toolchain", "install"},
         {{"Toolchain versions", {"installed versions"}}, {"Install a tool", {"apt", "package"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new DevToolsPage(ctx); }});
  c.add({"developer.vscode", "Developer", "Visual Studio Code", "Install, default editor and the code command", {"vscode", "code", "editor", "microsoft", "ide", "default editor", "open folder"},
         {{"Install Visual Studio Code", {"vs code"}}, {"Default code editor", {"file associations"}}, {"code command", {"terminal"}}},
         [](ShellContext& ctx) -> SettingsPage* { return new VsCodePage(ctx); }});
}

}  // namespace screw::settings
