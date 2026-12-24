#include "start_menu.h"

#include <pwd.h>
#include <unistd.h>

#include <QAbstractButton>
#include <QDir>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QStandardPaths>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <algorithm>

#include "app_registry.h"
#include "pinning.h"
#include "screw/appfs/screw_appfs.h"
#include "settings/app_entries.h"
#include "search_engine.h"
#include "shell_context.h"
#include "shell_style.h"

namespace screw::shell {

namespace {

/// A pinned tile (icon above name) or an All-apps / search row (icon left of name).
class EntryButton : public QAbstractButton {
 public:
  EntryButton(const QString& glyph, const QString& name, bool tile, QWidget* parent) : QAbstractButton(parent), tile_(tile), name_(name) {
    glyph_ = style::glyphFor(glyph, name);
    color_ = style::tileColor(name);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setToolTip(name);
    if (tile) setFixedSize(116, 86);
    else setFixedHeight(44);
  }
  QSize sizeHint() const override { return tile_ ? QSize(116, 86) : QSize(200, 44); }
  void setLogo(const QString& k) { logo_ = k; }
  void setSubtitle(const QString& s) {
    subtitle_ = s;
    if (!tile_ && !s.isEmpty()) setFixedHeight(48);
  }
  void setSelectedRow(bool on) {
    selected_ = on;
    update();
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    if (isDown()) p.setBrush(style::pressed());
    else if (underMouse() || selected_) p.setBrush(selected_ ? style::pressed() : style::hover());
    else p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), style::kItemRadius, style::kItemRadius);
    const QRectF t = tile_ ? QRectF(width() / 2.0 - 19, 9, 38, 38) : QRectF(10, (height() - 30) / 2.0, 30, 30);
    if (!style::drawLogo(p, t, logo_, devicePixelRatioF())) {
      p.setBrush(color_);
      p.drawRoundedRect(t, 8, 8);
      p.setPen(Qt::white);
      p.setFont(style::uiFont(glyph_.size() > 1 ? 9 : 11, true));
      p.drawText(t, Qt::AlignCenter, glyph_);
    }
    p.setPen(Qt::NoPen);
    p.setPen(style::text());
    p.setFont(style::uiFont(9));
    if (tile_) {
      const QRect r(4, 54, width() - 8, 28);
      p.drawText(r, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, p.fontMetrics().elidedText(name_, Qt::ElideRight, r.width() * 2 - 8));
    } else {
      if (subtitle_.isEmpty()) {
        p.drawText(QRect(50, 0, width() - 58, height()), Qt::AlignVCenter | Qt::AlignLeft, p.fontMetrics().elidedText(name_, Qt::ElideRight, width() - 58));
      } else {
        p.drawText(QRect(50, 5, width() - 58, 20), Qt::AlignVCenter | Qt::AlignLeft, p.fontMetrics().elidedText(name_, Qt::ElideRight, width() - 58));
        p.setPen(style::muted());
        p.setFont(style::uiFont(8));
        p.drawText(QRect(50, 25, width() - 58, 18), Qt::AlignVCenter | Qt::AlignLeft, p.fontMetrics().elidedText(subtitle_, Qt::ElideMiddle, width() - 58));
      }
    }
  }
  void enterEvent(QEnterEvent*) override { update(); }
  void leaveEvent(QEvent*) override { update(); }

 private:
  bool tile_;
  QString name_, glyph_, subtitle_, logo_;
  QColor color_;
  bool selected_ = false;
};

QString currentUserName(QString* login) {
  const passwd* pw = ::getpwuid(::getuid());
  QString user = pw != nullptr ? QString::fromLocal8Bit(pw->pw_name) : qEnvironmentVariable("USER", "user");
  QString full;
  if (pw != nullptr && pw->pw_gecos != nullptr) full = QString::fromLocal8Bit(pw->pw_gecos).section(',', 0, 0).trimmed();
  if (login != nullptr) *login = user;
  return full.isEmpty() ? user : full;
}

void clearLayout(QLayout* l) {
  while (QLayoutItem* it = l->takeAt(0)) {
    if (QWidget* w = it->widget()) {
      w->hide();
      w->deleteLater();
    }
    delete it;
  }
}

}  // namespace

StartMenu::StartMenu(ShellContext& context, QWidget* shell) : Flyout(shell, context.themes().effective().reducedGraphics), ctx_(context) {
  setObjectName("startMenu");
  setStyleSheet(style::flyoutStyleSheet());
  setFixedWidth(560);
  QString login;
  userName_ = currentUserName(&login);

  auto* col = new QVBoxLayout(this);
  col->setContentsMargins(20, 18, 20, 14);
  col->setSpacing(12);

  search_ = new QLineEdit(this);
  search_->setObjectName("startSearch");
  search_->setPlaceholderText("Search for apps, settings and documents");
  search_->setClearButtonEnabled(true);
  col->addWidget(search_);
  connect(search_, &QLineEdit::textChanged, this, [this](const QString& t) { search(t); });
  connect(search_, &QLineEdit::returnPressed, this, [this] { activateSelected(); });
  search_->installEventFilter(this);
  files_ = new FileSearch(this);
  connect(files_, &FileSearch::found, this, [this](const QList<SearchResult>& batch) {
    for (const SearchResult& r : batch) {
      bool dup = false;
      for (const auto& e : results_) dup |= e.id == r.id;
      if (!dup) results_.push_back(r);
    }
    sortResults();
    renderResults();
  });
  connect(files_, &FileSearch::finished, this, [this] {
    if (!search_->text().trimmed().isEmpty()) renderResults();
  });

  pages_ = new QStackedWidget(this);
  col->addWidget(pages_, 1);

  // Home: pinned grid.
  auto* home = new QWidget(pages_);
  auto* hv = new QVBoxLayout(home);
  hv->setContentsMargins(0, 0, 0, 0);
  hv->setSpacing(8);
  auto* head = new QHBoxLayout();
  auto* ptitle = new QLabel("Pinned", home);
  ptitle->setFont(style::uiFont(10, true));
  auto* allBtn = new QPushButton("All apps  >", home);
  allBtn->setObjectName("allAppsButton");
  head->addWidget(ptitle);
  head->addStretch(1);
  head->addWidget(allBtn);
  hv->addLayout(head);
  pinnedHost_ = new QWidget(home);
  pinnedGrid_ = new QGridLayout(pinnedHost_);
  pinnedGrid_->setContentsMargins(0, 0, 0, 0);
  pinnedGrid_->setSpacing(4);
  hv->addWidget(pinnedHost_);
  recHeader_ = new QLabel("Recommended", home);
  recHeader_->setFont(style::uiFont(10, true));
  recHeader_->setObjectName("recommendedTitle");
  hv->addWidget(recHeader_);
  recHost_ = new QWidget(home);
  recHost_->setObjectName("recommendedHost");
  new QGridLayout(recHost_);
  recHost_->layout()->setContentsMargins(0, 0, 0, 0);
  hv->addWidget(recHost_);
  hv->addStretch(1);
  pages_->addWidget(home);
  connect(allBtn, &QPushButton::clicked, this, [this] { showAllApps(); });

  auto scrollPage = [this](QWidget*& host, QVBoxLayout*& lay) {
    auto* sa = new QScrollArea(pages_);
    sa->setWidgetResizable(true);
    sa->setFrameShape(QFrame::NoFrame);
    sa->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sa->viewport()->setAutoFillBackground(false);
    host = new QWidget();
    host->setStyleSheet("background:transparent;");
    lay = new QVBoxLayout(host);
    lay->setContentsMargins(0, 0, 4, 0);
    lay->setSpacing(2);
    sa->setWidget(host);
    pages_->addWidget(sa);
    return sa;
  };
  auto* allPage = scrollPage(allHost_, allCol_);
  auto* resPage = scrollPage(resultsHost_, resultsCol_);
  resultsScroll_ = resPage;
  allPage->setObjectName("allAppsPage");
  resPage->setObjectName("searchPage");

  // Footer: profile on the left, Settings and Power on the right.
  powerPanel_ = new QWidget(this);
  powerPanel_->setObjectName("powerPanel");
  auto* pl = new QHBoxLayout(powerPanel_);
  pl->setContentsMargins(0, 0, 0, 0);
  pl->setSpacing(6);
  struct P { const char* label; const char* action; const char* name; };
  const bool haveLocker = !QStandardPaths::findExecutable("swaylock").isEmpty() || !QStandardPaths::findExecutable("gtklock").isEmpty() || !QStandardPaths::findExecutable("waylock").isEmpty();
  for (const P& p : {P{"Log out", "logout", "powerLogOut"}, P{"Suspend", "suspend", "powerSuspend"}, P{"Lock", "lock", "powerLock"}, P{"Restart", "restart", "powerRestart"}, P{"Shut down", "shutdown", "powerShutdown"}}) {
    auto* b = new QPushButton(p.label, powerPanel_);
    b->setObjectName(p.name);
    const QString action = p.action;
    if (action == "lock" && !haveLocker) {
      b->setEnabled(false);
      b->setToolTip("No screen locker (swaylock, gtklock or waylock) is installed.");
    }
    connect(b, &QPushButton::clicked, this, [this, action] {
      close();
      emit powerRequested(action);
    });
    pl->addWidget(b, 1);
  }
  powerPanel_->hide();
  col->addWidget(powerPanel_);
  restyle();

  auto* line = new QFrame(this);
  line->setFixedHeight(1);
  line->setObjectName("startLine");
  col->addWidget(line);
  auto* foot = new QHBoxLayout();
  foot->setSpacing(10);
  auto* avatar = new QLabel(userName_.left(1).toUpper(), this);
  avatar->setObjectName("profileAvatar");
  avatar->setFixedSize(32, 32);
  avatar->setAlignment(Qt::AlignCenter);
  avatar->setStyleSheet("QLabel{background:#3B82F6;color:white;border-radius:16px;font-weight:bold;}");
  auto* who = new QVBoxLayout();
  who->setSpacing(0);
  auto* nameLabel = new QLabel(userName_, this);
  nameLabel->setObjectName("profileName");
  nameLabel->setFont(style::uiFont(9, true));
  auto* sub = new QLabel(login == userName_ ? "Local account" : login, this);
  sub->setObjectName("muted");
  sub->setFont(style::uiFont(8));
  who->addWidget(nameLabel);
  who->addWidget(sub);
  foot->addWidget(avatar);
  foot->addLayout(who);
  foot->addStretch(1);
  auto* settings = new QPushButton("Settings", this);
  settings->setObjectName("startSettings");
  auto* power = new QPushButton("Power", this);
  power->setObjectName("startPower");
  foot->addWidget(settings);
  foot->addWidget(power);
  col->addLayout(foot);
  connect(settings, &QPushButton::clicked, this, [this] { launch("org.screwos.settings"); });
  connect(power, &QPushButton::clicked, this, [this] { togglePower(); });
}

const StartMenu::Entry* StartMenu::entryFor(const QString& id) const {
  for (const Entry& e : entries_) {
    if (e.id == id) return &e;
  }
  return nullptr;
}

void StartMenu::loadEntries() {
  entries_.clear();
  for (const AppDescriptor& a : ctx_.registry().all()) entries_.push_back({a.id, a.name, a.glyph, {}});
  if (auto* fs = ctx_.appfs()) {
    const auto installed = fs->list_installed_apps();
    if (installed.ok()) {
      for (const auto& info : installed.value) {
        const QString id = QString::fromStdString(info.manifest.id);
        if (entryFor(id) == nullptr) entries_.push_back({id, QString::fromStdString(info.manifest.name), {}, {}});
      }
    }
  }
  // System programs that opt in with X-Screw-StartMenu=true in their launcher (Kry Browse); id "desktop:<file>".
  for (const auto& app : settings::scanApplications(settings::defaultApplicationDirs(), settings::userApplicationsDir())) {
    if (!app.startMenu || app.noDisplay || app.hidden || app.terminal) continue;
    if (settings::execArgv(app.exec).isEmpty()) continue;
    const QString id = "desktop:" + app.id;
    if (entryFor(id) == nullptr) entries_.push_back({id, app.name, {}, app.icon});
  }
  std::sort(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) { return a.name.toLower() < b.name.toLower(); });
}

void StartMenu::rebuildPinned() {
  clearLayout(pinnedGrid_);
  int i = 0;
  for (const QString& id : readPinned(ctx_, "start.pinned")) {
    const Entry* e = entryFor(id);
    if (e == nullptr) continue;
    auto* b = new EntryButton(e->glyph, e->name, true, pinnedHost_);
    b->setLogo(e->logo.isEmpty() ? id : e->logo);
    b->setObjectName("pin:" + id);
    connect(b, &QAbstractButton::clicked, this, [this, id] { launch(id); });
    connect(b, &QWidget::customContextMenuRequested, this, [this, id, b](const QPoint& p) { entryContextMenu(id, b->mapToGlobal(p)); });
    pinnedGrid_->addWidget(b, i / 4, i % 4);
    ++i;
  }
  if (i == 0) {
    auto* l = new QLabel("Nothing is pinned. Right-click an app in All apps and choose Pin to Start.", pinnedHost_);
    l->setObjectName("muted");
    l->setWordWrap(true);
    pinnedGrid_->addWidget(l, 0, 0, 1, 4);
  }
}

void StartMenu::rebuildAll() {
  clearLayout(allCol_);
  QChar letter;
  for (const Entry& e : entries_) {
    const QChar c = e.name.isEmpty() ? QChar('#') : e.name.at(0).toUpper();
    if (c != letter) {
      letter = c;
      auto* h = new QLabel(QString(c), allHost_);
      h->setObjectName("muted");
      h->setContentsMargins(10, 8, 0, 2);
      allCol_->addWidget(h);
    }
    auto* b = new EntryButton(e.glyph, e.name, false, allHost_);
    b->setLogo(e.logo.isEmpty() ? e.id : e.logo);
    b->setObjectName("app:" + e.id);
    const QString id = e.id;
    connect(b, &QAbstractButton::clicked, this, [this, id] { launch(id); });
    connect(b, &QWidget::customContextMenuRequested, this, [this, id, b](const QPoint& p) { entryContextMenu(id, b->mapToGlobal(p)); });
    allCol_->addWidget(b);
  }
  allCol_->addStretch(1);
}

void StartMenu::search(const QString& text) {
  const QString q = text.trimmed();
  files_->cancel();
  results_.clear();
  selected_ = 0;
  if (q.isEmpty()) {
    renderResults();
    pages_->setCurrentIndex(0);
    return;
  }
  std::vector<search::AppEntry> apps;
  for (const Entry& e : entries_) apps.push_back({e.id, e.name});
  for (const SearchResult& r : search::searchStatic(q, apps)) results_.push_back(r);
  for (const SearchResult& r : search::searchRecent(q, QDir::homePath() + "/.local/share/recently-used.xbel")) results_.push_back(r);
  sortResults();
  renderResults();
  pages_->setCurrentIndex(2);
  files_->start(q, {QDir::homePath()});
}

void StartMenu::sortResults() {
  std::stable_sort(results_.begin(), results_.end(), [](const SearchResult& a, const SearchResult& b) {
    if (a.category != b.category) return a.category < b.category;
    return a.score > b.score;
  });
}

void StartMenu::renderResults() {
  clearLayout(resultsCol_);
  rows_.clear();
  const QString q = search_->text().trimmed();
  if (selected_ >= static_cast<int>(results_.size())) selected_ = 0;
  if (results_.empty() && !q.isEmpty()) {
    auto* l = new QLabel("No results for \"" + q.toHtmlEscaped() + "\".", resultsHost_);
    l->setObjectName("muted");
    l->setContentsMargins(10, 8, 0, 0);
    l->setObjectName("noResults");
    resultsCol_->addWidget(l);
  }
  bool haveCat[5] = {false, false, false, false, false};
  for (size_t i = 0; i < results_.size(); ++i) {
    const SearchResult& r = results_[i];
    const int ci = static_cast<int>(r.category);
    if (!haveCat[ci]) {
      haveCat[ci] = true;
      auto* h = new QLabel(categoryName(r.category), resultsHost_);
      h->setObjectName("muted");
      h->setContentsMargins(10, 8, 0, 2);
      resultsCol_->addWidget(h);
    }
    QString glyph;
    if (r.category == SearchResult::Category::App || r.category == SearchResult::Category::Setting) {
      if (const Entry* e = entryFor(r.id)) glyph = e->glyph;
    }
    if (glyph.isEmpty()) glyph = r.category == SearchResult::Category::Command ? ">" : r.isDir ? "D" : r.category == SearchResult::Category::Setting ? "S" : "F";
    auto* b = new EntryButton(glyph, r.title, false, resultsHost_);
    b->setSubtitle(r.subtitle);
    const Entry* le = r.category == SearchResult::Category::App ? entryFor(r.id) : nullptr;
    b->setLogo(r.category == SearchResult::Category::App ? (le != nullptr && !le->logo.isEmpty() ? le->logo : r.id)
               : r.category == SearchResult::Category::Setting ? QString("settings")
               : r.category == SearchResult::Category::Command ? QString("terminal")
               : appicons::categoryLogo(r.isDir ? "folder" : "file"));
    b->setObjectName("result:" + r.id);
    b->setSelectedRow(static_cast<int>(i) == selected_);
    const size_t idx = i;
    connect(b, &QAbstractButton::clicked, this, [this, idx] {
      if (idx < results_.size()) activate(results_[idx]);
    });
    if (r.category == SearchResult::Category::App) {
      const QString id = r.id;
      connect(b, &QWidget::customContextMenuRequested, this, [this, id, b](const QPoint& p) { entryContextMenu(id, b->mapToGlobal(p)); });
    }
    rows_.push_back(b);
    resultsCol_->addWidget(b);
  }
  if (!q.isEmpty() && files_->running()) {
    auto* l = new QLabel("Searching files...", resultsHost_);
    l->setObjectName("muted");
    l->setContentsMargins(10, 8, 0, 0);
    resultsCol_->addWidget(l);
  }
  resultsCol_->addStretch(1);
}

void StartMenu::moveSelection(int delta) {
  if (results_.empty()) return;
  const int n = static_cast<int>(results_.size());
  selected_ = (selected_ + delta % n + n) % n;
  for (size_t i = 0; i < rows_.size(); ++i) static_cast<EntryButton*>(rows_[i])->setSelectedRow(static_cast<int>(i) == selected_);
  if (selected_ >= 0 && selected_ < static_cast<int>(rows_.size())) resultsScroll_->ensureWidgetVisible(rows_[static_cast<size_t>(selected_)]);
}

void StartMenu::activateSelected() {
  if (selected_ >= 0 && selected_ < static_cast<int>(results_.size())) activate(results_[static_cast<size_t>(selected_)]);
}

void StartMenu::activate(const SearchResult& r) {
  switch (r.category) {
    case SearchResult::Category::App:
    case SearchResult::Category::Setting: launch(r.id); break;
    case SearchResult::Category::Command:
      close();
      emit commandRequested(r.id);
      break;
    case SearchResult::Category::File:
    case SearchResult::Category::Recent:
      close();
      emit pathRequested(r.id, r.isDir);
      break;
  }
}

bool StartMenu::eventFilter(QObject* watched, QEvent* e) {
  if (watched == search_ && e->type() == QEvent::KeyPress) {
    const int k = static_cast<QKeyEvent*>(e)->key();
    if (pages_->currentIndex() == 2 && (k == Qt::Key_Down || k == Qt::Key_Up)) {
      moveSelection(k == Qt::Key_Down ? 1 : -1);
      return true;
    }
  }
  return Flyout::eventFilter(watched, e);
}

QStringList StartMenu::resultCategories() const {
  QStringList out;
  for (const auto& r : results_) out << categoryName(r.category);
  return out;
}

void StartMenu::entryContextMenu(const QString& appId, const QPoint& globalPos) {
  QMenu menu(this);
  const bool onStart = readPinned(ctx_, "start.pinned").contains(appId);
  const bool onBar = readPinned(ctx_, "dock.pinned").contains(appId);
  menu.addAction("Open", this, [this, appId] { launch(appId); });
  menu.addSeparator();
  menu.addAction(onStart ? "Unpin from Start" : "Pin to Start", this, [this, appId, onStart] { pinToStart(appId, !onStart); });
  QAction* barAct = menu.addAction(onBar ? "Unpin from taskbar" : "Pin to taskbar", this, [this, appId, onBar] { pinToTaskbar(appId, !onBar); });
  barAct->setEnabled(ctx_.themes().config().getString("taskbar.locked") != "1");
  menu.exec(globalPos);
}

void StartMenu::pinToStart(const QString& appId, bool pin) {
  QStringList l = readPinned(ctx_, "start.pinned");
  l.removeAll(appId);
  if (pin) l << appId;
  writePinned(ctx_, "start.pinned", l);
  rebuildPinned();
}

void StartMenu::pinToTaskbar(const QString& appId, bool pin) {
  if (ctx_.themes().config().getString("taskbar.locked") == "1") return;  // taskbar is locked
  QStringList l = readPinned(ctx_, "dock.pinned");
  l.removeAll(appId);
  if (pin) l << appId;
  writePinned(ctx_, "dock.pinned", l);  // emits themeChanged, which refreshes the taskbar
}

void StartMenu::togglePower() { powerPanel_->setVisible(!powerPanel_->isVisible()); }
bool StartMenu::powerPanelVisible() const { return !powerPanel_->isHidden(); }

/// Recommended: recently used apps (recorded by the shell whenever an app opens) and recently used files (recently-used.xbel).
/// Hidden entirely when the user turns it off (start.recommended = 0) or when there is nothing to show.
void StartMenu::rebuildRecommended() {
  auto* grid = qobject_cast<QGridLayout*>(recHost_->layout());
  clearLayout(grid);
  struct Item { QString label, sub, appId, path; bool isDir; };
  QList<Item> items;
  if (ctx_.themes().config().getString("start.recommended") != "0") {
    for (const QString& id : QString::fromStdString(ctx_.themes().config().getString("start.recent_apps")).split(',', Qt::SkipEmptyParts)) {
      const Entry* e = entryFor(id);
      if (e != nullptr && items.size() < 3) items.push_back({e->name, "Recently used app", id, {}, false});
    }
    for (const SearchResult& r : search::listRecent(QDir::homePath() + "/.local/share/recently-used.xbel", 6 - static_cast<int>(items.size())))
      items.push_back({r.title, "Recent file", {}, r.id, r.isDir});
  }
  recHeader_->setVisible(!items.isEmpty());
  recHost_->setVisible(!items.isEmpty());
  int i = 0;
  for (const Item& it : items) {
    auto* b = new QPushButton(it.label + "\n" + it.sub, recHost_);
    b->setObjectName("recommendedItem");
    b->setStyleSheet(style::themed("QPushButton{text-align:left;padding:6px 10px;background:transparent;}QPushButton:hover{background:#243150;}"));
    b->setToolTip(it.path.isEmpty() ? it.label : it.path);
    {
      const QIcon logo = appicons::icon(!it.appId.isEmpty() ? it.appId : appicons::categoryLogo(it.isDir ? "folder" : "file"));
      if (!logo.isNull()) {
        b->setIcon(logo);
        b->setIconSize(QSize(28, 28));
      }
    }
    if (!it.appId.isEmpty()) connect(b, &QPushButton::clicked, this, [this, id = it.appId] { launch(id); });
    else connect(b, &QPushButton::clicked, this, [this, p = it.path, d = it.isDir] { close(); emit pathRequested(p, d); });
    grid->addWidget(b, i / 2, i % 2);
    ++i;
  }
}

void StartMenu::launch(const QString& appId) {
  close();
  emit appRequested(appId);
}

void StartMenu::showAllApps() { pages_->setCurrentIndex(1); }
void StartMenu::showHome() {
  search_->clear();
  pages_->setCurrentIndex(0);
}

QString StartMenu::page() const {
  switch (pages_->currentIndex()) {
    case 1: return "all";
    case 2: return "search";
    default: return "home";
  }
}
QStringList StartMenu::pinnedIds() const {
  QStringList out;
  for (const QString& id : readPinned(ctx_, "start.pinned")) {
    if (entryFor(id) != nullptr) out << id;
  }
  return out;
}
QStringList StartMenu::allAppIds() const {
  QStringList out;
  for (const Entry& e : entries_) out << e.id;
  return out;
}
QStringList StartMenu::resultIds() const {
  QStringList out;
  for (const auto& r : results_) out << r.id;
  return out;
}

/// Colours that depend on the light/dark chrome; called when the menu is built and every time it opens.
void StartMenu::restyle() {
  setStyleSheet(style::flyoutStyleSheet());
  powerPanel_->setStyleSheet(style::themed("QPushButton{background:#1B2A4A;text-align:center;}QPushButton:hover{background:#243150;}"));
  if (auto* l = findChild<QFrame*>("startLine")) l->setStyleSheet(style::themed("background:#334163;"));
}

void StartMenu::openMenu(const QRect& startRect, bool below, int barThickness) {
  restyle();  // pick up a light/dark change
  loadEntries();
  rebuildPinned();
  rebuildRecommended();
  rebuildAll();
  showHome();
  results_.clear();
  powerPanel_->hide();
  setFixedHeight(qMax(320, qMin(620, parentWidget()->height() - barThickness - 24)));
  openNear(startRect, 0, below);  // left edge, above the Start button
  search_->setFocus();
}

}  // namespace screw::shell
