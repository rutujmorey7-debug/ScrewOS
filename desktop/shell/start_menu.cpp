#include "start_menu.h"

#include <pwd.h>
#include <unistd.h>

#include <QAbstractButton>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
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

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    if (isDown()) p.setBrush(style::pressed());
    else if (underMouse()) p.setBrush(style::hover());
    else p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), style::kItemRadius, style::kItemRadius);
    const QRectF t = tile_ ? QRectF(width() / 2.0 - 16, 12, 32, 32) : QRectF(10, (height() - 30) / 2.0, 30, 30);
    p.setBrush(color_);
    p.drawRoundedRect(t, 8, 8);
    p.setPen(Qt::white);
    p.setFont(style::uiFont(glyph_.size() > 1 ? 9 : 11, true));
    p.drawText(t, Qt::AlignCenter, glyph_);
    p.setPen(style::text());
    p.setFont(style::uiFont(9));
    if (tile_) {
      const QRect r(4, 52, width() - 8, 28);
      p.drawText(r, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, p.fontMetrics().elidedText(name_, Qt::ElideRight, r.width() * 2 - 8));
    } else {
      p.drawText(QRect(50, 0, width() - 58, height()), Qt::AlignVCenter | Qt::AlignLeft, p.fontMetrics().elidedText(name_, Qt::ElideRight, width() - 58));
    }
  }
  void enterEvent(QEnterEvent*) override { update(); }
  void leaveEvent(QEvent*) override { update(); }

 private:
  bool tile_;
  QString name_, glyph_;
  QColor color_;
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
  search_->setPlaceholderText("Search apps");
  search_->setClearButtonEnabled(true);
  col->addWidget(search_);
  connect(search_, &QLineEdit::textChanged, this, [this](const QString& t) { search(t); });
  connect(search_, &QLineEdit::returnPressed, this, [this] {
    if (!results_.isEmpty()) launch(results_.first());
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
  allPage->setObjectName("allAppsPage");
  resPage->setObjectName("searchPage");

  // Footer: profile on the left, Settings and Power on the right.
  powerPanel_ = new QWidget(this);
  powerPanel_->setObjectName("powerPanel");
  auto* pl = new QHBoxLayout(powerPanel_);
  pl->setContentsMargins(0, 0, 0, 0);
  pl->setSpacing(6);
  struct P { const char* label; const char* action; const char* name; };
  for (const P& p : {P{"Exit desktop", "exit", "powerExit"}, P{"Restart", "restart", "powerRestart"}, P{"Shut down", "shutdown", "powerShutdown"}}) {
    auto* b = new QPushButton(p.label, powerPanel_);
    b->setObjectName(p.name);
    b->setStyleSheet("QPushButton{background:#1B2A4A;text-align:center;}QPushButton:hover{background:#243150;}");
    const QString action = p.action;
    connect(b, &QPushButton::clicked, this, [this, action] {
      close();
      emit powerRequested(action);
    });
    pl->addWidget(b, 1);
  }
  powerPanel_->hide();
  col->addWidget(powerPanel_);

  auto* line = new QFrame(this);
  line->setFixedHeight(1);
  line->setStyleSheet("background:#334163;");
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
  for (const AppDescriptor& a : ctx_.registry().all()) entries_.push_back({a.id, a.name, a.glyph});
  if (auto* fs = ctx_.appfs()) {
    const auto installed = fs->list_installed_apps();
    if (installed.ok()) {
      for (const auto& info : installed.value) {
        const QString id = QString::fromStdString(info.manifest.id);
        if (entryFor(id) == nullptr) entries_.push_back({id, QString::fromStdString(info.manifest.name), {}});
      }
    }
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
  if (q.isEmpty()) {
    results_.clear();
    pages_->setCurrentIndex(0);
    return;
  }
  clearLayout(resultsCol_);
  QStringList starts, contains;
  for (const Entry& e : entries_) {
    if (e.name.startsWith(q, Qt::CaseInsensitive)) starts << e.id;
    else if (e.name.contains(q, Qt::CaseInsensitive) || e.id.contains(q, Qt::CaseInsensitive)) contains << e.id;
  }
  results_ = starts + contains;
  for (const QString& id : results_) {
    const Entry* e = entryFor(id);
    auto* b = new EntryButton(e->glyph, e->name, false, resultsHost_);
    b->setObjectName("result:" + id);
    connect(b, &QAbstractButton::clicked, this, [this, id] { launch(id); });
    connect(b, &QWidget::customContextMenuRequested, this, [this, id, b](const QPoint& p) { entryContextMenu(id, b->mapToGlobal(p)); });
    resultsCol_->addWidget(b);
  }
  if (results_.isEmpty()) {
    auto* l = new QLabel("No apps match \"" + q.toHtmlEscaped() + "\".", resultsHost_);
    l->setObjectName("muted");
    l->setContentsMargins(10, 8, 0, 0);
    resultsCol_->addWidget(l);
  }
  resultsCol_->addStretch(1);
  pages_->setCurrentIndex(2);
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
QStringList StartMenu::resultIds() const { return results_; }

void StartMenu::openMenu(const QRect& startRect) {
  loadEntries();
  rebuildPinned();
  rebuildAll();
  showHome();
  powerPanel_->hide();
  setFixedHeight(qMax(320, qMin(620, parentWidget()->height() - style::kBarHeight - 24)));
  openAbove(startRect, false);
  search_->setFocus();
}

}  // namespace screw::shell
