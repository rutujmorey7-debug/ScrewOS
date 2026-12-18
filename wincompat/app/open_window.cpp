#include "open_window.h"

#include <QCloseEvent>
#include <QComboBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

#include "common.h"

namespace screw::wincompat::ui {

OpenWindow::OpenWindow(const QString& file, QWidget* parent) : QWidget(parent) {
  setWindowTitle("Windows Compatibility Manager");
  resize(760, 700);
  rt_ = detectRuntime();
  info_ = inspectWinFile(file, rt_.wine32);
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(24, 20, 24, 16);
  root->setSpacing(10);
  auto* title = new QLabel(QFileInfo(info_.path.isEmpty() ? file : info_.path).fileName(), this);
  QFont f = title->font();
  f.setPointSizeF(f.pointSizeF() * 1.5);
  f.setBold(true);
  title->setFont(f);
  title->setWordWrap(true);
  root->addWidget(title);
  if (!info_.error.isEmpty()) {
    root->addWidget(new QLabel(info_.error, this));
    root->addStretch();
    return;
  }
  root->addWidget(new QLabel(winKindName(info_.kind), this));
  auto* form = new QFormLayout;
  form->addRow("Location:", new QLabel(QFileInfo(info_.path).absolutePath(), this));
  form->addRow("Size:", new QLabel(QString::number(info_.size) + " bytes", this));
  if (info_.hasPe) {
    form->addRow("Architecture:", new QLabel(info_.machine, this));
    if (info_.kind == WinKind::Exe) form->addRow("Type:", new QLabel(info_.subsystem + (info_.dotnet ? ", .NET" : ""), this));
  }
  auto* sha = new QLabel(info_.sha256, this);
  sha->setTextInteractionFlags(Qt::TextSelectableByMouse);
  form->addRow("SHA-256:", sha);
  root->addLayout(form);
  if (!rt_.wineFound() && (info_.canRun || info_.canInstall || info_.canRunScript || info_.canImportReg))
    info_.blockers << "Wine is not installed. Open the Windows Compatibility Center to install it.";
  if (!info_.blockers.isEmpty()) {
    auto* b = new QLabel("✖ Cannot be handled here:\n" + info_.blockers.join("\n"), this);
    b->setWordWrap(true);
    b->setStyleSheet("color:#f85149;");
    root->addWidget(b);
  }
  if (!info_.notes.isEmpty()) {
    auto* n = new QLabel("Before you continue:\n• " + info_.notes.join("\n• "), this);
    n->setWordWrap(true);
    n->setStyleSheet("color:#d29922;");
    root->addWidget(n);
  }
  if (!info_.preview.isEmpty()) {
    root->addWidget(new QLabel("Contents (nothing has been run):", this));
    auto* pv = new QPlainTextEdit(info_.preview, this);
    pv->setReadOnly(true);
    pv->setMaximumHeight(160);
    root->addWidget(pv);
  }
  const bool actionable = info_.blockers.isEmpty() && (info_.canRun || info_.canInstall || info_.canRunScript || info_.canImportReg);
  if (actionable) {
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel("Wine prefix:", this));
    prefixes_ = new QComboBox(this);
    row->addWidget(prefixes_, 1);
    auto* np = new QPushButton("New prefix…", this);
    row->addWidget(np);
    root->addLayout(row);
    connect(np, &QPushButton::clicked, this, [this] { ensurePrefix([this](const QString& n) { refreshPrefixes(n); }); });
    refreshPrefixes();
  }
  result_ = new QLabel(this);
  result_->setWordWrap(true);
  result_->hide();
  root->addWidget(result_);
  bar_ = new QProgressBar(this);
  bar_->setRange(0, 0);
  bar_->setTextVisible(false);
  bar_->hide();
  root->addWidget(bar_);
  log_ = new QPlainTextEdit(this);
  log_->setReadOnly(true);
  log_->setMaximumBlockCount(5000);
  log_->hide();
  root->addWidget(log_, 1);
  root->addStretch(0);
  buttons_ = new QHBoxLayout;
  buttons_->addStretch();
  auto addAct = [this](const QString& text, bool accent, const QString& label, const QStringList& args, const QString& what) {
    auto* b = new QPushButton(text, this);
    if (accent) b->setObjectName("accent");
    connect(b, &QPushButton::clicked, this, [this, label, args, what] { act(label, args, what); });
    buttons_->addWidget(b);
    actions_ << b;
  };
  if (actionable) {
    const QString p = info_.path;
    if (info_.canRun) addAct("Run…", true, "run", {p}, "Run this Windows program");
    if (info_.canInstall) addAct("Install…", true, "install", {"msiexec", "/i", p}, "Install this package");
    if (info_.canRunScript) addAct("Run script…", false, "script", {"cmd", "/c", p}, "Run this script with Wine's cmd.exe");
    if (info_.canImportReg) addAct("Import into registry…", false, "reg-import", {"regedit", "/S", p}, "Import this registry file");
  }
  auto* close = new QPushButton("Close", this);
  connect(close, &QPushButton::clicked, this, &QWidget::close);
  buttons_->addWidget(close);
  root->addLayout(buttons_);
}

void OpenWindow::refreshPrefixes(const QString& select) {
  prefixes_->clear();
  for (const QString& n : store_.names()) {
    PrefixMeta m;
    store_.meta(n, &m);
    prefixes_->addItem(n + "  (" + (m.arch == "win32" ? "32-bit" : "64-bit") + ", " + m.winVersion + ")", n);
  }
  if (!select.isEmpty()) prefixes_->setCurrentIndex(std::max(0, prefixes_->findData(select)));
}

void OpenWindow::report(bool ok, const QString& text) {
  running_ = false;
  bar_->hide();
  for (QPushButton* b : actions_) b->setEnabled(true);
  result_->setText((ok ? "✔ " : "✖ ") + text);
  result_->setStyleSheet(ok ? "color:#3fb950;" : "color:#f85149;");
  result_->show();
}

void OpenWindow::ensurePrefix(std::function<void(const QString&)> then) {
  QString name, arch, ver;
  if (!newPrefixDialog(this, rt_, store_, info_.hasPe && !info_.is64, &name, &arch, &ver)) return;
  log_->show();
  log_->setPlainText("Creating prefix '" + name + "' (this takes a few seconds)…");
  bar_->show();
  for (QPushButton* b : actions_) b->setEnabled(false);
  store_.create(name, arch, ver, [this, name, then](bool ok, QString msg) {
    bar_->hide();
    for (QPushButton* b : actions_) b->setEnabled(true);
    if (!ok) { report(false, msg); return; }
    result_->hide();
    then(name);
  });
}

void OpenWindow::act(const QString& label, const QStringList& wineArgs, const QString& what) {
  if (running_) return;
  if (prefixes_->count() == 0) {
    ensurePrefix([this, label, wineArgs, what](const QString& n) {
      refreshPrefixes(n);  // the combo must list the new prefix before the action is retried
      act(label, wineArgs, what);
    });
    return;
  }
  const QString prefix = prefixes_->currentData().toString();
  QString text = what + " in the prefix \"" + prefix + "\"?\n\nFile: " + info_.path + "\nSHA-256: " + info_.sha256 + "\n\n• " + info_.notes.join("\n• ");
  if (!confirmDialog(this, "Confirm", text)) return;
  running_ = true;
  log_->show();
  log_->clear();
  result_->hide();
  bar_->show();
  for (QPushButton* b : actions_) b->setEnabled(false);
  store_.launch(prefix, wineArgs, info_.path, label, [this](JobResult r) {
    log_->setPlainText(humanTail(r.log));
    if (!r.started) { report(false, "Wine could not be started. " + r.log); return; }
    if (r.ok) report(true, "Finished (exit code 0). Log: " + r.logFile);
    else
      report(false, "The program ended with exit code " + QString::number(r.exitCode) +
                        ". Things to try: another Windows version for this prefix, installing the program's dependencies with winetricks, or reading the log: " + r.logFile);
  });
}

void OpenWindow::closeEvent(QCloseEvent* e) {
  if (running_ && !confirmDialog(this, "Still running", "A Windows program started from here is still running. Closing this window stops it. Close anyway?")) {
    e->ignore();
    return;
  }
  e->accept();
}

}  // namespace screw::wincompat::ui
