#pragma once

#include <QWidget>
#include <map>

#include "settings_catalog.h"

class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QTreeWidget;
class QTreeWidgetItem;
class QLabel;

namespace screw::shell {
class ShellContext;
}

namespace screw::settings {

class SettingsPage;

/// The Settings application: sidebar (profile + categories), header (back/forward, breadcrumb, search) and pages.
/// Pages are created the first time they are opened and refreshed each time they are shown.
class SettingsWindow : public QWidget {
  Q_OBJECT
 public:
  explicit SettingsWindow(shell::ShellContext& context, QWidget* parent = nullptr);

  const Catalog& catalog() const noexcept { return catalog_; }
  /// "home" or a page id. `settingTitle` (optional) highlights that card on the page.
  bool navigateTo(const QString& pageId, const QString& settingTitle = {});
  void back();
  void forward();
  QString currentPageId() const { return history_.current(); }
  QString breadcrumb() const;
  QLineEdit* searchField() const noexcept { return search_; }
  QStringList searchResultTitles() const;
  bool activateSearchResult(int index);
  SettingsPage* currentPage() const;
  bool canGoBack() const { return history_.canBack(); }
  bool canGoForward() const { return history_.canForward(); }

 protected:
  void keyPressEvent(QKeyEvent*) override;
  bool eventFilter(QObject*, QEvent*) override;

 private:
  void applyStyle();
  void buildSidebar();
  void updateSearch(const QString& text);
  void showPage(const QString& pageId, const QString& settingTitle, bool record);
  SettingsPage* pageWidget(const QString& id);

  shell::ShellContext& ctx_;
  Catalog catalog_;
  NavigationHistory history_;
  QTreeWidget* tree_;
  QTreeWidgetItem* homeItem_ = nullptr;
  std::map<QString, QTreeWidgetItem*> items_;
  QStackedWidget* stack_;
  std::map<QString, SettingsPage*> pages_;
  QPushButton* backBtn_;
  QPushButton* forwardBtn_;
  QLabel* crumb_;
  QLineEdit* search_;
  QListWidget* results_;
  QList<SearchHit> hits_;
  bool navigating_ = false;
};

}  // namespace screw::settings
