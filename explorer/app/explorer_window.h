#pragma once

#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QPointer>
#include <QSet>
#include <QWidget>
#include <atomic>
#include <functional>
#include <memory>

#include "address_bar.h"
#include "explorer_state.h"
#include "explorer_theme.h"
#include "file_views.h"
#include "item_loader.h"
#include "item_model.h"
#include "preview_panel.h"
#include "sidebar.h"
#include "transfer.h"

class QLabel;
class QLineEdit;
class QMenu;
class QProgressBar;
class QSlider;
class QSplitter;
class QStackedWidget;
class QTabBar;
class QToolButton;
class QPropertyAnimation;
class QTimer;
class QGraphicsOpacityEffect;

namespace screw::explorer_app {

/// Things the Explorer needs from whoever hosts it (the desktop shell). Every member is optional; without them the Explorer works as a
/// stand-alone program (new windows are created directly, Settings and Terminal buttons explain that they are unavailable).
struct ExplorerHost {
  std::function<void(const Location&)> openNewWindow;
  std::function<void(const QString& path)> openTerminal;
  std::function<void()> openSettings;  ///< Opens Settings > File Explorer.
};

/// SCREW OS File Explorer: tabs, sidebar, breadcrumb address bar, command bar, five view modes, preview/details pane, ZIP browsing,
/// Recycle Bin, transfers on worker threads. File operations go through screw::explorer (copy/move/trash/delete with safety rules).
class ExplorerWindow : public QWidget {
  Q_OBJECT
 public:
  explicit ExplorerWindow(const QString& start = QString(), QWidget* parent = nullptr);
  ~ExplorerWindow() override;

  void setHost(const ExplorerHost& h) { host_ = h; }
  void setTheme(const ExplorerTheme& t);
  const ExplorerTheme& theme() const { return theme_; }

  // ---- navigation
  Location location() const;
  void navigate(const Location& loc);
  void goBack();
  void goForward();
  void goUp();
  void refresh();
  bool canGoBack() const;
  bool canGoForward() const;
  void search(const QString& text);
  // ---- tabs
  int tabCount() const;
  int currentTab() const;
  void addTab(const Location& loc, bool activate = true);
  void closeTab(int index);
  void switchTab(int index);
  // ---- views
  void setViewMode(ViewMode m);
  ViewMode viewMode() const { return mode_; }
  void setIconSize(int px);
  int iconSize() const { return iconPx_; }
  void setSort(Col c, Qt::SortOrder o);
  void setGroup(Group g);
  void setKindFilter(KindFilter f);
  void setShowHidden(bool on);
  void setShowExtensions(bool on);
  void setPreviewVisible(bool on);
  bool previewVisible() const;
  // ---- items and operations
  int rowCount() const;  ///< Items shown (without group headers).
  QStringList selectedPaths() const;
  void selectPaths(const QStringList& paths);
  void selectAll();
  void invertSelection();
  void activatePath(const QString& path);  ///< Same as double-clicking it.
  void copySelection(bool cut);
  void paste();
  void newFolder();
  void newFile();
  void renameSelected();
  bool renameItem(const QString& path, const QString& newName);
  void deleteSelected(bool permanent);
  void compressSelected();
  void extractArchive(const QString& archive, const QStringList& names, const QString& destination);
  void restoreFromTrash(bool all);
  void emptyTrash();
  void showProperties();
  void transferTo(const QStringList& paths, const QString& destination, Qt::DropAction action);
  /// Waits for running file operations (tests).
  bool waitForIdle(int ms);
  bool waitForLoad(int ms);

  // ---- parts, for tests and for the shell
  ItemModel* model() const { return model_; }
  Sidebar* sidebar() const { return sidebar_; }
  AddressBar* addressBar() const { return address_; }
  PreviewPanel* preview() const { return preview_; }
  TransferManager* transfers() const { return transfers_; }
  QString statusText() const;
  QString notice() const { return noticeText_; }
  /// Programmatic access to a command-bar button or menu (tests): nullptr if missing.
  QToolButton* commandButton(const QString& objectName) const;
  QMenu* buildMenu(const QString& which);  ///< "new", "sort", "view", "filter", "more", "share"; caller owns it.
  QMenu* buildContextMenu(bool onItem);
  bool emptyStateVisible() const;
  QString emptyStateTitle() const;
  bool loading() const { return loading_; }
  /// Ask-user hooks, replaced by tests so no modal dialog blocks them.
  std::function<int(const QString& title, const QString& text, const QStringList& buttons, int def)> askHook;
  std::function<QString(const QString& title, const QString& label, const QString& def)> inputHook;
  std::function<QString(const QString& title)> folderHook;

 signals:
  void locationChanged(const screw::explorer_app::Location& loc);
  void titleChanged(const QString& title);
  void loaded();

 protected:
  void keyPressEvent(QKeyEvent* e) override;
  void closeEvent(QCloseEvent* e) override;
  bool eventFilter(QObject* o, QEvent* e) override;
  void resizeEvent(QResizeEvent* e) override;

 private:
  struct Tab {
    Location loc;
    QVector<Location> back, fwd;
    Col sortCol = Col::Name;
    Qt::SortOrder sortOrder = Qt::AscendingOrder;
    Group group = Group::None;
    bool groupSet = false;
    ViewMode mode = ViewMode::Details;
    int iconPx = 20;
    QStringList selection;
  };

  void buildUi();
  void buildCommandBar(QLayout* host);
  void installShortcuts();
  void applyTheme();
  void updateIcons();
  void updateCommands();
  void updateStatus();
  void updateTabTitle(int i);
  void applyViewMode(bool animate);
  void configureColumns();
  QAbstractItemView* activeView() const;
  void load(bool keepSelection);
  void onLoaded(int gen, const LoadResult& r, bool keepSelection);
  void showState(const QString& title, const QString& hint, bool error);
  void fadeIn();
  void notify(const QString& text, bool error = false);
  void pushHistory(const Location& next);
  void onActivated(const QModelIndex& idx);
  void showItemMenu(const QPoint& globalPos);
  void showBackgroundMenu(const QPoint& globalPos);
  void popup(QMenu* m, const QPoint& pos);
  void addOpenWithMenus(QMenu& menu, const QString& path);
  void fillMenu(const QString& which, QMenu* m);
  void openWithDefault(const QString& path);
  void startJob(TransferJob job);
  void onJobFinished(const TransferResult& r);
  bool resolveConflicts(const QStringList& sources, const QString& dest, bool move, screw::explorer::ConflictPolicy* policy, QStringList* effective);
  QString uniqueName(const QString& dir, const QString& base, const QString& ext = {}) const;
  int ask(const QString& title, const QString& text, const QStringList& buttons, int def = 0);
  QString askText(const QString& title, const QString& label, const QString& def);
  QString dropFolderFor(const Location& l) const;
  void applyWatch();
  void writeClipboard(const QStringList& paths, bool cut);
  bool readClipboard(QStringList* paths, bool* cut) const;
  Item selectedItem() const;
  QVector<Item> selectedItems() const;
  void copyPathText(bool asUrl);
  void sendByEmail();
  void saveTabState();
  void restoreTabState();
  QString currentFolder() const;  ///< Folder that new items/paste go to, or empty.
  bool canWriteHere() const;

  ExplorerHost host_;
  ExplorerTheme theme_;
  ItemModel* model_;
  Sidebar* sidebar_;
  AddressBar* address_;
  PreviewPanel* preview_;
  TransferManager* transfers_;
  TransferPanel* transferPanel_;
  QTabBar* tabBar_;
  QToolButton* newTabBtn_;
  QToolButton *back_, *fwd_, *up_, *refresh_;
  QLineEdit* searchBox_;
  QSplitter* splitter_;
  QStackedWidget* viewStack_;
  FileTree* tree_;
  FileList* list_;
  FileDelegate *treeDelegate_, *listDelegate_;
  HoverFader *treeHover_, *listHover_;
  QWidget* statePage_;
  QLabel *stateIcon_, *stateTitle_, *stateHint_;
  QToolButton* stateRetry_;
  QProgressBar* loadBar_;
  QLabel* notice_;
  QTimer* noticeTimer_;
  QLabel *statusLeft_, *statusRight_;
  QSlider* zoom_;
  QWidget* contentCard_;
  QGraphicsOpacityEffect* fade_;
  QPropertyAnimation* fadeAnim_;
  QHash<QString, QToolButton*> cmd_;
  QHash<QString, QAction*> acts_;
  QToolButton *btnDetails_ = nullptr, *btnIcons_ = nullptr;
  QWidget* commandBar_;
  QFileSystemWatcher* watcher_;
  QTimer *watchTimer_, *loadingTimer_;

  QVector<Tab> tabs_;
  int cur_ = 0;
  ViewMode mode_ = ViewMode::Details;
  int iconPx_ = 20;
  bool syncing_ = false;
  bool loading_ = false;
  bool stateShown_ = false;
  int loadGen_ = 0;
  std::shared_ptr<std::atomic<bool>> loadCancel_;
  QString pendingSelect_, pendingEdit_;
  QString noticeText_;
  QStringList scrollKeep_;
  int lastTotalItems_ = 0;
  LoadResult lastResult_;
  bool lastLoadFailed_ = false;
  bool showHidden_ = false;
};

}  // namespace screw::explorer_app
