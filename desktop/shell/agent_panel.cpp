#include "agent_panel.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

#include "desktop_control.h"

namespace screw::shell {

// ------------------------------------------------------------------------------------------------ ConfirmDialog

ConfirmDialog::ConfirmDialog(const QString& tool, const QString& why, const QVariantMap& args, const QStringList& argv, const QString& affected,
                             bool desktopTool, QWidget* parent)
    : QDialog(parent, Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint) {
  setWindowTitle("SCREW AI needs your permission");
  setModal(false);  // the desktop keeps running; the AI waits for the answer
  auto* v = new QVBoxLayout(this);
  auto* head = new QLabel(QString("<b>SCREW AI wants to run:</b> %1").arg(tool.toHtmlEscaped()), this);
  v->addWidget(head);
  auto* whyLabel = new QLabel("Why you are being asked: " + why, this);
  whyLabel->setWordWrap(true);
  v->addWidget(whyLabel);
  if (!affected.isEmpty()) {
    auto* a = new QLabel("Affects: " + affected, this);
    a->setWordWrap(true);
    v->addWidget(a);
  }
  QString text;
  for (auto it = args.begin(); it != args.end(); ++it) text += it.key() + ": " + it.value().toString().left(400) + "\n";
  if (!argv.isEmpty()) text += "command: " + argv.join(' ').left(600) + "\n";
  details_ = new QPlainTextEdit(text, this);
  details_->setReadOnly(true);
  details_->setMaximumHeight(110);
  v->addWidget(details_);
  if (desktopTool) {
    all_ = new QCheckBox("Allow all desktop actions until this request ends (files and commands still ask)", this);
    v->addWidget(all_);
  }
  auto* row = new QHBoxLayout;
  auto* ok = new QPushButton("Approve", this);
  auto* no = new QPushButton("Deny", this);
  auto* cancel = new QPushButton("Cancel request", this);
  no->setDefault(true);  // the safe choice is the default
  row->addStretch();
  row->addWidget(ok);
  row->addWidget(no);
  row->addWidget(cancel);
  v->addLayout(row);
  connect(ok, &QPushButton::clicked, this, [this] { choose(Answer::Approve); });
  connect(no, &QPushButton::clicked, this, [this] { choose(Answer::Deny); });
  connect(cancel, &QPushButton::clicked, this, [this] { choose(Answer::CancelRequest); });
  setMinimumWidth(420);
}

bool ConfirmDialog::approveAllDesktop() const { return all_ != nullptr && all_->isChecked(); }
QString ConfirmDialog::detailsText() const { return details_->toPlainText(); }

void ConfirmDialog::choose(Answer a) {
  if (answer_ != Answer::Pending) return;
  answer_ = a;
  emit answered(a);
  hide();
  deleteLater();
}

void ConfirmDialog::closeEvent(QCloseEvent* e) {
  choose(Answer::Deny);  // closing the window is a "no"
  e->accept();
}

// ------------------------------------------------------------------------------------------------ AgentPanel

namespace {
QString esc(const QString& s) { return s.toHtmlEscaped().replace('\n', "<br>"); }
}  // namespace

AgentPanel::AgentPanel(DesktopControl* control, QWidget* parent) : QWidget(parent), control_(control) {
  socketPath_ = qEnvironmentVariableIsSet("SCREW_AID_SOCKET") ? qEnvironmentVariable("SCREW_AID_SOCKET") : QString("/run/screw-ai/aid.sock");
  buildUi();
  connect(&conn_, &AidConnection::stateChanged, this, [this](AidConnection::State, const QString& m) {
    appendLine(QString("<i>[service] %1</i>").arg(esc(m)));
    refreshState();
  });
  connect(&conn_, &AidConnection::notice, this, [this](const QString& t) { appendLine(QString("<i>[notice] %1</i>").arg(esc(t))); });
  connect(&conn_, &AidConnection::toolRequested, this, [this](const QString& tool) { appendLine(QString("<font color=\"#555\">[tool] %1 ...</font>").arg(esc(tool))); });
  connect(&conn_, &AidConnection::toolFinished, this, [this](const QString& tool, bool ok, bool denied, const QString& text) {
    const QString what = ok ? "ok" : (denied ? "REFUSED" : "FAILED");
    appendLine(QString("<font color=\"%1\">[%2] %3: %4</font>").arg(ok ? "#060" : "#A00", what, esc(tool), esc(text.left(300))));
  });
  connect(&conn_, &AidConnection::confirmRequested, this, &AgentPanel::onConfirmRequested);
  connect(&conn_, &AidConnection::desktopRequested, this, &AgentPanel::onDesktopRequested);
  connect(&conn_, &AidConnection::done, this, [this](const QString& text, const QString& stop, int steps, int calls) {
    appendLine(QString("<p><b>SCREW AI:</b> %1</p>").arg(esc(text.isEmpty() ? QString("(no answer)") : text)));
    appendLine(QString("<font color=\"#777\">stopped: %1, %2 step(s), %3 tool call(s)</font>").arg(stop).arg(steps).arg(calls));
    setBusy(false);
  });
  connect(&conn_, &AidConnection::failed, this, [this](const QString& m) {
    appendLine(QString("<font color=\"#A00\"><b>Error:</b> %1</font>").arg(esc(m)));
    setBusy(false);
  });
  connect(&conn_, &AidConnection::rpcReply, this, &AgentPanel::onRpc);
  if (control_ != nullptr) {
    connect(control_, &DesktopControl::actionLogged, this, [this](const QString& l) { appendLine(QString("<font color=\"#06C\">[desktop] %1</font>").arg(esc(l))); });
    connect(control_, &DesktopControl::stateChanged, this, [this] { refreshState(); });
  }
  reconnect();
}

AgentPanel::~AgentPanel() {
  if (confirm_) confirm_->deleteLater();
  if (control_ != nullptr && control_->state() != DesktopControl::State::Idle) control_->endRequest();
}

void AgentPanel::buildUi() {
  auto* v = new QVBoxLayout(this);
  v->setContentsMargins(6, 6, 6, 6);
  v->setSpacing(4);
  auto* top = new QHBoxLayout;
  status_ = new QLabel(this);
  status_->setWordWrap(true);
  reconnect_ = new QPushButton("Reconnect", this);
  top->addWidget(status_, 1);
  top->addWidget(reconnect_);
  v->addLayout(top);
  auto* opts = new QHBoxLayout;
  opts->addWidget(new QLabel("Permission mode:", this));
  mode_ = new QComboBox(this);
  mode_->addItems({"read-only", "user", "admin"});
  mode_->setToolTip("You choose this, never the AI. The service limits it to the maximum set by the administrator.");
  opts->addWidget(mode_);
  desktop_ = new QCheckBox("Let the AI operate the desktop (AI cursor)", this);
  opts->addWidget(desktop_);
  pause_ = new QPushButton("Pause", this);
  stopDesktop_ = new QPushButton("Stop", this);
  opts->addStretch();
  opts->addWidget(pause_);
  opts->addWidget(stopDesktop_);
  v->addLayout(opts);
  log_ = new QTextBrowser(this);
  log_->setOpenLinks(false);
  v->addWidget(log_, 1);
  input_ = new QPlainTextEdit(this);
  input_->setPlaceholderText("Describe a task. The AI asks before anything risky. Enter sends, Shift+Enter adds a line.");
  input_->setFixedHeight(48);
  input_->installEventFilter(this);
  v->addWidget(input_);
  auto* row = new QHBoxLayout;
  new_ = new QPushButton("New session", this);
  clear_ = new QPushButton("Clear conversation", this);
  history_btn_ = new QPushButton("History...", this);
  cancel_ = new QPushButton("Cancel", this);
  send_ = new QPushButton("Send", this);
  row->addWidget(new_);
  row->addWidget(clear_);
  row->addWidget(history_btn_);
  row->addStretch();
  row->addWidget(cancel_);
  row->addWidget(send_);
  v->addLayout(row);

  connect(reconnect_, &QPushButton::clicked, this, [this] { reconnect(); });
  connect(send_, &QPushButton::clicked, this, [this] { submit(input_->toPlainText()); });
  connect(cancel_, &QPushButton::clicked, this, [this] {
    conn_.cancel();
    if (confirm_) confirm_->deny();
    appendLine("<i>[you] cancel requested</i>");
  });
  connect(new_, &QPushButton::clicked, this, [this] { newSession(); });
  connect(clear_, &QPushButton::clicked, this, [this] { clearSession(); });
  connect(history_btn_, &QPushButton::clicked, this, [this] { conn_.rpc("history"); });
  connect(mode_, &QComboBox::activated, this, [this] {
    wantedMode_ = mode_->currentText();
    conn_.rpc("set_mode", "mode", wantedMode_);
  });
  connect(desktop_, &QCheckBox::toggled, this, [this](bool) { reconnect(); });
  connect(pause_, &QPushButton::clicked, this, [this] {
    if (control_ == nullptr) return;
    if (control_->state() == DesktopControl::State::Paused) control_->resume();
    else control_->pause();
  });
  connect(stopDesktop_, &QPushButton::clicked, this, [this] {
    if (control_ != nullptr) control_->stop();
    conn_.cancel();  // stopping the AI's desktop control ends the whole request
  });
  desktop_->setEnabled(control_ != nullptr);
  pause_->setEnabled(false);
  stopDesktop_->setEnabled(false);
}

bool AgentPanel::eventFilter(QObject* o, QEvent* e) {
  if (o == input_ && e->type() == QEvent::KeyPress) {
    auto* k = static_cast<QKeyEvent*>(e);
    if ((k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter) && !(k->modifiers() & Qt::ShiftModifier)) {
      submit(input_->toPlainText());
      return true;
    }
  }
  return QWidget::eventFilter(o, e);
}

void AgentPanel::setWantedMode(const QString& m) {
  wantedMode_ = m;
  if (conn_.state() == AidConnection::State::Connected) conn_.rpc("set_mode", "mode", m);
}

void AgentPanel::setDesktopEnabled(bool on) { desktop_->setChecked(on); }

void AgentPanel::reconnect() {
  if (conn_.busy()) return;
  conn_.connectToService(socketPath_, wantedMode_, desktop_ != nullptr && desktop_->isChecked() && control_ != nullptr);
  refreshState();
}

void AgentPanel::appendLine(const QString& html) {
  log_->append(html);
  // Keep memory bounded on small machines.
  if (log_->document()->blockCount() > 2000) {
    QTextCursor c(log_->document());
    c.movePosition(QTextCursor::Start);
    c.movePosition(QTextCursor::Down, QTextCursor::KeepAnchor, 500);
    c.removeSelectedText();
  }
}

void AgentPanel::setBusy(bool busy) {
  if (!busy && control_ != nullptr) control_->endRequest();
  approveAllDesktop_ = approveAllDesktop_ && busy;
  refreshState();
}

void AgentPanel::refreshState() {
  const bool connected = conn_.state() == AidConnection::State::Connected;
  const bool connecting = conn_.state() == AidConnection::State::Connecting;
  const bool busy = conn_.busy();
  QString s = connected ? "Connected to the SCREW AI service" : (connecting ? "Connecting to the SCREW AI service..." : "Not connected to the SCREW AI service (is screw-aid running, and are you in the screw-ai group?)");
  if (connected) s += conn_.model().isEmpty() ? " - no model is loaded there" : " - " + conn_.model();
  if (connected) s += " - mode: " + conn_.mode();
  status_->setText(s);
  reconnect_->setEnabled(!connecting && !busy);
  send_->setEnabled(connected && !busy);
  cancel_->setEnabled(busy);
  input_->setEnabled(connected && !busy);
  mode_->setEnabled(connected && !busy);
  new_->setEnabled(connected && !busy);
  clear_->setEnabled(connected && !busy);
  history_btn_->setEnabled(connected && !busy);
  const auto st = control_ != nullptr ? control_->state() : DesktopControl::State::Idle;
  pause_->setEnabled(st == DesktopControl::State::Running || st == DesktopControl::State::Paused);
  pause_->setText(st == DesktopControl::State::Paused ? "Resume" : "Pause");
  stopDesktop_->setEnabled(st == DesktopControl::State::Running || st == DesktopControl::State::Paused);
  const int idx = mode_->findText(conn_.mode());
  if (connected && idx >= 0) mode_->setCurrentIndex(idx);
}

void AgentPanel::submit(const QString& raw) {
  const QString text = raw.trimmed();
  if (text.isEmpty() || conn_.state() != AidConnection::State::Connected || conn_.busy()) return;
  input_->clear();
  appendLine(QString("<p><b>You:</b> %1</p>").arg(esc(text)));
  approveAllDesktop_ = false;
  conn_.sendPrompt(text);
  refreshState();
}

QString AgentPanel::logText() const { return log_->toPlainText(); }
QString AgentPanel::statusText() const { return status_->text(); }

void AgentPanel::onConfirmRequested(qint64 id, const QString& tool, const QString& why, const QVariantMap& args, const QStringList& argv) {
  const bool desktopTool = tool.startsWith("desktop_");
  if (desktopTool && approveAllDesktop_) {
    conn_.answerConfirm(id, true);
    appendLine(QString("<font color=\"#06C\">[approved automatically: %1, as you allowed desktop actions for this request]</font>").arg(esc(tool)));
    return;
  }
  QString affected;
  if (args.contains("path")) affected = args.value("path").toString();
  if (args.contains("window")) {
    bool ok = false;
    const quint32 w = args.value("window").toString().toUInt(&ok);
    affected = ok && control_ != nullptr ? control_->describeWindow(w) : args.value("window").toString();
    if (affected.isEmpty()) affected = "window " + args.value("window").toString();
  }
  if (args.contains("app")) affected = "opens application " + args.value("app").toString();
  if (!argv.isEmpty()) affected = "runs a program as your user account";
  if (confirm_) confirm_->deny();
  auto* d = new ConfirmDialog(tool, why, args, argv, affected, desktopTool, window());
  confirm_ = d;
  appendLine(QString("<font color=\"#C60\">[permission needed] %1: %2</font>").arg(esc(tool), esc(why)));
  connect(d, &ConfirmDialog::answered, this, [this, id, tool, d](ConfirmDialog::Answer a) {
    if (a == ConfirmDialog::Answer::Approve && d->approveAllDesktop()) approveAllDesktop_ = true;
    // Cancel ends the wait on the service side directly; a plain "no" lets the AI carry on without that action.
    if (a == ConfirmDialog::Answer::CancelRequest) conn_.cancel();
    else conn_.answerConfirm(id, a == ConfirmDialog::Answer::Approve);
    appendLine(QString("<font color=\"#777\">[you] %1 %2</font>").arg(a == ConfirmDialog::Answer::Approve ? "approved" : (a == ConfirmDialog::Answer::CancelRequest ? "cancelled the request at" : "denied"), esc(tool)));
  });
  d->show();
  d->raise();
}

void AgentPanel::onDesktopRequested(qint64 id, const QString& tool, const QVariantMap& args) {
  if (control_ == nullptr) {
    conn_.answerDesktop(id, false, "this desktop has no AI control");
    return;
  }
  if (control_->state() == DesktopControl::State::Idle) control_->beginRequest();  // shows the cursor and the control bar
  QMap<QString, QString> a;
  for (auto it = args.begin(); it != args.end(); ++it) a.insert(it.key(), it.value().toString());
  const DesktopControl::Outcome r = control_->perform(tool, a);
  conn_.answerDesktop(id, r.ok, r.text);
  refreshState();
}

void AgentPanel::newSession() {
  if (conn_.busy()) return;
  conn_.rpc("new_session");
  log_->clear();
  appendLine("<i>New session started. The previous conversation stays in History (read-only).</i>");
}

void AgentPanel::clearSession() {
  if (conn_.busy()) return;
  conn_.rpc("clear");
  log_->clear();
  appendLine("<i>Conversation cleared and deleted from the service.</i>");
}

void AgentPanel::onRpc(const QString& op, const QString& json) {
  const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
  const QString type = o.value("type").toString();
  if (type == "error") {
    appendLine(QString("<font color=\"#A00\">[service] %1</font>").arg(esc(o.value("message").toString())));
    return;
  }
  if (op == "set_mode" || (type == "mode")) {
    conn_.mode();  // state shown from the reply below
    const QString m = o.value("mode").toString();
    if (o.value("clamped").toBool()) appendLine(QString("<i>[service] the maximum allowed mode here is %1</i>").arg(esc(m)));
    const int idx = mode_->findText(m);
    if (idx >= 0) mode_->setCurrentIndex(idx);
    wantedMode_ = m;
    status_->setText(status_->text().section(" - mode:", 0, 0) + " - mode: " + m);
  } else if (op == "history") {
    showHistory();
    // Fill the (just created) dialog's list.
    if (history_) {
      auto* list = history_->findChild<QListWidget*>();
      for (const QJsonValue& v : o.value("sessions").toArray()) {
        const QJsonObject s = v.toObject();
        auto* it = new QListWidgetItem(QString("%1  (%2 messages)  %3").arg(s.value("title").toString()).arg(s.value("messages").toInt())
                                           .arg(QDateTime::fromSecsSinceEpoch(static_cast<qint64>(s.value("updated").toDouble())).toString("yyyy-MM-dd HH:mm")),
                                       list);
        it->setData(Qt::UserRole, s.value("id").toString());
        if (s.value("id").toString() == o.value("current").toString()) it->setText(it->text() + "  [open now]");
      }
    }
  } else if (op == "view_session") {
    auto* d = new QDialog(this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle("Conversation (read-only): " + o.value("title").toString());
    auto* v = new QVBoxLayout(d);
    auto* t = new QPlainTextEdit(d);
    t->setReadOnly(true);
    QString text;
    for (const QJsonValue& m : o.value("messages").toArray()) {
      const QJsonObject mo = m.toObject();
      text += (mo.value("role").toString() == "user" ? "You: " : "SCREW AI: ") + mo.value("content").toString() + "\n\n";
    }
    t->setPlainText(text);
    v->addWidget(t);
    d->resize(520, 380);
    d->show();
  } else if (op == "delete_session") {
    conn_.rpc("history");
  }
}

void AgentPanel::showHistory() {
  if (history_) {
    history_->findChild<QListWidget*>()->clear();
    return;
  }
  auto* d = new QDialog(this);
  d->setAttribute(Qt::WA_DeleteOnClose);
  d->setWindowTitle("Conversation history");
  history_ = d;
  auto* v = new QVBoxLayout(d);
  v->addWidget(new QLabel("Past conversations are kept by the service for your account only. You can read or delete them; continuing an old conversation is not supported yet.", d));
  auto* list = new QListWidget(d);
  v->addWidget(list);
  auto* row = new QHBoxLayout;
  auto* view = new QPushButton("View", d);
  auto* del = new QPushButton("Delete", d);
  auto* close = new QPushButton("Close", d);
  row->addStretch();
  row->addWidget(view);
  row->addWidget(del);
  row->addWidget(close);
  v->addLayout(row);
  connect(view, &QPushButton::clicked, this, [this, list] {
    if (auto* it = list->currentItem()) conn_.rpc("view_session", "id", it->data(Qt::UserRole).toString());
  });
  connect(del, &QPushButton::clicked, this, [this, list] {
    if (auto* it = list->currentItem()) conn_.rpc("delete_session", "id", it->data(Qt::UserRole).toString());
  });
  connect(close, &QPushButton::clicked, d, &QDialog::close);
  d->resize(480, 320);
  d->show();
}

}  // namespace screw::shell
