#include <signal.h>
#include <unistd.h>

#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProcess>
#include <QRegularExpression>
#include <QShowEvent>
#include <QStandardPaths>
#include <QVBoxLayout>

#include "classic_apps.h"
#include "shell_context.h"

namespace screw::shell {
namespace {

constexpr int kMaxLines = 5000;

/// Removes terminal escape sequences (colours, cursor moves, window titles) from shell output.
QString stripEscapes(const QString& in) {
  static const QRegularExpression csi("\x1B\\[[0-9;?]*[ -/]*[@-~]");
  static const QRegularExpression osc("\x1B\\][^\x07\x1B]*(\x07|\x1B\\\\)");
  static const QRegularExpression other("\x1B[@-Z\\\\-_]");
  QString out = in;
  out.remove(osc);
  out.remove(csi);
  out.remove(other);
  out.remove('\r');
  // bash warns about job control because a pipe is not a terminal; the warning is expected and harmless.
  static const QRegularExpression jobControl("bash: (cannot set terminal process group \\([0-9]+\\): [^\n]*|no job control in this shell)\n");
  out.remove(jobControl);
  out.remove(QChar(0x07));
  return out;
}

/// Terminal: runs the user's shell and shows its output. It talks to the shell through pipes, not a
/// pseudo-terminal, so line-oriented commands work (ls, cat, grep, git, make...) but full-screen
/// programs (vim, nano, top) do not. The shell runs with this desktop's own privileges.
class Terminal : public QWidget {
 public:
  explicit Terminal(const QString& startDir = QString()) : startDir_(startDir) {
    setWindowTitle("Terminal");
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(8, 8, 8, 8);
    lay->setSpacing(6);
    out_ = new QPlainTextEdit(this);
    out_->setReadOnly(true);
    out_->setMaximumBlockCount(kMaxLines);
    out_->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    out_->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    out_->setStyleSheet("QPlainTextEdit{background:#0C0C0C;color:#CCCCCC;border:1px solid #3A3A3A;border-radius:8px;padding:6px;selection-background-color:#CCCCCC;selection-color:#0C0C0C;}");
    lay->addWidget(out_, 1);
    in_ = new QLineEdit(this);
    in_->setFont(out_->font());
    in_->setStyleSheet("QLineEdit{background:#0C0C0C;color:#FFFFFF;border:1px solid #3A3A3A;border-radius:8px;padding:6px 8px;}QLineEdit:focus{border:1px solid #3A3A3A;border-bottom:2px solid #60CDFF;}");
    in_->installEventFilter(this);
    lay->addWidget(in_);
    connect(in_, &QLineEdit::returnPressed, this, [this] { submit(in_->text()); in_->clear(); });
    setFocusProxy(in_);

    append("SCREW Terminal - basic shell (pipes, no pseudo-terminal).\nLine-oriented commands work; full-screen programs (vim, nano, top) do not.\n");
    if (::geteuid() == 0) append("WARNING: the SCREW desktop is running as root, so this shell is root too.\n");
    startShell();
  }
  // Typing must work as soon as the window opens: put the caret in the input line when shown/activated.
  void showEvent(QShowEvent* e) override { QWidget::showEvent(e); in_->setFocus(Qt::ActiveWindowFocusReason); }
  void changeEvent(QEvent* e) override {
    QWidget::changeEvent(e);
    if (e->type() == QEvent::ActivationChange && isActiveWindow() && !in_->hasFocus()) in_->setFocus(Qt::ActiveWindowFocusReason);
  }

  ~Terminal() override {
    if (proc_ != nullptr) {
      proc_->disconnect();
      proc_->kill();
      proc_->waitForFinished(500);
    }
  }

  void submit(const QString& line) {
    if (line.trimmed() == "clear") {
      out_->clear();
      if (proc_ != nullptr) proc_->write("\n");
      return;
    }
    history_.removeAll(line);
    if (!line.trimmed().isEmpty()) history_.prepend(line);
    histPos_ = -1;
    append(line + "\n");  // a pipe has no terminal echo: show what was typed
    if (proc_ == nullptr || proc_->state() != QProcess::Running) {
      append("[no shell running - starting a new session]\n");
      startShell();
    }
    proc_->write((line + "\n").toLocal8Bit());
  }
  QString text() const { return out_->toPlainText(); }
  bool running() const { return proc_ != nullptr && proc_->state() == QProcess::Running; }

 protected:
  bool eventFilter(QObject* obj, QEvent* ev) override {
    if (obj == in_ && ev->type() == QEvent::KeyPress) {
      auto* k = static_cast<QKeyEvent*>(ev);
      if (k->key() == Qt::Key_C && (k->modifiers() & Qt::ControlModifier) && !in_->hasSelectedText()) {
        interrupt();
        return true;
      }
      if (k->key() == Qt::Key_L && (k->modifiers() & Qt::ControlModifier)) {
        out_->clear();
        return true;
      }
      if (k->key() == Qt::Key_Up && !history_.isEmpty()) {
        histPos_ = std::min(histPos_ + 1, static_cast<int>(history_.size()) - 1);
        in_->setText(history_[histPos_]);
        return true;
      }
      if (k->key() == Qt::Key_Down) {
        histPos_ = std::max(histPos_ - 1, -1);
        in_->setText(histPos_ >= 0 ? history_[histPos_] : QString());
        return true;
      }
    }
    return QWidget::eventFilter(obj, ev);
  }

 private:
  void append(const QString& text) {
    QTextCursor c = out_->textCursor();
    c.movePosition(QTextCursor::End);
    c.insertText(text);
    out_->setTextCursor(c);
    out_->ensureCursorVisible();
  }
  void startShell() {
    delete proc_;
    proc_ = new QProcess(this);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("TERM", "dumb");
    env.insert("PAGER", "cat");
    env.insert("GIT_PAGER", "cat");
    env.insert("PS1", "\\w\\$ ");
    proc_->setProcessEnvironment(env);
    proc_->setProcessChannelMode(QProcess::MergedChannels);
    proc_->setWorkingDirectory(!startDir_.isEmpty() && QFileInfo(startDir_).isDir() ? startDir_ : QDir::homePath());
    connect(proc_, &QProcess::readyRead, this, [this] { append(stripEscapes(QString::fromLocal8Bit(proc_->readAll()))); });
    connect(proc_, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) { append(QString("\n[shell exited with status %1 - press Enter to start a new one]\n").arg(code)); });
    connect(proc_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) { append("\n[cannot start the shell: " + proc_->errorString() + "]\n"); });
    const QString bash = QStandardPaths::findExecutable("bash");
    if (!bash.isEmpty()) proc_->start(bash, {"--norc", "--noprofile", "-i"});
    else proc_->start("/bin/sh", {"-i"});
  }
  /// Ctrl+C: send SIGINT to the programs the shell started (its children), never to the shell itself.
  void interrupt() {
    if (proc_ == nullptr || proc_->state() != QProcess::Running) return;
    const pid_t shell = static_cast<pid_t>(proc_->processId());
    int sent = 0;
    const QDir proc("/proc");
    for (const QString& e : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
      bool ok = false;
      const int pid = e.toInt(&ok);
      if (!ok) continue;
      QFile stat(QString("/proc/%1/stat").arg(pid));
      if (!stat.open(QIODevice::ReadOnly)) continue;
      const QByteArray s = stat.readAll();
      const int rp = s.lastIndexOf(')');
      if (rp < 0) continue;
      const QList<QByteArray> rest = s.mid(rp + 2).split(' ');  // state ppid ...
      if (rest.size() > 1 && rest[1].toInt() == shell && ::kill(pid, SIGINT) == 0) ++sent;
    }
    append(sent > 0 ? "^C\n" : "^C (nothing is running)\n");
  }

  QPlainTextEdit* out_;
  QLineEdit* in_;
  QProcess* proc_ = nullptr;
  QString startDir_;
  QStringList history_;
  int histPos_ = -1;
};

}  // namespace

QWidget* createTerminal(ShellContext& ctx) { return new Terminal(ctx.pendingArgument.startsWith('/') ? ctx.pendingArgument : QString()); }

void terminalSubmitForTest(QWidget* t, const QString& line) { static_cast<Terminal*>(t)->submit(line); }
QString terminalTextForTest(QWidget* t) { return static_cast<Terminal*>(t)->text(); }

}  // namespace screw::shell
