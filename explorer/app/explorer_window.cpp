// SCREW OS File Explorer: window construction, theme, views, command bar and menus.
#include "explorer_window.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QDir>
#include <QFileInfo>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QProcess>
#include <QProgressBar>
#include <QPropertyAnimation>
#include <QShortcut>
#include <QSlider>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>
#include <sys/stat.h>
#include <QVBoxLayout>

#include "screw/explorer/directory_listing.h"
#include "properties_dialog.h"
#include "view_helpers.h"

namespace screw::explorer_app {
using icons::Glyph;

namespace {
ExplorerTheme themeFromPalette() {
  const QPalette pal = QApplication::palette();
  const bool dark = pal.color(QPalette::Window).lightness() < 128;
  QColor accent = pal.color(QPalette::Highlight);
  if (!accent.isValid() || accent.saturation() < 30) accent = QColor(dark ? "#4CC2FF" : "#0067C0");
  return ExplorerTheme::make(dark, accent);
}
}  // namespace

ExplorerWindow::ExplorerWindow(const QString& start, QWidget* parent) : QWidget(parent) {
  setObjectName("explorerRoot");
  setAttribute(Qt::WA_StyledBackground, true);
  setWindowTitle("File Explorer");
  resize(1100, 700);
  model_ = new ItemModel(this);
  transfers_ = new TransferManager(this);
  watcher_ = new QFileSystemWatcher(this);
  watchTimer_ = new QTimer(this);
  watchTimer_->setSingleShot(true);
  watchTimer_->setInterval(300);
  loadingTimer_ = new QTimer(this);
  loadingTimer_->setSingleShot(true);
  loadingTimer_->setInterval(80);
  noticeTimer_ = new QTimer(this);
  noticeTimer_->setSingleShot(true);
  noticeTimer_->setInterval(7000);
  theme_ = themeFromPalette();
  showHidden_ = Prefs::instance().getBool("showHidden", false);
  buildUi();
  installShortcuts();

  Location first = Location::special(Prefs::instance().get("openTo", "home") == "thispc" ? Location::ThisPC : Location::Home);
  if (!start.isEmpty()) first = Location::fromString(start);
  Tab t;
  t.loc = first;
  const int m = Prefs::instance().getInt("viewMode", 0);
  t.mode = static_cast<ViewMode>(std::clamp(m, 0, 3));
  t.iconPx = t.mode == ViewMode::Icons ? Prefs::instance().getInt("iconSize", 72) : 20;
  tabs_.append(t);
  tabBar_->addTab("");
  cur_ = 0;
  mode_ = t.mode;
  iconPx_ = t.iconPx;
  applyTheme();
  setPreviewVisible(Prefs::instance().getBool("preview", false));
  applyViewMode(false);
  connect(&Prefs::instance(), &Prefs::changed, this, [this](const QString& k) {
    if (k == "showHidden") setShowHidden(Prefs::instance().getBool("showHidden", false));
    else if (k == "showExtensions") setShowExtensions(Prefs::instance().getBool("showExtensions", true));
    else if (k == "preview") setPreviewVisible(Prefs::instance().getBool("preview", false));
    else if (k == "pinned") sidebar_->reload();
  });
  connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, [this] {
    QStringList p;
    bool c = false;
    if (!(readClipboard(&p, &c) && c)) model_->setCutPaths({});
    updateCommands();
  });
  setShowExtensions(Prefs::instance().getBool("showExtensions", true));
  model_->setShowHidden(showHidden_);
  sidebar_->reload();
  load(false);
}

ExplorerWindow::~ExplorerWindow() {
  if (loadCancel_) loadCancel_->store(true);
}

void ExplorerWindow::closeEvent(QCloseEvent* e) {
  if (transfers_->activeCount() > 0) {
    if (ask("File transfers are running", "Closing now cancels the running file operations.", {"Cancel them and close", "Keep working"}, 1) != 0) {
      e->ignore();
      return;
    }
    transfers_->cancelAll();
  }
  if (loadCancel_) loadCancel_->store(true);
  e->accept();
}

// ---------------------------------------------------------------- construction
void ExplorerWindow::buildUi() {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  // tabs
  auto* tabRow = new QHBoxLayout;
  tabRow->setContentsMargins(10, 6, 10, 0);
  tabRow->setSpacing(4);
  tabBar_ = new QTabBar(this);
  tabBar_->setObjectName("explorerTabs");
  tabBar_->setTabsClosable(false);  // close buttons are installed by updateTabTitle (drawn with the Explorer's own glyph)
  tabBar_->setMovable(true);
  tabBar_->setExpanding(false);
  tabBar_->setDrawBase(false);
  tabBar_->setElideMode(Qt::ElideRight);
  tabBar_->setUsesScrollButtons(true);
  tabBar_->setFocusPolicy(Qt::NoFocus);
  newTabBtn_ = new QToolButton(this);
  newTabBtn_->setObjectName("newTab");
  newTabBtn_->setToolTip("New tab (Ctrl+T)");
  newTabBtn_->setAutoRaise(true);
  tabRow->addWidget(tabBar_, 0);
  tabRow->addWidget(newTabBtn_);
  tabRow->addStretch(1);
  root->addLayout(tabRow);
  connect(newTabBtn_, &QToolButton::clicked, this, [this] { addTab(Location::special(Location::Home)); });
  connect(tabBar_, &QTabBar::currentChanged, this, [this](int i) {
    if (!syncing_) switchTab(i);
  });
  connect(tabBar_, &QTabBar::tabCloseRequested, this, [this](int i) { closeTab(i); });
  connect(tabBar_, &QTabBar::tabMoved, this, [this](int from, int to) {
    tabs_.move(from, to);
    cur_ = tabBar_->currentIndex();
  });

  // navigation row
  auto* nav = new QHBoxLayout;
  nav->setContentsMargins(10, 6, 10, 6);
  nav->setSpacing(2);
  auto mkNav = [&](const QString& name, const QString& tip) {
    auto* b = new QToolButton(this);
    b->setObjectName(name);
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setIconSize({18, 18});
    b->setFixedSize(34, 32);
    nav->addWidget(b);
    cmd_.insert(name, b);
    return b;
  };
  back_ = mkNav("back", "Back (Alt+Left)");
  fwd_ = mkNav("forward", "Forward (Alt+Right)");
  up_ = mkNav("up", "Up (Alt+Up)");
  refresh_ = mkNav("refresh", "Refresh (F5)");
  nav->addSpacing(6);
  address_ = new AddressBar(this);
  nav->addWidget(address_, 1);
  nav->addSpacing(6);
  searchBox_ = new QLineEdit(this);
  searchBox_->setObjectName("searchBox");
  searchBox_->setPlaceholderText("Search");
  searchBox_->setClearButtonEnabled(true);
  searchBox_->setMinimumWidth(180);
  searchBox_->setMaximumWidth(260);
  searchBox_->setFixedHeight(32);
  nav->addWidget(searchBox_);
  root->addLayout(nav);
  connect(back_, &QToolButton::clicked, this, &ExplorerWindow::goBack);
  connect(fwd_, &QToolButton::clicked, this, &ExplorerWindow::goForward);
  connect(up_, &QToolButton::clicked, this, &ExplorerWindow::goUp);
  connect(refresh_, &QToolButton::clicked, this, &ExplorerWindow::refresh);
  connect(address_, &AddressBar::locationRequested, this, [this](const Location& l) { navigate(l); });
  connect(address_, &AddressBar::textSubmitted, this, [this](const QString& text) {
    QString p = text;
    if (p.startsWith("~")) p = QDir::homePath() + p.mid(1);
    if (p.startsWith("screw:")) {
      navigate(Location::fromString(p));
      return;
    }
    if (!p.startsWith('/')) p = (currentFolder().isEmpty() ? QDir::homePath() : currentFolder()) + "/" + p;
    p = QDir::cleanPath(p);
    const QFileInfo fi(p);
    if (fi.isFile() && p.endsWith(".zip", Qt::CaseInsensitive)) navigate(Location::zip(p));
    else if (fi.isDir()) navigate(Location::folder(p));
    else notify("\"" + text + "\" does not exist.", true);
  });
  connect(searchBox_, &QLineEdit::returnPressed, this, [this] { search(searchBox_->text()); });
  connect(searchBox_, &QLineEdit::textChanged, this, [this](const QString& t) {
    if (t.isEmpty() && location().kind == Location::Search) {
      Location l = Location::folder(location().path);
      navigate(l);
    }
  });

  // command bar
  commandBar_ = new QWidget(this);
  commandBar_->setObjectName("commandBar");
  commandBar_->setAttribute(Qt::WA_StyledBackground, true);
  auto* cb = new QHBoxLayout(commandBar_);
  cb->setContentsMargins(10, 0, 10, 6);
  cb->setSpacing(2);
  root->addWidget(commandBar_);
  buildCommandBar(cb);

  // body
  splitter_ = new QSplitter(Qt::Horizontal, this);
  splitter_->setChildrenCollapsible(false);
  splitter_->setHandleWidth(1);
  sidebar_ = new Sidebar(this);
  sidebar_->setMinimumWidth(180);
  sidebar_->setMaximumWidth(380);
  splitter_->addWidget(sidebar_);

  contentCard_ = new QWidget(this);
  contentCard_->setObjectName("contentCard");
  contentCard_->setAttribute(Qt::WA_StyledBackground, true);
  auto* cv = new QVBoxLayout(contentCard_);
  cv->setContentsMargins(1, 1, 0, 0);
  cv->setSpacing(0);
  notice_ = new QLabel(contentCard_);
  notice_->setObjectName("notice");
  notice_->setWordWrap(true);
  notice_->hide();
  cv->addWidget(notice_);
  loadBar_ = new QProgressBar(contentCard_);
  loadBar_->setRange(0, 0);
  loadBar_->setTextVisible(false);
  loadBar_->setFixedHeight(3);
  loadBar_->hide();
  cv->addWidget(loadBar_);
  viewStack_ = new QStackedWidget(contentCard_);
  cv->addWidget(viewStack_, 1);
  fade_ = new QGraphicsOpacityEffect(viewStack_);
  fade_->setOpacity(1.0);
  fadeAnim_ = new QPropertyAnimation(fade_, "opacity", this);
  connect(fadeAnim_, &QPropertyAnimation::finished, this, [this] { fade_->setEnabled(false); });

  tree_ = new FileTree(viewStack_);
  tree_->setModel(model_);
  tree_->setRootIsDecorated(false);
  tree_->setItemsExpandable(false);
  tree_->setAllColumnsShowFocus(true);
  tree_->setUniformRowHeights(false);
  tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  tree_->setEditTriggers(QAbstractItemView::EditKeyPressed);
  tree_->setDragEnabled(true);
  tree_->setAcceptDrops(true);
  tree_->setDragDropMode(QAbstractItemView::DragDrop);
  tree_->setDefaultDropAction(Qt::MoveAction);
  tree_->setDropIndicatorShown(false);
  tree_->setFrameShape(QFrame::NoFrame);
  tree_->viewport()->setAutoFillBackground(false);
  tree_->header()->setSectionsClickable(true);
  tree_->header()->setSortIndicatorShown(true);
  tree_->header()->setSectionResizeMode(QHeaderView::Interactive);
  tree_->header()->setStretchLastSection(true);
  tree_->header()->setHighlightSections(false);
  treeHover_ = new HoverFader(tree_);
  treeDelegate_ = new FileDelegate(tree_, treeHover_);
  tree_->setItemDelegate(treeDelegate_);
  viewStack_->addWidget(tree_);

  list_ = new FileList(viewStack_);
  list_->setModel(model_);
  list_->setSelectionModel(tree_->selectionModel());
  list_->setSelectionMode(QAbstractItemView::ExtendedSelection);
  list_->setEditTriggers(QAbstractItemView::EditKeyPressed);
  list_->setDragEnabled(true);
  list_->setAcceptDrops(true);
  list_->setDragDropMode(QAbstractItemView::DragDrop);
  list_->setDefaultDropAction(Qt::MoveAction);
  list_->setDropIndicatorShown(false);
  list_->setFrameShape(QFrame::NoFrame);
  list_->viewport()->setAutoFillBackground(false);
  list_->setMovement(QListView::Static);
  list_->setModelColumn(0);
  listHover_ = new HoverFader(list_);
  listDelegate_ = new FileDelegate(list_, listHover_);
  list_->setItemDelegate(listDelegate_);
  viewStack_->addWidget(list_);

  statePage_ = new QWidget(viewStack_);
  auto* sv = new QVBoxLayout(statePage_);
  sv->addStretch(2);
  stateIcon_ = new QLabel(statePage_);
  stateIcon_->setAlignment(Qt::AlignCenter);
  stateTitle_ = new QLabel(statePage_);
  stateTitle_->setObjectName("emptyTitle");
  stateTitle_->setAlignment(Qt::AlignCenter);
  stateTitle_->setWordWrap(true);
  stateHint_ = new QLabel(statePage_);
  stateHint_->setObjectName("muted");
  stateHint_->setAlignment(Qt::AlignCenter);
  stateHint_->setWordWrap(true);
  stateRetry_ = new QToolButton(statePage_);
  stateRetry_->setObjectName("retry");
  stateRetry_->setText("Try again");
  stateRetry_->setToolButtonStyle(Qt::ToolButtonTextOnly);
  sv->addWidget(stateIcon_);
  sv->addWidget(stateTitle_);
  sv->addWidget(stateHint_);
  sv->addWidget(stateRetry_, 0, Qt::AlignHCenter);
  sv->addStretch(3);
  viewStack_->addWidget(statePage_);
  connect(stateRetry_, &QToolButton::clicked, this, &ExplorerWindow::refresh);
  viewStack_->setGraphicsEffect(fade_);
  fade_->setEnabled(false);

  // status bar
  auto* status = new QWidget(contentCard_);
  status->setObjectName("statusBar");
  status->setAttribute(Qt::WA_StyledBackground, true);
  status->setFixedHeight(30);
  auto* sh = new QHBoxLayout(status);
  sh->setContentsMargins(14, 0, 8, 0);
  sh->setSpacing(8);
  statusLeft_ = new QLabel(status);
  statusLeft_->setObjectName("muted");
  statusRight_ = new QLabel(status);
  statusRight_->setObjectName("muted");
  zoom_ = new QSlider(Qt::Horizontal, status);
  zoom_->setRange(32, 220);
  zoom_->setFixedWidth(110);
  zoom_->setToolTip("Icon size (Ctrl + mouse wheel)");
  btnDetails_ = new QToolButton(status);
  btnDetails_->setObjectName("viewDetails");
  btnDetails_->setCheckable(true);
  btnDetails_->setToolTip("Details view (Ctrl+Shift+6)");
  btnIcons_ = new QToolButton(status);
  btnIcons_->setObjectName("viewIcons");
  btnIcons_->setCheckable(true);
  btnIcons_->setToolTip("Large icons (Ctrl+Shift+2)");
  sh->addWidget(statusLeft_);
  sh->addStretch(1);
  sh->addWidget(statusRight_);
  sh->addSpacing(10);
  sh->addWidget(zoom_);
  sh->addWidget(btnDetails_);
  sh->addWidget(btnIcons_);
  cv->addWidget(status);
  connect(zoom_, &QSlider::valueChanged, this, [this](int v) {
    if (!syncing_ && mode_ == ViewMode::Icons) setIconSize(v);
  });
  connect(btnDetails_, &QToolButton::clicked, this, [this] { setViewMode(ViewMode::Details); });
  connect(btnIcons_, &QToolButton::clicked, this, [this] {
    iconPx_ = 112;
    setViewMode(ViewMode::Icons);
  });
  splitter_->addWidget(contentCard_);

  preview_ = new PreviewPanel(this);
  preview_->setObjectName("previewPanel");
  splitter_->addWidget(preview_);
  splitter_->setStretchFactor(0, 0);
  splitter_->setStretchFactor(1, 1);
  splitter_->setStretchFactor(2, 0);
  splitter_->setSizes({240, 640, 300});
  root->addWidget(splitter_, 1);

  transferPanel_ = new TransferPanel(transfers_, this);
  connect(transfers_, &TransferManager::finished, this, &ExplorerWindow::onJobFinished);

  // views <-> window
  for (QAbstractItemView* v : {static_cast<QAbstractItemView*>(tree_), static_cast<QAbstractItemView*>(list_)}) {
    connect(v, &QAbstractItemView::activated, this, &ExplorerWindow::onActivated);
    v->installEventFilter(this);
    v->viewport()->installEventFilter(this);
  }
  connect(tree_, &FileTree::zoomRequested, this, [this](int s) { setIconSize(std::clamp(iconPx_ + s * 12, 32, 220)); });
  connect(list_, &FileList::zoomRequested, this, [this](int s) { setIconSize(std::clamp(iconPx_ + s * 12, 32, 220)); });
  connect(tree_, &FileTree::backgroundContext, this, &ExplorerWindow::showBackgroundMenu);
  connect(list_, &FileList::backgroundContext, this, &ExplorerWindow::showBackgroundMenu);
  connect(tree_, &QWidget::customContextMenuRequested, this, [](const QPoint&) {});
  tree_->setContextMenuPolicy(Qt::DefaultContextMenu);
  list_->setContextMenuPolicy(Qt::DefaultContextMenu);
  tree_->viewport()->installEventFilter(this);
  connect(tree_->header(), &QHeaderView::sectionClicked, this, [this](int section) {
    if (section < 0 || section >= model_->columns().size()) return;
    const Col c = model_->columns()[section];
    const Qt::SortOrder o = (model_->sortColumn() == c && model_->sortOrder() == Qt::AscendingOrder) ? Qt::DescendingOrder : Qt::AscendingOrder;
    setSort(c, o);
  });
  connect(tree_->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this](const QItemSelection& sel, const QItemSelection&) {
    treeDelegate_->noteSelection(sel.indexes());
    listDelegate_->noteSelection(sel.indexes());
    updateCommands();
    updateStatus();
    const Item* only = nullptr;
    const QVector<Item> items = selectedItems();
    if (items.size() == 1) only = &items.front();
    if (!previewVisible()) return;
    if (only && only->kind == ItemKind::ZipFile) preview_->setArchiveEntry(only->archive, only->path);
    else if (only && only->kind == ItemKind::ZipFolder) preview_->setArchiveEntry(only->archive, only->path);
    else preview_->setPaths(selectedPaths());
  });
  connect(model_, &ItemModel::modelReset, this, [this] {
    for (int r = 0; r < model_->rowCount(); ++r)
      if (model_->isHeader(r)) tree_->setFirstColumnSpanned(r, QModelIndex(), true);
    treeDelegate_->resetSelectionFade();
    listDelegate_->resetSelectionFade();
  });
  connect(model_, &ItemModel::renameRequested, this, [this](const QString& path, const QString& name) { renameItem(path, name); });
  connect(model_, &ItemModel::dropRequested, this, [this](const QStringList& paths, const QString& dest, int) {
    Qt::DropAction a = Qt::MoveAction;
    const auto mods = QGuiApplication::keyboardModifiers();
    if (mods & Qt::ControlModifier) a = Qt::CopyAction;
    else if (!(mods & Qt::ShiftModifier)) {
      // Dragging within one disk moves; dragging to another disk copies (the usual Windows behaviour).
      struct stat a1 {}, a2 {};
      if (!paths.isEmpty() && ::stat(paths.front().toLocal8Bit().constData(), &a1) == 0 && ::stat(dest.toLocal8Bit().constData(), &a2) == 0 && a1.st_dev != a2.st_dev) a = Qt::CopyAction;
    }
    transferTo(paths, dest, a);
  });
  connect(sidebar_, &Sidebar::locationRequested, this, [this](const Location& l, bool newTab) {
    if (newTab) addTab(l);
    else navigate(l);
  });
  connect(sidebar_, &Sidebar::newWindowRequested, this, [this](const Location& l) {
    if (host_.openNewWindow) host_.openNewWindow(l);
    else {
      auto* w = new ExplorerWindow(l.toString());
      w->setAttribute(Qt::WA_DeleteOnClose);
      w->setTheme(theme_);
      w->show();
    }
  });
  connect(sidebar_, &Sidebar::emptyTrashRequested, this, &ExplorerWindow::emptyTrash);
  connect(sidebar_, &Sidebar::propertiesRequested, this, [this](const QString& p) {
    auto* d = new PropertiesDialog({p}, theme_, this);
    d->setStyleSheet(theme_.styleSheet());
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->show();
  });
  connect(sidebar_, &Sidebar::dropRequested, this, [this](const QStringList& paths, const QString& dest, int) {
    Qt::DropAction a = (QGuiApplication::keyboardModifiers() & Qt::ControlModifier) ? Qt::CopyAction : Qt::MoveAction;
    transferTo(paths, dest, a);
  });
  connect(watcher_, &QFileSystemWatcher::directoryChanged, this, [this] { watchTimer_->start(); });
  connect(watchTimer_, &QTimer::timeout, this, [this] {
    if (!loading_) load(true);
  });
  connect(loadingTimer_, &QTimer::timeout, this, [this] {
    if (loading_) loadBar_->show();
  });
  connect(noticeTimer_, &QTimer::timeout, notice_, &QLabel::hide);
}

void ExplorerWindow::buildCommandBar(QLayout* hostLayout) {
  auto* lay = static_cast<QHBoxLayout*>(hostLayout);
  auto mk = [&](const QString& name, const QString& text, const QString& tip, bool menu) {
    auto* b = new QToolButton(commandBar_);
    b->setObjectName(name);
    b->setText(text);
    b->setToolTip(tip);
    b->setAutoRaise(true);
    b->setIconSize({18, 18});
    b->setToolButtonStyle(text.isEmpty() ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
    b->setFixedHeight(32);
    if (menu) {
      b->setPopupMode(QToolButton::InstantPopup);
      auto* m = new QMenu(b);
      b->setMenu(m);
      connect(m, &QMenu::aboutToShow, this, [this, name, m] {
        m->clear();
        fillMenu(name, m);
      });
    }
    lay->addWidget(b);
    cmd_.insert(name, b);
    return b;
  };
  auto sep = [&] {
    auto* s = new QFrame(commandBar_);
    s->setObjectName("cmdSep");
    s->setFixedSize(1, 20);
    lay->addSpacing(4);
    lay->addWidget(s);
    lay->addSpacing(4);
  };
  mk("new", "New", "Create a folder or a file", true);
  sep();
  connect(mk("cut", {}, "Cut (Ctrl+X)", false), &QToolButton::clicked, this, [this] { copySelection(true); });
  connect(mk("copy", {}, "Copy (Ctrl+C)", false), &QToolButton::clicked, this, [this] { copySelection(false); });
  connect(mk("paste", {}, "Paste (Ctrl+V)", false), &QToolButton::clicked, this, [this] { paste(); });
  connect(mk("rename", {}, "Rename (F2)", false), &QToolButton::clicked, this, [this] { renameSelected(); });
  mk("share", {}, "Share", true);
  connect(mk("delete", {}, "Delete (Del)", false), &QToolButton::clicked, this, [this] { deleteSelected(false); });
  sep();
  mk("sort", "Sort", "Sort and group", true);
  mk("view", "View", "Change how items look", true);
  mk("filter", "Filter", "Show only some kinds of items", true);
  sep();
  connect(mk("extract", "Extract all", "Extract the whole archive", false), &QToolButton::clicked, this, [this] {
    const Location l = location();
    if (l.kind != Location::Zip) return;
    const QString def = QFileInfo(l.path).absolutePath() + "/" + QFileInfo(l.path).completeBaseName();
    const QString dest = folderHook ? folderHook("Extract to") : askText("Extract all", "Extract to this folder:", def);
    if (!dest.isEmpty()) extractArchive(l.path, {}, dest);
  });
  connect(mk("restoreAll", "Restore all items", "Put every item back where it was deleted", false), &QToolButton::clicked, this, [this] { restoreFromTrash(true); });
  connect(mk("restoreSel", "Restore selected", "Put the selected items back", false), &QToolButton::clicked, this, [this] { restoreFromTrash(false); });
  connect(mk("emptyTrash", "Empty Recycle Bin", "Delete everything in the Recycle Bin", false), &QToolButton::clicked, this, &ExplorerWindow::emptyTrash);
  lay->addStretch(1);
  mk("more", {}, "See more", true);
  auto* pv = mk("previewToggle", {}, "Preview pane (Alt+P)", false);
  pv->setCheckable(true);
  connect(pv, &QToolButton::clicked, this, [this](bool on) {
    setPreviewVisible(on);
    Prefs::instance().setBool("preview", on);
  });
}

void ExplorerWindow::setTheme(const ExplorerTheme& t) {
  theme_ = t;
  applyTheme();
}

void ExplorerWindow::applyTheme() {
  setStyleSheet(theme_.styleSheet() + QString(R"(
QWidget#commandBar, QWidget#statusBar { background: transparent; }
QWidget#statusBar { border-top: 1px solid %1; }
QFrame#cmdSep { background: %1; }
QFrame#addressBar { background: %2; border: 1px solid %1; border-radius: 6px; }
QFrame#addressBar:hover { background: %3; }
QToolButton#crumb { padding: 2px 6px; border-radius: 4px; }
QToolButton#crumbChevron { padding: 0px; border-radius: 4px; }
QLineEdit#addressEdit { background: transparent; border: none; padding: 2px 6px; }
QLineEdit#searchBox { background: %2; }
QLabel#notice { background: %4; color: %5; padding: 8px 14px; border-bottom: 1px solid %1; }
QFrame#previewPanel { background: %6; border-left: 1px solid %1; }
QToolButton#panelTab { padding: 4px 12px; }
QToolButton#panelTab:checked { background: %4; }
QLabel#panelHeading { font-weight: 600; font-size: 11pt; }
QToolButton#retry { background: %7; color: %8; padding: 6px 18px; border-radius: 6px; }
QToolButton#newTab { padding: 4px; }
QSplitter::handle { background: transparent; }
QWidget#transferPanel { background: %6; }
QTabBar#explorerTabs::tab { min-width: 120px; max-width: 220px; padding: 7px 12px; margin-right: 2px; border-top-left-radius: 8px; border-top-right-radius: 8px; border-bottom-left-radius: 0; border-bottom-right-radius: 0; }
QTabBar#explorerTabs::tab:selected { background: %6; color: %9; }
QTabBar#explorerTabs::tab:hover:!selected { background: %3; }
)").arg(theme_.border.name(), theme_.field.name(), theme_.cardHover.name(), theme_.selection.name(), theme_.text.name(), theme_.content.name(), theme_.accent.name(), theme_.accentText.name(), theme_.text.name()));
  model_->setDark(theme_.dark);
  treeDelegate_->setTheme(theme_);
  listDelegate_->setTheme(theme_);
  sidebar_->setTheme(theme_);
  address_->setTheme(theme_);
  preview_->setTheme(theme_);
  updateIcons();
  tree_->viewport()->update();
  list_->viewport()->update();
}

void ExplorerWindow::updateIcons() {
  const qreal dpr = devicePixelRatioF();
  auto set = [&](const QString& name, Glyph g, const QColor& c) {
    if (QToolButton* b = cmd_.value(name)) b->setIcon(QIcon(icons::glyph(g, 18, c, dpr)));
  };
  const QColor c = theme_.text;
  set("back", Glyph::Back, c);
  set("forward", Glyph::Forward, c);
  set("up", Glyph::Up, c);
  set("refresh", Glyph::Refresh, c);
  set("new", Glyph::New, theme_.accent);
  set("cut", Glyph::Cut, c);
  set("copy", Glyph::Copy, c);
  set("paste", Glyph::Paste, c);
  set("rename", Glyph::Rename, c);
  set("share", Glyph::Share, c);
  set("delete", Glyph::Delete, c);
  set("sort", Glyph::Sort, c);
  set("view", Glyph::View, c);
  set("filter", Glyph::Filter, c);
  set("extract", Glyph::Extract, theme_.accent);
  set("restoreAll", Glyph::Restore, c);
  set("restoreSel", Glyph::Restore, c);
  set("emptyTrash", Glyph::Trash, c);
  set("more", Glyph::More, c);
  set("previewToggle", Glyph::Panel, c);
  newTabBtn_->setIcon(QIcon(icons::glyph(Glyph::Plus, 16, c, dpr)));
  btnDetails_->setIcon(QIcon(icons::glyph(Glyph::Sort, 16, c, dpr)));
  btnIcons_->setIcon(QIcon(icons::glyph(Glyph::View, 16, c, dpr)));
  for (QAction* old : searchBox_->actions()) searchBox_->removeAction(old);
  searchBox_->addAction(QIcon(icons::glyph(Glyph::Search, 14, theme_.muted, dpr)), QLineEdit::LeadingPosition);
  tabBar_->setStyleSheet(QString());
  for (int i = 0; i < tabs_.size() && i < tabBar_->count(); ++i) updateTabTitle(i);
}

QToolButton* ExplorerWindow::commandButton(const QString& n) const { return cmd_.value(n, nullptr); }

void ExplorerWindow::installShortcuts() {
  auto sc = [this](const QKeySequence& k, std::function<void()> fn) {
    auto* s = new QShortcut(k, this);
    s->setContext(Qt::WidgetWithChildrenShortcut);
    connect(s, &QShortcut::activated, this, std::move(fn));
  };
  sc(QKeySequence("Alt+Left"), [this] { goBack(); });
  sc(QKeySequence("Alt+Right"), [this] { goForward(); });
  sc(QKeySequence("Alt+Up"), [this] { goUp(); });
  sc(QKeySequence("F5"), [this] { refresh(); });
  sc(QKeySequence("Ctrl+R"), [this] { refresh(); });
  sc(QKeySequence("Ctrl+L"), [this] { address_->beginEdit(); });
  sc(QKeySequence("F4"), [this] { address_->beginEdit(); });
  sc(QKeySequence("Alt+D"), [this] { address_->beginEdit(); });
  sc(QKeySequence("Ctrl+E"), [this] { searchBox_->setFocus(); searchBox_->selectAll(); });
  sc(QKeySequence("Ctrl+F"), [this] { searchBox_->setFocus(); searchBox_->selectAll(); });
  sc(QKeySequence("Ctrl+T"), [this] { addTab(location().kind == Location::Path ? location() : Location::special(Location::Home)); });
  sc(QKeySequence("Ctrl+W"), [this] { closeTab(cur_); });
  sc(QKeySequence("Ctrl+Tab"), [this] { switchTab((cur_ + 1) % tabs_.size()); });
  sc(QKeySequence("Ctrl+Shift+Tab"), [this] { switchTab((cur_ + tabs_.size() - 1) % tabs_.size()); });
  sc(QKeySequence("Ctrl+N"), [this] {
    if (host_.openNewWindow) host_.openNewWindow(location());
    else {
      auto* w = new ExplorerWindow(location().toString());
      w->setAttribute(Qt::WA_DeleteOnClose);
      w->setTheme(theme_);
      w->show();
    }
  });
  sc(QKeySequence("Ctrl+Shift+N"), [this] { newFolder(); });
  sc(QKeySequence("Ctrl+C"), [this] { copySelection(false); });
  sc(QKeySequence("Ctrl+X"), [this] { copySelection(true); });
  sc(QKeySequence("Ctrl+V"), [this] { paste(); });
  sc(QKeySequence("Ctrl+A"), [this] { selectAll(); });
  sc(QKeySequence("F2"), [this] { renameSelected(); });
  sc(QKeySequence("Delete"), [this] { deleteSelected(false); });
  sc(QKeySequence("Shift+Delete"), [this] { deleteSelected(true); });
  sc(QKeySequence("Alt+Return"), [this] { showProperties(); });
  sc(QKeySequence("Alt+P"), [this] {
    setPreviewVisible(!previewVisible());
    Prefs::instance().setBool("preview", previewVisible());
  });
  sc(QKeySequence("Backspace"), [this] {
    if (!address_->editing() && !searchBox_->hasFocus()) goBack();
  });
  const QList<QPair<QString, ViewMode>> modes = {{"Ctrl+Shift+6", ViewMode::Details}, {"Ctrl+Shift+5", ViewMode::List}, {"Ctrl+Shift+7", ViewMode::Tiles}};
  for (const auto& m : modes) sc(QKeySequence(m.first), [this, m] { setViewMode(m.second); });
  const int sizes[] = {176, 112, 72, 44};  // Ctrl+Shift+1..4: extra large, large, medium, small
  for (int i = 0; i < 4; ++i)
    sc(QKeySequence(QString("Ctrl+Shift+%1").arg(i + 1)), [this, i, sizes] {
      iconPx_ = sizes[i];
      setViewMode(ViewMode::Icons);
      setIconSize(sizes[i]);
    });
}

bool ExplorerWindow::eventFilter(QObject* o, QEvent* e) {
  if (e->type() == QEvent::ContextMenu && (o == tree_->viewport() || o == list_->viewport())) {
    auto* ce = static_cast<QContextMenuEvent*>(e);
    QAbstractItemView* v = o == tree_->viewport() ? static_cast<QAbstractItemView*>(tree_) : static_cast<QAbstractItemView*>(list_);
    const QModelIndex idx = v->indexAt(ce->pos());
    if (idx.isValid() && !model_->isHeader(idx.row())) {
      if (!v->selectionModel()->isSelected(idx)) {
        v->selectionModel()->select(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        v->setCurrentIndex(idx);
      }
      showItemMenu(ce->globalPos());
    } else {
      showBackgroundMenu(ce->globalPos());
    }
    return true;
  }
  if (e->type() == QEvent::KeyPress) {
    auto* k = static_cast<QKeyEvent*>(e);
    if ((o == tree_ || o == list_) && (k->key() == Qt::Key_Return || k->key() == Qt::Key_Enter) && !(k->modifiers() & Qt::AltModifier)) {
      QAbstractItemView* v = activeView();
      if (!qobject_cast<QLineEdit*>(QApplication::focusWidget()) || !v->isAncestorOf(QApplication::focusWidget())) {
        const QModelIndex i = v->currentIndex();
        if (i.isValid() && v->selectionModel()->isSelected(i)) {
          onActivated(i);
          return true;
        }
      }
    }
  }
  return QWidget::eventFilter(o, e);
}

void ExplorerWindow::keyPressEvent(QKeyEvent* e) {
  if (e->key() == Qt::Key_Escape) {
    if (searchBox_->hasFocus() && !searchBox_->text().isEmpty()) {
      searchBox_->clear();
      return;
    }
    if (activeView()->selectionModel()->hasSelection()) {
      activeView()->clearSelection();
      return;
    }
  }
  QWidget::keyPressEvent(e);
}

void ExplorerWindow::resizeEvent(QResizeEvent* e) {
  QWidget::resizeEvent(e);
  const bool narrow = width() < 820;
  for (const char* n : {"sort", "view", "filter"})
    if (QToolButton* b = cmd_.value(n)) b->setToolButtonStyle(narrow ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
  if (QToolButton* b = cmd_.value("share")) b->setVisible(width() >= 640);
  searchBox_->setMinimumWidth(width() < 700 ? 110 : 180);
  const int cw = contentCard_->width();
  statusRight_->setVisible(cw >= 560);
  zoom_->setVisible(mode_ == ViewMode::Icons && cw >= 440);
}

QAbstractItemView* ExplorerWindow::activeView() const {
  return viewStack_->currentWidget() == list_ ? static_cast<QAbstractItemView*>(list_) : static_cast<QAbstractItemView*>(tree_);
}

// ---------------------------------------------------------------- views
void ExplorerWindow::setViewMode(ViewMode m) {
  mode_ = m;
  if (m != ViewMode::Icons) iconPx_ = 20;
  else if (iconPx_ < 32) iconPx_ = 72;
  tabs_[cur_].mode = m;
  tabs_[cur_].iconPx = iconPx_;
  Prefs::instance().set("viewMode", QString::number(static_cast<int>(m)));
  if (m == ViewMode::Icons) Prefs::instance().set("iconSize", QString::number(iconPx_));
  applyViewMode(true);
}

void ExplorerWindow::setIconSize(int px) {
  iconPx_ = std::clamp(px, 32, 220);
  if (mode_ != ViewMode::Icons) {
    mode_ = ViewMode::Icons;
  }
  tabs_[cur_].mode = mode_;
  tabs_[cur_].iconPx = iconPx_;
  Prefs::instance().set("iconSize", QString::number(iconPx_));
  applyViewMode(false);
}

void ExplorerWindow::applyViewMode(bool animate) {
  const QStringList keep = selectedPaths();
  syncing_ = true;
  if (mode_ == ViewMode::Details) {
    treeDelegate_->setMode(ViewMode::Details, 20);
    model_->setShowHeaders(true);
    if (stateShown_ == false) viewStack_->setCurrentWidget(tree_);
  } else {
    listDelegate_->setMode(mode_, iconPx_);
    model_->setShowHeaders(false);
    const QSize cell = listDelegate_->cellSize();
    if (mode_ == ViewMode::List) {
      list_->setViewMode(QListView::ListMode);
      list_->setFlow(QListView::TopToBottom);
      list_->setWrapping(true);
    } else {
      list_->setViewMode(QListView::IconMode);
      list_->setFlow(QListView::LeftToRight);
      list_->setWrapping(true);
    }
    list_->setMovement(QListView::Static);
    list_->setResizeMode(QListView::Adjust);
    list_->setLayoutMode(QListView::Batched);
    list_->setBatchSize(200);
    list_->setUniformItemSizes(true);
    list_->setSpacing(0);
    list_->setGridSize(cell);
    list_->setIconSize({mode_ == ViewMode::Icons ? iconPx_ : 48, mode_ == ViewMode::Icons ? iconPx_ : 48});
    list_->setModelColumn(0);
    list_->setDragEnabled(true);
    list_->setAcceptDrops(true);
    list_->setDefaultDropAction(Qt::MoveAction);
    list_->doItemsLayout();
    if (stateShown_ == false) viewStack_->setCurrentWidget(list_);
  }
  zoom_->setVisible(mode_ == ViewMode::Icons);
  zoom_->setValue(iconPx_);
  btnDetails_->setChecked(mode_ == ViewMode::Details);
  btnIcons_->setChecked(mode_ == ViewMode::Icons);
  syncing_ = false;
  selectPaths(keep);
  if (animate) fadeIn();
}

void ExplorerWindow::configureColumns() {
  QHeaderView* h = tree_->header();
  const auto& cols = model_->columns();
  for (int i = 0; i < cols.size(); ++i) {
    int w = 140;
    switch (cols[i]) {
      case Col::Name: w = 340; break;
      case Col::Modified: case Col::Deleted: w = 170; break;
      case Col::Type: w = 150; break;
      case Col::Size: case Col::Total: case Col::Free: w = 100; break;
      case Col::Folder: w = 240; break;
      default: break;
    }
    h->resizeSection(i, w);
  }
  const int sc = model_->columnOf(model_->sortColumn());
  h->setSortIndicator(sc < 0 ? 0 : sc, model_->sortOrder());
}

void ExplorerWindow::setSort(Col c, Qt::SortOrder o) {
  model_->setSort(c, o);
  tabs_[cur_].sortCol = c;
  tabs_[cur_].sortOrder = o;
  configureColumns();
}

void ExplorerWindow::setGroup(Group g) {
  model_->setGroup(g);
  tabs_[cur_].group = g;
  tabs_[cur_].groupSet = true;
}

void ExplorerWindow::setKindFilter(KindFilter f) {
  model_->setKindFilter(f);
  updateStatus();
  if (model_->itemCount() == 0 && lastTotalItems_ > 0) showState("No items match this filter", "Choose \"All items\" in Filter to see everything again.", false);
  else if (stateShown_ && !lastLoadFailed_) {
    stateShown_ = false;
    applyViewMode(false);
  }
}

void ExplorerWindow::setShowHidden(bool on) {
  showHidden_ = on;
  model_->setShowHidden(on);
  if (Prefs::instance().getBool("showHidden", false) != on) Prefs::instance().setBool("showHidden", on);
  updateStatus();
}

void ExplorerWindow::setShowExtensions(bool on) {
  model_->setShowExtensions(on);
  if (Prefs::instance().getBool("showExtensions", true) != on) Prefs::instance().setBool("showExtensions", on);
}

void ExplorerWindow::setPreviewVisible(bool on) {
  preview_->setVisible(on);
  if (QToolButton* b = cmd_.value("previewToggle")) b->setChecked(on);
  if (on) {
    const QVector<Item> items = selectedItems();
    if (items.size() == 1 && (items[0].kind == ItemKind::ZipFile || items[0].kind == ItemKind::ZipFolder)) preview_->setArchiveEntry(items[0].archive, items[0].path);
    else preview_->setPaths(selectedPaths());
    splitter_->setSizes({splitter_->widget(0)->width(), std::max(300, splitter_->width() - splitter_->widget(0)->width() - 300), 300});
  }
}
bool ExplorerWindow::previewVisible() const { return !preview_->isHidden(); }

void ExplorerWindow::fadeIn() {
  const int ms = animMs(150);
  if (ms == 0) return;
  fade_->setEnabled(true);
  fadeAnim_->stop();
  fadeAnim_->setDuration(ms);
  fadeAnim_->setStartValue(0.35);
  fadeAnim_->setEndValue(1.0);
  fadeAnim_->start();
}

void ExplorerWindow::showState(const QString& title, const QString& hint, bool error) {
  stateShown_ = true;
  stateIcon_->setPixmap(icons::glyph(error ? Glyph::Warning : Glyph::Folder, 56, error ? theme_.danger : theme_.muted, devicePixelRatioF()));
  stateTitle_->setText(title);
  stateHint_->setText(hint);
  stateHint_->setVisible(!hint.isEmpty());
  stateRetry_->setVisible(error);
  viewStack_->setCurrentWidget(statePage_);
}

bool ExplorerWindow::emptyStateVisible() const { return viewStack_->currentWidget() == statePage_; }
QString ExplorerWindow::emptyStateTitle() const { return stateTitle_->text(); }

void ExplorerWindow::notify(const QString& text, bool error) {
  noticeText_ = text;
  notice_->setText(text);
  notice_->setStyleSheet(error ? QString("background: %1; color: white;").arg(theme_.danger.name()) : QString());
  notice_->show();
  noticeTimer_->start();
}

void ExplorerWindow::updateStatus() {
  QString left = QString("%1 item%2").arg(model_->itemCount()).arg(model_->itemCount() == 1 ? "" : "s");
  const QVector<Item> sel = selectedItems();
  if (!sel.isEmpty()) {
    qint64 bytes = 0;
    bool any = false;
    for (const Item& i : sel)
      if (i.size >= 0 && !i.isDir()) {
        bytes += i.size;
        any = true;
      }
    left += QString("   |   %1 selected").arg(sel.size());
    if (any) left += "   " + QString::fromStdString(screw::explorer::formatSize(static_cast<std::uint64_t>(bytes)));
  }
  if (loading_) left = "Loading…";
  statusLeft_->setText(left);
  QString right;
  if (lastResult_.freeBytes >= 0 && location().kind == Location::Path)
    right = QString::fromStdString(screw::explorer::formatSize(static_cast<std::uint64_t>(lastResult_.freeBytes))) + " free";
  if (!lastResult_.note.isEmpty()) right = lastResult_.note + (right.isEmpty() ? QString() : "   |   " + right);
  statusRight_->setText(right);
}

QString ExplorerWindow::statusText() const { return statusLeft_->text(); }

// ---------------------------------------------------------------- menus
void ExplorerWindow::popup(QMenu* m, const QPoint& pos) {
  m->setAttribute(Qt::WA_DeleteOnClose);
  const int ms = animMs(110);
  if (ms > 0) {
    m->setWindowOpacity(0.0);
    auto* a = new QPropertyAnimation(m, "windowOpacity", m);
    a->setDuration(ms);
    a->setStartValue(0.0);
    a->setEndValue(1.0);
    QTimer::singleShot(0, a, [a] { a->start(QAbstractAnimation::DeleteWhenStopped); });
  }
  m->popup(pos);
}

QMenu* ExplorerWindow::buildMenu(const QString& which) {
  auto* m = new QMenu(this);
  fillMenu(which, m);
  return m;
}

void ExplorerWindow::fillMenu(const QString& which, QMenu* m) {
  const Location loc = location();
  if (which == "new") {
    const bool can = canWriteHere();
    m->addAction("Folder\tCtrl+Shift+N", this, [this] { newFolder(); })->setEnabled(can);
    m->addAction("Text document", this, [this] { newFile(); })->setEnabled(can);
    const QString tdir = QStandardPaths::writableLocation(QStandardPaths::TemplatesLocation);
    const QFileInfoList tpl = QDir(tdir).entryInfoList(QDir::Files | QDir::Readable, QDir::Name);
    if (!tpl.isEmpty()) {
      m->addSeparator();
      for (const QFileInfo& fi : tpl.mid(0, 12)) {
        m->addAction("From template: " + fi.fileName(), this, [this, fi] {
          const QString dir = currentFolder();
          if (dir.isEmpty()) return;
          const QString name = uniqueName(dir, fi.completeBaseName(), fi.suffix());
          if (QFile::copy(fi.absoluteFilePath(), dir + "/" + name)) {
            pendingSelect_ = dir + "/" + name;
            pendingEdit_ = pendingSelect_;
            load(true);
          } else {
            notify("Could not create a file from the template.", true);
          }
        })->setEnabled(can);
      }
    }
    if (!can) {
      m->addSeparator();
      m->addAction(loc.kind == Location::Path ? "You cannot create items in this folder" : "Open a folder to create items")->setEnabled(false);
    }
  } else if (which == "sort") {
    auto* sg = new QActionGroup(m);
    const QList<QPair<QString, Col>> keys = [&] {
      QList<QPair<QString, Col>> k;
      for (Col c : model_->columns()) k.append({columnTitle(c), c});
      return k;
    }();
    for (const auto& k : keys) {
      QAction* a = m->addAction(k.first, this, [this, c = k.second] { setSort(c, model_->sortOrder()); });
      a->setCheckable(true);
      a->setChecked(model_->sortColumn() == k.second);
      sg->addAction(a);
    }
    m->addSeparator();
    auto* og = new QActionGroup(m);
    QAction* asc = m->addAction("Ascending", this, [this] { setSort(model_->sortColumn(), Qt::AscendingOrder); });
    QAction* desc = m->addAction("Descending", this, [this] { setSort(model_->sortColumn(), Qt::DescendingOrder); });
    for (QAction* a : {asc, desc}) {
      a->setCheckable(true);
      og->addAction(a);
    }
    (model_->sortOrder() == Qt::AscendingOrder ? asc : desc)->setChecked(true);
    m->addSeparator();
    QMenu* gm = m->addMenu("Group by");
    auto* gg = new QActionGroup(gm);
    const QList<QPair<QString, Group>> groups = {{"(None)", Group::None}, {"Name", Group::Name}, {"Type", Group::Type}, {"Size", Group::Size}, {"Date modified", Group::Modified}};
    for (const auto& g : groups) {
      QAction* a = gm->addAction(g.first, this, [this, gv = g.second] { setGroup(gv); });
      a->setCheckable(true);
      a->setChecked(model_->group() == g.second || (g.second == Group::None && model_->group() == Group::Section && false));
      gg->addAction(a);
    }
    if (model_->group() == Group::Section) gm->addAction("Sections (this page)")->setEnabled(false);
  } else if (which == "view") {
    auto* vg = new QActionGroup(m);
    struct V { QString t; ViewMode m; int px; };
    const QList<V> vs = {{"Extra large icons", ViewMode::Icons, 176}, {"Large icons", ViewMode::Icons, 112}, {"Medium icons", ViewMode::Icons, 72},
                         {"Small icons", ViewMode::Icons, 44}, {"List", ViewMode::List, 20}, {"Details", ViewMode::Details, 20}, {"Tiles", ViewMode::Tiles, 48}};
    for (const V& v : vs) {
      QAction* a = m->addAction(v.t, this, [this, v] {
        if (v.m == ViewMode::Icons) iconPx_ = v.px;
        setViewMode(v.m);
      });
      a->setCheckable(true);
      const bool on = mode_ == v.m && (v.m != ViewMode::Icons || std::abs(iconPx_ - v.px) < 20);
      a->setChecked(on && !vg->checkedAction());
      vg->addAction(a);
    }
    m->addSeparator();
    QAction* p = m->addAction("Preview pane\tAlt+P", this, [this](bool on) {
      setPreviewVisible(on);
      Prefs::instance().setBool("preview", on);
    });
    p->setCheckable(true);
    p->setChecked(previewVisible());
    QMenu* sm = m->addMenu("Show");
    QAction* h = sm->addAction("Hidden items", this, [this](bool on) { setShowHidden(on); });
    h->setCheckable(true);
    h->setChecked(model_->showHidden());
    QAction* x = sm->addAction("File name extensions", this, [this](bool on) { setShowExtensions(on); });
    x->setCheckable(true);
    x->setChecked(model_->showExtensions());
    QAction* th = sm->addAction("Picture thumbnails", this, [this](bool on) {
      model_->setThumbnails(on);
      Prefs::instance().setBool("thumbnails", on);
      tree_->viewport()->update();
      list_->viewport()->update();
    });
    th->setCheckable(true);
    th->setChecked(Prefs::instance().getBool("thumbnails", true));
  } else if (which == "filter") {
    auto* fg = new QActionGroup(m);
    const QList<QPair<QString, KindFilter>> fs = {{"All items", KindFilter::All}, {"Folders", KindFilter::Folders}, {"Documents", KindFilter::Documents},
                                                  {"Pictures", KindFilter::Images}, {"Audio", KindFilter::Audio}, {"Video", KindFilter::Video},
                                                  {"Archives", KindFilter::Archives}, {"Source and markup", KindFilter::Code}};
    for (const auto& f : fs) {
      QAction* a = m->addAction(f.first, this, [this, k = f.second] { setKindFilter(k); });
      a->setCheckable(true);
      a->setChecked(model_->kindFilter() == f.second);
      fg->addAction(a);
    }
    m->addSeparator();
    QAction* h = m->addAction("Show hidden items", this, [this](bool on) { setShowHidden(on); });
    h->setCheckable(true);
    h->setChecked(model_->showHidden());
  } else if (which == "share") {
    const QStringList sel = selectedPaths();
    m->addAction("Copy path", this, [this] { copyPathText(false); })->setEnabled(!sel.isEmpty());
    m->addAction("Copy as file link", this, [this] { copyPathText(true); })->setEnabled(!sel.isEmpty());
    const bool mail = !QStandardPaths::findExecutable("xdg-email").isEmpty();
    QAction* e = m->addAction(mail ? "Send by email…" : "Send by email (xdg-email is not installed)", this, [this] { sendByEmail(); });
    bool files = !sel.isEmpty();
    for (const QString& s : sel)
      if (QFileInfo(s).isDir()) files = false;
    e->setEnabled(mail && files);
    if (!files && !sel.isEmpty() && mail) e->setToolTip("Only files can be attached; compress a folder to ZIP first.");
  } else if (which == "more") {
    m->addAction("Select all\tCtrl+A", this, [this] { selectAll(); });
    m->addAction("Select none", this, [this] { activeView()->clearSelection(); });
    m->addAction("Invert selection", this, [this] { invertSelection(); });
    m->addSeparator();
    const QStringList sel = selectedPaths();
    m->addAction("Compress to ZIP file", this, [this] { compressSelected(); })->setEnabled(!sel.isEmpty() && loc.kind == Location::Path);
    m->addAction("Properties\tAlt+Enter", this, [this] { showProperties(); });
    m->addSeparator();
    m->addAction("Open in new window", this, [this] {
      if (host_.openNewWindow) host_.openNewWindow(location());
      else {
        auto* w = new ExplorerWindow(location().toString());
        w->setAttribute(Qt::WA_DeleteOnClose);
        w->setTheme(theme_);
        w->show();
      }
    });
    m->addAction("Open in Terminal", this, [this] {
      const QString dir = currentFolder();
      if (host_.openTerminal) host_.openTerminal(dir.isEmpty() ? QDir::homePath() : dir);
      else notify("The terminal is only available inside the SCREW OS desktop.", true);
    })->setEnabled(!currentFolder().isEmpty());
    m->addAction("Clear recent files list", this, [this] {
      places::clearRecent();
      if (location().kind == Location::Recent || location().kind == Location::Home) refresh();
    });
    m->addSeparator();
    m->addAction("Options", this, [this] {
      if (host_.openSettings) host_.openSettings();
      else notify("Explorer options are in Settings > File Explorer inside the SCREW OS desktop.");
    });
  }
}

void ExplorerWindow::showBackgroundMenu(const QPoint& pos) {
  popup(buildContextMenu(false), pos);
}

QMenu* ExplorerWindow::buildContextMenu(bool onItem) {
  auto* m = new QMenu(this);
  const Location loc = location();
  const QVector<Item> sel = selectedItems();
  if (!onItem || sel.isEmpty()) {
    QMenu* vm = m->addMenu("View");
    fillMenu("view", vm);
    QMenu* sm = m->addMenu("Sort by");
    fillMenu("sort", sm);
    m->addAction("Refresh", this, [this] { refresh(); });
    m->addSeparator();
    if (loc.kind == Location::Trash) {
      m->addAction("Empty Recycle Bin", this, [this] { emptyTrash(); });
      m->addAction("Restore all items", this, [this] { restoreFromTrash(true); });
    } else if (loc.kind == Location::Zip) {
      m->addAction("Extract all…", this, [this] { cmd_.value("extract")->click(); });
    } else {
      QMenu* nm = m->addMenu("New");
      fillMenu("new", nm);
      QStringList clip;
      bool cut = false;
      m->addAction("Paste", this, [this] { paste(); })->setEnabled(canWriteHere() && readClipboard(&clip, &cut));
      m->addSeparator();
      m->addAction("Open in Terminal", this, [this] {
        const QString dir = currentFolder();
        if (host_.openTerminal) host_.openTerminal(dir);
        else notify("The terminal is only available inside the SCREW OS desktop.", true);
      })->setEnabled(!currentFolder().isEmpty());
    }
    m->addAction("Properties", this, [this] { showProperties(); });
    return m;
  }

  const Item& first = sel.front();
  const bool one = sel.size() == 1;
  const bool real = first.isRealFile();
  const QString loc1 = first.path;
  if (loc.kind == Location::Trash) {
    m->addAction("Restore", this, [this] { restoreFromTrash(false); });
    m->addAction("Delete permanently", this, [this] { deleteSelected(true); });
    m->addSeparator();
    m->addAction("Properties", this, [this] { showProperties(); })->setEnabled(one);
    return m;
  }
  if (loc.kind == Location::Zip) {
    m->addAction("Open", this, [this, loc1] { activatePath(loc1); })->setEnabled(one && first.enterable);
    m->addAction("Extract to…", this, [this] {
      QStringList names;
      for (const Item& i : selectedItems()) names << i.path;
      const Location l = location();
      const QString def = QFileInfo(l.path).absolutePath();
      const QString dest = folderHook ? folderHook("Extract to") : askText("Extract", "Extract the selected items to this folder:", def);
      if (!dest.isEmpty()) extractArchive(l.path, names, dest);
    });
    m->addAction("Extract all…", this, [this] { cmd_.value("extract")->click(); });
    return m;
  }
  m->addAction("Open", this, [this, loc1] { activatePath(loc1); })->setEnabled(one);
  if (one) addOpenWithMenus(*m, loc1);
  if (one && first.enterable && real) {
    m->addAction("Open in new tab", this, [this, loc1] { addTab(Location::folder(loc1)); });
    m->addAction("Open in new window", this, [this, loc1] {
      if (host_.openNewWindow) host_.openNewWindow(Location::folder(loc1));
      else {
        auto* w = new ExplorerWindow(loc1);
        w->setAttribute(Qt::WA_DeleteOnClose);
        w->setTheme(theme_);
        w->show();
      }
    });
    if (places::isPinned(loc1)) m->addAction("Unpin from Quick access", this, [this, loc1] { places::unpin(loc1); sidebar_->reload(); sidebar_->setCurrentLocation(location()); });
    else m->addAction("Pin to Quick access", this, [this, loc1] { places::pin(loc1); sidebar_->reload(); sidebar_->setCurrentLocation(location()); });
    m->addAction("Open in Terminal", this, [this, loc1] {
      if (host_.openTerminal) host_.openTerminal(loc1);
      else notify("The terminal is only available inside the SCREW OS desktop.", true);
    });
  }
  if (one && !first.enterable && first.ext == "zip" && real) {
    m->addAction("Extract here", this, [this, loc1] {
      const QFileInfo fi(loc1);
      extractArchive(loc1, {}, fi.absolutePath() + "/" + fi.completeBaseName());
    });
    m->addAction("Extract to…", this, [this, loc1] {
      const QString dest = folderHook ? folderHook("Extract to") : askText("Extract", "Extract to this folder:", QFileInfo(loc1).absolutePath() + "/" + QFileInfo(loc1).completeBaseName());
      if (!dest.isEmpty()) extractArchive(loc1, {}, dest);
    });
  }
  m->addSeparator();
  QStringList clip;
  bool cut = false;
  const bool writable = canWriteHere();
  m->addAction("Cut", this, [this] { copySelection(true); })->setEnabled(real && writable);
  m->addAction("Copy", this, [this] { copySelection(false); })->setEnabled(real);
  if (one && first.enterable && real)
    m->addAction("Paste into folder", this, [this, loc1] {
      QStringList p;
      bool c = false;
      if (readClipboard(&p, &c)) {
        TransferJob j;
        j.kind = c ? TransferJob::Move : TransferJob::Copy;
        transferTo(p, loc1, c ? Qt::MoveAction : Qt::CopyAction);
      }
    })->setEnabled(readClipboard(&clip, &cut));
  m->addAction("Copy path", this, [this] { copyPathText(false); })->setEnabled(real);
  m->addSeparator();
  m->addAction("Rename", this, [this] { renameSelected(); })->setEnabled(one && real && writable);
  m->addAction("Compress to ZIP file", this, [this] { compressSelected(); })->setEnabled(real);
  m->addAction("Send by email…", this, [this] { sendByEmail(); })->setEnabled(real && !QStandardPaths::findExecutable("xdg-email").isEmpty());
  m->addSeparator();
  m->addAction("Move to Recycle Bin", this, [this] { deleteSelected(false); })->setEnabled(real && writable);
  m->addAction("Delete permanently…", this, [this] { deleteSelected(true); })->setEnabled(real && writable);
  m->addSeparator();
  m->addAction("Properties", this, [this] { showProperties(); });
  return m;
}

void ExplorerWindow::showItemMenu(const QPoint& pos) { popup(buildContextMenu(true), pos); }

}  // namespace screw::explorer_app
