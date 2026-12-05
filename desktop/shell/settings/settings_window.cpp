#include "settings_window.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QShortcut>
#include <QStackedWidget>
#include <QStorageInfo>
#include <QTreeWidget>
#include <QVBoxLayout>

#include "../shell_context.h"
#include "../theme_manager.h"
#include "settings_components.h"
#include "settings_pages.h"
#include "settings_style.h"
#include "settings_sysinfo.h"

namespace screw::settings {

namespace {

const char* kHome = "home";

/// Home: profile, recommendations computed from real state, overview cards for implemented pages.
class HomePage : public SettingsPage {
  Q_OBJECT
 public:
  HomePage(shell::ShellContext& ctx, const Catalog& catalog)
      : SettingsPage("Settings", "Your device at a glance."), ctx_(ctx), catalog_(catalog) {
    host_ = new QWidget(widget());
    host_->setObjectName("pageHost");
    hostLayout_ = new QVBoxLayout(host_);
    hostLayout_->setContentsMargins(0, 0, 0, 0);
    hostLayout_->setSpacing(8);
    addCard(host_);
  }

  void refresh() override {
    while (QLayoutItem* it = hostLayout_->takeAt(0)) {
      if (QWidget* w = it->widget()) w->deleteLater();
      delete it;
    }
    const auto user = sysinfo::currentUser();
    auto* profile = new SettingsCard(user.displayName.isEmpty() ? "Unknown user" : user.displayName,
                                     QString(user.administrator ? "Administrator" : "Standard user") + "  -  " + user.login, nullptr, host_);
    hostLayout_->addWidget(profile);

    // Recommended: only things that are true right now.
    QList<QPair<QString, QPair<QString, QString>>> rec;  // page, (title, reason)
    for (const QStorageInfo& v : QStorageInfo::mountedVolumes()) {
      if (!v.isValid() || !v.isReady() || v.bytesTotal() <= 0) continue;
      const QString fs = QString::fromUtf8(v.fileSystemType());
      if (fs == "tmpfs" || fs == "overlay" || fs == "squashfs" || fs == "devtmpfs") continue;
      const int pct = static_cast<int>(100 * (v.bytesTotal() - v.bytesAvailable()) / v.bytesTotal());
      if (pct > 85) {
        rec.push_back({"system.storage", {"Free up space", v.rootPath() + " is " + QString::number(pct) + "% full"}});
        break;
      }
    }
    if (ctx_.themes().config().getString("notify.dnd") == "1")
      rec.push_back({"system.notifications", {"Do not disturb is on", "Notification pop-ups are turned off"}});
    const qint64 mem = sysinfo::memTotalKb();
    if (mem > 0 && mem < 2LL * 1024 * 1024 && !ctx_.themes().theme().reducedGraphics)
      rec.push_back({"personalization.colors", {"Low memory detected", "Turn on low graphics mode to make the desktop lighter"}});
    int shown = 0;
    for (const auto& r : rec) {
      if (!catalog_.find(r.first)) continue;
      if (shown++ == 0) addLabel("Recommended");
      addNav(r.second.first, r.second.second, r.first, "Open");
    }

    addLabel("Overview");
    auto summary = [&](const QString& id, const QString& title, const QString& text) {
      if (catalog_.find(id)) addNav(title, text, id, "Open");
    };
    for (const QStorageInfo& v : {QStorageInfo::root()}) {
      if (v.isValid() && v.bytesTotal() > 0)
        summary("system.storage", "Storage",
                sysinfo::formatBytes(v.bytesTotal() - v.bytesAvailable()) + " used of " + sysinfo::formatBytes(v.bytesTotal()) + " on " + v.rootPath());
    }
    const auto& th = ctx_.themes().theme();
    summary("personalization.colors", "Personalization",
            QString(th.mode == desktop::ThemeMode::Dark ? "Dark" : "Light") + " mode, accent " + QString::fromStdString(th.accent));
    summary("system.notifications", "Notifications",
            ctx_.themes().config().getString("notify.dnd") == "1" ? "Do not disturb is on" : "Pop-ups are on");
    const QString os = sysinfo::prettyOsName();
    summary("system.about", "About", (os.isEmpty() ? QString("Unknown OS") : os) + "  -  " + sysinfo::hostName());
  }

 private:
  void addLabel(const QString& text) {
    auto* l = new QLabel(text, host_);
    l->setObjectName("sectionTitle");
    hostLayout_->addWidget(l);
  }
  void addNav(const QString& title, const QString& text, const QString& pageId, const QString& label) {
    auto* b = new QPushButton(label, host_);
    auto* card = new SettingsCard(title, text, b, host_);
    connect(b, &QPushButton::clicked, this, [this, pageId] { emit navigateRequested(pageId); });
    hostLayout_->addWidget(card);
  }

  shell::ShellContext& ctx_;
  const Catalog& catalog_;
  QWidget* host_;
  QVBoxLayout* hostLayout_;

 signals:
  void navigateRequested(const QString& pageId);
};

}  // namespace

SettingsWindow::SettingsWindow(shell::ShellContext& context, QWidget* parent) : QWidget(parent), ctx_(context) {
  setObjectName("settingsRoot");
  setAttribute(Qt::WA_StyledBackground, true);
  registerAllPages(catalog_);

  auto* root = new QHBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  auto* side = new QFrame(this);
  side->setObjectName("sidebar");
  side->setFixedWidth(250);
  auto* sl = new QVBoxLayout(side);
  sl->setContentsMargins(10, 12, 10, 10);
  const auto user = sysinfo::currentUser();
  auto* name = new QLabel(user.displayName.isEmpty() ? user.login : user.displayName, side);
  name->setObjectName("sectionTitle");
  auto* type = new QLabel(user.administrator ? "Administrator" : "Standard user", side);
  type->setObjectName("muted");
  sl->addWidget(name);
  sl->addWidget(type);
  sl->addSpacing(8);
  tree_ = new QTreeWidget(side);
  tree_->setHeaderHidden(true);
  tree_->setIndentation(10);
  tree_->setAnimated(true);
  tree_->setObjectName("sidebarTree");
  sl->addWidget(tree_, 1);
  root->addWidget(side);

  auto* main = new QWidget(this);
  main->setObjectName("settingsMain");
  main->setAttribute(Qt::WA_StyledBackground, true);
  auto* ml = new QVBoxLayout(main);
  ml->setContentsMargins(16, 10, 16, 0);
  auto* header = new QHBoxLayout;
  backBtn_ = new QPushButton(QString::fromUtf8("\xE2\x86\x90"), main);
  forwardBtn_ = new QPushButton(QString::fromUtf8("\xE2\x86\x92"), main);
  for (auto* b : {backBtn_, forwardBtn_}) {
    b->setObjectName("nav");
    b->setFlat(true);
  }
  backBtn_->setToolTip("Back (Alt+Left)");
  forwardBtn_->setToolTip("Forward (Alt+Right)");
  crumb_ = new QLabel(main);
  crumb_->setObjectName("crumb");
  search_ = new QLineEdit(main);
  search_->setPlaceholderText("Find a setting  (Ctrl+F)");
  search_->setClearButtonEnabled(true);
  search_->setFixedWidth(280);
  search_->installEventFilter(this);
  header->addWidget(backBtn_);
  header->addWidget(forwardBtn_);
  header->addWidget(crumb_, 1);
  header->addWidget(search_);
  ml->addLayout(header);
  stack_ = new QStackedWidget(main);
  ml->addWidget(stack_, 1);
  root->addWidget(main, 1);

  results_ = new QListWidget(this);
  results_->setObjectName("searchResults");
  results_->hide();
  results_->setFocusPolicy(Qt::NoFocus);

  buildSidebar();

  connect(backBtn_, &QPushButton::clicked, this, &SettingsWindow::back);
  connect(forwardBtn_, &QPushButton::clicked, this, &SettingsWindow::forward);
  connect(search_, &QLineEdit::textChanged, this, &SettingsWindow::updateSearch);
  connect(results_, &QListWidget::itemClicked, this, [this](QListWidgetItem*) { activateSearchResult(results_->currentRow()); });
  connect(tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* cur, QTreeWidgetItem*) {
    if (navigating_ || !cur) return;
    const QString id = cur->data(0, Qt::UserRole).toString();
    if (!id.isEmpty()) showPage(id, {}, true);
  });
  connect(&ctx_.themes(), &shell::ThemeManager::themeChanged, this, &SettingsWindow::applyStyle);

  auto sc = [this](const QKeySequence& k, auto fn) {
    auto* s = new QShortcut(k, this);
    s->setContext(Qt::WidgetWithChildrenShortcut);
    connect(s, &QShortcut::activated, this, fn);
  };
  sc(QKeySequence("Ctrl+F"), [this] { search_->setFocus(); search_->selectAll(); });
  sc(QKeySequence("Alt+Left"), [this] { back(); });
  sc(QKeySequence("Alt+Right"), [this] { forward(); });

  applyStyle();
  showPage(kHome, {}, true);
}

void SettingsWindow::applyStyle() {
  const auto& th = ctx_.themes().effective();
  QColor accent(QString::fromStdString(th.accent));
  if (!accent.isValid()) accent = QColor("#0A246A");
  // Very dark accents vanish on the dark surfaces; lift them for contrast only.
  const bool dark = th.mode == desktop::ThemeMode::Dark;
  if (dark && accent.lightness() < 90) accent = accent.lighter(190);
  setStyleSheet(Tokens::make(dark, accent).styleSheet());
}

void SettingsWindow::buildSidebar() {
  homeItem_ = new QTreeWidgetItem(tree_, QStringList("Home"));
  homeItem_->setData(0, Qt::UserRole, kHome);
  items_[kHome] = homeItem_;
  for (const QString& cat : catalog_.categories()) {
    auto* c = new QTreeWidgetItem(tree_, QStringList(cat));
    QFont f = c->font(0);
    f.setBold(true);
    c->setFont(0, f);
    for (const PageInfo* p : catalog_.pagesIn(cat)) {
      auto* it = new QTreeWidgetItem(c, QStringList(p->title));
      it->setData(0, Qt::UserRole, p->id);
      items_[p->id] = it;
    }
    c->setExpanded(true);
  }
}

SettingsPage* SettingsWindow::pageWidget(const QString& id) {
  auto found = pages_.find(id);
  if (found != pages_.end()) return found->second;
  SettingsPage* page = nullptr;
  if (id == kHome) {
    auto* h = new HomePage(ctx_, catalog_);
    connect(h, &HomePage::navigateRequested, this, [this](const QString& pid) { navigateTo(pid); });
    page = h;
  } else if (const PageInfo* info = catalog_.find(id)) {
    page = info->create(ctx_);
  }
  if (!page) return nullptr;
  stack_->addWidget(page);
  pages_[id] = page;
  return page;
}

SettingsPage* SettingsWindow::currentPage() const { return qobject_cast<SettingsPage*>(stack_->currentWidget()); }

QString SettingsWindow::breadcrumb() const {
  const QString id = history_.current();
  if (id == kHome) return "Home";
  if (const PageInfo* p = catalog_.find(id)) return p->category + "  >  " + p->title;
  return {};
}

bool SettingsWindow::navigateTo(const QString& pageId, const QString& settingTitle) {
  if (pageId != kHome && !catalog_.find(pageId)) return false;
  showPage(pageId, settingTitle, true);
  return true;
}

void SettingsWindow::showPage(const QString& pageId, const QString& settingTitle, bool record) {
  SettingsPage* page = pageWidget(pageId);
  if (!page) return;
  if (record) history_.visit(pageId);
  page->refresh();
  stack_->setCurrentWidget(page);
  navigating_ = true;
  auto it = items_.find(pageId);
  if (it != items_.end()) tree_->setCurrentItem(it->second);
  navigating_ = false;
  crumb_->setText(breadcrumb());
  backBtn_->setEnabled(history_.canBack());
  forwardBtn_->setEnabled(history_.canForward());
  if (!settingTitle.isEmpty()) {
    if (SettingsCard* c = page->cardTitled(settingTitle)) {
      page->ensureWidgetVisible(c);
      c->setHighlighted(true);
    }
  }
}

void SettingsWindow::back() {
  if (!history_.canBack()) return;
  showPage(history_.back(), {}, false);
}

void SettingsWindow::forward() {
  if (!history_.canForward()) return;
  showPage(history_.forward(), {}, false);
}

void SettingsWindow::updateSearch(const QString& text) {
  results_->clear();
  hits_ = searchCatalog(catalog_, text);
  if (hits_.isEmpty()) {
    if (text.trimmed().isEmpty()) {
      results_->hide();
      return;
    }
    results_->addItem("No matching settings");
    results_->item(0)->setFlags(Qt::NoItemFlags);
  } else {
    for (const SearchHit& h : hits_) results_->addItem(h.title + "    " + h.subtitle);
    results_->setCurrentRow(0);
  }
  const QPoint p = search_->mapTo(this, QPoint(0, search_->height() + 4));
  results_->setGeometry(p.x() - 40, p.y(), search_->width() + 40, qMin(8, qMax(1, results_->count())) * 30 + 6);
  results_->raise();
  results_->show();
}

QStringList SettingsWindow::searchResultTitles() const {
  QStringList out;
  for (const SearchHit& h : hits_) out << h.title;
  return out;
}

bool SettingsWindow::activateSearchResult(int index) {
  if (index < 0 || index >= hits_.size()) return false;
  const SearchHit h = hits_[index];
  results_->hide();
  search_->blockSignals(true);
  search_->clear();
  search_->blockSignals(false);
  hits_.clear();
  return navigateTo(h.pageId, h.settingTitle);
}

bool SettingsWindow::eventFilter(QObject* o, QEvent* e) {
  if (o == search_ && e->type() == QEvent::KeyPress) {
    auto* k = static_cast<QKeyEvent*>(e);
    const int n = results_->count();
    switch (k->key()) {
      case Qt::Key_Down:
        if (results_->isVisible() && n > 0) results_->setCurrentRow(qMin(n - 1, results_->currentRow() + 1));
        return true;
      case Qt::Key_Up:
        if (results_->isVisible() && n > 0) results_->setCurrentRow(qMax(0, results_->currentRow() - 1));
        return true;
      case Qt::Key_Return:
      case Qt::Key_Enter:
        if (results_->isVisible()) activateSearchResult(results_->currentRow());
        return true;
      case Qt::Key_Escape:
        if (results_->isVisible()) {
          results_->hide();
          return true;
        }
        break;
      default:
        break;
    }
  }
  return QWidget::eventFilter(o, e);
}

void SettingsWindow::keyPressEvent(QKeyEvent* e) {
  if (e->key() == Qt::Key_Escape && results_->isVisible()) {
    results_->hide();
    return;
  }
  QWidget::keyPressEvent(e);
}

}  // namespace screw::settings

#include "settings_window.moc"
