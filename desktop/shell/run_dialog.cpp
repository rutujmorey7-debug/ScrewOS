#include "run_dialog.h"

#include <QCompleter>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QStandardPaths>
#include <QStringListModel>
#include <QVBoxLayout>

#include "app_registry.h"
#include "shell_context.h"
#include "shell_style.h"
#include "theme_manager.h"

namespace screw::shell {
namespace {
constexpr int kMaxHistory = 12;

QString appForName(const QString& word, const AppRegistry& apps) {
  static const std::pair<const char*, const char*> aliases[] = {
      {"explorer", "org.screwos.explorer"}, {"files", "org.screwos.explorer"}, {"settings", "org.screwos.settings"}, {"control", "org.screwos.settings"},
      {"taskmgr", "org.screwos.taskmanager"}, {"calc", "org.screwos.calculator"}, {"notepad", "org.screwos.notepad"}, {"mspaint", "org.screwos.paint"},
      {"cmd", "org.screwos.terminal"}, {"terminal", "org.screwos.terminal"}, {"powershell", "org.screwos.terminal"}, {"msinfo32", "org.screwos.sysinfo"}};
  const QString w = word.toLower();
  for (const auto& [name, id] : aliases)
    if (w == name && apps.find(id) != nullptr) return id;
  for (const auto& a : apps.all()) {
    if (a.name.toLower() == w) return a.id;
    if (a.id.toLower() == w) return a.id;
    if (a.id.section('.', -1).toLower() == w) return a.id;
  }
  return {};
}
}  // namespace

RunTarget resolveRunCommand(const QString& textIn, const AppRegistry& apps, const QString& homeIn) {
  RunTarget r;
  QString text = textIn.trimmed();
  if (text.isEmpty()) {
    r.error = "Type the name of a program, folder or document.";
    return r;
  }
  const QString home = homeIn.isEmpty() ? QDir::homePath() : homeIn;
  if (text == "~" || text.startsWith("~/")) text = home + text.mid(1);
  if (const QString id = appForName(text, apps); !id.isEmpty()) {
    r.kind = RunTarget::App;
    r.target = id;
    return r;
  }
  if (text.startsWith('/') || text.startsWith("./") || text.startsWith("../")) {
    const QFileInfo fi(text);
    if (fi.isDir()) {
      r.kind = RunTarget::Folder;
      r.target = fi.canonicalFilePath();
    } else if (fi.exists() && fi.isExecutable()) {
      r.kind = RunTarget::Program;
      r.target = fi.absoluteFilePath();
    } else if (fi.exists()) {
      r.kind = RunTarget::File;
      r.target = fi.canonicalFilePath();
    } else {
      r.error = "Cannot find '" + text + "'. Check the name and try again.";
    }
    return r;
  }
  const QStringList parts = QProcess::splitCommand(text);
  if (parts.isEmpty()) {
    r.error = "That command is not valid (check the quotes).";
    return r;
  }
  if (const QString id = appForName(parts.first(), apps); !id.isEmpty() && parts.size() == 1) {
    r.kind = RunTarget::App;
    r.target = id;
    return r;
  }
  const QString exe = QStandardPaths::findExecutable(parts.first());
  if (exe.isEmpty()) {
    r.error = "Cannot find '" + parts.first() + "'. Check the name and try again.";
    return r;
  }
  r.kind = RunTarget::Program;
  r.target = exe;
  r.args = parts.mid(1);
  return r;
}

RunDialog::RunDialog(ShellContext& ctx, QWidget* shell) : Flyout(shell, true), ctx_(ctx) {
  setObjectName("runDialog");
  setFixedWidth(420);
  auto* col = new QVBoxLayout(this);
  col->setContentsMargins(16, 14, 16, 14);
  col->setSpacing(8);
  auto* title = new QLabel("Run", this);
  title->setFont(style::uiFont(11, true));
  auto* hint = new QLabel("Type the name of a program, folder, document or app, and SCREW OS will open it.", this);
  hint->setObjectName("muted");
  hint->setWordWrap(true);
  input_ = new QLineEdit(this);
  input_->setObjectName("runInput");
  input_->setPlaceholderText("settings, explorer, ~/Documents, firefox …");
  message_ = new QLabel(this);
  message_->setWordWrap(true);
  message_->setStyleSheet("color:#F87171;background:transparent;");
  message_->hide();
  auto* row = new QHBoxLayout;
  auto* ok = new QPushButton("OK", this);
  ok->setObjectName("runOk");
  auto* cancel = new QPushButton("Cancel", this);
  auto* browse = new QPushButton("Browse…", this);
  row->addStretch(1);
  row->addWidget(ok);
  row->addWidget(cancel);
  row->addWidget(browse);
  col->addWidget(title);
  col->addWidget(hint);
  col->addWidget(input_);
  col->addWidget(message_);
  col->addLayout(row);
  connect(ok, &QPushButton::clicked, this, [this] { submit(input_->text()); });
  connect(input_, &QLineEdit::returnPressed, this, [this] { submit(input_->text()); });
  connect(input_, &QLineEdit::textEdited, this, [this] { message_->hide(); });
  connect(cancel, &QPushButton::clicked, this, [this] { close(); });
  connect(browse, &QPushButton::clicked, this, [this] {
    const QString f = QFileDialog::getOpenFileName(this, "Browse", QDir::homePath());
    if (!f.isEmpty()) input_->setText(f);
    input_->setFocus();
  });
  auto* completer = new QCompleter(new QStringListModel(history(), this), this);
  completer->setCaseSensitivity(Qt::CaseInsensitive);
  completer->setCompletionMode(QCompleter::InlineCompletion);
  input_->setCompleter(completer);
}

QStringList RunDialog::history() const {
  const QJsonDocument d = QJsonDocument::fromJson(QByteArray::fromStdString(ctx_.themes().config().getString("run.history")));
  QStringList out;
  if (d.isArray())
    for (const QJsonValue v : d.array())
      if (v.isString()) out << v.toString();
  return out;
}

void RunDialog::pushHistory(const QString& text) {
  QStringList h = history();
  h.removeAll(text);
  h.prepend(text);
  while (h.size() > kMaxHistory) h.removeLast();
  QJsonArray a;
  for (const QString& s : h) a.append(s);
  ctx_.themes().setSetting("run.history", QJsonDocument(a).toJson(QJsonDocument::Compact).toStdString());
}

void RunDialog::openBox(const QRect& anchor, bool below) {
  setStyleSheet(style::flyoutStyleSheet());
  message_->hide();
  input_->clear();
  if (auto* m = qobject_cast<QStringListModel*>(input_->completer()->model())) m->setStringList(history());
  openNear(anchor, 0, below);
  input_->setFocus();
}

bool RunDialog::submit(const QString& text) {
  const RunTarget t = resolveRunCommand(text, ctx_.registry());
  if (t.kind == RunTarget::Invalid) {
    message_->setText(t.error);
    message_->show();
    adjustSize();
    return false;
  }
  pushHistory(text.trimmed());
  close();
  switch (t.kind) {
    case RunTarget::App: emit openApp(t.target); break;
    case RunTarget::Folder: emit openPath(t.target, true); break;
    case RunTarget::File: emit openPath(t.target, false); break;
    case RunTarget::Program: emit startProgram(t.target, t.args); break;
    case RunTarget::Invalid: break;
  }
  return true;
}

}  // namespace screw::shell
