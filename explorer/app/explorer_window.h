#pragma once

#include <QMainWindow>
#include <QStringList>

#include "screw/explorer/file_operations.h"
#include "screw/explorer/path_utils.h"

class QLineEdit;
class QPlainTextEdit;
class QTabWidget;
class QTableView;
class QLabel;
class QMenu;
class QAction;
class QFileSystemModel;
class QTreeView;

namespace screw::explorer_app {

class DirectoryModel;

/// One tab: a directory view with its own navigation history.
struct Pane;

/// SCREW Explorer main window: tabs, navigation, file operations, preview and properties.
/// Operations go through screw::explorer (copy/move/trash/delete with safety rules).
/// This build runs as the current user; there is no root mode in the UI yet.
class ExplorerWindow : public QMainWindow {
  Q_OBJECT
 public:
  explicit ExplorerWindow(const QString& startPath);
  /// Test hooks for the offscreen smoke test.
  QString currentPath() const;
  int tabCount() const;
  int rowCount() const;
  /// Lets the host's style sheet apply (the window otherwise brings its own dark one for standalone use).
  void useHostStyle();
  enum class ViewMode { Details, List, Icons };
  void setViewMode(ViewMode mode);
  ViewMode viewMode() const;
  /// Test hooks: current selection and actions that normally need a mouse.
  QStringList selectedPathsForTest() const { return selectedPaths(); }
  bool hasNavigationTree() const;
  void refresh();

 private:
  Pane* pane() const;
  void addTab(const QString& path);
  void navigate(const QString& path);
  void openFile(const QString& path);
 public:
  /// Same as double-clicking a row (also used by the smoke test).
  void activateRow(int row);
  int firstFileRow() const;
 private:
  void reload();
  QStringList selectedPaths() const;
  void updatePreview();
  void showProperties();
  void doCopy(bool cut);
  void doPaste();
  void doNewFolder();
  void doRename();
  void doTrash();
  void doDelete();
  void doSearch();
  void doDiskUsage();
  void showContextMenu(const QPoint& globalPos);
  void addOpenWithMenus(QMenu& menu, const QStringList& sel);
  void syncTree();
  bool reportResult(const QString& title, const screw::explorer::OperationResult& r);

  QTabWidget* tabs_;
  QLineEdit* pathEdit_;
  QPlainTextEdit* preview_;
  QLabel* status_;
  QAction* back_;
  QAction* forward_;
  QAction* up_;
  QTreeView* tree_ = nullptr;
  QFileSystemModel* treeModel_ = nullptr;
  ViewMode mode_ = ViewMode::Details;
  QStringList clipboard_;
  bool clipboardIsCut_ = false;
  bool showHidden_ = false;
};

}  // namespace screw::explorer_app
