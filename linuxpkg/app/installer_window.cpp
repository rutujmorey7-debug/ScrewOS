#include "installer_window.h"

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

#include "settings/dev_tools.h"

namespace screw::linuxpkg {

InstallerWindow::InstallerWindow(const QString& file, bool launcherMode, QWidget* parent)
    : QWidget(parent), launcherMode_(launcherMode) {
  setWindowTitle(launcherMode ? "Linux Application Launcher" : "Linux Package Installer");
  resize(720, 640);
  info_ = inspect(file);
  confirm = [this](const QString& title, const QString& text) {
    QMessageBox box(QMessageBox::Question, title, text, QMessageBox::Yes | QMessageBox::Cancel, this);
    box.setDefaultButton(QMessageBox::Cancel);  // Enter never confirms by accident.
    return box.exec() == QMessageBox::Yes;
  };
  admin_ = new settings::AdminClient(this);
  connect(admin_, &settings::AdminClient::output, this, [this](const QString& l) { log_->appendPlainText(l); });
  connect(admin_, &settings::AdminClient::finished, this, [this](bool ok, const QString& m) { report(ok, ok ? "Done." : m); });
  build();
}

QString InstallerWindow::warningText() const {
  QString t;
  for (const QString& w : info_.warnings) t += "• " + w + "\n";
  return t.trimmed();
}

bool InstallerWindow::ask(const QString& title, const QString& extra) {
  QString text = extra + "\n\nFile: " + info_.path + "\nSHA-256: " + info_.sha256;
  const QString w = warningText();
  if (!w.isEmpty()) text += "\n\n" + w;
  return confirm(title, text);
}

void InstallerWindow::addAction(const QString& text, bool accent, std::function<void()> fn) {
  auto* b = new QPushButton(text, this);
  if (accent) b->setObjectName("accent");
  connect(b, &QPushButton::clicked, this, [fn] { fn(); });
  buttons_->insertWidget(buttons_->count() - 1, b);
  actionButtons_ << b;
}

void InstallerWindow::setBusy(bool busy) {
  bar_->setVisible(busy);
  for (QPushButton* b : actionButtons_) b->setEnabled(!busy);
}

void InstallerWindow::report(bool ok, const QString& message) {
  setBusy(false);
  result_->setText((ok ? "✔ " : "✖ ") + message);
  result_->setStyleSheet(ok ? "color:#3fb950;" : "color:#f85149;");
  result_->show();
  if (!ok) log_->show();
}

void InstallerWindow::runProcess(const QString& program, const QStringList& args, const QString& doneMessage) {
  const QString exe = QStandardPaths::findExecutable(program);
  if (exe.isEmpty()) { report(false, program + " is not installed."); return; }
  log_->show();
  log_->clear();
  setBusy(true);
  result_->hide();
  proc_ = new QProcess(this);
  proc_->setProcessChannelMode(QProcess::MergedChannels);
  connect(proc_, &QProcess::readyRead, this, [this] { log_->appendPlainText(QString::fromUtf8(proc_->readAll()).trimmed()); });
  connect(proc_, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
    if (e == QProcess::FailedToStart) report(false, "Could not start the installer program.");
  });
  connect(proc_, &QProcess::finished, this, [this, doneMessage](int code, QProcess::ExitStatus st) {
    const bool ok = st == QProcess::NormalExit && code == 0;
    report(ok, ok ? doneMessage : "The installer program failed (exit code " + QString::number(code) + "). See the log.");
    proc_->deleteLater();
    proc_ = nullptr;
  });
  proc_->start(exe, args);
}

void InstallerWindow::build() {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(24, 20, 24, 16);
  root->setSpacing(10);
  auto* title = new QLabel(this);
  title->setObjectName("pageTitle");
  QFont f = title->font();
  f.setPointSizeF(f.pointSizeF() * 1.5);
  f.setBold(true);
  title->setFont(f);
  root->addWidget(title);
  if (!info_.error.isEmpty()) {
    title->setText("Cannot open this file");
    auto* e = new QLabel(info_.error, this);
    e->setWordWrap(true);
    root->addWidget(e);
    root->addStretch();
    auto* close = new QPushButton("Close", this);
    connect(close, &QPushButton::clicked, this, &QWidget::close);
    root->addWidget(close);
    return;
  }
  title->setText((info_.name.isEmpty() ? QFileInfo(info_.path).fileName() : info_.name) + (info_.version.isEmpty() ? QString() : "  " + info_.version));
  title->setWordWrap(true);
  auto* sub = new QLabel(kindName(info_.kind) + (info_.summary.isEmpty() ? QString() : " — " + info_.summary), this);
  sub->setObjectName("muted");
  sub->setWordWrap(true);
  root->addWidget(sub);

  auto* form = new QFormLayout;
  form->setLabelAlignment(Qt::AlignTop | Qt::AlignLeft);
  for (const auto& d : info_.details) {
    auto* v = new QLabel(d.second, this);
    v->setWordWrap(true);
    v->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(d.first + ":", v);
  }
  auto* sha = new QLabel(info_.sha256, this);
  sha->setTextInteractionFlags(Qt::TextSelectableByMouse);
  sha->setWordWrap(true);
  form->addRow("SHA-256:", sha);
  root->addLayout(form);

  if (!info_.blockers.isEmpty()) {
    auto* b = new QLabel("✖ Cannot be handled here:\n" + info_.blockers.join("\n"), this);
    b->setStyleSheet("color:#f85149;");
    b->setWordWrap(true);
    root->addWidget(b);
  }
  if (!info_.warnings.isEmpty()) {
    auto* w = new QLabel("Before you continue:\n" + warningText(), this);
    w->setWordWrap(true);
    w->setStyleSheet("color:#d29922;");
    root->addWidget(w);
  }

  result_ = new QLabel(this);
  result_->setWordWrap(true);
  result_->hide();
  root->addWidget(result_);
  bar_ = new QProgressBar(this);
  bar_->setRange(0, 0);  // indeterminate: apt/flatpak/tar give no reliable percentage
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
  auto* close = new QPushButton("Close", this);
  connect(close, &QPushButton::clicked, this, &QWidget::close);
  buttons_->addWidget(close);
  root->addLayout(buttons_);

  if (!info_.blockers.isEmpty()) return;  // no controls for things that cannot work
  const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
  const QString home = QDir::homePath();
  const QString path = info_.path;
  switch (info_.kind) {
    case Kind::Deb:
      addAction("Install", true, [this, path] {
        if (!ask("Install package?", "Install " + info_.name + " " + info_.version + " for all users? You will be asked for administrator authentication.")) return;
        log_->show(); log_->clear(); setBusy(true); result_->hide();
        if (!admin_->run("deb-install", path)) report(false, "Another administrative action is already running.");
      });
      break;
    case Kind::Snap:
      addAction("Install", true, [this, path] {
        if (!ask("Install snap?", "Install " + info_.name + " (not confined by the Snap Store signature check)?")) return;
        log_->show(); log_->clear(); setBusy(true); result_->hide();
        if (!admin_->run("snap-install", path)) report(false, "Another administrative action is already running.");
      });
      break;
    case Kind::AppImage:
      addAction("Add to launcher", true, [this, path, home, dataHome] {
        if (!ask("Add AppImage to launcher?", "Copy it to " + home + "/Applications and add a launcher entry? It will not be run.")) return;
        const StepResult r = installAppImage(path, home + "/Applications", dataHome);
        report(r.ok, r.message);
      });
      addAction("Run once", false, [this, path] {
        if (!ask("Run this AppImage?", "It will be marked executable and started with your user's full permissions.")) return;
        if (!QFileInfo(path).isExecutable()) { const StepResult m = makeExecutable(path); if (!m.ok) { report(false, m.message); return; } }
        const StepResult r = runExecutable(path);
        report(r.ok, r.ok ? "Started." : r.message);
      });
      break;
    case Kind::Elf:
      addAction("Run", true, [this, path] {
        if (!ask("Run this program?", "It runs with your user's full permissions." + QString(QFileInfo(path).isExecutable() ? "" : " It will first be marked executable."))) return;
        if (!QFileInfo(path).isExecutable()) { const StepResult m = makeExecutable(path); if (!m.ok) { report(false, m.message); return; } }
        const StepResult r = runExecutable(path);
        report(r.ok, r.ok ? "Started." : r.message);
      });
      addAction("Add to launcher", false, [this, path, dataHome] {
        if (!QFileInfo(path).isExecutable()) { report(false, "Make the file executable first (use Run, or chmod u+x)."); return; }
        if (!ask("Add to launcher?", "Add a launcher entry that points at this file where it is now. If you move or delete the file the entry stops working.")) return;
        const StepResult r = addExecutableLauncher(path, QString(), dataHome);
        report(r.ok, r.message);
      });
      break;
    case Kind::SourceTarball:
      addAction("Extract…", true, [this, path, home] {
        const QString def = home + "/Sources";
        QDir().mkpath(def);
        const QString dir = QFileDialog::getExistingDirectory(this, "Extract into a new folder inside…", def);
        if (dir.isEmpty()) return;
        if (!ask("Extract archive?", "Unpack into a new folder inside " + dir + ". Nothing will be built or run.")) return;
        const StepResult r = extractTarball(path, dir);
        report(r.ok, r.message);
        if (r.ok) addAction("Open folder", false, [r] { QDesktopServices::openUrl(QUrl::fromLocalFile(r.path)); });
      });
      break;
    case Kind::FlatpakRef:
    case Kind::FlatpakBundle: {
      const bool bundle = info_.kind == Kind::FlatpakBundle;
      addAction("Install (current user)", true, [this, path, bundle] {
        if (!ask("Install Flatpak?", "Install for your user only" + QString(bundle ? "." : ", downloading from the address shown above."))) return;
        QStringList a{"install", "--user", "-y", "--noninteractive"};
        if (bundle) a << "--bundle";
        a << path;
        runProcess("flatpak", a, "Installed.");
      });
      break;
    }
    case Kind::Unknown: break;
  }
}

}  // namespace screw::linuxpkg
