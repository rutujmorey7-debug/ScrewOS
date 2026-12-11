#include "center_window.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

#include "common.h"
#include "open_window.h"
#include "settings/dev_tools.h"

namespace screw::wincompat::ui {

namespace {
QPushButton* button(const QString& t, QWidget* p, std::function<void()> fn) {
  auto* b = new QPushButton(t, p);
  QObject::connect(b, &QPushButton::clicked, p, [fn] { fn(); });
  return b;
}
// Curated dependency verbs (winetricks names). Nothing outside this list can be requested from the UI.
const QList<QPair<QString, QString>>& depVerbs() {
  static const QList<QPair<QString, QString>> v = {{"corefonts", "Microsoft core fonts"},       {"vcrun2022", "Visual C++ 2015-2022 runtime"},
                                                     {"vcrun2019", "Visual C++ 2019 runtime"},     {"vcrun2013", "Visual C++ 2013 runtime"},
                                                     {"d3dcompiler_47", "Direct3D shader compiler 47"}, {"dxvk", "DXVK (Direct3D 9/10/11 over Vulkan)"},
                                                     {"vkd3d", "VKD3D-Proton (Direct3D 12 over Vulkan)"}, {"dotnet48", ".NET Framework 4.8"}};
  return v;
}
}  // namespace

CenterWindow::CenterWindow() {
  setWindowTitle("Windows Compatibility Center");
  resize(980, 700);
  admin_ = new settings::AdminClient(this);
  connect(admin_, &settings::AdminClient::output, this, [this](const QString& l) { adminLog_->appendPlainText(l); });
  connect(admin_, &settings::AdminClient::finished, this, [this](bool ok, const QString& m) { done(ok, ok ? "Done." : m); refreshAll(); });
  auto* root = new QVBoxLayout(this);
  tabs_ = new QTabWidget(this);
  tabs_->addTab(buildOverview(), "Overview");
  tabs_->addTab(buildPrefixes(), "Prefixes");
  tabs_->addTab(buildApps(), "Applications");
  tabs_->addTab(buildHistory(), "History and logs");
  root->addWidget(tabs_, 1);
  bar_ = new QProgressBar(this);
  bar_->setRange(0, 0);
  bar_->setTextVisible(false);
  bar_->hide();
  root->addWidget(bar_);
  status_ = new QLabel(this);
  status_->setWordWrap(true);
  root->addWidget(status_);
  adminLog_ = new QPlainTextEdit(this);
  adminLog_->setReadOnly(true);
  adminLog_->setMaximumBlockCount(3000);
  adminLog_->setMaximumHeight(120);
  adminLog_->hide();
  root->addWidget(adminLog_);
  refreshAll();
}

void CenterWindow::busy(bool on, const QString& text) {
  busy_ = on;
  bar_->setVisible(on);
  if (!text.isEmpty()) { status_->setText(text); status_->setStyleSheet(""); }
  tabs_->setEnabled(!on);
}

void CenterWindow::done(bool ok, const QString& msg) {
  busy(false);
  status_->setText((ok ? "✔ " : "✖ ") + msg);
  status_->setStyleSheet(ok ? "color:#3fb950;" : "color:#f85149;");
}

void CenterWindow::refreshAll() {
  rt_ = detectRuntime();
  store_.setWine(rt_.winePath);
  refreshOverview();
  refreshPrefixList();
  refreshApps();
  refreshHistory();
}

QString CenterWindow::current() const { return prefixList_->currentItem() ? prefixList_->currentItem()->data(Qt::UserRole).toString() : QString(); }

void CenterWindow::adminRun(const QString& op, const QString& id, const QString& confirmText) {
  if (!confirmDialog(this, "Administrator action", confirmText + "\n\nYou will be asked for administrator authentication.")) return;
  adminLog_->show();
  adminLog_->clear();
  busy(true, "Working…");
  if (!admin_->run(op, id)) done(false, "Another administrative action is already running.");
}

void CenterWindow::launchIn(const QString& prefix, const QStringList& args, const QString& target, const QString& label, const QString& program) {
  busy(true, "Running " + label + " in " + prefix + "…");
  auto finish = [this](JobResult r) {
    refreshHistory();
    if (!r.started) done(false, "Could not start: " + r.log);
    else if (r.ok) done(true, "Finished (exit code 0).");
    else done(false, "Exit code " + QString::number(r.exitCode) + ". See History and logs.");
  };
  if (program.isEmpty()) {
    store_.launch(prefix, args, target, label, finish);
    return;
  }
  // Tools other than wine (winetricks, wineserver) run in the same sanitized environment.
  auto* job = new WineJob(rt_.winePath, store_.environmentFor(prefix), this);
  job->start(args, QString(), store_.logDir() + "/" + label + "-" + prefix + ".log", finish, program);
}

// ---- Overview -----------------------------------------------------------------------------------------------------------------------
QWidget* CenterWindow::buildOverview() {
  auto* w = new QWidget(this);
  auto* l = new QVBoxLayout(w);
  overview_ = new QLabel(w);
  overview_->setWordWrap(true);
  overview_->setTextFormat(Qt::RichText);
  l->addWidget(overview_);
  overviewButtons_ = new QWidget(w);
  new QHBoxLayout(overviewButtons_);
  l->addWidget(overviewButtons_);
  auto* open = button("Open a Windows file…", w, [this] {
    const QString f = QFileDialog::getOpenFileName(this, "Open a Windows file", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                                   "Windows files (*.exe *.msi *.bat *.cmd *.reg *.ini *.dll *.cab *.msu *.ps1);;All files (*)");
    if (f.isEmpty()) return;
    auto* ow = new OpenWindow(f);
    ow->setAttribute(Qt::WA_DeleteOnClose);
    ow->show();
  });
  l->addWidget(open, 0, Qt::AlignLeft);
  l->addStretch();
  return w;
}

void CenterWindow::refreshOverview() {
  QString t = "<h3>Wine</h3>";
  if (rt_.wineFound()) {
    t += "<p>✔ " + rt_.wineVersion.toHtmlEscaped() + " at " + rt_.winePath.toHtmlEscaped() + "</p>";
    t += rt_.wine32 ? "<p>✔ 32-bit Wine is installed (32-bit Windows programs can run).</p>"
                    : "<p>✖ 32-bit Wine is not installed: 32-bit Windows programs and 32-bit prefixes are unavailable.</p>";
  } else {
    t += "<p>✖ Wine is not installed. It is not part of the base system; install it below.</p>";
  }
  t += QString("<p>%1 winetricks (dependency installer) &nbsp; %2 cabextract</p>").arg(rt_.winetricks ? "✔" : "✖", rt_.cabextract ? "✔" : "✖");
  t += "<h3>Proton</h3>";
  if (rt_.proton.isEmpty()) t += "<p>No Proton installation was found (looked in Steam's compatibilitytools.d and steamapps/common).</p>";
  else {
    t += "<p>Detected:</p><ul>";
    for (const ProtonTool& p : rt_.proton) t += "<li>" + p.name.toHtmlEscaped() + " — " + p.path.toHtmlEscaped() + "</li>";
    t += "</ul>";
  }
  t += "<p><i>Programs are run through Wine. Proton is only detected and listed in this release; it is not used to run anything.</i></p>";
  t += "<p><i>Compatibility is not guaranteed: many Windows programs work, some need tweaks, some do not run.</i></p>";
  t += QString("<p>Prefixes: %1 &nbsp; Recorded runs: %2</p>").arg(store_.names().size()).arg(store_.history(1000).size());
  overview_->setText(t);
  auto* lay = qobject_cast<QHBoxLayout*>(overviewButtons_->layout());
  while (QLayoutItem* it = lay->takeAt(0)) { delete it->widget(); delete it; }
  if (!rt_.wineFound()) lay->addWidget(button("Install Wine…", this, [this] { adminRun("pkg-install", "wine", "Install Wine (64-bit) from the Ubuntu repositories?"); }));
  if (rt_.wineFound() && !rt_.wine32)
    lay->addWidget(button("Enable 32-bit Wine…", this, [this] { adminRun("wine32-setup", QString(), "Enable the i386 architecture and install 32-bit Wine (about 100 MB download)?"); }));
  if (rt_.wineFound() && !rt_.winetricks)
    lay->addWidget(button("Install winetricks…", this, [this] { adminRun("pkg-install", "winetricks", "Install winetricks and cabextract?"); }));
  lay->addStretch();
}

// ---- Prefixes -----------------------------------------------------------------------------------------------------------------------
QWidget* CenterWindow::buildPrefixes() {
  auto* w = new QWidget(this);
  auto* h = new QHBoxLayout(w);
  auto* left = new QVBoxLayout;
  prefixList_ = new QListWidget(w);
  prefixList_->setMaximumWidth(240);
  left->addWidget(prefixList_, 1);
  left->addWidget(button("New prefix…", w, [this] {
    if (!rt_.wineFound()) { done(false, "Install Wine first (Overview tab)."); return; }
    QString n, a, v;
    if (!newPrefixDialog(this, rt_, store_, false, &n, &a, &v)) return;
    busy(true, "Creating prefix '" + n + "' (this takes a few seconds)…");
    store_.create(n, a, v, [this](bool ok, QString m) { done(ok, m); refreshAll(); });
  }));
  left->addWidget(button("Restore backup…", w, [this] {
    const QString f = QFileDialog::getOpenFileName(this, "Restore a prefix backup", QDir::homePath(), "Prefix backups (*.tar.gz *.tgz)");
    if (f.isEmpty()) return;
    busy(true, "Restoring…");
    store_.restore(f, [this](bool ok, QString m) { done(ok, m); refreshAll(); });
  }));
  h->addLayout(left);

  prefixDetail_ = new QWidget(w);
  auto* d = new QVBoxLayout(prefixDetail_);
  prefixInfo_ = new QLabel(prefixDetail_);
  prefixInfo_->setWordWrap(true);
  d->addWidget(prefixInfo_);
  auto applyRow = [&](const QString& label, QWidget* field, std::function<void()> fn) {
    auto* r = new QHBoxLayout;
    r->addWidget(new QLabel(label, prefixDetail_), 0);
    r->addWidget(field, 1);
    r->addWidget(button("Apply", prefixDetail_, fn));
    d->addLayout(r);
  };
  winVer_ = new QComboBox(prefixDetail_);
  for (const char* v : {"win11", "win10", "win81", "win8", "win7", "vista", "winxp", "win2k"}) winVer_->addItem(v);
  applyRow("Windows version:", winVer_, [this] {
    busy(true, "Applying…");
    store_.setWindowsVersion(current(), winVer_->currentText(), [this](bool ok, QString m) { done(ok, ok ? m + " applied." : m); showPrefix(); });
  });
  auto* vrow = new QWidget(prefixDetail_);
  auto* vl = new QHBoxLayout(vrow);
  vl->setContentsMargins(0, 0, 0, 0);
  vdesk_ = new QCheckBox("Virtual desktop", vrow);
  vdeskSize_ = new QLineEdit("1280x720", vrow);
  vdeskSize_->setMaximumWidth(110);
  vl->addWidget(vdesk_);
  vl->addWidget(vdeskSize_);
  vl->addStretch();
  applyRow("Window mode:", vrow, [this] {
    busy(true, "Applying…");
    store_.setVirtualDesktop(current(), vdesk_->isChecked(), vdeskSize_->text(), [this](bool ok, QString m) {
      done(ok, ok ? m + " applied." : m);
      showPrefix();
    });
  });
  dpi_ = new QSpinBox(prefixDetail_);
  dpi_->setRange(96, 480);
  dpi_->setSingleStep(24);
  dpi_->setSuffix(" DPI (96 = 100%)");
  applyRow("Display scaling:", dpi_, [this] {
    busy(true, "Applying…");
    store_.setDpi(current(), dpi_->value(), [this](bool ok, QString m) { done(ok, ok ? m + " applied." : m); showPrefix(); });
  });
  renderer_ = new QComboBox(prefixDetail_);
  for (const char* r : {"gl", "vulkan", "gdi", "no3d"}) renderer_->addItem(r);
  applyRow("Graphics (Direct3D):", renderer_, [this] {
    busy(true, "Applying…");
    store_.setRenderer(current(), renderer_->currentText(), [this](bool ok, QString m) { done(ok, ok ? m + " applied." : m); showPrefix(); });
  });
  audio_ = new QComboBox(prefixDetail_);
  for (const char* a : {"pulse", "alsa", "oss"}) audio_->addItem(a);
  applyRow("Audio driver:", audio_, [this] {
    busy(true, "Applying…");
    store_.setAudioDriver(current(), audio_->currentText(), [this](bool ok, QString m) { done(ok, ok ? m + " applied." : m); showPrefix(); });
  });
  zdrive_ = new QCheckBox("Allow Windows programs to see all Linux files (Z: drive). Turn off to isolate this prefix.", prefixDetail_);
  connect(zdrive_, &QCheckBox::clicked, this, [this](bool on) {
    QString err;
    if (store_.setZDrive(current(), on, &err)) done(true, on ? "Z: drive restored." : "Z: drive removed: programs in this prefix can no longer browse your Linux files (they can still use their own C: drive).");
    else done(false, err);
    showPrefix();
  });
  d->addWidget(zdrive_);
  // Dependencies
  auto* dg = new QGroupBox("Dependencies (winetricks)", prefixDetail_);
  auto* dl = new QHBoxLayout(dg);
  deps_ = new QComboBox(dg);
  for (const auto& v : depVerbs()) deps_->addItem(v.second + "  [" + v.first + "]", v.first);
  depsBtn_ = button("Install…", dg, [this] {
    const QString verb = deps_->currentData().toString();
    if (!confirmDialog(this, "Install dependency", "Download and install \"" + verb + "\" into the prefix \"" + current() + "\" with winetricks?\n\nWinetricks downloads files from the internet (often from Microsoft) and runs their installers inside the prefix.")) return;
    launchIn(current(), {"-q", verb}, verb, "winetricks-" + verb, QStandardPaths::findExecutable("winetricks"));
  });
  dl->addWidget(deps_, 1);
  dl->addWidget(depsBtn_);
  d->addWidget(dg);
  auto* actions = new QHBoxLayout;
  actions->addWidget(button("Back up…", prefixDetail_, [this] {
    const QString f = QFileDialog::getSaveFileName(this, "Save backup", QDir::homePath() + "/" + current() + ".tar.gz", "Prefix backups (*.tar.gz)");
    if (f.isEmpty()) return;
    busy(true, "Backing up (waits for Windows programs to finish)…");
    store_.backup(current(), f, [this](bool ok, QString m) { done(ok, m); });
  }));
  actions->addWidget(button("Open folder", prefixDetail_, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(store_.prefixDir(current()))); }));
  actions->addWidget(button("Wine configuration…", prefixDetail_, [this] { launchIn(current(), {"winecfg"}, "winecfg", "winecfg"); }));
  actions->addStretch();
  auto* del = button("Delete prefix…", prefixDetail_, [this] {
    const QString n = current();
    if (!confirmDialog(this, "Delete prefix", "Permanently delete the prefix \"" + n + "\" and everything installed inside it?\n\nYour Linux files are not touched. This cannot be undone (back it up first if unsure).")) return;
    QString err;
    if (store_.remove(n, &err)) done(true, "Prefix '" + n + "' deleted.");
    else done(false, err);
    refreshAll();
  });
  actions->addWidget(del);
  d->addLayout(actions);
  d->addStretch();
  h->addWidget(prefixDetail_, 1);
  connect(prefixList_, &QListWidget::currentRowChanged, this, [this] { showPrefix(); });
  return w;
}

void CenterWindow::refreshPrefixList() {
  const QString keep = current();
  prefixList_->blockSignals(true);
  prefixList_->clear();
  for (const QString& n : store_.names()) {
    auto* it = new QListWidgetItem(n, prefixList_);
    it->setData(Qt::UserRole, n);
    if (n == keep) prefixList_->setCurrentItem(it);
  }
  if (!prefixList_->currentItem() && prefixList_->count() > 0) prefixList_->setCurrentRow(0);
  prefixList_->blockSignals(false);
  showPrefix();
}

void CenterWindow::showPrefix() {
  const QString n = current();
  PrefixMeta m;
  const bool ok = !n.isEmpty() && store_.meta(n, &m);
  prefixDetail_->setEnabled(ok && rt_.wineFound());
  if (!ok) { prefixInfo_->setText(prefixList_->count() == 0 ? "No prefixes yet. Create one with “New prefix…”, or open a Windows program and one will be offered." : ""); return; }
  prefixInfo_->setText("<b>" + n.toHtmlEscaped() + "</b> — " + (m.arch == "win32" ? "32-bit" : "64-bit") + ", created " + m.created.toHtmlEscaped() + "<br>" + store_.prefixDir(n).toHtmlEscaped());
  winVer_->setCurrentText(m.winVersion);
  const QString desk = m.settings.value("desktop");
  vdesk_->setChecked(!desk.isEmpty());
  if (!desk.isEmpty()) vdeskSize_->setText(desk);
  dpi_->setValue(m.settings.value("dpi", "96").toInt());
  if (m.settings.contains("renderer")) renderer_->setCurrentText(m.settings["renderer"]);
  if (m.settings.contains("audio")) audio_->setCurrentText(m.settings["audio"]);
  zdrive_->blockSignals(true);
  zdrive_->setChecked(store_.zDriveExposed(n));
  zdrive_->blockSignals(false);
  depsBtn_->setEnabled(rt_.winetricks);
  depsBtn_->setToolTip(rt_.winetricks ? QString() : "winetricks is not installed (Overview tab).");
  deps_->setEnabled(rt_.winetricks);
}

// ---- Applications ------------------------------------------------------------------------------------------------------------------
QWidget* CenterWindow::buildApps() {
  auto* w = new QWidget(this);
  auto* l = new QVBoxLayout(w);
  l->addWidget(new QLabel("Windows programs found in your prefixes (folders in Program Files that a fresh prefix does not have).", w));
  apps_ = new QTableWidget(0, 3, w);
  apps_->setHorizontalHeaderLabels({"Application", "Prefix", "Programs"});
  apps_->horizontalHeader()->setStretchLastSection(true);
  apps_->setSelectionBehavior(QAbstractItemView::SelectRows);
  apps_->setSelectionMode(QAbstractItemView::SingleSelection);
  apps_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  l->addWidget(apps_, 1);
  auto* r = new QHBoxLayout;
  r->addWidget(button("Run", w, [this] {
    const int row = apps_->currentRow();
    if (row < 0) { done(false, "Select an application first."); return; }
    const QStringList exes = apps_->item(row, 0)->data(Qt::UserRole).toStringList();
    const QString prefix = apps_->item(row, 1)->text();
    QString exe = exes.value(0);
    if (exes.size() > 1) {
      QStringList names;
      for (const QString& e : exes) names << QFileInfo(e).fileName() + "  —  " + e.section("/drive_c/", 1);
      bool ok = false;
      const QString pick = QInputDialog::getItem(this, "Choose program", "This application has several programs:", names, 0, false, &ok);
      if (!ok) return;
      exe = exes.value(names.indexOf(pick));
    }
    if (exe.isEmpty()) { done(false, "No program found inside this application."); return; }
    launchIn(prefix, {exe}, exe, "run");
  }));
  r->addWidget(button("Uninstall…", w, [this] {
    const int row = apps_->currentRow();
    if (row < 0) { done(false, "Select an application first."); return; }
    const QString prefix = apps_->item(row, 1)->text();
    if (!confirmDialog(this, "Uninstall", "Open Wine's uninstaller for the prefix \"" + prefix + "\"? Choose the application in the list that appears.")) return;
    launchIn(prefix, {"uninstaller"}, "uninstaller", "uninstall");
  }));
  r->addStretch();
  r->addWidget(button("Refresh", w, [this] { refreshApps(); }));
  l->addLayout(r);
  return w;
}

void CenterWindow::refreshApps() {
  apps_->setRowCount(0);
  for (const QString& p : store_.names())
    for (const PrefixStore::App& a : store_.installedApps(p)) {
      const int row = apps_->rowCount();
      apps_->insertRow(row);
      auto* name = new QTableWidgetItem(a.name);
      name->setData(Qt::UserRole, a.exes);
      apps_->setItem(row, 0, name);
      apps_->setItem(row, 1, new QTableWidgetItem(p));
      QStringList n;
      for (const QString& e : a.exes) n << QFileInfo(e).fileName();
      apps_->setItem(row, 2, new QTableWidgetItem(n.join(", ")));
    }
}

// ---- History -------------------------------------------------------------------------------------------------------------------------
QWidget* CenterWindow::buildHistory() {
  auto* w = new QWidget(this);
  auto* l = new QVBoxLayout(w);
  auto* sp = new QSplitter(Qt::Vertical, w);
  history_ = new QTableWidget(0, 5, sp);
  history_->setHorizontalHeaderLabels({"Time (UTC)", "Prefix", "Action", "Program", "Exit"});
  history_->horizontalHeader()->setStretchLastSection(true);
  history_->setSelectionBehavior(QAbstractItemView::SelectRows);
  history_->setSelectionMode(QAbstractItemView::SingleSelection);
  history_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  logView_ = new QPlainTextEdit(sp);
  logView_->setReadOnly(true);
  logView_->setPlaceholderText("Select a run to read its log. A non-zero exit code means the program failed or was closed with an error; the log often says why.");
  sp->addWidget(history_);
  sp->addWidget(logView_);
  l->addWidget(sp, 1);
  auto* r = new QHBoxLayout;
  r->addWidget(button("Open logs folder", w, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(store_.logDir())); }));
  r->addStretch();
  l->addLayout(r);
  connect(history_, &QTableWidget::currentCellChanged, this, [this](int row) {
    if (row < 0) return;
    QFile f(history_->item(row, 0)->data(Qt::UserRole).toString());
    if (!f.open(QIODevice::ReadOnly)) { logView_->setPlainText("The log file is no longer available."); return; }
    f.seek(std::max<qint64>(0, f.size() - 200000));
    logView_->setPlainText(QString::fromUtf8(f.readAll()));
  });
  return w;
}

void CenterWindow::refreshHistory() {
  history_->setRowCount(0);
  for (const auto& e : store_.history(300)) {
    const int row = history_->rowCount();
    history_->insertRow(row);
    auto* t = new QTableWidgetItem(e.time);
    t->setData(Qt::UserRole, e.logFile);
    history_->setItem(row, 0, t);
    history_->setItem(row, 1, new QTableWidgetItem(e.prefix));
    history_->setItem(row, 2, new QTableWidgetItem(e.action));
    history_->setItem(row, 3, new QTableWidgetItem(QFileInfo(e.target).fileName()));
    history_->setItem(row, 4, new QTableWidgetItem(QString::number(e.exitCode)));
  }
}

}  // namespace screw::wincompat::ui
