#include <QCheckBox>
#include <QDateTime>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QStackedLayout>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include "pages.h"
#include "screw/appfs/screw_appfs.h"
#include "screw/packaging/manifest.h"

namespace screw::store_ui {

static QTableWidget* makeTable(const QStringList& headers) {
  auto* t = new QTableWidget(0, static_cast<int>(headers.size()));
  t->setHorizontalHeaderLabels(headers);
  t->setSelectionBehavior(QAbstractItemView::SelectRows);
  t->setSelectionMode(QAbstractItemView::SingleSelection);
  t->setEditTriggers(QAbstractItemView::NoEditTriggers);
  t->verticalHeader()->hide();
  t->setShowGrid(false);
  t->horizontalHeader()->setStretchLastSection(true);
  t->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
  return t;
}

// ---------------------------------------------------------------------------------------------------- Downloads
DownloadsPage::DownloadsPage(Ctx& c, QWidget* p) : Page(c, p) {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(28, 22, 28, 12);
  outer->addWidget(heading("Downloads", 22));
  auto* bar = new QHBoxLayout;
  pause_ = new QPushButton("Pause");
  resume_ = new QPushButton("Resume");
  cancel_ = new QPushButton("Cancel");
  retry_ = new QPushButton("Retry");
  clear_ = new QPushButton("Clear history");
  for (auto* b : {pause_, resume_, cancel_, retry_}) bar->addWidget(b);
  bar->addStretch(1);
  bar->addWidget(clear_);
  outer->addLayout(bar);
  table_ = makeTable({"Application", "Version", "Status", "Progress", "Size", "Details"});
  table_->setColumnWidth(1, 90);
  table_->setColumnWidth(2, 170);
  table_->setColumnWidth(3, 170);
  table_->setColumnWidth(4, 90);
  outer->addWidget(table_, 1);
  empty_ = emptyState("No downloads", "Applications you install or update from the store show their progress here.", "store");
  outer->addWidget(empty_, 1);
  connect(table_, &QTableWidget::itemSelectionChanged, this, [this] { updateButtons(); });
  connect(pause_, &QPushButton::clicked, this, [this] { ctx.downloads->pause(selectedId()); });
  connect(resume_, &QPushButton::clicked, this, [this] { ctx.downloads->resume(selectedId()); });
  connect(cancel_, &QPushButton::clicked, this, [this] {
    if (confirm(this, "Cancel download", "Cancel this download? The partial file is deleted.", "Cancel download", true)) ctx.downloads->cancel(selectedId());
  });
  connect(retry_, &QPushButton::clicked, this, [this] { ctx.downloads->retry(selectedId()); });
  connect(clear_, &QPushButton::clicked, this, [this] { ctx.downloads->clearFinished(); });
  auto* t = new QTimer(this);
  t->setSingleShot(true);
  t->setInterval(150);
  connect(ctx.downloads.get(), &store::DownloadManager::jobChanged, t, qOverload<>(&QTimer::start));
  connect(t, &QTimer::timeout, this, [this] { refresh(); });
  updateButtons();
}

int DownloadsPage::selectedId() const {
  const auto rows = table_->selectionModel()->selectedRows();
  return rows.isEmpty() ? 0 : table_->item(rows.first().row(), 0)->data(Qt::UserRole).toInt();
}

void DownloadsPage::updateButtons() {
  const store::Job* j = ctx.downloads->job(selectedId());
  using S = store::JobState;
  pause_->setEnabled(j && j->state == S::Downloading);
  resume_->setEnabled(j && j->state == S::Paused);
  cancel_->setEnabled(j && (j->state == S::Downloading || j->state == S::Paused || j->state == S::Queued || j->state == S::WaitingForDependencies));
  retry_->setEnabled(j && (j->state == S::Failed || j->state == S::Canceled));
  clear_->setEnabled(!ctx.downloads->jobs().isEmpty());
}

void DownloadsPage::refresh() {
  const int keep = selectedId();
  const auto& jobs = ctx.downloads->jobs();
  table_->setVisible(!jobs.isEmpty());
  empty_->setVisible(jobs.isEmpty());
  table_->setRowCount(static_cast<int>(jobs.size()));
  int row = 0;
  for (int i = static_cast<int>(jobs.size()) - 1; i >= 0; --i, ++row) {  // newest first
    const store::Job& j = jobs[i];
    auto set = [&](int col, const QString& text) {
      auto* it = table_->item(row, col);
      if (!it) {
        it = new QTableWidgetItem;
        table_->setItem(row, col, it);
      }
      it->setText(text);
      return it;
    };
    set(0, j.name)->setData(Qt::UserRole, j.id);
    set(1, j.version);
    set(2, QString(store::toString(j.state)) + (j.isUpdate ? " (update)" : ""));
    auto* pb = qobject_cast<QProgressBar*>(table_->cellWidget(row, 3));
    if (!pb) {
      pb = new QProgressBar;
      pb->setTextVisible(false);
      table_->setCellWidget(row, 3, pb);
    }
    pb->setRange(0, 1000);
    pb->setValue(j.total > 0 ? static_cast<int>(std::min<qint64>(1000, j.received * 1000 / j.total)) : (j.state == store::JobState::Done ? 1000 : 0));
    set(4, j.total > 0 ? humanSize(j.total) : "-");
    QString d = j.error;
    if (d.isEmpty() && j.state == store::JobState::Downloading && j.total > 0) d = QString("%1 of %2").arg(humanSize(j.received), humanSize(j.total));
    if (d.isEmpty() && j.state == store::JobState::Done) d = "Installed " + QDateTime::fromSecsSinceEpoch(j.finishedAt).toString("yyyy-MM-dd HH:mm");
    if (!j.waitingOn.isEmpty() && j.state == store::JobState::WaitingForDependencies) d = "Installing required: " + j.waitingOn.join(", ");
    set(5, d)->setToolTip(d);
    table_->setRowHeight(row, 36);
    if (j.id == keep) table_->selectRow(row);
  }
  updateButtons();
}

// ---------------------------------------------------------------------------------------------------- Library
LibraryPage::LibraryPage(Ctx& c, QWidget* p) : Page(c, p) {
  auto* outer = new QVBoxLayout(this);
  outer->setContentsMargins(28, 22, 28, 12);
  outer->addWidget(heading("Library", 22));
  status_ = muted({});
  outer->addWidget(status_);
  auto* bar = new QHBoxLayout;
  open_ = new QPushButton("Open");
  update_ = new QPushButton("Update");
  update_->setObjectName("primary");
  uninstall_ = new QPushButton("Uninstall...");
  uninstall_->setObjectName("danger");
  rollback_ = new QPushButton("Roll back...");
  details_ = new QPushButton("Store page");
  auto* check = new QPushButton("Check for updates");
  auto* file = new QPushButton("Install from file...");
  for (auto* b : {open_, update_, uninstall_, rollback_, details_}) bar->addWidget(b);
  bar->addStretch(1);
  bar->addWidget(check);
  bar->addWidget(file);
  outer->addLayout(bar);
  table_ = makeTable({"Application", "Installed", "Update", "Disk use", "Installed on"});
  table_->setColumnWidth(1, 100);
  table_->setColumnWidth(2, 130);
  table_->setColumnWidth(3, 100);
  outer->addWidget(table_, 1);
  empty_ = emptyState("No applications installed", "Applications you install from the store appear here. Apps that are part of SCREW OS are listed in Settings > Apps.", "applications");
  outer->addWidget(empty_, 1);
  connect(table_, &QTableWidget::itemSelectionChanged, this, [this] { updateButtons(); });
  connect(table_, &QTableWidget::cellDoubleClicked, this, [this] {
    const auto r = ctx.fs->launch_app(selectedId().toStdString(), {});
    if (!r.ok()) ctx.toast("Cannot open: " + QString::fromStdString(r.error()), true);
  });
  connect(open_, &QPushButton::clicked, this, [this] {
    const auto r = ctx.fs->launch_app(selectedId().toStdString(), {});
    if (!r.ok()) ctx.toast("Cannot open: " + QString::fromStdString(r.error()), true);
  });
  connect(details_, &QPushButton::clicked, this, [this] { ctx.openApp(selectedId()); });
  connect(update_, &QPushButton::clicked, this, [this] {
    ctx.downloads->enqueue(selectedId(), selectedId(), true);
    ctx.navigate("downloads");
  });
  connect(uninstall_, &QPushButton::clicked, this, [this] {
    const QString id = selectedId();
    QMessageBox box(QMessageBox::Question, "Uninstall", "Uninstall " + id + "?", QMessageBox::NoButton, this);
    auto* del = new QCheckBox("Also delete the app's saved data and settings");
    box.setCheckBox(del);
    QPushButton* ok = box.addButton("Uninstall", QMessageBox::AcceptRole);
    ok->setObjectName("danger");
    box.addButton("Cancel", QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() != ok) return;
    const auto r = ctx.installer->uninstall(id, del->isChecked());
    ctx.toast(r.ok ? "Uninstalled." : r.error, !r.ok);
    if (r.ok && ctx.signedIn()) ctx.client->send("POST", "/api/v1/installations", {{"app_id", id}, {"version", r.version.isEmpty() ? "0.0.0" : r.version}, {"action", "uninstall"}}, {});
    refresh();
  });
  connect(rollback_, &QPushButton::clicked, this, [this] {
    const QString id = selectedId();
    if (!confirm(this, "Roll back", "Go back to the version that was installed before the last update? Your data is kept as it is.", "Roll back")) return;
    const auto r = ctx.installer->rollback(id);
    ctx.toast(r.ok ? "Rolled back to " + r.version : r.error, !r.ok);
    refresh();
  });
  connect(check, &QPushButton::clicked, this, [this] { ctx.checkUpdates(); });
  connect(file, &QPushButton::clicked, this, [this] { installFromFile(); });
  connect(ctx.downloads.get(), &store::DownloadManager::installedOrRemoved, this, [this] { refresh(); });
}

QString LibraryPage::selectedId() const {
  const auto rows = table_->selectionModel()->selectedRows();
  return rows.isEmpty() ? QString() : table_->item(rows.first().row(), 0)->data(Qt::UserRole).toString();
}

void LibraryPage::updateButtons() {
  const QString id = selectedId();
  const bool sel = !id.isEmpty();
  const auto info = sel ? ctx.fs->get_app_info(id.toStdString()) : appfs::Result<appfs::AppInfo>{};
  bool upd = false;
  for (const QJsonValue& u : ctx.updates) upd = upd || u.toObject()["app_id"].toString() == id;
  open_->setEnabled(sel);
  update_->setEnabled(sel && upd && !ctx.downloads->busyWith(id));
  uninstall_->setEnabled(sel && info.ok() && !info.value.system);
  rollback_->setEnabled(sel && ctx.fs->list_backups(id.toStdString()).ok() && !ctx.fs->list_backups(id.toStdString()).value.empty());
  details_->setEnabled(sel && ctx.client->server().isValid());
}

void LibraryPage::refresh() {
  const QString keep = selectedId();
  std::vector<std::string> problems;
  auto list = ctx.fs->list_installed_apps(&problems);
  std::vector<appfs::AppInfo> apps = list.ok() ? list.value : std::vector<appfs::AppInfo>{};
  std::sort(apps.begin(), apps.end(), [](const appfs::AppInfo& a, const appfs::AppInfo& b) { return a.installedAt > b.installedAt; });  // recently installed first
  table_->setVisible(!apps.empty());
  empty_->setVisible(apps.empty());
  table_->setRowCount(static_cast<int>(apps.size()));
  int n = 0;
  for (const auto& a : apps) {
    const QString id = QString::fromStdString(a.manifest.id);
    QString upd = "Up to date";
    for (const QJsonValue& u : ctx.updates)
      if (u.toObject()["app_id"].toString() == id) upd = "Update to " + u.toObject()["latest"].toString();
    const QStringList cols{QString::fromStdString(a.manifest.name) + (a.system ? "  (system)" : ""), QString::fromStdString(a.manifest.version), upd,
                           humanSize(static_cast<qint64>(a.usage.appBytes + a.usage.usedBytes())), QDateTime::fromSecsSinceEpoch(a.installedAt).toString("yyyy-MM-dd")};
    for (int c = 0; c < cols.size(); ++c) {
      auto* it = new QTableWidgetItem(cols[c]);
      if (c == 0) it->setData(Qt::UserRole, id);
      table_->setItem(n, c, it);
    }
    table_->setRowHeight(n, 34);
    if (id == keep) table_->selectRow(n);
    ++n;
  }
  QString s = QString("%1 installed.").arg(apps.size());
  if (!ctx.updates.isEmpty()) s += QString("  %1 update(s) available.").arg(ctx.updates.size());
  if (!problems.empty()) s += QString("  %1 damaged app record(s) were skipped; see Settings > Apps.").arg(problems.size());
  status_->setText(s);
  updateButtons();
}

void LibraryPage::installFromFile() {
  const QString path = QFileDialog::getOpenFileName(this, "Install from file", QDir::homePath(), "SCREW packages (*.screwapp)");
  if (path.isEmpty()) return;
  packaging::Package pkg;
  const auto st = packaging::readPackageFile(path.toStdString(), pkg);
  if (!st.isOk()) {
    ctx.toast("This is not a valid package: " + QString::fromStdString(st.message()), true);
    return;
  }
  const QString id = QString::fromStdString(pkg.manifest.id);
  const bool isUpdate = ctx.fs->app_exists(id.toStdString());
  // A package downloaded by this store has a signature file next to it: verify offline.
  QFile side(path + ".meta.json");
  if (side.open(QIODevice::ReadOnly)) {
    const store::PackageMeta meta = store::PackageMeta::fromJson(QJsonDocument::fromJson(side.readAll()).object());
    const auto r = isUpdate ? ctx.installer->update(path, meta) : ctx.installer->install(path, meta);
    ctx.toast(r.ok ? QString("Installed %1 %2 (signature verified).").arg(id, r.version) : r.error, !r.ok);
    refresh();
    return;
  }
  QStringList perms;
  for (const auto& p : pkg.manifest.permissions) perms << QString::fromStdString(p);
  const QString text = QString("This package has no store signature, so SCREW PLAY STORE cannot tell who made it.\n\n%1 %2 by %3\nPermissions: %4\n\nOnly install it if you trust where it came from. Continue?")
                           .arg(QString::fromStdString(pkg.manifest.name), QString::fromStdString(pkg.manifest.version), QString::fromStdString(pkg.manifest.author), perms.isEmpty() ? "none" : perms.join(", "));
  if (!confirm(this, "Unsigned package", text, isUpdate ? "Update anyway" : "Install anyway", true)) return;
  const auto r = ctx.installer->installUnsigned(path, isUpdate);
  ctx.toast(r.ok ? QString("Installed %1 %2 (unsigned).").arg(id, r.version) : r.error, !r.ok);
  refresh();
}

}  // namespace screw::store_ui
