#pragma once

#include "app_grid.h"
#include "store_common.h"

class QComboBox;
class QLineEdit;
class QPushButton;
class QVBoxLayout;
class QTableWidget;
class QProgressBar;

namespace screw::store_ui {

QString encodeQuery(const QList<QPair<QString, QString>>& kv);

class HomePage : public Page {
  Q_OBJECT
 public:
  explicit HomePage(Ctx& c, QWidget* p = nullptr);
  void refresh() override;

 private:
  void build(const QJsonObject& home);
  QVBoxLayout* col_;
  QWidget* body_ = nullptr;
};

/// Catalogue listing with filters. Used for Applications, Games, a category and search results.
class BrowsePage : public Page {
  Q_OBJECT
 public:
  enum class Mode { Apps, Games, Search };
  BrowsePage(Ctx& c, Mode m, QWidget* p = nullptr);
  void setCategory(const QString& slug);
  void setQuery(const QString& q);
  void refresh() override;
  void focusSearch();
  QLineEdit* searchBox() { return search_; }

 private:
  Mode mode_;
  QLineEdit* search_ = nullptr;
  QComboBox *category_, *sort_, *avail_;
  QPushButton* freeOnly_;
  QVBoxLayout* resultBox_;
  QWidget* result_ = nullptr;
  QLabel* count_;
  bool loadingCats_ = false;
  QWidget* historyBox_ = nullptr;
  void loadCategories();
  void showHistory();
};

class CategoriesPage : public Page {
  Q_OBJECT
 public:
  explicit CategoriesPage(Ctx& c, QWidget* p = nullptr);
  void refresh() override;

 private:
  QVBoxLayout* box_;
};

class DetailsPage : public Page {
  Q_OBJECT
 public:
  explicit DetailsPage(Ctx& c, QWidget* p = nullptr);
  void show(const QString& appId);
  void refresh() override;
  QString current() const { return appId_; }

 private:
  void build(const QJsonObject& app, const QJsonArray& versions, const QJsonObject& reviews);
  void actionClicked();
  QString appId_;
  QVBoxLayout* col_;
  QWidget* body_ = nullptr;
};

class DownloadsPage : public Page {
  Q_OBJECT
 public:
  explicit DownloadsPage(Ctx& c, QWidget* p = nullptr);
  void refresh() override;

 private:
  QTableWidget* table_;
  QPushButton *pause_, *resume_, *cancel_, *retry_, *clear_;
  QWidget* empty_;
  int selectedId() const;
  void updateButtons();
};

class LibraryPage : public Page {
  Q_OBJECT
 public:
  explicit LibraryPage(Ctx& c, QWidget* p = nullptr);
  void refresh() override;

 private:
  QTableWidget* table_;
  QLabel* status_;
  QPushButton *open_, *update_, *uninstall_, *rollback_, *details_;
  QWidget* empty_;
  QString selectedId() const;
  void updateButtons();
  void installFromFile();
};

class SettingsPage : public Page {
  Q_OBJECT
 public:
  explicit SettingsPage(Ctx& c, std::function<void()> applyTheme, QWidget* p = nullptr);
  void refresh() override;

 private:
  std::function<void()> applyTheme_;
  QVBoxLayout* col_;
  QWidget* body_ = nullptr;
  void build();
  void showTrust();
  void accountDialog(bool registerMode);
};

class DeveloperPage : public Page {
  Q_OBJECT
 public:
  explicit DeveloperPage(Ctx& c, QWidget* p = nullptr);
  void refresh() override;

 private:
  QVBoxLayout* col_;
  QWidget* body_ = nullptr;
  void build(const QJsonArray& apps);
  void registerDialog();
  void publishDialog(const QString& appId);
};

class AdminPage : public Page {
  Q_OBJECT
 public:
  explicit AdminPage(Ctx& c, QWidget* p = nullptr);
  void refresh() override;

 private:
  QTabWidget* tabs_;
  QTableWidget* table(const QStringList& headers);
  QTableWidget *queue_, *users_, *devs_, *apps_, *cats_, *reports_, *audit_;
  QLabel *analytics_, *health_;
  QPushButton *regOpen_;
  void loadAll();
};

}  // namespace screw::store_ui
