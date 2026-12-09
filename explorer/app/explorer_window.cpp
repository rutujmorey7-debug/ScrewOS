#include "explorer_window.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QProcess>
#include <QStandardPaths>
#include <QDir>
#include <QDockWidget>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QListView>
#include <QMenu>
#include <QStackedWidget>
#include <QToolButton>
#include <QTreeView>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStatusBar>
#include <QTabWidget>
#include <QTableView>
#include <QToolBar>
#include <QVBoxLayout>

#include <QSet>

#include <algorithm>
#include <atomic>

#include <QMimeDatabase>
#include <QMimeType>

#include "directory_model.h"
#include "settings/app_entries.h"
#include "screw/appfs/screw_appfs.h"
#include "screw/core/palette.h"
#include "screw/core/permissions.h"
#include "screw/explorer/disk_usage.h"
#include "screw/explorer/file_preview.h"
#include "screw/explorer/file_search.h"
#include "screw/explorer/permission_report.h"

namespace screw::explorer_app {

namespace ex = screw::explorer;

struct Pane {
  QWidget* widget = nullptr;
  QStackedWidget* stack = nullptr;
  QTableView* view = nullptr;
  QListView* list = nullptr;
  DirectoryModel* model = nullptr;
  ex::NavigationHistory history{"/"};
};

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

QString explorerStyleSheet() {
  const auto p = screw::core::darkPalette();
  return QString("QWidget{background:%1;color:%3;} QTableView{background:%2;alternate-background-color:%1;"
                 "gridline-color:%2;selection-background-color:%4;selection-color:%1;border:none;}"
                 "QHeaderView::section{background:%2;color:%5;border:none;padding:4px;}"
                 "QLineEdit,QPlainTextEdit{background:%2;border:1px solid #2a3338;border-radius:6px;padding:4px;}"
                 "QToolBar{background:%2;border:none;spacing:4px;} QTabBar::tab{background:%2;padding:6px 12px;}"
                 "QTabBar::tab:selected{border-bottom:2px solid %4;}")
      .arg(q(p.background), q(p.surface), q(p.text), q(p.accent), q(p.mutedText));
}

}  // namespace

ExplorerWindow::ExplorerWindow(const QString& startPath) {
  setWindowTitle("File Explorer");
  resize(1100, 700);
  setStyleSheet(explorerStyleSheet());

  tabs_ = new QTabWidget;
  tabs_->setTabsClosable(true);
  tabs_->setDocumentMode(true);
  setCentralWidget(tabs_);
  connect(tabs_, &QTabWidget::tabCloseRequested, this, [this](int i) {
    if (tabs_->count() > 1) {
      delete static_cast<Pane*>(tabs_->widget(i)->property("pane").value<void*>());
      tabs_->removeTab(i);
    }
  });
  connect(tabs_, &QTabWidget::currentChanged, this, [this](int) {
    if (pane() != nullptr) {
      pathEdit_->setText(q(pane()->history.current()));
      updatePreview();
    }
  });

  auto* bar = addToolBar("Navigation");
  bar->setMovable(false);
  back_ = bar->addAction("Back", this, [this] { if (pane()->history.back()) reload(); });
  forward_ = bar->addAction("Forward", this, [this] { if (pane()->history.forward()) reload(); });
  up_ = bar->addAction("Up", this, [this] { if (pane()->history.up()) reload(); });
  bar->addAction("Refresh", this, [this] { refresh(); })->setShortcut(Qt::Key_F5);
  bar->addAction("Root (/)", this, [this] { navigate("/"); })->setToolTip("Browse the whole filesystem from /. Writing outside your own files needs permissions you may not have.");
  back_->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Left));
  forward_->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Right));
  up_->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Up));
  // The address bar gets its own row so it is never squeezed by the buttons.
  auto* addressBar = new QToolBar("Address");
  addressBar->setMovable(false);
  addToolBarBreak();
  addToolBar(addressBar);
  addressBar->addWidget(new QLabel(" Address: "));
  pathEdit_ = new QLineEdit;
  pathEdit_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  addressBar->addWidget(pathEdit_);
  connect(pathEdit_, &QLineEdit::returnPressed, this, [this] { navigate(pathEdit_->text()); });
  {
    auto* viewButton = new QToolButton;
    viewButton->setText("View");
    viewButton->setPopupMode(QToolButton::InstantPopup);
    auto* vm = new QMenu(viewButton);
    vm->addAction("Details", this, [this] { setViewMode(ViewMode::Details); });
    vm->addAction("List", this, [this] { setViewMode(ViewMode::List); });
    vm->addAction("Icons", this, [this] { setViewMode(ViewMode::Icons); });
    viewButton->setMenu(vm);
    bar->addWidget(viewButton);
  }
  bar->addAction("New tab", this, [this] { addTab(q(pane()->history.current())); })->setShortcut(QKeySequence::AddTab);
  bar->addAction("New folder", this, [this] { doNewFolder(); });
  bar->addAction("Copy", this, [this] { doCopy(false); })->setShortcut(QKeySequence::Copy);
  bar->addAction("Cut", this, [this] { doCopy(true); })->setShortcut(QKeySequence::Cut);
  bar->addAction("Paste", this, [this] { doPaste(); })->setShortcut(QKeySequence::Paste);
  bar->addAction("Rename", this, [this] { doRename(); })->setShortcut(Qt::Key_F2);
  bar->addAction("Trash", this, [this] { doTrash(); })->setShortcut(Qt::Key_Delete);
  bar->addAction("Delete…", this, [this] { doDelete(); })->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_Delete));
  bar->addAction("Search…", this, [this] { doSearch(); })->setShortcut(QKeySequence::Find);
  bar->addAction("Disk usage", this, [this] { doDiskUsage(); });
  bar->addAction("Program Files", this, [this] {
    const std::string root = screw::appfs::ScrewAppFS::default_root();
    if (root.empty() || !QDir(q(root)).exists()) {
      status_->setText("No SCREW program files folder yet (nothing installed with screw-appfs).");
      return;
    }
    navigate(q(root));
  });
  auto* hidden = bar->addAction("Hidden", this, [this](bool on) { showHidden_ = on; reload(); });
  hidden->setCheckable(true);
  hidden->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_H));

  treeModel_ = new QFileSystemModel(this);
  treeModel_->setFilter(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Drives);
  treeModel_->setRootPath("/");
  tree_ = new QTreeView;
  tree_->setModel(treeModel_);
  for (int c = 1; c < treeModel_->columnCount(); ++c) tree_->hideColumn(c);
  tree_->setHeaderHidden(true);
  tree_->setUniformRowHeights(true);
  tree_->setRootIndex(treeModel_->index("/").parent());  // show "/" itself as the top node
  tree_->expand(treeModel_->index("/"));
  auto* treeDock = new QDockWidget("Folders", this);
  treeDock->setWidget(tree_);
  treeDock->setFeatures(QDockWidget::NoDockWidgetFeatures);
  addDockWidget(Qt::LeftDockWidgetArea, treeDock);
  resizeDocks({treeDock}, {190}, Qt::Horizontal);
  connect(tree_, &QTreeView::clicked, this, [this](const QModelIndex& i) {
    const QString path = treeModel_->filePath(i);
    if (!path.isEmpty() && path != currentPath()) navigate(path);
  });

  preview_ = new QPlainTextEdit;
  preview_->setReadOnly(true);
  auto* dock = new QDockWidget("Preview / Properties", this);
  dock->setWidget(preview_);
  dock->setFeatures(QDockWidget::NoDockWidgetFeatures);
  addDockWidget(Qt::RightDockWidgetArea, dock);
  resizeDocks({dock}, {170}, Qt::Horizontal);
  dock->setMinimumWidth(120);

  status_ = new QLabel;
  statusBar()->addWidget(status_, 1);

  addTab(startPath);
}

Pane* ExplorerWindow::pane() const {
  auto* w = tabs_->currentWidget();
  return w != nullptr ? static_cast<Pane*>(w->property("pane").value<void*>()) : nullptr;
}

QString ExplorerWindow::currentPath() const { return pane() ? q(pane()->history.current()) : QString(); }
int ExplorerWindow::tabCount() const { return tabs_->count(); }
int ExplorerWindow::rowCount() const { return pane() ? pane()->model->rowCount() : 0; }

void ExplorerWindow::addTab(const QString& path) {
  auto* p = new Pane;
  p->history = ex::NavigationHistory(path.toStdString());
  p->model = new DirectoryModel;
  p->view = new QTableView;
  p->view->setModel(p->model);
  p->view->setSelectionBehavior(QAbstractItemView::SelectRows);
  p->view->setAlternatingRowColors(true);
  p->view->setShowGrid(false);
  p->view->setSortingEnabled(true);
  p->view->horizontalHeader()->setSortIndicator(DirectoryModel::NameColumn, Qt::AscendingOrder);
  p->view->verticalHeader()->hide();
  p->view->horizontalHeader()->setStretchLastSection(true);
  p->view->setColumnWidth(DirectoryModel::NameColumn, 320);
  p->view->setColumnWidth(DirectoryModel::SizeColumn, 90);
  p->view->setColumnWidth(DirectoryModel::ModifiedColumn, 150);
  p->view->setColumnWidth(DirectoryModel::PermissionsColumn, 110);
  p->view->setWordWrap(false);
  p->view->setDragEnabled(false);  // drag and drop between panes is not implemented yet
  p->list = new QListView;
  p->list->setModel(p->model);
  p->list->setSelectionModel(p->view->selectionModel());  // one selection for every view mode
  p->list->setSelectionMode(QAbstractItemView::ExtendedSelection);
  p->list->setUniformItemSizes(true);
  p->list->setWordWrap(false);
  p->list->setDragEnabled(false);
  p->view->setSelectionMode(QAbstractItemView::ExtendedSelection);
  p->stack = new QStackedWidget;
  p->stack->addWidget(p->view);
  p->stack->addWidget(p->list);
  p->widget = p->stack;
  p->widget->setProperty("pane", QVariant::fromValue(static_cast<void*>(p)));
  for (QAbstractItemView* v : {static_cast<QAbstractItemView*>(p->view), static_cast<QAbstractItemView*>(p->list)}) {
    v->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(v, &QWidget::customContextMenuRequested, this, [this, v](const QPoint& pos) {
      // Right-clicking an unselected row selects it first, like every file manager.
      const QModelIndex i = v->indexAt(pos);
      if (i.isValid() && !v->selectionModel()->isRowSelected(i.row(), QModelIndex())) {
        v->selectionModel()->select(i, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
      }
      showContextMenu(v->viewport()->mapToGlobal(pos));
    });
  }
  const int idx = tabs_->addTab(p->widget, QFileInfo(path).fileName().isEmpty() ? "/" : QFileInfo(path).fileName());
  tabs_->setCurrentIndex(idx);
  connect(p->view, &QTableView::doubleClicked, this, [this](const QModelIndex& i) { activateRow(i.row()); });
  connect(p->list, &QListView::doubleClicked, this, [this](const QModelIndex& i) {
    if (const auto* e = pane()->model->entryAt(i.row())) {
      if (e->isEnterable()) navigate(q(e->path));
      else openFile(q(e->path));
    }
  });
  connect(p->view->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] { updatePreview(); });
  reload();
  setViewMode(mode_);
}

// Opens a regular file with the user's default application (xdg-open: honours ~/.config/mimeapps.list, which Settings > Default apps writes).
void ExplorerWindow::openFile(const QString& path) {
  const QFileInfo fi(path);
  if (!fi.isFile()) return;
  if (!fi.isReadable()) {
    status_->setText("Cannot open " + fi.fileName() + ": permission denied");
    return;
  }
  // Started directly (not through QDesktopServices) so it behaves the same on every Qt platform plugin.
  const QString opener = QStandardPaths::findExecutable("xdg-open");
  if (!opener.isEmpty() && QProcess::startDetached(opener, {fi.absoluteFilePath()})) status_->setText("Opening " + fi.fileName());
  else status_->setText("Cannot open " + fi.fileName() + ": xdg-open is not available");
}

void ExplorerWindow::activateRow(int row) {
  if (const auto* e = pane()->model->entryAt(row)) {
    if (e->isEnterable()) {
      navigate(q(e->path));
    } else {
      updatePreview();
      openFile(q(e->path));
    }
  }
}

int ExplorerWindow::firstFileRow() const {
  for (int r = 0; r < pane()->model->rowCount(); ++r)
    if (const auto* e = pane()->model->entryAt(r))
      if (!e->isEnterable()) return r;
  return -1;
}

void ExplorerWindow::navigate(const QString& path) {
  const auto status = pane()->history.navigate(path.toStdString());
  if (!status.isOk()) {
    QMessageBox::warning(this, "SCREW Explorer", q(status.message()));
    return;
  }
  reload();
}

void ExplorerWindow::reload() {
  Pane* p = pane();
  const QString dir = q(p->history.current());
  const QString err = p->model->load(dir, showHidden_);
  if (!err.isEmpty()) {
    // Keep the history consistent: failed directory => step back if we just arrived here.
    status_->setText("Cannot open " + dir + ": " + err);
    if (p->history.canGoBack()) p->history.back();
    else QMessageBox::warning(this, "SCREW Explorer", err);
    p->model->load(q(p->history.current()), showHidden_);
  }
  const QString now = q(p->history.current());
  pathEdit_->setText(now);
  tabs_->setTabText(tabs_->currentIndex(), QFileInfo(now).fileName().isEmpty() ? "/" : QFileInfo(now).fileName());
  back_->setEnabled(p->history.canGoBack());
  forward_->setEnabled(p->history.canGoForward());
  up_->setEnabled(p->history.canGoUp());
  QString msg = QString("%1 items").arg(p->model->rowCount());
  if (p->model->listing().virtualFilesystem) msg += " — kernel interface (procfs/sysfs): sizes are not real file sizes";
  if (p->model->listing().truncated) msg += " — list truncated";
  if (!p->model->listing().warnings.empty()) msg += QString(" — %1 warning(s)").arg(p->model->listing().warnings.size());
  if (err.isEmpty()) status_->setText(msg);
  syncTree();
  updatePreview();
}

QStringList ExplorerWindow::selectedPaths() const {
  QStringList out;
  if (!pane()) return out;
  QSet<int> rows;
  for (const auto& idx : pane()->view->selectionModel()->selectedIndexes()) rows.insert(idx.row());
  QList<int> sorted = rows.values();
  std::sort(sorted.begin(), sorted.end());
  for (const int r : sorted) {
    if (const auto* e = pane()->model->entryAt(r)) out << q(e->path);
  }
  return out;
}

void ExplorerWindow::updatePreview() {
  if (!pane()) return;
  const auto sel = selectedPaths();
  if (sel.size() != 1) {
    preview_->setPlainText(sel.isEmpty() ? QString() : QString("%1 items selected").arg(sel.size()));
    return;
  }
  showProperties();
}

void ExplorerWindow::showProperties() {
  const std::string path = selectedPaths().front().toStdString();
  QString text;
  screw::core::FileInfo info;
  if (const auto st = screw::core::inspectPath(path, info); !st.isOk()) {
    preview_->setPlainText(q(st.message()));
    return;
  }
  const auto report = ex::describePermissions(info);
  text += q(path) + "\n\n";
  for (const auto& l : report.lines) text += q(l) + "\n";
  for (const auto& w : report.warnings) text += "\n⚠ " + q(w);
  const auto pv = ex::previewFile(path);
  text += "\n\n── Preview ──\n";
  switch (pv.kind) {
    case ex::PreviewKind::Text:
      text += q(pv.text) + (pv.truncated ? "\n… (truncated)" : "");
      break;
    case ex::PreviewKind::Binary:
      text += q(pv.mimeType) + "\n" + q(pv.hexDump);
      break;
    case ex::PreviewKind::Image:
      text += q(pv.image->format) + " image";
      if (pv.image->width && pv.image->height) text += QString(" %1×%2").arg(*pv.image->width).arg(*pv.image->height);
      text += "\n(pixel preview is not implemented yet)";
      break;
    case ex::PreviewKind::Empty: text += "(empty file)"; break;
    case ex::PreviewKind::Directory: text += "(folder)"; break;
    default: text += q(pv.note); break;
  }
  preview_->setPlainText(text);
}

void ExplorerWindow::useHostStyle() { setStyleSheet(QString()); }
bool ExplorerWindow::hasNavigationTree() const { return tree_ != nullptr; }
ExplorerWindow::ViewMode ExplorerWindow::viewMode() const { return mode_; }
void ExplorerWindow::refresh() { reload(); }

void ExplorerWindow::setViewMode(ViewMode mode) {
  mode_ = mode;
  for (int i = 0; i < tabs_->count(); ++i) {
    auto* p = static_cast<Pane*>(tabs_->widget(i)->property("pane").value<void*>());
    if (p == nullptr) continue;
    if (mode == ViewMode::Details) {
      p->stack->setCurrentWidget(p->view);
    } else {
      p->list->setViewMode(mode == ViewMode::Icons ? QListView::IconMode : QListView::ListMode);
      p->list->setIconSize(mode == ViewMode::Icons ? QSize(32, 32) : QSize(16, 16));
      p->list->setGridSize(mode == ViewMode::Icons ? QSize(96, 70) : QSize());
      p->list->setFlow(mode == ViewMode::Icons ? QListView::LeftToRight : QListView::TopToBottom);
      p->list->setWrapping(true);
      p->list->setResizeMode(QListView::Adjust);
      p->list->setMovement(QListView::Static);
      p->stack->setCurrentWidget(p->list);
    }
  }
}

void ExplorerWindow::syncTree() {
  if (tree_ == nullptr || pane() == nullptr) return;
  const QModelIndex idx = treeModel_->index(q(pane()->history.current()));
  if (!idx.isValid()) return;
  const QSignalBlocker block(tree_);
  tree_->setCurrentIndex(idx);
  tree_->scrollTo(idx);
}

// "Open with" for a single regular file (candidates = installed applications that declare the file's MIME type), plus
// "Open in Visual Studio Code" for files and folders when VS Code is installed. Nothing is shown that cannot work.
void ExplorerWindow::addOpenWithMenus(QMenu& menu, const QStringList& sel) {
  using namespace screw::settings;
  if (sel.size() != 1) return;
  const QFileInfo fi(sel.front());
  const QString codeExe = QStandardPaths::findExecutable("code");
  if (!codeExe.isEmpty() && (fi.isFile() || fi.isDir())) {
    const QString target = fi.absoluteFilePath();
    menu.addAction("Open in Visual Studio Code", this, [this, codeExe, target] {
      if (QProcess::startDetached(codeExe, {target})) status_->setText("Opening in Visual Studio Code");
      else status_->setText("Could not start Visual Studio Code");
    });
  }
  if (!fi.isFile()) return;
  const QMimeType mt = QMimeDatabase().mimeTypeForFile(fi);
  const QString mime = mt.name();
  const QList<AppEntry> all = scanApplications(defaultApplicationDirs(), userApplicationsDir());
  QList<AppEntry> apps;
  for (const AppEntry& a : MimeDefaults::candidates(mime, all))
    if (!a.noDisplay && !a.hidden && !a.terminal && !execArgv(a.exec).isEmpty()) apps << a;
  MimeDefaults defaults;
  const QString current = defaults.defaultFor(mime);
  const QString path = fi.absoluteFilePath();
  QMenu* sub = menu.addMenu("Open with");
  for (const AppEntry& a : apps) {
    QAction* act = sub->addAction(a.name + (a.id == current ? "  (default)" : ""));
    connect(act, &QAction::triggered, this, [this, a, path] {
      QStringList argv = execArgv(a.exec);
      const QString prog = argv.takeFirst();
      const QString exe = QStandardPaths::findExecutable(prog);
      if (!exe.isEmpty() && QProcess::startDetached(exe, argv + QStringList{path})) status_->setText("Opening with " + a.name);
      else status_->setText("Could not start " + a.name);
    });
  }
  if (apps.isEmpty()) sub->addAction("No installed application declares " + mime)->setEnabled(false);
  if (!apps.isEmpty()) {
    sub->addSeparator();
    QMenu* always = sub->addMenu("Always open " + mt.preferredSuffix().prepend(".") + " files with");
    for (const AppEntry& a : apps) {
      connect(always->addAction(a.name), &QAction::triggered, this, [this, a, mime] {
        MimeDefaults d;
        QString err;
        if (d.setDefault(mime, a.id, &err)) status_->setText(a.name + " is now the default for " + mime);
        else QMessageBox::warning(this, "Default application", err);
      });
    }
  }
  menu.addAction("File type: " + (mt.comment().isEmpty() ? mime : mt.comment()) + " (" + mime + ")")->setEnabled(false);
}

void ExplorerWindow::showContextMenu(const QPoint& globalPos) {
  const QStringList sel = selectedPaths();
  QMenu menu(this);
  const bool one = sel.size() == 1;
  const bool any = !sel.isEmpty();
  bool canEnter = false;
  if (one) canEnter = QFileInfo(sel.front()).isDir();
  const bool isFile = one && QFileInfo(sel.front()).isFile();
  menu.addAction("Open", this, [this, sel] {
    if (QFileInfo(sel.front()).isDir()) navigate(sel.front());
    else openFile(sel.front());
  })->setEnabled(one && (canEnter || isFile));
  addOpenWithMenus(menu, sel);
  menu.addAction("Open in new tab", this, [this, sel] { addTab(sel.front()); setViewMode(mode_); })->setEnabled(one && canEnter);
  menu.addSeparator();
  menu.addAction("Cut", this, [this] { doCopy(true); })->setEnabled(any);
  menu.addAction("Copy", this, [this] { doCopy(false); })->setEnabled(any);
  menu.addAction("Paste", this, [this] { doPaste(); })->setEnabled(!clipboard_.isEmpty());
  menu.addSeparator();
  menu.addAction("Rename", this, [this] { doRename(); })->setEnabled(one);
  menu.addAction("Move to Trash", this, [this] { doTrash(); })->setEnabled(any);
  menu.addAction("Delete permanently…", this, [this] { doDelete(); })->setEnabled(any);
  menu.addSeparator();
  menu.addAction("New Folder", this, [this] { doNewFolder(); });
  menu.addAction("Refresh", this, [this] { refresh(); });
  menu.addAction("Search here…", this, [this] { doSearch(); });
  menu.exec(globalPos);
}

bool ExplorerWindow::reportResult(const QString& title, const ex::OperationResult& r) {
  reload();
  if (r.ok()) {
    status_->setText(QString("%1: %2 item(s) done").arg(title).arg(r.itemsDone) +
                     (r.itemsSkipped ? QString(", %1 skipped").arg(r.itemsSkipped) : QString()));
    return true;
  }
  QString msg = r.cancelled ? "Cancelled.\n" : QString();
  for (const auto& e : r.errors) msg += q(e) + "\n";
  QMessageBox::warning(this, title, msg.trimmed());
  return false;
}

void ExplorerWindow::doCopy(bool cut) {
  clipboard_ = selectedPaths();
  clipboardIsCut_ = cut;
  status_->setText(QString("%1 item(s) %2").arg(clipboard_.size()).arg(cut ? "cut" : "copied"));
}

void ExplorerWindow::doPaste() {
  if (clipboard_.isEmpty()) return;
  std::vector<std::string> src;
  for (const auto& s : clipboard_) src.push_back(s.toStdString());
  const std::string dest = pane()->history.current();
  ex::OperationOptions opts;
  // Ask only if something would clash; the library refuses (Fail) before touching anything.
  auto result = clipboardIsCut_ ? ex::moveItems(src, dest, opts) : ex::copyItems(src, dest, opts);
  if (!result.ok() && !result.errors.empty() && result.errors[0].find("already exists") != std::string::npos) {
    QMessageBox box(this);
    box.setWindowTitle("Name conflict");
    box.setText(q(result.errors[0]));
    QAbstractButton* keep = box.addButton("Keep both", QMessageBox::AcceptRole);
    QAbstractButton* over = box.addButton("Replace", QMessageBox::DestructiveRole);
    QAbstractButton* skip = box.addButton("Skip", QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() == keep) opts.conflict = ex::ConflictPolicy::KeepBoth;
    else if (box.clickedButton() == over) opts.conflict = ex::ConflictPolicy::Overwrite;
    else if (box.clickedButton() == skip) opts.conflict = ex::ConflictPolicy::Skip;
    else return;
    result = clipboardIsCut_ ? ex::moveItems(src, dest, opts) : ex::copyItems(src, dest, opts);
  }
  if (reportResult(clipboardIsCut_ ? "Move" : "Copy", result) && clipboardIsCut_) clipboard_.clear();
}

void ExplorerWindow::doNewFolder() {
  bool ok = false;
  const QString name = QInputDialog::getText(this, "New folder", "Name:", QLineEdit::Normal, "New folder", &ok);
  if (ok) reportResult("New folder", ex::makeDirectory(pane()->history.current(), name.toStdString()));
}

void ExplorerWindow::doRename() {
  const auto sel = selectedPaths();
  if (sel.size() != 1) return;
  bool ok = false;
  const QString name = QInputDialog::getText(this, "Rename", "New name:", QLineEdit::Normal,
                                             q(ex::baseName(sel[0].toStdString())), &ok);
  if (ok) reportResult("Rename", ex::renameItem(sel[0].toStdString(), name.toStdString()));
}

void ExplorerWindow::doTrash() {
  std::vector<std::string> paths;
  for (const auto& s : selectedPaths()) paths.push_back(s.toStdString());
  if (!paths.empty()) reportResult("Move to trash", ex::trashItems(paths));
}

void ExplorerWindow::doDelete() {
  std::vector<std::string> paths;
  QStringList names;
  for (const auto& s : selectedPaths()) {
    paths.push_back(s.toStdString());
    names << s;
  }
  if (paths.empty()) return;
  const auto answer = QMessageBox::warning(
      this, "Delete permanently",
      QString("Permanently delete %1 item(s)? This cannot be undone.\n\n%2").arg(paths.size()).arg(names.join("\n")),
      QMessageBox::Cancel | QMessageBox::Yes, QMessageBox::Cancel);
  if (answer == QMessageBox::Yes) reportResult("Delete", ex::deletePermanently(paths));
}

void ExplorerWindow::doSearch() {
  bool ok = false;
  const QString query = QInputDialog::getText(this, "Search", "File name contains (or glob like *.txt):",
                                              QLineEdit::Normal, "", &ok);
  if (!ok || query.isEmpty()) return;
  ex::SearchOptions opts;
  opts.root = pane()->history.current();
  opts.query = query.toStdString();
  opts.maxResults = 500;
  std::vector<ex::SearchHit> hits;
  ex::SearchSummary summary;
  std::atomic<bool> cancel{false};
  const auto st = ex::searchFiles(opts, cancel, hits, summary);  // runs on the UI thread; see docs for the limitation
  if (!st.isOk()) {
    QMessageBox::warning(this, "Search", q(st.message()));
    return;
  }
  QString text = QString("%1 result(s) in %2 (%3 folders unreadable)%4\n\n")
                     .arg(hits.size()).arg(q(opts.root)).arg(summary.skippedUnreadable)
                     .arg(summary.truncated ? ", list truncated" : "");
  for (const auto& h : hits) text += q(h.path) + "\n";
  preview_->setPlainText(text);
}

void ExplorerWindow::doDiskUsage() {
  ex::UsageOptions opts;
  const auto sel = selectedPaths();
  opts.root = sel.size() == 1 ? sel[0].toStdString() : pane()->history.current();
  ex::UsageReport report;
  std::atomic<bool> cancel{false};
  const auto st = ex::measureUsage(opts, cancel, report);
  if (!st.isOk()) {
    QMessageBox::warning(this, "Disk usage", q(st.message()));
    return;
  }
  QString text = QString("%1\nOn disk:   %2\nApparent:  %3\nFiles %4, folders %5, links %6, hard-link duplicates %7\n"
                         "Unreadable folders: %8, other filesystems skipped: %9\n\nLargest items:\n")
                     .arg(q(report.total.path), q(ex::formatSize(report.total.allocatedBytes)),
                          q(ex::formatSize(report.total.apparentBytes)))
                     .arg(report.fileCount).arg(report.directoryCount).arg(report.symlinkCount)
                     .arg(report.hardLinkDuplicates).arg(report.unreadableDirectories).arg(report.skippedMounts);
  for (const auto& c : report.children) text += q(ex::formatSize(c.allocatedBytes)) + "  " + q(c.path) + "\n";
  preview_->setPlainText(text);
}

}  // namespace screw::explorer_app
