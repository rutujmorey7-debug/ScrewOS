#include "browserwindow.h"

#include <QActionGroup>
#include <QApplication>
#include <QBuffer>
#include <QCloseEvent>
#include <QCompleter>
#include <QDesktopServices>
#include <QGraphicsDropShadowEffect>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QListView>
#include <QMenu>
#include <QMouseEvent>
#include <QPropertyAnimation>
#include <QRegularExpression>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QWebEngineFindTextResult>
#include <QWebEngineFullScreenRequest>
#include <QWebEngineHistory>
#include <QWebEngineProfile>
#include <QWebEngineSettings>

#include "app.h"
#include "kryscheme.h"
#include "theme.h"
#include "urlutil.h"
#include "webview.h"

namespace screwb {

// ---- AddressBar -------------------------------------------------------------------------------------------------

AddressBar::AddressBar(QWidget* parent) : QFrame(parent), model_(new QStringListModel(this)) {
  setObjectName("addressFrame");
  setProperty("focused", false);
  auto* l = new QHBoxLayout(this);
  l->setContentsMargins(8, 1, 6, 1);
  l->setSpacing(4);
  status_ = new QToolButton(this);
  status_->setAutoRaise(true);
  status_->setFocusPolicy(Qt::NoFocus);
  edit_ = new QLineEdit(this);
  edit_->setObjectName("address");
  edit_->setPlaceholderText("Search or enter address");
  edit_->setClearButtonEnabled(false);
  star_ = new QToolButton(this);
  star_->setAutoRaise(true);
  star_->setFocusPolicy(Qt::NoFocus);
  star_->setToolTip("Bookmark this page (Ctrl+D)");
  l->addWidget(status_);
  l->addWidget(edit_, 1);
  l->addWidget(star_);
  auto* shadow = new QGraphicsDropShadowEffect(this);
  shadow->setBlurRadius(14);
  shadow->setOffset(0, 1);
  shadow->setColor(QColor(0, 0, 0, 38));
  setGraphicsEffect(shadow);

  auto* c = new QCompleter(model_, this);
  c->setCaseSensitivity(Qt::CaseInsensitive);
  c->setFilterMode(Qt::MatchContains);
  c->setCompletionMode(QCompleter::PopupCompletion);
  c->popup()->setObjectName("suggest");
  edit_->setCompleter(c);
  connect(c, QOverload<const QString&>::of(&QCompleter::activated), this, [this](const QString& t) { emit submitted(t); });
  connect(edit_, &QLineEdit::returnPressed, this, [this] { emit submitted(edit_->text()); });
  connect(edit_, &QLineEdit::textEdited, this, &AddressBar::textTyped);
  edit_->installEventFilter(this);
}

void AddressBar::setSuggestions(const QStringList& urls) {
  model_->setStringList(urls);
  if (!urls.isEmpty() && edit_->hasFocus()) {
    edit_->completer()->setCompletionPrefix(edit_->text());
    edit_->completer()->complete();
  }
}

bool AddressBar::eventFilter(QObject* o, QEvent* e) {
  if (o == edit_ && (e->type() == QEvent::FocusIn || e->type() == QEvent::FocusOut)) {
    const bool f = e->type() == QEvent::FocusIn;
    setProperty("focused", f);
    style()->unpolish(this);
    style()->polish(this);
    if (f) QTimer::singleShot(0, edit_, &QLineEdit::selectAll);
  }
  return QFrame::eventFilter(o, e);
}

// ---- FindBar ----------------------------------------------------------------------------------------------------

FindBar::FindBar(QWidget* parent) : QWidget(parent) {
  setObjectName("findbar");
  auto* l = new QHBoxLayout(this);
  l->setContentsMargins(14, 6, 14, 6);
  edit_ = new QLineEdit(this);
  edit_->setObjectName("find");
  edit_->setPlaceholderText("Find in page");
  edit_->setMinimumWidth(280);
  count_ = new QLabel(this);
  prev = new QToolButton(this);
  next = new QToolButton(this);
  close = new QToolButton(this);
  prev->setToolTip("Previous (Shift+Enter)");
  next->setToolTip("Next (Enter)");
  close->setToolTip("Close (Esc)");
  l->addWidget(edit_);
  l->addWidget(count_);
  l->addWidget(prev);
  l->addWidget(next);
  l->addStretch(1);
  l->addWidget(close);
  connect(edit_, &QLineEdit::textChanged, this, [this](const QString& t) { emit searchRequested(t, false); });
  connect(edit_, &QLineEdit::returnPressed, this, [this] { emit searchRequested(edit_->text(), QApplication::keyboardModifiers() & Qt::ShiftModifier); });
  connect(next, &QToolButton::clicked, this, [this] { emit searchRequested(edit_->text(), false); });
  connect(prev, &QToolButton::clicked, this, [this] { emit searchRequested(edit_->text(), true); });
  connect(close, &QToolButton::clicked, this, &FindBar::closed);
  hide();
}
void FindBar::open() {
  show();
  edit_->setFocus();
  edit_->selectAll();
}
void FindBar::setResult(int active, int total) {
  count_->setText(edit_->text().isEmpty() ? QString() : total == 0 ? "No matches" : QString("%1 of %2").arg(active).arg(total));
}

// ---- BrowserWindow ----------------------------------------------------------------------------------------------

BrowserWindow::BrowserWindow(BrowserApp* app, bool isPrivate) : app_(app), private_(isPrivate) {
  setAttribute(Qt::WA_DeleteOnClose);
  if (private_) {
    profile_ = new QWebEngineProfile(this);  // off-the-record: no cookies, cache or history reach the disk
    profile_->settings()->setAttribute(QWebEngineSettings::LocalContentCanAccessRemoteUrls, false);
    privateHandler_ = new KrySchemeHandler(app_->services(), true, this);
    profile_->installUrlSchemeHandler("kry", privateHandler_);
    connect(profile_, &QWebEngineProfile::downloadRequested, this, [this](QWebEngineDownloadRequest* r) { app_->downloads()->handle(r, true); });
  } else {
    profile_ = app_->profile();
  }
  buildUi();
  buildActions();
  refreshTheme();
  resize(1180, 760);
  setMinimumSize(480, 320);
  if (!private_) {
    connect(app_->downloads(), &DownloadManager::downloadStarted, this, [this](const QString& n) { if (isActiveWindow()) showToast("Downloading " + n + "…"); });
    connect(app_->downloads(), &DownloadManager::downloadFinished, this, [this](const QString& n, bool ok) { if (isActiveWindow()) showToast(ok ? n + " downloaded. Open Downloads (Ctrl+J)" : n + " did not finish"); });
  } else {
    connect(app_->downloads(), &DownloadManager::downloadFinished, this, [this](const QString& n, bool ok) { if (isActiveWindow()) showToast(ok ? n + " downloaded" : n + " did not finish"); });
  }
}

BrowserWindow::~BrowserWindow() { app_->windowGone(this); }

void BrowserWindow::buildUi() {
  auto* root = new QWidget(this);
  root->setObjectName("root");
  auto* v = new QVBoxLayout(root);
  v->setContentsMargins(0, 0, 0, 0);
  v->setSpacing(0);

  tabRow_ = new QWidget(root);
  auto* tr = new QHBoxLayout(tabRow_);
  tr->setContentsMargins(8, 0, 8, 0);
  tr->setSpacing(2);
  tabBar_ = new QTabBar(tabRow_);
  tabBar_->setMovable(true);
  tabBar_->setExpanding(false);
  tabBar_->setDocumentMode(true);
  tabBar_->setDrawBase(false);
  tabBar_->setElideMode(Qt::ElideRight);
  tabBar_->setUsesScrollButtons(true);
  tabBar_->setTabsClosable(false);
  tabBar_->setSelectionBehaviorOnRemove(QTabBar::SelectPreviousTab);
  tabBar_->installEventFilter(this);
  newTab_ = new QToolButton(tabRow_);
  newTab_->setToolTip("New tab (Ctrl+T)");
  tr->addWidget(tabBar_);
  tr->addWidget(newTab_);
  tr->addStretch(1);
  if (private_) {
    auto* badge = new QLabel("Private", tabRow_);
    badge->setObjectName("privateBadge");
    tr->addWidget(badge);
  }
  v->addWidget(tabRow_);

  toolbar_ = new QWidget(root);
  toolbar_->setObjectName("toolbar");
  auto* tb = new QHBoxLayout(toolbar_);
  tb->setContentsMargins(10, 7, 10, 7);
  tb->setSpacing(4);
  auto mk = [&](const QString& tip) {
    auto* b = new QToolButton(toolbar_);
    b->setToolTip(tip);
    b->setFocusPolicy(Qt::NoFocus);
    tb->addWidget(b);
    return b;
  };
  back_ = mk("Back (Alt+Left)");
  fwd_ = mk("Forward (Alt+Right)");
  reload_ = mk("Reload (F5)");
  home_ = mk("Home (Alt+Home)");
  address_ = new AddressBar(toolbar_);
  address_->setMinimumHeight(36);
  tb->addSpacing(4);
  tb->addWidget(address_, 1);
  tb->addSpacing(4);
  downloads_ = mk("Downloads (Ctrl+J)");
  menuBtn_ = mk("Menu");
  menuBtn_->setPopupMode(QToolButton::InstantPopup);
  v->addWidget(toolbar_);

  progress_ = new QProgressBar(root);
  progress_->setObjectName("progress");
  progress_->setTextVisible(false);
  progress_->setRange(0, 100);
  progress_->setFixedHeight(3);
  progress_->hide();
  v->addWidget(progress_);

  stack_ = new QStackedWidget(root);
  v->addWidget(stack_, 1);
  find_ = new FindBar(root);
  v->addWidget(find_);
  setCentralWidget(root);

  connect(tabBar_, &QTabBar::currentChanged, this, &BrowserWindow::onCurrentChanged);
  connect(newTab_, &QToolButton::clicked, this, [this] { createTab(QUrl(app_->settings()->homepage()), false); });
  connect(back_, &QToolButton::clicked, this, [this] { if (auto* c = currentView()) c->back(); });
  connect(fwd_, &QToolButton::clicked, this, [this] { if (auto* c = currentView()) c->forward(); });
  connect(reload_, &QToolButton::clicked, this, [this] {
    if (auto* c = currentView()) { if (reload_->property("loading").toBool()) c->stop(); else c->reload(); }
  });
  connect(home_, &QToolButton::clicked, this, [this] { navigate(app_->settings()->homepage()); });
  connect(downloads_, &QToolButton::clicked, this, [this] { navigate("kry://downloads"); });
  connect(address_, &AddressBar::submitted, this, [this](const QString& t) { navigate(t); if (auto* c = currentView()) c->setFocus(); });
  connect(address_, &AddressBar::textTyped, this, [this](const QString& t) { address_->setSuggestions(app_->db()->suggest(t, 8).replaceInStrings(QRegularExpression("\t.*$"), "")); });
  connect(address_->star(), &QToolButton::clicked, this, &BrowserWindow::toggleBookmark);
  connect(find_, &FindBar::searchRequested, this, &BrowserWindow::runFind);
  connect(find_, &FindBar::closed, this, [this] {
    find_->hide();
    if (auto* c = currentView()) { c->findText(QString()); c->setFocus(); }
  });
}

QWidget* BrowserWindow::tabCloseButton(WebView* v) {
  auto* b = new QToolButton(tabBar_);
  b->setObjectName("tabclose");
  b->setIcon(Theme::icon("close", app_->palette().muted, 12));
  b->setIconSize(QSize(12, 12));
  b->setFocusPolicy(Qt::NoFocus);
  b->setToolTip("Close tab");
  connect(b, &QToolButton::clicked, this, [this, v] { closeTab(indexOf(v)); });
  return b;
}

int BrowserWindow::indexOf(WebView* v) const {
  for (int i = 0; i < tabBar_->count(); ++i)
    if (tabBar_->tabData(i).value<QWidget*>() == v) return i;
  return -1;
}

WebView* BrowserWindow::currentView() const {
  const int i = tabBar_->currentIndex();
  return i < 0 ? nullptr : qobject_cast<WebView*>(tabBar_->tabData(i).value<QWidget*>());
}

WebView* BrowserWindow::createTab(const QUrl& url, bool background) {
  auto* v = new WebView(profile_, this);
  stack_->addWidget(v);
  const int idx = tabBar_->addTab("New tab");
  tabBar_->setTabData(idx, QVariant::fromValue<QWidget*>(v));
  tabBar_->setTabButton(idx, QTabBar::RightSide, tabCloseButton(v));
  connectView(v);
  if (!background) tabBar_->setCurrentIndex(idx);
  if (url.isValid() && !url.isEmpty()) v->load(url);
  if (!background && url.isEmpty()) v->setFocus();
  if (!app_->settings()->reduceMotion()) {  // tab content fades in
    auto* fx = new QGraphicsOpacityEffect(v);
    v->setGraphicsEffect(fx);
    auto* a = new QPropertyAnimation(fx, "opacity", v);
    a->setDuration(160);
    a->setStartValue(0.0);
    a->setEndValue(1.0);
    connect(a, &QAbstractAnimation::finished, v, [v] { v->setGraphicsEffect(nullptr); });
    a->start(QAbstractAnimation::DeleteWhenStopped);
  }
  if (!background && (url.isEmpty() || url.scheme() == "kry") && address_) QTimer::singleShot(0, this, [this] { if (!currentView() || currentView()->url().scheme() == "kry" || currentView()->url().isEmpty()) address_->edit()->setFocus(); });
  return v;
}

void BrowserWindow::connectView(WebView* v) {
  connect(v, &QWebEngineView::titleChanged, this, [this, v](const QString& t) {
    const int i = indexOf(v);
    if (i < 0) return;
    tabBar_->setTabText(i, t.isEmpty() ? "New tab" : t);
    tabBar_->setTabToolTip(i, t);
    if (!private_) app_->db()->updateTitle(v->url(), t);
    if (i == tabBar_->currentIndex()) setWindowTitle((t.isEmpty() ? QString("SCREW Browser") : t + " — SCREW Browser") + (private_ ? " (Private)" : ""));
  });
  connect(v, &QWebEngineView::iconChanged, this, [this, v](const QIcon& icon) {
    const int i = indexOf(v);
    if (i < 0) return;
    tabBar_->setTabIcon(i, icon);
    if (!private_ && isWebUrl(v->url()) && !icon.isNull()) {
      QByteArray png;
      QBuffer buf(&png);
      buf.open(QIODevice::WriteOnly);
      icon.pixmap(QSize(32, 32)).save(&buf, "PNG");
      app_->db()->setFavicon(v->url().host(), png);
    }
  });
  connect(v, &QWebEngineView::urlChanged, this, [this, v] { if (v == currentView()) { updateAddress(); updateNav(); updateStar(); } });
  connect(v, &QWebEngineView::loadStarted, this, [this, v] {
    if (v != currentView()) return;
    reload_->setProperty("loading", true);
    reload_->setIcon(Theme::icon("stop", app_->palette().text));
    progress_->setValue(5);
    progress_->show();
    updateNav();
  });
  connect(v, &QWebEngineView::loadProgress, this, [this, v](int p) { if (v == currentView()) progress_->setValue(qMax(p, 8)); });
  connect(v, &QWebEngineView::loadFinished, this, [this, v](bool ok) {
    if (ok && !private_ && isWebUrl(v->url())) app_->db()->addVisit(v->url(), v->title());
    if (v != currentView()) return;
    reload_->setProperty("loading", false);
    reload_->setIcon(Theme::icon("reload", app_->palette().text));
    progress_->hide();
    updateNav();
    updateAddress();
  });
  connect(v->page(), &QWebEnginePage::findTextFinished, this, [this, v](const QWebEngineFindTextResult& r) {
    if (v == currentView()) find_->setResult(r.activeMatch(), r.numberOfMatches());
  });
  connect(v->page(), &QWebEnginePage::fullScreenRequested, this, [this](QWebEngineFullScreenRequest req) {
    req.accept();
    toggleFullScreen(req.toggleOn());
  });
  connect(v->page(), &QWebEnginePage::windowCloseRequested, this, [this, v] { closeTab(indexOf(v)); });
}

void BrowserWindow::closeTab(int i) {
  if (i < 0 || i >= tabBar_->count()) return;
  auto* v = qobject_cast<WebView*>(tabBar_->tabData(i).value<QWidget*>());
  if (!private_ && v && isWebUrl(v->url())) {
    closedTabs_.append(v->url());
    if (closedTabs_.size() > 20) closedTabs_.removeFirst();
  }
  if (tabBar_->count() == 1) {
    close();
    return;
  }
  tabBar_->removeTab(i);
  if (v) {
    stack_->removeWidget(v);
    v->page()->setParent(nullptr);  // let the page die before its view (and its profile) so Chromium does not warn
    v->deleteLater();
    v->page()->deleteLater();
  }
}

void BrowserWindow::onCurrentChanged(int i) {
  auto* v = i < 0 ? nullptr : qobject_cast<WebView*>(tabBar_->tabData(i).value<QWidget*>());
  if (!v) return;
  stack_->setCurrentWidget(v);
  find_->hide();
  updateAddress();
  updateNav();
  updateStar();
  const QString t = v->title();
  setWindowTitle((t.isEmpty() ? QString("SCREW Browser") : t + " — SCREW Browser") + (private_ ? " (Private)" : ""));
  const bool loading = v->page()->isLoading();
  reload_->setProperty("loading", loading);
  reload_->setIcon(Theme::icon(loading ? "stop" : "reload", app_->palette().text));
  progress_->setVisible(loading);
}

void BrowserWindow::navigate(const QString& text) {
  const auto c = classify(text, app_->settings()->searchTemplate());
  if (!currentView()) createTab(c.url, false);
  else currentView()->load(c.url);
}

void BrowserWindow::updateNav() {
  auto* v = currentView();
  back_->setEnabled(v && v->history()->canGoBack());
  fwd_->setEnabled(v && v->history()->canGoForward());
}

void BrowserWindow::updateAddress() {
  auto* v = currentView();
  if (!v || address_->edit()->hasFocus()) return;
  const QUrl u = v->url();
  const bool home = u.scheme() == "kry" && u.host() == "home";
  address_->edit()->setText(home || u.isEmpty() ? QString() : displayText(u));
  address_->edit()->setCursorPosition(0);
  const QColor muted = app_->palette().muted;
  if (u.scheme() == "https" || u.scheme() == "kry") {
    address_->status()->setIcon(Theme::icon("lock", muted, 16));
    address_->status()->setToolTip(u.scheme() == "kry" ? "SCREW Browser page" : "Connection is secure (HTTPS)");
  } else if (u.scheme() == "http") {
    address_->status()->setIcon(Theme::icon("warn", app_->palette().danger, 16));
    address_->status()->setToolTip("Connection is not secure (HTTP)");
  } else {
    address_->status()->setIcon(Theme::icon("search", muted, 16));
    address_->status()->setToolTip(QString());
  }
  address_->star()->setVisible(isWebUrl(u));
}

void BrowserWindow::updateStar() {
  auto* v = currentView();
  const bool on = v && app_->db()->isBookmarked(v->url());
  address_->star()->setIcon(Theme::icon(on ? "star-fill" : "star", on ? app_->palette().accent : app_->palette().muted, 18));
  address_->star()->setToolTip(on ? "Remove bookmark (Ctrl+D)" : "Bookmark this page (Ctrl+D)");
}

void BrowserWindow::toggleBookmark() {
  auto* v = currentView();
  if (!v || !isWebUrl(v->url())) return;
  if (app_->db()->isBookmarked(v->url())) {
    app_->db()->removeBookmarkByUrl(v->url());
    showToast("Bookmark removed");
  } else {
    app_->db()->addBookmark(v->url(), v->title());
    showToast("Bookmarked");
  }
  updateStar();
}

void BrowserWindow::showFind() {
  find_->open();
  if (auto* v = currentView(); v && !find_->edit()->text().isEmpty()) runFind(find_->edit()->text(), false);
}

void BrowserWindow::runFind(const QString& text, bool backward) {
  auto* v = currentView();
  if (!v) return;
  if (text.isEmpty()) {
    v->findText(QString());
    find_->setResult(0, 0);
    return;
  }
  v->findText(text, backward ? QWebEnginePage::FindBackward : QWebEnginePage::FindFlags());
}

void BrowserWindow::toggleFullScreen(bool on) {
  if (on == fullScreen_) return;
  fullScreen_ = on;
  tabRow_->setVisible(!on);
  toolbar_->setVisible(!on);
  if (on) { find_->hide(); showFullScreen(); } else showNormal();
}

void BrowserWindow::zoom(double d) {
  auto* v = currentView();
  if (!v) return;
  v->setZoomFactor(d == 0 ? 1.0 : qBound(0.25, v->zoomFactor() + d, 5.0));
  showToast(QString("Zoom %1%").arg(qRound(v->zoomFactor() * 100)));
}

void BrowserWindow::showToast(const QString& text) {
  if (!toast_) {
    toast_ = new QLabel(this);
    toast_->setAlignment(Qt::AlignCenter);
    toast_->setAttribute(Qt::WA_TransparentForMouseEvents);
  }
  const Palette& p = app_->palette();
  toast_->setStyleSheet(QString("background:%1;color:%2;border-radius:14px;padding:9px 18px;font-size:13px;").arg(p.text.name(), p.bg.name()));
  toast_->setText(text);
  toast_->adjustSize();
  toast_->move((width() - toast_->width()) / 2, height() - toast_->height() - 28);
  toast_->show();
  toast_->raise();
  QTimer::singleShot(2600, toast_, [t = QPointer<QLabel>(toast_), text] { if (t && t->text() == text) t->hide(); });
}

void BrowserWindow::refreshTheme() {
  const Palette& p = app_->palette();
  back_->setIcon(Theme::icon("back", p.text));
  fwd_->setIcon(Theme::icon("forward", p.text));
  reload_->setIcon(Theme::icon(reload_->property("loading").toBool() ? "stop" : "reload", p.text));
  home_->setIcon(Theme::icon("home", p.text));
  downloads_->setIcon(Theme::icon("download", p.text));
  menuBtn_->setIcon(Theme::icon("menu", p.text));
  newTab_->setIcon(Theme::icon("plus", p.muted));
  find_->prev->setIcon(Theme::icon("up", p.text, 16));
  find_->next->setIcon(Theme::icon("down", p.text, 16));
  find_->close->setIcon(Theme::icon("close", p.text, 16));
  for (int i = 0; i < tabBar_->count(); ++i)
    if (auto* b = qobject_cast<QToolButton*>(tabBar_->tabButton(i, QTabBar::RightSide))) b->setIcon(Theme::icon("close", p.muted, 12));
  updateAddress();
  updateStar();
}

void BrowserWindow::reloadInternalPages() {
  for (int i = 0; i < tabBar_->count(); ++i)
    if (auto* v = qobject_cast<WebView*>(tabBar_->tabData(i).value<QWidget*>()); v && v->url().scheme() == "kry") v->reload();
}

bool BrowserWindow::eventFilter(QObject* o, QEvent* e) {
  if (o == tabBar_ && e->type() == QEvent::MouseButtonRelease) {
    auto* m = static_cast<QMouseEvent*>(e);
    if (m->button() == Qt::MiddleButton) {
      const int i = tabBar_->tabAt(m->position().toPoint());
      if (i >= 0) { closeTab(i); return true; }
    }
  }
  if (o == tabBar_ && e->type() == QEvent::MouseButtonDblClick && static_cast<QMouseEvent*>(e)->button() == Qt::LeftButton &&
      tabBar_->tabAt(static_cast<QMouseEvent*>(e)->position().toPoint()) < 0) {
    createTab(QUrl(app_->settings()->homepage()), false);
    return true;
  }
  return QMainWindow::eventFilter(o, e);
}

void BrowserWindow::closeEvent(QCloseEvent* e) {
  // Stop every page before the window (and a private profile) is destroyed.
  for (int i = tabBar_->count() - 1; i >= 0; --i)
    if (auto* v = qobject_cast<WebView*>(tabBar_->tabData(i).value<QWidget*>())) {
      v->stop();
      v->page()->setParent(nullptr);
      v->page()->deleteLater();
    }
  e->accept();
}

void BrowserWindow::buildActions() {
  auto act = [this](const QString& text, const QKeySequence& ks, auto fn) {
    auto* a = new QAction(text, this);
    if (!ks.isEmpty()) a->setShortcut(ks);
    a->setShortcutContext(Qt::WindowShortcut);
    connect(a, &QAction::triggered, this, fn);
    addAction(a);
    return a;
  };
  auto* newTab = act("New tab", QKeySequence::AddTab, [this] { createTab(QUrl(app_->settings()->homepage()), false); });
  auto* newWin = act("New window", QKeySequence::New, [this] { app_->newWindow(false); });
  auto* newPriv = act("New private window", QKeySequence("Ctrl+Shift+N"), [this] { app_->newWindow(true); });
  act("Close tab", QKeySequence("Ctrl+W"), [this] { closeTab(tabBar_->currentIndex()); });
  act("Reopen closed tab", QKeySequence("Ctrl+Shift+T"), [this] {
    if (!closedTabs_.isEmpty()) createTab(closedTabs_.takeLast(), false);
  });
  auto focusAddr = [this] { address_->edit()->setFocus(); address_->edit()->selectAll(); };
  act("Focus address bar", QKeySequence("Ctrl+L"), focusAddr);
  act("Focus address bar", QKeySequence("F6"), focusAddr);
  act("Focus address bar", QKeySequence("Alt+D"), focusAddr);
  act("Reload", QKeySequence("F5"), [this] { if (auto* c = currentView()) c->reload(); });
  act("Reload", QKeySequence("Ctrl+R"), [this] { if (auto* c = currentView()) c->reload(); });
  act("Hard reload", QKeySequence("Ctrl+Shift+R"), [this] { if (auto* c = currentView()) c->triggerPageAction(QWebEnginePage::ReloadAndBypassCache); });
  act("Stop", QKeySequence("Esc"), [this] {
    if (find_->isVisible()) { emit find_->closed(); return; }
    if (fullScreen_) { toggleFullScreen(false); return; }
    if (auto* c = currentView()) c->stop();
  });
  act("Back", QKeySequence("Alt+Left"), [this] { if (auto* c = currentView()) c->back(); });
  act("Forward", QKeySequence("Alt+Right"), [this] { if (auto* c = currentView()) c->forward(); });
  act("Home", QKeySequence("Alt+Home"), [this] { navigate(app_->settings()->homepage()); });
  auto* findA = act("Find in page", QKeySequence::Find, [this] { showFind(); });
  act("Find next", QKeySequence("F3"), [this] { runFind(find_->edit()->text(), false); });
  act("Find previous", QKeySequence("Shift+F3"), [this] { runFind(find_->edit()->text(), true); });
  auto* fs = act("Full screen", QKeySequence("F11"), [this] { toggleFullScreen(!fullScreen_); });
  auto* bm = act("Bookmark this page", QKeySequence("Ctrl+D"), [this] { toggleBookmark(); });
  auto* hist = act("History", QKeySequence("Ctrl+H"), [this] { createTab(QUrl("kry://history"), false); });
  auto* dls = act("Downloads", QKeySequence("Ctrl+J"), [this] { createTab(QUrl("kry://downloads"), false); });
  act("Bookmarks", QKeySequence("Ctrl+Shift+O"), [this] { createTab(QUrl("kry://bookmarks"), false); });
  auto* zin = act("Zoom in", QKeySequence("Ctrl+="), [this] { zoom(0.1); });
  act("Zoom in", QKeySequence("Ctrl++"), [this] { zoom(0.1); });
  auto* zout = act("Zoom out", QKeySequence("Ctrl+-"), [this] { zoom(-0.1); });
  auto* zres = act("Reset zoom", QKeySequence("Ctrl+0"), [this] { zoom(0); });
  act("Next tab", QKeySequence("Ctrl+Tab"), [this] { tabBar_->setCurrentIndex((tabBar_->currentIndex() + 1) % tabBar_->count()); });
  act("Previous tab", QKeySequence("Ctrl+Shift+Tab"), [this] { tabBar_->setCurrentIndex((tabBar_->currentIndex() + tabBar_->count() - 1) % tabBar_->count()); });
  for (int n = 1; n <= 9; ++n)
    act(QString("Tab %1").arg(n), QKeySequence(QString("Ctrl+%1").arg(n)), [this, n] { tabBar_->setCurrentIndex(n == 9 ? tabBar_->count() - 1 : qMin(n - 1, tabBar_->count() - 1)); });

  auto* menu = new QMenu(this);
  menu->addAction(newTab);
  menu->addAction(newWin);
  menu->addAction(newPriv);
  menu->addSeparator();
  menu->addAction(hist);
  menu->addAction("Bookmarks", this, [this] { createTab(QUrl("kry://bookmarks"), false); });
  menu->addAction(dls);
  menu->addAction("News", this, [this] { createTab(QUrl("kry://news"), false); });
  menu->addSeparator();
  menu->addAction(bm);
  menu->addAction(findA);
  auto* zm = menu->addMenu("Zoom");
  zm->addAction(zin);
  zm->addAction(zout);
  zm->addAction(zres);
  menu->addAction(fs);
  menu->addSeparator();
  menu->addAction("Settings", this, [this] { createTab(QUrl("kry://settings"), false); });
  menu->addAction("About SCREW Browser", this, [this] { createTab(QUrl("kry://about"), false); });
  menu->addSeparator();
  menu->addAction("Quit", this, [] { QApplication::closeAllWindows(); });
  menuBtn_->setMenu(menu);
}

}  // namespace screwb
