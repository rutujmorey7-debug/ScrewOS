#include "store_window.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QShortcut>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

#include "pages.h"
#ifdef SCREW_HAVE_APT_STORE
#include "pages_apt.h"
#endif
#include "screw/appfs/screw_appfs.h"

namespace screw::store_ui {

StoreWindow::StoreWindow(appfs::ScrewAppFS* fs, QWidget* parent) : QWidget(parent) {
  setWindowTitle("SCREW PLAY STORE");
  setObjectName("storeRoot");
  setAttribute(Qt::WA_StyledBackground, true);
  ctx_.fs = fs;
  ctx_.cfg = Config::load();
  ctx_.client = std::make_unique<store::StoreClient>();
  ctx_.trust = std::make_unique<store::TrustStore>("/etc/screw/store/trusted-keys", Config::dir() + "/trusted-keys");
  ctx_.installer = std::make_unique<store::Installer>(fs, ctx_.trust.get());
  ctx_.downloads = std::make_unique<store::DownloadManager>(ctx_.client.get(), ctx_.installer.get(), ctx_.cfg.dataDir);
  ctx_.toast = [this](const QString& m, bool e) { showToast(m, e); };
  ctx_.openApp = [this](const QString& id) {
    details_->show(id);
    go("details", true);
  };
  ctx_.openCategory = [this](const QString& slug) {
    apps_->setCategory(slug);
    go("apps", true);
  };
  ctx_.navigate = [this](const QString& id) {
    if (id == "back") {
      if (history_.size() > 1) {
        history_.removeLast();
        go(history_.takeLast(), true);
      }
      return;
    }
    go(id, true);
  };
  ctx_.userChanged = [this] {
    rebuildNav();
    if (current_ == "developer" || current_ == "admin") go("home", false);
    checkUpdates();
  };
  ctx_.checkUpdates = [this] { checkUpdates(); };
  ctx_.reconnect = [this] { connectServer(); };
  build();
  connectServer();
  QObject::connect(ctx_.downloads.get(), &store::DownloadManager::installedOrRemoved, this, [this] { checkUpdates(); });
  updateTimer_ = new QTimer(this);
  updateTimer_->setInterval(6 * 60 * 60 * 1000);
  connect(updateTimer_, &QTimer::timeout, this, [this] {
    if (ctx_.cfg.autoUpdates) checkUpdates();
  });
  updateTimer_->start();
}

StoreWindow::~StoreWindow() = default;

void StoreWindow::setSystemDark(bool dark) {
  systemDark_ = dark;
  applyTheme();
}

void StoreWindow::applyTheme() {
  ctx_.dark = ctx_.cfg.theme == "dark" || (ctx_.cfg.theme == "system" && systemDark_);
  setStyleSheet(screw::store_ui::styleSheet(ctx_.dark));
  for (Page* p : pages_) p->update();
  if (auto* d = pages_.value(current_)) d->refresh();
}

void StoreWindow::build() {
  auto* root = new QHBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  nav_ = new QListWidget;
  nav_->setObjectName("nav");
  nav_->setFixedWidth(190);
  nav_->setFocusPolicy(Qt::NoFocus);
  root->addWidget(nav_);

  auto* right = new QWidget;
  right->setObjectName("page");
  auto* rl = new QVBoxLayout(right);
  rl->setContentsMargins(0, 0, 0, 0);
  rl->setSpacing(0);
  auto* bar = new QHBoxLayout;
  bar->setContentsMargins(28, 14, 28, 6);
  search_ = new QLineEdit;
  search_->setPlaceholderText("Search apps and games   (Ctrl+F)");
  search_->setClearButtonEnabled(true);
  search_->setMaximumWidth(520);
  bar->addWidget(search_, 1);
  bar->addStretch(1);
  rl->addLayout(bar);
  offline_ = new QLabel;
  offline_->setObjectName("banner");
  offline_->setWordWrap(true);
  offline_->hide();
  rl->addWidget(offline_);
  stack_ = new QStackedWidget;
  rl->addWidget(stack_, 1);
  root->addWidget(right, 1);

  toast_ = new QLabel(this);
  toast_->setObjectName("toast");
  toast_->setWordWrap(true);
  toast_->hide();
  toastTimer_ = new QTimer(this);
  toastTimer_->setSingleShot(true);
  connect(toastTimer_, &QTimer::timeout, toast_, &QLabel::hide);

  auto add = [this](const QString& id, Page* p) {
    pages_[id] = p;
    stack_->addWidget(p);
  };
#ifdef SCREW_HAVE_APT_STORE
  apt_ = new AptPage(ctx_);
  add("ubuntu", apt_);
#endif
  add("home", new HomePage(ctx_));
  apps_ = new BrowsePage(ctx_, BrowsePage::Mode::Apps);
  games_ = new BrowsePage(ctx_, BrowsePage::Mode::Games);
  searchPage_ = new BrowsePage(ctx_, BrowsePage::Mode::Search);
  add("apps", apps_);
  add("games", games_);
  add("search", searchPage_);
  add("categories", new CategoriesPage(ctx_));
  details_ = new DetailsPage(ctx_);
  add("details", details_);
  add("downloads", new DownloadsPage(ctx_));
  add("library", new LibraryPage(ctx_));
  add("settings", new SettingsPage(ctx_, [this] { applyTheme(); }));
  add("developer", new DeveloperPage(ctx_));
  add("admin", new AdminPage(ctx_));

  connect(nav_, &QListWidget::currentRowChanged, this, [this](int row) {
    if (row >= 0 && row < navIds_.size() && navIds_[row] != current_) go(navIds_[row], true);
  });
  connect(search_, &QLineEdit::returnPressed, this, [this] {
    const QString q = search_->text().trimmed();
    if (q.isEmpty()) return;
#ifdef SCREW_HAVE_APT_STORE
    if (current_ == "ubuntu") {
      apt_->setQuery(q);
      return;
    }
#endif
    searchPage_->setQuery(q);
    go("search", true);
  });

  auto sc = [this](const QKeySequence& k, std::function<void()> f) {
    auto* s = new QShortcut(k, this);
    connect(s, &QShortcut::activated, this, std::move(f));
  };
  sc(QKeySequence("Ctrl+F"), [this] {
    search_->setFocus();
    search_->selectAll();
  });
  sc(QKeySequence("F5"), [this] {
    if (auto* p = pages_.value(current_)) p->refresh();
  });
  sc(QKeySequence("Alt+Left"), [this] { ctx_.navigate("back"); });
  #ifdef SCREW_HAVE_APT_STORE
  const QStringList quick{"ubuntu", "home", "apps", "games", "categories", "downloads"};
#else
  const QStringList quick{"home", "apps", "games", "categories", "downloads", "library"};
#endif
  for (int i = 0; i < quick.size(); ++i) sc(QKeySequence(QString("Ctrl+%1").arg(i + 1)), [this, id = quick[i]] { go(id, true); });

  rebuildNav();
  applyTheme();
#ifdef SCREW_HAVE_APT_STORE
  go("ubuntu", true);
#else
  go("home", true);
#endif
}

void StoreWindow::rebuildNav() {
  struct Item { QString id; QString label; };
  QList<Item> items;
#ifdef SCREW_HAVE_APT_STORE
  items.append(Item{"ubuntu", "Ubuntu Apps"});
#endif
  items += QList<Item>{{"home", "SCREW Store"}, {"apps", "Applications"}, {"games", "Games"}, {"categories", "Categories"}, {"downloads", "Downloads"}, {"library", "Library"}};
  if (ctx_.signedIn()) items.append(Item{"developer", "Developer portal"});
  if (ctx_.isMod()) items.append(Item{"admin", "Administration"});
  items.append(Item{"settings", "Settings"});
  QSignalBlocker b(nav_);
  nav_->clear();
  navIds_.clear();
  for (const Item& i : items) {
    nav_->addItem(i.label);
    navIds_ << i.id;
  }
  const int row = static_cast<int>(navIds_.indexOf(current_));
  nav_->setCurrentRow(row);
}

void StoreWindow::go(const QString& id, bool pushHistory) {
  Page* p = pages_.value(id);
  if (!p) return;
  if (pushHistory && (history_.isEmpty() || history_.last() != id)) history_ << id;
  if (history_.size() > 50) history_.removeFirst();
  current_ = id;
  stack_->setCurrentWidget(p);
  updateBanner();
  const int row = static_cast<int>(navIds_.indexOf(id));
  QSignalBlocker b(nav_);
  nav_->setCurrentRow(row);  // -1 (no selection) for details/search
  p->onShown();
}

void StoreWindow::updateBanner() { offline_->setVisible(offlineWanted_ && current_ != "ubuntu"); }

void StoreWindow::showPage(const QString& id) { go(id, true); }

void StoreWindow::showToast(const QString& msg, bool error) {
  toast_->setProperty("error", error);
  toast_->style()->unpolish(toast_);
  toast_->style()->polish(toast_);
  toast_->setText(msg);
  toast_->setFixedWidth(std::min(460, width() - 40));
  toast_->adjustSize();
  toast_->move(width() - toast_->width() - 20, height() - toast_->height() - 20);
  toast_->raise();
  toast_->show();
  toastTimer_->start(error ? 8000 : 4500);
}

void StoreWindow::connectServer() {
  const QString token = Config::loadToken();
  ctx_.user = {};
  ctx_.updates = {};
  QString why;
  if (ctx_.cfg.server.isEmpty() || !ctx_.client->setServer(QUrl(ctx_.cfg.server), &why)) {
    offline_->setText(ctx_.cfg.server.isEmpty() ? "No store server is configured. Open Settings and enter the store address to browse and download applications. Applications you already installed still work."
                                                  : "The store address is not usable: " + why);
    offlineWanted_ = true;
    updateBanner();
    rebuildNav();
    if (auto* p = pages_.value(current_)) p->refresh();
    return;
  }
  offlineWanted_ = false;
  updateBanner();
  ctx_.client->setToken(token);
  loadUser();
  if (auto* p = pages_.value(current_)) p->refresh();
  if (ctx_.cfg.autoUpdates) checkUpdates();
}

void StoreWindow::loadUser() {
  if (ctx_.client->token().isEmpty()) {
    rebuildNav();
    return;
  }
  ctx_.client->get("/api/v1/auth/me", [this](const store::ApiReply& r) {
    if (r.ok()) {
      ctx_.user = r.json.object();
    } else if (r.status == 401) {
      ctx_.client->setToken({});
      Config::saveToken({});
    }
    rebuildNav();
  });
}

void StoreWindow::checkUpdates() {
  if (!ctx_.client->server().isValid() || !ctx_.fs) return;
  const auto list = ctx_.fs->list_installed_apps();
  if (!list.ok()) return;
  QJsonArray inst;
  for (const auto& a : list.value) inst.append(QJsonObject{{"app_id", QString::fromStdString(a.manifest.id)}, {"version", QString::fromStdString(a.manifest.version)}});
  ctx_.client->send("POST", "/api/v1/updates/check", {{"installed", inst}}, [this](const store::ApiReply& r) {
    if (!r.ok()) return;
    const QJsonArray before = ctx_.updates;
    ctx_.updates = r.json.object()["updates"].toArray();
    if (ctx_.cfg.notifications && ctx_.updates.size() > before.size()) showToast(QString("%1 update(s) available in Library.").arg(ctx_.updates.size()), false);
    if (current_ == "library") pages_["library"]->refresh();
  });
}

void StoreWindow::keyPressEvent(QKeyEvent* e) {
  if (e->key() == Qt::Key_Escape && toast_->isVisible()) toast_->hide();
  QWidget::keyPressEvent(e);
}

}  // namespace screw::store_ui
