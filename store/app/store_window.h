#pragma once

#include <QJsonArray>
#include <QStringList>
#include <QWidget>

#include "store_common.h"

class QListWidget;
class QLineEdit;
class QStackedWidget;
class QLabel;
class QTimer;

namespace screw::store_ui {

class BrowsePage;
class CategoriesPage;
class DetailsPage;
class SettingsPage;
class DeveloperPage;
class AdminPage;
#ifdef SCREW_HAVE_APT_STORE
class AptPage;
#endif

/// The SCREW PLAY STORE window: navigation, search, pages, toast. Hosted in the shell or run standalone.
class StoreWindow : public QWidget {
  Q_OBJECT
 public:
  /// `fs` must outlive the window. `systemDark` is the desktop theme when the shell hosts the window.
  explicit StoreWindow(appfs::ScrewAppFS* fs, QWidget* parent = nullptr);
  ~StoreWindow() override;
  void setSystemDark(bool dark);
  void showPage(const QString& id);
  /// For tests.
  Ctx& context() { return ctx_; }
  Page* page(const QString& id) const { return pages_.value(id); }
  QString currentPage() const { return current_; }

 protected:
  void keyPressEvent(QKeyEvent* e) override;

 private:
  Ctx ctx_;
  bool systemDark_ = false;
  QListWidget* nav_;
  QStackedWidget* stack_;
  QLineEdit* search_;
  QLabel* toast_;
  QLabel* offline_;
  QTimer *toastTimer_, *updateTimer_;
  QMap<QString, Page*> pages_;
  QStringList history_;
  QString current_;
  QStringList navIds_;
  BrowsePage *apps_, *games_, *searchPage_;
  DetailsPage* details_;
#ifdef SCREW_HAVE_APT_STORE
  AptPage* apt_ = nullptr;
#endif
  bool offlineWanted_ = false;
  void updateBanner();
  void build();
  void applyTheme();
  void connectServer();
  void loadUser();
  void checkUpdates();
  void rebuildNav();
  void go(const QString& id, bool pushHistory);
  void showToast(const QString& msg, bool error);
};

}  // namespace screw::store_ui
