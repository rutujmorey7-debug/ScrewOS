// "Ubuntu Apps": the Play Store's primary catalogue, backed by the Ubuntu 24.04 APT repositories.
// Reads package metadata locally through libapt-pkg; every change is performed by the privileged
// screw-pkgd service after the user confirmed the exact package list and authenticated.
#pragma once
#include <memory>

#include "package_client.h"
#include "apt_catalog.h"
#include "store_common.h"

class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QProgressBar;
class QPushButton;
class QPlainTextEdit;
class QThread;
class QButtonGroup;

namespace screw::store_ui {

class AptPage : public Page {
  Q_OBJECT
 public:
  enum class View { Available, Installed, Updates };

  explicit AptPage(Ctx& c, QWidget* p = nullptr);
  // Tests / alternative backends: supply the client (e.g. on a session bus) and a confirmation hook.
  AptPage(Ctx& c, std::unique_ptr<pkg::PackageClient> client, QWidget* p = nullptr);
  ~AptPage() override;

  void refresh() override;
  void onShown() override;

  void setView(View v);
  void setCategory(const QString& id);  // "" = all, otherwise pkg::categoryId
  void setQuery(const QString& q);
  void selectPackage(const QString& name);
  // Replaces the confirmation dialog (tests). Return true to proceed.
  void setConfirmHook(std::function<bool(const pkg::Plan&)> hook) { confirmHook_ = std::move(hook); }
  bool catalogueReady() const { return ready_; }
  int shownCount() const;
  QString selected() const { return selected_; }

  // Exposed for tests.
  QPushButton* actionButton() const { return action_; }
  QPushButton* updateAllButton() const { return updateAll_; }
  QPushButton* refreshListsButton() const { return refreshLists_; }
  QListWidget* list() const { return list_; }
  QProgressBar* progressBar() const { return bar_; }
  QLabel* statusLabel() const { return status_; }
  QLabel* detailName() const { return dName_; }
  bool operationRunning() const { return client_ && client_->busy(); }

 signals:
  void catalogueLoaded();

 private:
  void init();
  void loadCatalogue();
  void rebuildList();
  void showDetails(const QString& name);
  void updateActions();
  void runPlan(pkg::Op op, const QStringList& targets);
  bool confirmPlan(const pkg::Plan& plan);
  void setBusy(bool busy);
  QIcon iconFor(const pkg::AppInfo& a) const;

  std::unique_ptr<pkg::PackageClient> client_;
  std::unique_ptr<pkg::AptCatalog> cat_;
  std::unique_ptr<pkg::AptCatalog> loading_;
  QThread* worker_ = nullptr;
  bool ready_ = false;
  bool reloadAfter_ = false;
  View view_ = View::Available;
  QString category_, query_, selected_;
  QList<pkg::AppInfo> shown_;
  QList<pkg::AppInfo> updates_;
  std::function<bool(const pkg::Plan&)> confirmHook_;

  QLineEdit* search_;
  QButtonGroup *viewGroup_, *catGroup_;
  QPushButton *viewBtn_[3];
  QPushButton* refreshLists_;
  QPushButton* updateAll_;
  QLabel* status_;
  QListWidget* list_;
  QLabel *dName_, *dSummary_, *dFacts_, *dDesc_;
  QPushButton* action_;
  QWidget* progressBox_;
  QProgressBar* bar_;
  QLabel* progressText_;
  QPlainTextEdit* log_;
  QPushButton* logToggle_;
  QString opText_;
  bool opIsRefresh_ = false;
  QStringList opTargets_;
  pkg::Op op_ = pkg::Op::Install;
};

}  // namespace screw::store_ui
