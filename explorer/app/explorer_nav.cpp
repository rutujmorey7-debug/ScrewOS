// SCREW OS File Explorer: navigation, tabs, loading.
#include <QApplication>
#include <QHeaderView>
#include <QStackedWidget>
#include <QToolButton>
#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QMenu>
#include <QPointer>
#include <QProgressBar>
#include <QProcess>
#include <QScrollBar>
#include <QStandardPaths>
#include <QTabBar>
#include <QThreadPool>
#include <QTimer>
#include <QLineEdit>
#include <QLabel>

#include "explorer_window.h"
#include "screw/explorer/trash_bin.h"
#include "screw/explorer/zip_archive.h"
#include "screw/explorer/directory_listing.h"
#include "view_helpers.h"

namespace screw::explorer_app {

Location ExplorerWindow::location() const { return tabs_.value(cur_).loc; }
int ExplorerWindow::tabCount() const { return static_cast<int>(tabs_.size()); }
int ExplorerWindow::currentTab() const { return cur_; }
int ExplorerWindow::rowCount() const { return model_->itemCount(); }
bool ExplorerWindow::canGoBack() const { return !tabs_[cur_].back.isEmpty(); }
bool ExplorerWindow::canGoForward() const { return !tabs_[cur_].fwd.isEmpty(); }

QString ExplorerWindow::currentFolder() const {
  const Location l = location();
  return l.kind == Location::Path ? l.path : QString();
}

bool ExplorerWindow::canWriteHere() const {
  const QString d = currentFolder();
  return !d.isEmpty() && QFileInfo(d).isWritable();
}

void ExplorerWindow::pushHistory(const Location& next) {
  Tab& t = tabs_[cur_];
  if (t.loc == next) return;
  t.back.append(t.loc);
  if (t.back.size() > 100) t.back.removeFirst();
  t.fwd.clear();
  t.loc = next;
}

void ExplorerWindow::navigate(const Location& loc) {
  Location target = loc;
  if (target.kind == Location::Path) target.path = QDir::cleanPath(target.path);
  if (target == location() && !stateShown_) {
    refresh();
    return;
  }
  saveTabState();
  pushHistory(target);
  searchBox_->blockSignals(true);
  if (target.kind != Location::Search) searchBox_->clear();
  searchBox_->blockSignals(false);
  load(false);
}

void ExplorerWindow::goBack() {
  Tab& t = tabs_[cur_];
  if (t.back.isEmpty()) return;
  saveTabState();
  t.fwd.append(t.loc);
  t.loc = t.back.takeLast();
  load(false);
}

void ExplorerWindow::goForward() {
  Tab& t = tabs_[cur_];
  if (t.fwd.isEmpty()) return;
  saveTabState();
  t.back.append(t.loc);
  t.loc = t.fwd.takeLast();
  load(false);
}

void ExplorerWindow::goUp() {
  const Location l = location();
  Location up;
  switch (l.kind) {
    case Location::Path:
      if (l.path == "/") return;
      up = Location::folder(QFileInfo(l.path).absolutePath());
      pendingSelect_ = l.path;
      break;
    case Location::Zip:
      if (l.inner.isEmpty()) {
        up = Location::folder(QFileInfo(l.path).absolutePath());
        pendingSelect_ = l.path;
      } else {
        QString in = l.inner;
        in.chop(1);
        const int s = in.lastIndexOf('/');
        up = Location::zip(l.path, s < 0 ? QString() : in.left(s + 1));
      }
      break;
    case Location::Search: up = Location::folder(l.path); break;
    case Location::Home: case Location::ThisPC: return;
    default: up = Location::special(Location::Home); break;
  }
  navigate(up);
}

void ExplorerWindow::refresh() { load(true); }

void ExplorerWindow::saveTabState() {
  tabs_[cur_].selection = selectedPaths();
}

void ExplorerWindow::search(const QString& text) {
  const QString q = text.trimmed();
  if (q.isEmpty()) return;
  Location l = location();
  QString root = l.kind == Location::Path ? l.path : (l.kind == Location::Search ? l.path : (l.kind == Location::Zip ? QFileInfo(l.path).absolutePath() : QDir::homePath()));
  if (searchBox_->text() != q) {
    searchBox_->blockSignals(true);
    searchBox_->setText(q);
    searchBox_->blockSignals(false);
  }
  navigate(Location::search(root, q));
}

// ---------------------------------------------------------------- tabs
void ExplorerWindow::updateTabTitle(int i) {
  if (i < 0 || i >= tabs_.size() || i >= tabBar_->count()) return;
  tabBar_->setTabText(i, tabs_[i].loc.title());
  tabBar_->setTabToolTip(i, tabs_[i].loc.kind == Location::Path ? tabs_[i].loc.path : tabs_[i].loc.title());
  icons::Glyph g = icons::Glyph::Folder;
  switch (tabs_[i].loc.kind) {
    case Location::Home: g = icons::Glyph::Home; break;
    case Location::Gallery: g = icons::Glyph::Gallery; break;
    case Location::ThisPC: g = icons::Glyph::Pc; break;
    case Location::Network: g = icons::Glyph::Network; break;
    case Location::Trash: g = icons::Glyph::Trash; break;
    case Location::Recent: g = icons::Glyph::Star; break;
    case Location::Search: g = icons::Glyph::Search; break;
    case Location::Zip: g = icons::Glyph::Compress; break;
    case Location::Path: g = icons::glyphForKey(places::iconKeyFor(tabs_[i].loc.path)); if (tabs_[i].loc.path == "/") g = icons::Glyph::Linux; break;
  }
  tabBar_->setTabIcon(i, QIcon(icons::glyph(g, 16, icons::glyphColor(g, theme_.dark), devicePixelRatioF())));
  auto* cb = qobject_cast<QToolButton*>(tabBar_->tabButton(i, QTabBar::RightSide));
  if (!cb) {
    cb = new QToolButton(tabBar_);
    cb->setObjectName("tabClose");
    cb->setAutoRaise(true);
    cb->setFixedSize(20, 20);
    cb->setToolTip("Close tab (Ctrl+W)");
    tabBar_->setTabButton(i, QTabBar::RightSide, cb);
    connect(cb, &QToolButton::clicked, this, [this, cb] {
      for (int k = 0; k < tabBar_->count(); ++k)
        if (tabBar_->tabButton(k, QTabBar::RightSide) == cb) {
          closeTab(k);
          return;
        }
    });
  }
  cb->setIcon(QIcon(icons::glyph(icons::Glyph::Close, 12, theme_.muted, devicePixelRatioF())));
}

void ExplorerWindow::addTab(const Location& loc, bool activate) {
  saveTabState();
  Tab t;
  t.loc = loc;
  t.mode = mode_;
  t.iconPx = iconPx_;
  tabs_.append(t);
  syncing_ = true;
  const int idx = tabBar_->addTab("");
  syncing_ = false;
  updateTabTitle(idx);
  if (activate) switchTab(idx);
}

void ExplorerWindow::closeTab(int index) {
  if (index < 0 || index >= tabs_.size()) return;
  if (tabs_.size() == 1) {
    window()->close();  // closing the last tab closes the window, as in Windows 11
    return;
  }
  const bool wasCurrent = index == cur_;
  syncing_ = true;
  tabs_.removeAt(index);
  tabBar_->removeTab(index);
  syncing_ = false;
  int next = cur_;
  if (index < cur_) next = cur_ - 1;
  else if (wasCurrent) next = std::min<int>(index, static_cast<int>(tabs_.size()) - 1);
  cur_ = -1;
  switchTab(next);
}

void ExplorerWindow::switchTab(int index) {
  if (index < 0 || index >= tabs_.size()) return;
  if (cur_ >= 0 && cur_ < tabs_.size() && index != cur_) saveTabState();
  cur_ = index;
  syncing_ = true;
  tabBar_->setCurrentIndex(index);
  syncing_ = false;
  const Tab& t = tabs_[index];
  mode_ = t.mode;
  iconPx_ = t.iconPx;
  model_->setSort(t.sortCol, t.sortOrder);
  model_->setGroup(t.groupSet ? t.group : Group::None);
  applyViewMode(false);
  pendingSelect_ = t.selection.value(0);
  load(false);
  fadeIn();
}

// ---------------------------------------------------------------- loading
void ExplorerWindow::load(bool keepSelection) {
  if (loadCancel_) loadCancel_->store(true);
  loadCancel_ = std::make_shared<std::atomic<bool>>(false);
  const int gen = ++loadGen_;
  loading_ = true;
  lastLoadFailed_ = false;
  loadingTimer_->start();
  const Location loc = location();
  const bool hidden = showHidden_;
  QStringList keep;
  if (keepSelection) keep = selectedPaths();
  scrollKeep_ = keep;
  updateTabTitle(cur_);
  address_->setLocation(loc);
  sidebar_->setCurrentLocation(loc);
  setWindowTitle(loc.title() + " - File Explorer");
  emit titleChanged(windowTitle());
  emit locationChanged(loc);
  updateCommands();
  updateStatus();
  auto flag = loadCancel_;
  QPointer<ExplorerWindow> self(this);
  QThreadPool::globalInstance()->start([self, loc, hidden, gen, flag, keepSelection] {
    LoadResult r = loadLocation(loc, hidden, flag.get());
    if (flag->load()) return;
    QMetaObject::invokeMethod(self.data(), [self, gen, r, keepSelection] {
      if (self) self->onLoaded(gen, r, keepSelection);
    }, Qt::QueuedConnection);
  });
}

void ExplorerWindow::onLoaded(int gen, const LoadResult& r, bool keepSelection) {
  if (gen != loadGen_) return;
  loading_ = false;
  loadingTimer_->stop();
  loadBar_->hide();
  lastResult_ = r;
  Tab& t = tabs_[cur_];
  if (!r.error.isEmpty()) {
    lastLoadFailed_ = true;
    // A folder that cannot be opened keeps you where you were: undo the history step and say why.
    const Location failed = t.loc;
    if (!t.back.isEmpty()) {
      t.loc = t.back.takeLast();
      notify("Cannot open " + failed.title() + ": " + r.error, true);
      load(false);
      return;
    }
    model_->setItems({}, {Col::Name}, true);
    showState("Cannot open this location", r.error, true);
    updateStatus();
    updateCommands();
    emit loaded();
    return;
  }
  const bool wasState = stateShown_;
  stateShown_ = false;
  QVector<Col> cols = r.columns;
  const bool sameCols = model_->columns() == cols;
  // Sorting default per location: Trash by date deleted (newest first), Recent / Search by date modified, others keep the tab's choice.
  Col sc = t.sortCol;
  Qt::SortOrder so = t.sortOrder;
  if (!cols.contains(sc)) {
    sc = cols.value(0, Col::Name);
    so = Qt::AscendingOrder;
  }
  if (t.loc.kind == Location::Trash && !t.groupSet && sc == Col::Name && t.sortOrder == Qt::AscendingOrder) {
    sc = Col::Deleted;
    so = Qt::DescendingOrder;
  }
  if (t.loc.kind == Location::Recent && sc == Col::Name && t.sortOrder == Qt::AscendingOrder) {
    sc = Col::Modified;
    so = Qt::DescendingOrder;
  }
  model_->setSort(sc, so);
  model_->setGroup(t.groupSet ? t.group : r.defaultGroup);
  model_->setThumbnails(Prefs::instance().getBool("thumbnails", true));
  const int scrollV = keepSelection && !sameCols ? 0 : (mode_ == ViewMode::Details ? tree_->verticalScrollBar()->value() : list_->verticalScrollBar()->value());
  lastTotalItems_ = static_cast<int>(r.items.size());
  model_->setItems(r.items, cols, r.foldersFirst);
  model_->setDropFolder(currentFolder());
  if (!sameCols || wasState) configureColumns();
  else tree_->header()->setSortIndicator(std::max(0, model_->columnOf(sc)), so);
  syncing_ = true;
  tree_->header()->setSortIndicator(std::max(0, model_->columnOf(sc)), so);
  syncing_ = false;
  if (model_->itemCount() == 0) {
    QString title = r.emptyTitle.isEmpty() ? QString("This folder is empty") : r.emptyTitle;
    QString hint = r.emptyHint;
    if (lastTotalItems_ > 0) {
      title = "Nothing to show here";
      hint = "Only hidden items are here. Turn on \"Hidden items\" in View > Show to see them.";
    }
    showState(title, hint, false);
  } else {
    viewStack_->setCurrentWidget(mode_ == ViewMode::Details ? static_cast<QWidget*>(tree_) : static_cast<QWidget*>(list_));
    if (mode_ == ViewMode::Details) tree_->verticalScrollBar()->setValue(scrollV);
    else list_->verticalScrollBar()->setValue(scrollV);
  }
  applyWatch();
  // selection
  QStringList want = scrollKeep_;
  if (!pendingSelect_.isEmpty()) want = QStringList{pendingSelect_};
  if (!want.isEmpty()) {
    selectPaths(want);
    if (!pendingSelect_.isEmpty()) {
      const int row = model_->rowOfPath(pendingSelect_);
      if (row >= 0) activeView()->scrollTo(model_->index(row, 0), QAbstractItemView::PositionAtCenter);
    }
  }
  if (!pendingEdit_.isEmpty()) {
    const int row = model_->rowOfPath(pendingEdit_);
    pendingEdit_.clear();
    if (row >= 0) {
      selectPaths({model_->item(row).path});
      QAbstractItemView* v = activeView();
      v->setCurrentIndex(model_->index(row, 0));
      v->edit(model_->index(row, 0));
    }
  }
  pendingSelect_.clear();
  if (!r.note.isEmpty() && r.note.startsWith("This is a kernel")) notify(r.note);
  updateCommands();
  updateStatus();
  if (previewVisible() && selectedPaths().isEmpty()) {
    preview_->setEmptyText(r.emptyTitle.isEmpty() ? QString("Select a file to preview it.") : QString("Select a file to preview it."));
    preview_->setPaths({});
  }
  if (!wasState && !keepSelection) fadeIn();
  emit loaded();
}

void ExplorerWindow::applyWatch() {
  const QStringList old = watcher_->directories();
  if (!old.isEmpty()) watcher_->removePaths(old);
  const Location l = location();
  if (l.kind == Location::Path) watcher_->addPath(l.path);
  else if (l.kind == Location::Trash) {
    const QString root = QString::fromStdString(screw::explorer::defaultTrashDirectory());
    watcher_->addPaths({root + "/files", root + "/info"});
  } else if (l.kind == Location::Home) {
    watcher_->addPath(QDir::homePath());
  }
}

bool ExplorerWindow::waitForLoad(int ms) {
  QDeadlineTimer dl(ms);
  while (loading_ && !dl.hasExpired()) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  // Another load may have been chained (a failed navigation steps back): wait for it too.
  while (loading_ && !dl.hasExpired()) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  return !loading_;
}

// ---------------------------------------------------------------- selection helpers
QStringList ExplorerWindow::selectedPaths() const {
  QStringList out;
  QSet<int> seen;
  for (const QModelIndex& i : tree_->selectionModel()->selectedIndexes()) {
    if (seen.contains(i.row()) || model_->isHeader(i.row())) continue;
    seen.insert(i.row());
    const Item& it = model_->item(i.row());
    if (it.kind == ItemKind::Header) continue;
    out << it.path;
  }
  std::sort(out.begin(), out.end(), [this](const QString& a, const QString& b) { return model_->rowOfPath(a) < model_->rowOfPath(b); });
  return out;
}

QVector<Item> ExplorerWindow::selectedItems() const {
  QVector<Item> out;
  QSet<int> seen;
  QList<int> rows;
  for (const QModelIndex& i : tree_->selectionModel()->selectedIndexes()) {
    if (seen.contains(i.row()) || model_->isHeader(i.row())) continue;
    seen.insert(i.row());
    rows << i.row();
  }
  std::sort(rows.begin(), rows.end());
  for (int r : rows) out.append(model_->item(r));
  return out;
}

Item ExplorerWindow::selectedItem() const {
  const QVector<Item> l = selectedItems();
  return l.isEmpty() ? Item() : l.front();
}

void ExplorerWindow::selectPaths(const QStringList& paths) {
  QItemSelection sel;
  for (const QString& p : paths) {
    const int r = model_->rowOfPath(p);
    if (r >= 0) sel.select(model_->index(r, 0), model_->index(r, std::max(0, model_->columnCount() - 1)));
  }
  tree_->selectionModel()->select(sel, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
  if (!sel.isEmpty()) tree_->selectionModel()->setCurrentIndex(sel.indexes().front(), QItemSelectionModel::NoUpdate);
}

void ExplorerWindow::selectAll() {
  QItemSelection sel;
  const int n = model_->rowCount();
  for (int r = 0; r < n; ++r)
    if (!model_->isHeader(r)) sel.select(model_->index(r, 0), model_->index(r, std::max(0, model_->columnCount() - 1)));
  tree_->selectionModel()->select(sel, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
}

void ExplorerWindow::invertSelection() {
  QItemSelection sel;
  const QStringList cur = selectedPaths();
  const int n = model_->rowCount();
  for (int r = 0; r < n; ++r)
    if (!model_->isHeader(r) && !cur.contains(model_->item(r).path)) sel.select(model_->index(r, 0), model_->index(r, std::max(0, model_->columnCount() - 1)));
  tree_->selectionModel()->select(sel, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
}

void ExplorerWindow::updateCommands() {
  const Location l = location();
  const QVector<Item> sel = selectedItems();
  const bool any = !sel.isEmpty();
  bool allReal = any;
  for (const Item& i : sel)
    if (!i.isRealFile()) allReal = false;
  const bool writable = canWriteHere();
  auto en = [this](const char* n, bool on) {
    if (QToolButton* b = cmd_.value(n)) b->setEnabled(on);
  };
  auto vis = [this](const char* n, bool on) {
    if (QToolButton* b = cmd_.value(n)) b->setVisible(on);
  };
  const bool trash = l.kind == Location::Trash, zip = l.kind == Location::Zip;
  en("back", canGoBack());
  en("forward", canGoForward());
  en("up", !(l.kind == Location::Home || l.kind == Location::ThisPC || (l.kind == Location::Path && l.path == "/")));
  en("new", writable);
  en("cut", allReal && writable);
  en("copy", allReal);
  QStringList clip;
  bool cut = false;
  en("paste", writable && readClipboard(&clip, &cut));
  en("rename", sel.size() == 1 && allReal && writable);
  en("share", allReal);
  en("delete", (allReal && writable) || (trash && any));
  en("sort", true);
  vis("new", !trash && !zip);
  vis("cut", !trash && !zip);
  vis("copy", !trash && !zip);
  vis("paste", !trash && !zip);
  vis("rename", !trash && !zip);
  vis("share", !trash && !zip && width() >= 640);
  vis("extract", zip);
  vis("restoreAll", trash);
  vis("restoreSel", trash);
  vis("emptyTrash", trash);
  en("restoreSel", trash && any);
  en("restoreAll", trash && lastResult_.items.size() > 0);
  en("emptyTrash", trash && lastResult_.items.size() > 0);
  if (QToolButton* b = cmd_.value("delete")) b->setToolTip(trash ? "Delete permanently (Del)" : "Move to Recycle Bin (Del)");
}

void ExplorerWindow::onActivated(const QModelIndex& idx) {
  if (!idx.isValid() || model_->isHeader(idx.row())) return;
  const Item it = model_->item(idx.row());
  switch (it.kind) {
    case ItemKind::Folder:
    case ItemKind::Drive: navigate(Location::folder(it.path)); break;
    case ItemKind::ZipFolder: navigate(Location::zip(it.archive, it.path)); break;
    case ItemKind::ZipFile: notify("Extract \"" + it.name + "\" to open it.", false); break;
    case ItemKind::TrashItem: notify("Restore \"" + it.name + "\" from the Recycle Bin to open it.", false); break;
    case ItemKind::File: activatePath(it.path); break;
    case ItemKind::Header: break;
  }
}

void ExplorerWindow::activatePath(const QString& path) {
  const QFileInfo fi(path);
  if (fi.isDir()) {
    navigate(Location::folder(path));
    return;
  }
  if (!fi.exists()) {
    notify("\"" + fi.fileName() + "\" no longer exists.", true);
    return;
  }
  if (fi.suffix().compare("zip", Qt::CaseInsensitive) == 0) {
    screw::explorer::ZipArchive z;
    if (screw::explorer::ZipArchive::open(path.toStdString(), z).isOk()) {
      navigate(Location::zip(path));
      return;
    }
    notify("Cannot browse this archive here; opening it with its default app.");
  }
  openWithDefault(path);
}

void ExplorerWindow::openWithDefault(const QString& path) {
  const QFileInfo fi(path);
  if (!fi.isReadable()) {
    notify("Cannot open " + fi.fileName() + ": permission denied", true);
    return;
  }
  const QString opener = QStandardPaths::findExecutable("xdg-open");
  if (!opener.isEmpty() && QProcess::startDetached(opener, {fi.absoluteFilePath()})) {
    places::addRecent(fi.absoluteFilePath());
    notify("Opening " + fi.fileName());
  } else {
    notify("Cannot open " + fi.fileName() + ": xdg-open is not available", true);
  }
}

}  // namespace screw::explorer_app
