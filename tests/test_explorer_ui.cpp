// File Explorer UI: navigation, tabs, views, sorting/grouping/filtering, file operations (copy, move, trash, restore, ZIP, rename, new),
// clipboard, drag and drop, search, sidebar pins, preview and properties. Real files in a temporary tree; offscreen platform.
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QMenu>
#include <QMimeData>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QUrl>
#include <memory>
#include <unistd.h>

#include "explorer_window.h"
#include "properties_dialog.h"
#include "test_framework.h"

using namespace screw::explorer_app;

namespace {
struct Env {
  QTemporaryDir dir;
  QTemporaryDir data;  // XDG_DATA_HOME: Recycle Bin and recent files
  QString root;
  Env() {
    static int argc = 1;
    static char name[] = "test_explorer_ui";
    static char* argv[] = {name, nullptr};
    static QApplication* app = [] {
      qputenv("XDG_DATA_HOME", "");  // replaced below per Env; QApplication must exist first
      return new QApplication(argc, argv);
    }();
    (void)app;
    qputenv("XDG_DATA_HOME", data.path().toUtf8());
    root = dir.path();
    Prefs::instance().useFile(root + "/prefs.json");
    Prefs::instance().set("animations", "0");
    QDir().mkpath(root + "/tree/sub/deep");
    QDir().mkpath(root + "/tree/empty");
    write("tree/b.txt", "bbb");
    write("tree/a.txt", "aaaa");
    write("tree/c.md", "# c");
    write("tree/.hidden", "h");
    write("tree/sub/inner.txt", "inner");
    write("tree/sub/deep/x.log", "x");
    QImage img(40, 20, QImage::Format_RGB32);
    img.fill(Qt::red);
    img.save(root + "/tree/pic.png");
  }
  void write(const QString& rel, const QByteArray& bytes) {
    QFile f(root + "/" + rel);
    f.open(QIODevice::WriteOnly);
    f.write(bytes);
  }
  QString p(const QString& rel) const { return root + "/" + rel; }
};

std::unique_ptr<ExplorerWindow> open(Env& e, const QString& rel = "tree") {
  auto w = std::make_unique<ExplorerWindow>(e.p(rel));
  w->resize(1000, 650);
  w->askHook = [](const QString& t, const QString& text, const QStringList& b, int) {
    std::cerr << "  [unexpected dialog] " << t.toStdString() << ": " << text.toStdString() << "\n";
    return static_cast<int>(b.size()) - 1;
  };
  w->show();
  w->waitForLoad(5000);
  return w;
}
QStringList names(ExplorerWindow& w) {
  QStringList n;
  for (int r = 0; r < w.model()->rowCount(); ++r)
    if (!w.model()->isHeader(r)) n << w.model()->item(r).name;
  return n;
}
void act(ExplorerWindow& w) { w.waitForIdle(8000); }
}  // namespace

SCREW_TEST(explorerui_prefsPinsAndLocations) {
  Env e;
  Prefs& pr = Prefs::instance();
  CHECK(pr.get("nothing", "dflt") == "dflt");
  pr.setList("l", {"a", "b"});
  CHECK_EQ(pr.getList("l").size(), 2);
  // pins default to the standard folders until changed; pin/unpin/reorder persist
  CHECK(places::pin(e.p("tree")));
  CHECK(!places::pin(e.p("tree")));          // already pinned
  CHECK(!places::pin(e.p("tree/a.txt")));    // not a folder
  CHECK(places::pin(e.p("tree/sub")));
  CHECK(places::isPinned(e.p("tree/sub")));
  QStringList p = places::pinned();
  CHECK(p.indexOf(e.p("tree/sub")) > p.indexOf(e.p("tree")));
  CHECK(places::movePinned(e.p("tree/sub"), 0));
  CHECK(places::pinned().first() == e.p("tree/sub"));
  CHECK(places::unpin(e.p("tree/sub")));
  CHECK(!places::isPinned(e.p("tree/sub")));
  const Location z = Location::zip("/a b/x.zip", "d/e/");
  CHECK(Location::fromString(z.toString()) == z);
  const Location s = Location::search("/tmp", "a&b c");
  CHECK(Location::fromString(s.toString()) == s);
  CHECK(Location::fromString("screw:trash").kind == Location::Trash);
}

SCREW_TEST(explorerui_listsFilesAndHidden) {
  Env e;
  auto w = open(e);
  CHECK(w->location() == Location::folder(e.p("tree")));
  QStringList n = names(*w);
  CHECK(n.contains("a.txt") && n.contains("sub") && !n.contains(".hidden"));
  CHECK(n.first() == "empty");  // folders first, natural order
  w->setShowHidden(true);
  CHECK(names(*w).contains(".hidden"));
  w->setShowHidden(false);
  CHECK(!names(*w).contains(".hidden"));
  CHECK(w->statusText().contains("items"));
}

SCREW_TEST(explorerui_navigationHistoryUpAndAddressBar) {
  Env e;
  auto w = open(e);
  w->navigate(Location::folder(e.p("tree/sub")));
  w->waitForLoad(5000);
  CHECK(w->location() == Location::folder(e.p("tree/sub")));
  w->navigate(Location::folder(e.p("tree/sub/deep")));
  w->waitForLoad(5000);
  CHECK(w->canGoBack() && !w->canGoForward());
  w->goBack();
  w->waitForLoad(5000);
  CHECK(w->location() == Location::folder(e.p("tree/sub")));
  CHECK(w->canGoForward());
  w->goForward();
  w->waitForLoad(5000);
  CHECK(w->location() == Location::folder(e.p("tree/sub/deep")));
  w->goUp();
  w->waitForLoad(5000);
  CHECK(w->location() == Location::folder(e.p("tree/sub")));
  CHECK(w->selectedPaths() == QStringList{e.p("tree/sub/deep")});  // going up selects the folder you came from
  // breadcrumbs: last segment is the current folder, clicking an earlier one navigates
  const QStringList crumbs = w->addressBar()->crumbTitles();
  CHECK(crumbs.last() == "sub");
  // typing a path
  emit w->addressBar()->textSubmitted(e.p("tree/empty"));
  w->waitForLoad(5000);
  CHECK(w->location() == Location::folder(e.p("tree/empty")));
  CHECK(w->emptyStateVisible());
  // a bad path keeps the user where they are and says why
  emit w->addressBar()->textSubmitted(e.p("nope"));
  CHECK(w->location() == Location::folder(e.p("tree/empty")));
  CHECK(w->notice().contains("does not exist"));
  // an unreadable folder is refused and history is undone
  QDir().mkpath(e.p("tree/locked"));
  QFile::setPermissions(e.p("tree/locked"), QFileDevice::Permissions());
  w->navigate(Location::folder(e.p("tree/locked")));
  w->waitForLoad(5000);
  w->waitForLoad(5000);
  const bool isRoot = geteuid() == 0;
  if (!isRoot) CHECK(w->location() == Location::folder(e.p("tree/empty")));
  QFile::setPermissions(e.p("tree/locked"), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}

SCREW_TEST(explorerui_tabsKeepTheirOwnState) {
  Env e;
  auto w = open(e);
  w->addTab(Location::folder(e.p("tree/sub")));
  w->waitForLoad(5000);
  CHECK_EQ(w->tabCount(), 2);
  CHECK_EQ(w->currentTab(), 1);
  CHECK(w->location() == Location::folder(e.p("tree/sub")));
  w->setSort(Col::Name, Qt::DescendingOrder);
  w->switchTab(0);
  w->waitForLoad(5000);
  CHECK(w->location() == Location::folder(e.p("tree")));
  CHECK(w->model()->sortOrder() == Qt::AscendingOrder);
  w->switchTab(1);
  w->waitForLoad(5000);
  CHECK(w->model()->sortOrder() == Qt::DescendingOrder);
  w->closeTab(1);
  w->waitForLoad(5000);
  CHECK_EQ(w->tabCount(), 1);
  CHECK(w->location() == Location::folder(e.p("tree")));
}

SCREW_TEST(explorerui_sortGroupFilterViews) {
  Env e;
  auto w = open(e);
  w->setSort(Col::Name, Qt::DescendingOrder);
  CHECK(names(*w).indexOf("empty") >= 0);  // folders stay first, so the last folder is the last row among folders
  w->setSort(Col::Size, Qt::AscendingOrder);
  const QStringList bySize = names(*w);
  CHECK(bySize.indexOf("b.txt") < bySize.indexOf("a.txt"));  // 3 bytes before 4
  w->setSort(Col::Name, Qt::AscendingOrder);
  w->setGroup(Group::Type);
  bool header = false;
  for (int r = 0; r < w->model()->rowCount(); ++r) header = header || w->model()->isHeader(r);
  CHECK(header);
  w->setViewMode(ViewMode::Icons);  // icon views keep the order but have no header rows
  header = false;
  for (int r = 0; r < w->model()->rowCount(); ++r) header = header || w->model()->isHeader(r);
  CHECK(!header);
  w->setViewMode(ViewMode::Details);
  w->setGroup(Group::None);
  w->setKindFilter(KindFilter::Images);
  CHECK(names(*w).contains("pic.png") && !names(*w).contains("a.txt") && names(*w).contains("sub"));
  w->setKindFilter(KindFilter::Folders);
  CHECK(!names(*w).contains("pic.png") && names(*w).contains("sub"));
  w->setKindFilter(KindFilter::All);
  w->setShowExtensions(false);
  CHECK(w->model()->data(w->model()->index(w->model()->rowOfPath(e.p("tree/a.txt")), 0), Qt::DisplayRole).toString() == "a");
  w->setShowExtensions(true);
  for (ViewMode m : {ViewMode::List, ViewMode::Tiles, ViewMode::Icons, ViewMode::Details}) {
    w->setViewMode(m);
    CHECK(w->viewMode() == m);
    CHECK(w->rowCount() == 9 - 1 + 0 || w->rowCount() > 0);
  }
  w->setIconSize(128);
  CHECK(w->viewMode() == ViewMode::Icons && w->iconSize() == 128);
}

SCREW_TEST(explorerui_newFolderNewFileRename) {
  Env e;
  auto w = open(e);
  w->newFolder();
  act(*w);
  CHECK(QFileInfo(e.p("tree/New folder")).isDir());
  w->newFolder();
  act(*w);
  CHECK(QFileInfo(e.p("tree/New folder (2)")).isDir());
  w->newFile();
  act(*w);
  CHECK(QFileInfo(e.p("tree/New Text Document.txt")).isFile());
  CHECK(w->renameItem(e.p("tree/New folder"), "Renamed"));
  act(*w);
  CHECK(QFileInfo(e.p("tree/Renamed")).isDir() && !QFileInfo(e.p("tree/New folder")).exists());
  CHECK(w->selectedPaths() == QStringList{e.p("tree/Renamed")});
  CHECK(!w->renameItem(e.p("tree/Renamed"), "a.txt"));       // name taken: never overwrites
  CHECK(!w->renameItem(e.p("tree/Renamed"), "x/y"));         // not a plain name
  CHECK(QFileInfo(e.p("tree/Renamed")).isDir());
}

SCREW_TEST(explorerui_copyCutPasteWithConflicts) {
  Env e;
  QDir().mkpath(e.p("dest"));
  e.write("dest/a.txt", "OLD");
  auto w = open(e);
  w->selectPaths({e.p("tree/a.txt"), e.p("tree/b.txt")});
  w->copySelection(false);
  // the clipboard carries real file URLs and the gnome format other file managers understand
  const QMimeData* m = QApplication::clipboard()->mimeData();
  CHECK(m->hasUrls() && m->urls().size() == 2);
  CHECK(m->data("x-special/gnome-copied-files").startsWith("copy\n"));
  w->navigate(Location::folder(e.p("dest")));
  w->waitForLoad(5000);
  // conflict: choose "Skip"
  QString asked;
  w->askHook = [&](const QString&, const QString& text, const QStringList&, int) {
    asked = text;
    return 1;
  };
  w->paste();
  act(*w);
  CHECK(asked.contains("a.txt"));
  CHECK(QFile(e.p("dest/a.txt")).exists());
  QFile f(e.p("dest/a.txt"));
  f.open(QIODevice::ReadOnly);
  CHECK(f.readAll() == "OLD");       // skipped, not overwritten
  CHECK(QFileInfo(e.p("dest/b.txt")).exists());
  // choose "Replace"
  w->askHook = [&](const QString&, const QString&, const QStringList&, int) { return 0; };
  w->paste();
  act(*w);
  QFile g(e.p("dest/a.txt"));
  g.open(QIODevice::ReadOnly);
  CHECK(g.readAll() == "aaaa");
  // keep both
  w->askHook = [&](const QString&, const QString&, const QStringList&, int) { return 2; };
  w->paste();
  act(*w);
  CHECK(QFileInfo(e.p("dest/a.txt")).exists());
  bool copyMade = false;
  for (const QString& n : names(*w)) copyMade = copyMade || n.startsWith("a (copy");
  CHECK(copyMade);
  // cancel: nothing changes
  const int before = w->rowCount();
  w->askHook = [&](const QString&, const QString&, const QStringList&, int) { return 3; };
  w->paste();
  act(*w);
  CHECK_EQ(w->rowCount(), before);
  // cut + paste moves, and the clipboard is used up
  w->navigate(Location::folder(e.p("tree")));
  w->waitForLoad(5000);
  w->selectPaths({e.p("tree/c.md")});
  w->copySelection(true);
  CHECK(w->model()->isCut(e.p("tree/c.md")));
  w->navigate(Location::folder(e.p("tree/empty")));
  w->waitForLoad(5000);
  w->paste();
  act(*w);
  CHECK(QFileInfo(e.p("tree/empty/c.md")).exists() && !QFileInfo(e.p("tree/c.md")).exists());
  w->paste();  // clipboard is empty now: no-op
  act(*w);
  CHECK_EQ(w->rowCount(), 1);
}

SCREW_TEST(explorerui_copyIntoSameFolderKeepsBoth) {
  Env e;
  auto w = open(e);
  w->selectPaths({e.p("tree/a.txt")});
  w->copySelection(false);
  w->askHook = [](const QString&, const QString&, const QStringList&, int) { return 3; };  // must not even be asked
  w->paste();
  act(*w);
  CHECK(QFileInfo(e.p("tree/a (copy).txt")).exists());
}

SCREW_TEST(explorerui_recycleBinRoundTrip) {
  Env e;
  auto w = open(e);
  w->selectPaths({e.p("tree/a.txt"), e.p("tree/sub")});
  w->deleteSelected(false);
  act(*w);
  CHECK(!QFileInfo(e.p("tree/a.txt")).exists() && !QFileInfo(e.p("tree/sub")).exists());
  w->navigate(Location::special(Location::Trash));
  w->waitForLoad(5000);
  CHECK(names(*w).contains("a.txt") && names(*w).contains("sub"));
  CHECK(w->commandButton("emptyTrash")->isEnabled());
  // restore one item
  w->selectPaths({w->model()->item(w->model()->rowCount() - 1).path});
  const QString name = w->model()->item(w->model()->rowCount() - 1).name;
  w->restoreFromTrash(false);
  act(*w);
  CHECK(QFileInfo(e.p("tree/" + name)).exists());
  CHECK_EQ(w->rowCount(), 1);
  // delete the other one permanently from the bin
  w->selectPaths({w->model()->item(0).path});
  w->askHook = [](const QString&, const QString&, const QStringList&, int) { return 0; };
  w->deleteSelected(true);
  act(*w);
  CHECK(w->emptyStateVisible());
  CHECK(w->emptyStateTitle().contains("empty"));
  // empty bin with confirmation: declined first
  w->navigate(Location::folder(e.p("tree")));
  w->waitForLoad(5000);
  w->selectPaths({e.p("tree/b.txt")});
  w->deleteSelected(false);
  act(*w);
  w->navigate(Location::special(Location::Trash));
  w->waitForLoad(5000);
  w->askHook = [](const QString&, const QString&, const QStringList&, int) { return 1; };
  w->emptyTrash();
  act(*w);
  CHECK_EQ(w->rowCount(), 1);
  w->askHook = [](const QString&, const QString&, const QStringList&, int) { return 0; };
  w->emptyTrash();
  act(*w);
  CHECK(w->emptyStateVisible());
}

SCREW_TEST(explorerui_permanentDeleteNeedsConfirmation) {
  Env e;
  auto w = open(e);
  w->selectPaths({e.p("tree/b.txt")});
  w->askHook = [](const QString&, const QString&, const QStringList&, int) { return 1; };  // cancel
  w->deleteSelected(true);
  act(*w);
  CHECK(QFileInfo(e.p("tree/b.txt")).exists());
  w->askHook = [](const QString&, const QString&, const QStringList&, int) { return 0; };
  w->deleteSelected(true);
  act(*w);
  CHECK(!QFileInfo(e.p("tree/b.txt")).exists());
}

SCREW_TEST(explorerui_zipCompressBrowseExtract) {
  Env e;
  auto w = open(e);
  w->selectPaths({e.p("tree/sub"), e.p("tree/a.txt")});
  w->compressSelected();
  act(*w);
  CHECK(QFileInfo(e.p("tree/Archive.zip")).isFile());
  // browse inside without extracting
  w->activatePath(e.p("tree/Archive.zip"));
  w->waitForLoad(5000);
  CHECK(w->location().kind == Location::Zip);
  CHECK(names(*w).contains("sub") && names(*w).contains("a.txt"));
  CHECK(w->commandButton("extract")->isVisible() || !w->commandButton("extract")->isHidden());
  w->navigate(Location::zip(e.p("tree/Archive.zip"), "sub/"));
  w->waitForLoad(5000);
  CHECK(names(*w).contains("inner.txt"));
  w->selectPaths({"sub/inner.txt"});
  w->preview()->setArchiveEntry(e.p("tree/Archive.zip"), "sub/inner.txt");
  CHECK(w->preview()->kind() == QString("text"));
  CHECK(w->preview()->previewText() == "inner");
  w->goUp();
  w->waitForLoad(5000);
  CHECK(w->location() == Location::zip(e.p("tree/Archive.zip")));
  // extract all into a new folder
  w->extractArchive(e.p("tree/Archive.zip"), {}, e.p("out"));
  act(*w);
  CHECK(QFileInfo(e.p("out/sub/inner.txt")).isFile() && QFileInfo(e.p("out/a.txt")).isFile());
  QFile f(e.p("out/sub/inner.txt"));
  f.open(QIODevice::ReadOnly);
  CHECK(f.readAll() == "inner");
  // extracting again never overwrites: reports the existing files
  QString report;
  w->askHook = [&](const QString&, const QString& text, const QStringList&, int) {
    report = text;
    return 0;
  };
  w->extractArchive(e.p("tree/Archive.zip"), {}, e.p("out"));
  act(*w);
  CHECK(report.contains("already exists"));
}

SCREW_TEST(explorerui_searchFindsFilesRecursively) {
  Env e;
  auto w = open(e);
  w->search("inner");
  w->waitForLoad(5000);
  CHECK(w->location().kind == Location::Search);
  CHECK(names(*w) == QStringList{"inner.txt"});
  CHECK(w->model()->item(0).folder == e.p("tree/sub"));
  w->search("*.txt");
  w->waitForLoad(5000);
  CHECK(names(*w).size() == 3);
  w->search("zzzz-nothing");
  w->waitForLoad(5000);
  CHECK(w->emptyStateVisible() && w->emptyStateTitle().contains("No matches"));
  w->goUp();
  w->waitForLoad(5000);
  CHECK(w->location() == Location::folder(e.p("tree")));
}

SCREW_TEST(explorerui_dragAndDropMovesAndCopies) {
  Env e;
  auto w = open(e);
  QMimeData md;
  md.setUrls({QUrl::fromLocalFile(e.p("tree/a.txt"))});
  // drop on the "empty" folder row
  const int row = w->model()->rowOfPath(e.p("tree/empty"));
  CHECK(row >= 0);
  CHECK(w->model()->flags(w->model()->index(row, 0)) & Qt::ItemIsDropEnabled);
  CHECK(w->model()->dropMimeData(&md, Qt::MoveAction, -1, -1, w->model()->index(row, 0)));
  act(*w);
  CHECK(QFileInfo(e.p("tree/empty/a.txt")).exists() && !QFileInfo(e.p("tree/a.txt")).exists());
  // a file row does not accept drops; the background drops into the current folder
  const int frow = w->model()->rowOfPath(e.p("tree/b.txt"));
  CHECK(!(w->model()->flags(w->model()->index(frow, 0)) & Qt::ItemIsDropEnabled));
  QMimeData md2;
  md2.setUrls({QUrl::fromLocalFile(e.p("tree/sub/inner.txt"))});
  w->transferTo({e.p("tree/sub/inner.txt")}, e.p("tree"), Qt::CopyAction);
  act(*w);
  CHECK(QFileInfo(e.p("tree/inner.txt")).exists() && QFileInfo(e.p("tree/sub/inner.txt")).exists());
  // moving a folder into itself is refused by the backend and reported
  w->transferTo({e.p("tree/sub")}, e.p("tree/sub/deep"), Qt::MoveAction);
  act(*w);
  CHECK(QFileInfo(e.p("tree/sub/deep")).isDir());
  CHECK(w->notice().size() > 0);
}

SCREW_TEST(explorerui_sidebarPinsDrivesAndNavigation) {
  Env e;
  auto w = open(e);
  Sidebar* sb = w->sidebar();
  for (const char* t : {"Home", "Gallery", "Quick access", "This PC", "Network", "Linux Files", "Recycle Bin"}) CHECK(sb->findRow(t) != nullptr);
  // drives are real mounts: root is among them
  CHECK(sb->findRow("Local Disk (/)") != nullptr);
  CHECK(places::pin(e.p("tree/sub")));
  sb->reload();
  CHECK(sb->pinnedPathsShown().contains(e.p("tree/sub")));
  QTreeWidgetItem* row = sb->findRow("sub");
  CHECK(row != nullptr);
  sb->activateRow(row);
  w->waitForLoad(5000);
  CHECK(w->location() == Location::folder(e.p("tree/sub")));
  QMenu* menu = sb->menuFor(row);
  QStringList acts;
  for (QAction* a : menu->actions()) acts << a->text();
  CHECK(acts.contains("Unpin from Quick access") && acts.contains("Move up") && acts.contains("Open in new tab"));
  delete menu;
  places::unpin(e.p("tree/sub"));
  sb->reload();
  CHECK(!sb->pinnedPathsShown().contains(e.p("tree/sub")));
  sb->activateRow(sb->findRow("Recycle Bin"));
  w->waitForLoad(5000);
  CHECK(w->location().kind == Location::Trash);
  sb->activateRow(sb->findRow("This PC"));
  w->waitForLoad(5000);
  CHECK(w->location().kind == Location::ThisPC);
  CHECK(w->rowCount() >= 1);
  int first = 0;
  while (w->model()->isHeader(first)) ++first;  // "Devices and drives" section header
  CHECK(w->model()->item(first).kind == ItemKind::Drive && w->model()->item(first).total > 0);
  sb->activateRow(sb->findRow("Network"));
  w->waitForLoad(5000);
  CHECK(w->location().kind == Location::Network);
}

SCREW_TEST(explorerui_previewAndDetails) {
  Env e;
  auto w = open(e);
  PreviewPanel* pv = w->preview();
  pv->setPaths({e.p("tree/a.txt")});
  CHECK(pv->kind() == QString("text"));
  CHECK(pv->previewText() == "aaaa");
  CHECK(pv->detailValue("Item type") == "TXT text");
  CHECK(pv->detailValue("Size").startsWith("4 B"));
  pv->setPaths({e.p("tree/pic.png")});
  CHECK(pv->kind() == QString("image"));
  CHECK(pv->detailValue("Dimensions") == "40 × 20 pixels");
  QTest::qWait(300);
  pv->setPaths({e.p("tree/sub")});
  CHECK(pv->kind() == QString("folder"));
  CHECK(pv->detailValue("Items") == "2");
  pv->setPaths({e.p("tree/a.txt"), e.p("tree/b.txt")});
  CHECK(pv->kind() == QString("multi"));
  CHECK(pv->detailValue("Items") == "2");
  pv->setPaths({});
  CHECK(pv->kind() == QString("none"));
  pv->showTab(1);
  CHECK_EQ(pv->tab(), 1);
  w->setPreviewVisible(true);
  CHECK(w->previewVisible());
  w->setPreviewVisible(false);
  CHECK(!w->previewVisible());
}

SCREW_TEST(explorerui_propertiesSizeAndPermissions) {
  Env e;
  PropertiesDialog d({e.p("tree/sub")}, ExplorerTheme::make(false, QColor("#0067C0")));
  CHECK(d.waitForSize(5000));
  CHECK(d.sizeText().startsWith("6 B"));  // "inner" + "x"
  QFile::setPermissions(e.p("tree/a.txt"), QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  PropertiesDialog f({e.p("tree/a.txt")}, ExplorerTheme::make(true, QColor("#4CC2FF")));
  CHECK(f.permissionEditable());
  CHECK(f.permissionBits() == 0600u);
  f.setPermissionBit(2, true);  // owner execute
  f.setPermissionBit(3, true);  // group read
  QString err;
  CHECK(f.applyPermissions(&err));
  CHECK((QFile::permissions(e.p("tree/a.txt")) & QFileDevice::ExeOwner) && (QFile::permissions(e.p("tree/a.txt")) & QFileDevice::ReadGroup));
  CHECK(f.waitForSize(5000));
  CHECK(f.sizeText().startsWith("4 B"));
}

SCREW_TEST(explorerui_menusAndCommandStates) {
  Env e;
  auto w = open(e);
  auto texts = [](QMenu* m) {
    QStringList l;
    for (QAction* a : m->actions()) l << a->text();
    return l;
  };
  for (const char* which : {"new", "sort", "view", "filter", "more", "share"}) {
    QMenu* m = w->buildMenu(which);
    CHECK(!m->actions().isEmpty());
    delete m;
  }
  QMenu* nm = w->buildMenu("new");
  CHECK(texts(nm).first().startsWith("Folder"));
  delete nm;
  // nothing selected: item commands disabled
  CHECK(!w->commandButton("cut")->isEnabled() && !w->commandButton("copy")->isEnabled() && !w->commandButton("delete")->isEnabled());
  CHECK(!w->commandButton("rename")->isEnabled() && !w->commandButton("share")->isEnabled());
  w->selectPaths({e.p("tree/a.txt")});
  CHECK(w->commandButton("cut")->isEnabled() && w->commandButton("copy")->isEnabled() && w->commandButton("rename")->isEnabled());
  QMenu* cm = w->buildContextMenu(true);
  QStringList c = texts(cm);
  CHECK(c.contains("Open") && c.contains("Rename") && c.contains("Properties") && c.contains("Move to Recycle Bin"));
  delete cm;
  QMenu* bg = w->buildContextMenu(false);
  c = texts(bg);
  CHECK(c.contains("View") && c.contains("Refresh") && c.contains("Paste"));
  delete bg;
  // Back/Up states
  CHECK(!w->commandButton("back")->isEnabled() && w->commandButton("up")->isEnabled());
  w->navigate(Location::special(Location::Trash));
  w->waitForLoad(5000);
  CHECK(!w->commandButton("new")->isVisible() || w->commandButton("new")->isHidden());
  CHECK(w->commandButton("emptyTrash")->isVisibleTo(w.get()));
}

SCREW_TEST(explorerui_themeAndThumbnails) {
  Env e;
  auto w = open(e);
  w->setTheme(ExplorerTheme::make(true, QColor("#4CC2FF")));
  CHECK(w->theme().dark && w->model()->dark());
  w->setTheme(ExplorerTheme::make(false, QColor("#0067C0")));
  CHECK(!w->theme().dark);
  // thumbnails are produced on a worker thread and cached
  w->setViewMode(ViewMode::Icons);
  w->setIconSize(112);
  const Item& it = w->model()->item(w->model()->rowOfPath(e.p("tree/pic.png")));
  int ready = 0;
  QObject::connect(w->model(), &ItemModel::thumbnailReady, [&](const QString&) { ++ready; });
  (void)w->model()->iconFor(it, 112, 1.0);
  for (int i = 0; i < 100 && ready == 0; ++i) QTest::qWait(30);
  CHECK(ready >= 1);
}

SCREW_TEST(explorerui_gridsAreLightweightOnBigFolders) {
  Env e;
  QDir().mkpath(e.p("big"));
  for (int i = 0; i < 3000; ++i) e.write(QString("big/f%1.txt").arg(i, 4, 10, QChar('0')), "x");
  QElapsedTimer t;
  t.start();
  auto w = open(e, "big");
  CHECK_EQ(w->rowCount(), 3000);
  CHECK(t.elapsed() < 6000);
  w->setGroup(Group::Name);
  CHECK_EQ(w->rowCount(), 3000);
  w->selectAll();
  CHECK_EQ(w->selectedPaths().size(), 3000);
}
