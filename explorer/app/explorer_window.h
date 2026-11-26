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
class QAction;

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

 private:
  Pane* pane() const;
  void addTab(const QString& path);
  void navigate(const QString& path);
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
  bool reportResult(const QString& title, const screw::explorer::OperationResult& r);

  QTabWidget* tabs_;
  QLineEdit* pathEdit_;
  QPlainTextEdit* preview_;
  QLabel* status_;
  QAction* back_;
  QAction* forward_;
  QAction* up_;
  QStringList clipboard_;
  bool clipboardIsCut_ = false;
  bool showHidden_ = false;
};

}  // namespace screw::explorer_app
