#include "shell_window.h"
#include "settings/app_entries.h"
#include "window_placement.h"
#include "sound_player.h"

#include "ai_cursor.h"
#include "desktop_control.h"

#include <signal.h>
#include <sys/wait.h>

#include <QApplication>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QMessageBox>
#include <QProcess>
#include <QResizeEvent>
#include <QShortcut>
#include <QTimer>
#include <algorithm>
#include <cerrno>

#include "app_frame.h"
#include "app_switcher.h"
#include "run_dialog.h"
#include "shortcut_manager.h"
#include "app_registry.h"
#include "desktop_view.h"
#include "pinning.h"
#include "shell_context.h"
#include "shell_style.h"
#include "notification_center.h"
#include "notification_model.h"
#include "start_menu.h"
#include "flyout.h"
#include "motion_fx.h"
#include "taskbar.h"
#include "task_view.h"
#include <QPropertyAnimation>
#include <QStandardPaths>
#include <QCursor>

namespace screw::shell {

using desktop::WindowEvent;
using desktop::WindowId;
using desktop::WindowState;

/// The shell's side of DesktopControl: translates between the window model and the plain ids the AI sees.
class ShellDesktopHost : public DesktopHost {
 public:
  ShellDesktopHost(ShellWindow& sw, ShellContext& ctx) : sw_(sw), ctx_(ctx) {}
  std::vector<DeskApp> apps() const override {
    std::vector<DeskApp> v;
    for (const auto& a : ctx_.registry().all()) v.push_back({a.id, a.name});
    return v;
  }
  std::vector<DeskWindow> windows() const override {
    std::vector<DeskWindow> v;
    for (const WindowId id : ctx_.windows().all())
      if (const desktop::Window* w = ctx_.windows().find(id))
        v.push_back({static_cast<quint32>(w->id), QString::fromStdString(w->appId), QString::fromStdString(w->title), QString::fromLatin1(desktop::toString(w->state))});
    return v;
  }
  quint32 openApp(const QString& appId, const QString& arg) override { return static_cast<quint32>(sw_.openApp(appId, arg)); }
  bool focusWindow(quint32 id) override {
    if (ctx_.windows().find(id) == nullptr) return false;
    ctx_.windows().focus(id);
    return true;
  }
  bool closeWindow(quint32 id) override { return ctx_.windows().find(id) != nullptr && sw_.closeWindow(id); }
  QWidget* contentOf(quint32 id) override {
    AppFrame* f = sw_.frameFor(id);
    return f != nullptr ? f->content() : nullptr;
  }

 private:
  ShellWindow& sw_;
  ShellContext& ctx_;
};


ShellWindow::ShellWindow(ShellContext& context, QWidget* parent) : QWidget(parent), ctx_(context) {
  Flyout::setMotionProvider([&context](double ms) { return context.themes().animationMs(ms); });
  applyChromeTheme();  // light or dark chrome must be known before any shell widget builds its style sheet
  setObjectName("shellWindow");
  desktop_ = new DesktopView(ctx_, this);
  taskbar_ = new Taskbar(ctx_, this);
  toast_ = new QLabel(this);
  toast_->setObjectName("toast");
  toast_->setWordWrap(true);
  toast_->setMargin(6);
  toast_->setFixedWidth(280);
  toast_->hide();
  toastTimer_ = new QTimer(this);
  toastTimer_->setSingleShot(true);
  connect(toastTimer_, &QTimer::timeout, toast_, &QLabel::hide);
  reapTimer_ = new QTimer(this);
  connect(reapTimer_, &QTimer::timeout, this, [this] { reapExternal(); });
  reapTimer_->start(1500);

  aiHost_ = new ShellDesktopHost(*this, ctx_);
  aiControl_ = new DesktopControl(*aiHost_, this);
  aiCursor_ = new AiCursor(this);
  aiBar_ = new AiControlBar(this);
  aiControl_->setCursor(aiCursor_);
  aiBar_->hide();
  ctx_.setAiControl(aiControl_);
  connect(aiControl_, &DesktopControl::stateChanged, this, [this](DesktopControl::State st) {
    const bool on = st == DesktopControl::State::Running || st == DesktopControl::State::Paused;
    aiBar_->setVisible(on);
    aiBar_->setRunning(on, st == DesktopControl::State::Paused);
    relayout();
  });
  connect(aiBar_, &AiControlBar::pauseToggled, this, [this] {
    if (aiControl_->state() == DesktopControl::State::Paused) aiControl_->resume();
    else aiControl_->pause();
  });
  connect(aiBar_, &AiControlBar::stopRequested, aiControl_, &DesktopControl::stop);
  ctx_.windows().setListener([this](const WindowEvent& e) { onWindowEvent(e); });
  connect(&ctx_, &ShellContext::openRequested, this, [this](const QString& id, const QString& arg) { openApp(id, arg); });
  connect(&ctx_, &ShellContext::notify, this, [this](const QString& t, const QString& b) { showNotification(t, b); });
  connect(&ctx_, &ShellContext::quitRequested, qApp, &QApplication::quit);
  startMenu_ = new StartMenu(ctx_, this);
  connect(startMenu_, &StartMenu::appRequested, this, [this](const QString& id) { openApp(id); });
  connect(startMenu_, &StartMenu::closed, this, [this] { taskbar_->setStartActive(false); });
  connect(startMenu_, &StartMenu::powerRequested, this, [this](const QString& a) {
    requestPower(a == "restart" ? PowerAction::Restart : a == "shutdown" ? PowerAction::ShutDown : a == "suspend" ? PowerAction::Suspend : a == "lock" ? PowerAction::Lock : a == "logout" ? PowerAction::LogOut : PowerAction::ExitDesktop);
  });
  connect(taskbar_, &Taskbar::startClicked, this, [this] {
    // A click outside closes the menu first; clicking Start itself while it is open must toggle it off, not reopen it.
    if (startMenu_->isVisible() || startMenu_->justClosed()) {
      startMenu_->close();
      return;
    }
    showStartMenu();
  });
  connect(taskbar_, &Taskbar::searchClicked, this, [this] {
    if (startMenu_->isVisible() || startMenu_->justClosed()) {
      startMenu_->close();
      return;
    }
    showStartMenu();
  });
  connect(startMenu_, &StartMenu::commandRequested, this, [this](const QString& id) { runCommand(id); });
  connect(startMenu_, &StartMenu::pathRequested, this, [this](const QString& path, bool isDir) { openPath(path, isDir); });
  connect(taskbar_, &Taskbar::launchRequested, this, [this](const QString& id) { openApp(id); });
  connect(taskbar_, &Taskbar::appContextMenu, this, [this](const QString& id, const QPoint& p) { showAppMenu(id, p); });
  notifications_ = new NotificationModel(this);
  connect(&ctx_, &ShellContext::notificationsClearRequested, notifications_, &NotificationModel::clear);
  connect(notifications_, &NotificationModel::changed, this, [this] { taskbar_->setNotificationCount(notifications_->count()); });
  center_ = new NotificationCenter(*notifications_, ctx_, this);
  connect(taskbar_, &Taskbar::notificationsClicked, this, [this] {
    if (center_->isVisible() || center_->justClosed()) {
      center_->close();
      return;
    }
    showNotificationCenter();
  });
  connect(taskbar_, &Taskbar::barContextMenu, this, [this](const QPoint& p) { showBarMenu(p); });
  connect(taskbar_, &Taskbar::closeRequested, this, [this](const QString& appId) {
    const auto ids = ctx_.windows().windowsOfApp(appId.toStdString());
    if (ids.empty()) return;
    const auto f = std::find(ids.begin(), ids.end(), ctx_.windows().focused());
    closeWindow(f != ids.end() ? *f : ids.back());  // middle-click closes the active window of the app, else the newest
  });
  connect(taskbar_, &Taskbar::taskClicked, this, [this](WindowId id) {
    auto& wm = ctx_.windows();
    const desktop::Window* w = wm.find(id);
    if (w == nullptr) return;
    // Classic behaviour: clicking the active window's button minimizes it; otherwise bring it forward.
    if (wm.focused() == id && w->state != WindowState::Minimized) wm.minimize(id);
    else wm.focus(id);
  });
  connect(&ctx_.themes(), &ThemeManager::themeChanged, this, [this] {
    applyChromeTheme();
    taskbar_->refresh();
    relayout();
    update();
  });
  taskView_ = new TaskView(ctx_, this);
  taskView_->hide();
  taskView_->thumbnail = [this](WindowId id) { AppFrame* f = frameFor(id); return f != nullptr ? f->grab() : QPixmap(); };
  connect(taskView_, &TaskView::closeWindowRequested, this, [this](WindowId id) { closeWindow(id); if (taskView_->isVisible()) taskView_->refresh(); });
  applyChromeTheme();
  connect(taskbar_, &Taskbar::taskViewClicked, this, [this] { toggleTaskView(); });
  connect(taskbar_, &Taskbar::showDesktopClicked, this, [this] { showDesktop(); });
  connect(&ctx_.themes(), &ThemeManager::settingChanged, this, [this](const QString& key) {
    if (key.startsWith("taskbar.")) {
      applyChromeTheme();
      taskbar_->update();
      relayout();
      update();
    }
  });
  autoHideTimer_ = new QTimer(this);
  connect(autoHideTimer_, &QTimer::timeout, this, [this] { pollAutoHide(); });
  autoHideTimer_->start(120);
  shownTimer_.start();
  switcher_ = new AppSwitcher(ctx_, this);
  run_ = new RunDialog(ctx_, this);
  connect(run_, &RunDialog::openApp, this, [this](const QString& id) { openApp(id); });
  connect(run_, &RunDialog::openPath, this, [this](const QString& p, bool d) { openPath(p, d); });
  connect(run_, &RunDialog::startProgram, this, [this](const QString& prog, const QStringList& args) {
    if (!QProcess::startDetached(prog, args)) showNotification("Cannot start the program", prog);
  });
  installShortcuts();
  relayout();
}

void ShellWindow::applyChromeTheme() {
  const std::string mode = ctx_.themes().config().getString("taskbar.theme");
  bool light = ctx_.themes().theme().mode == desktop::ThemeMode::Light;
  if (mode == "light") light = true;
  else if (mode == "dark") light = false;
  style::setLight(light);
}

/// Taskbar rectangle when shown, and the area left for windows. With auto-hide the windows use the whole screen.
QRect ShellWindow::barRect(bool shown) const {
  const int h = taskbar_->thickness();
  const int y = taskbar_->atTop() ? (shown ? 0 : -h + 2) : (shown ? height() - h : height() - 2);
  return QRect(0, y, width(), h);
}

void ShellWindow::relayout() {
  const QRect full = rect();
  if (full.width() <= 0 || full.height() <= 0) return;
  const int barH = taskbar_->thickness();
  const bool hide = taskbar_->autoHide();
  const int reserved = hide ? 0 : barH;
  const int top = (!hide && taskbar_->atTop()) ? barH : 0;
  desktop_->setGeometry(0, top, full.width(), full.height() - reserved);
  barShown_ = !hide || barShown_;
  taskbar_->setGeometry(barRect(barShown_));
  // Windows live beside the taskbar; snapping and maximizing use the area it leaves.
  ctx_.windows().setScreen({0, 0, full.width(), full.height()}, {0, top, full.width(), full.height() - reserved});
  for (auto& [id, frame] : frames_) frame->syncFromModel();
  taskbar_->raise();
  if (aiBar_ != nullptr) {
    const int ay = taskbar_->atTop() ? full.height() - aiBar_->sizeHint().height() : full.height() - reserved - aiBar_->sizeHint().height();
    aiBar_->setGeometry(0, ay, full.width(), aiBar_->sizeHint().height());
    aiBar_->raise();
    aiCursor_->fitToParent();
    aiCursor_->raise();
  }
  toast_->move(full.width() - toast_->width() - 8, taskbar_->atTop() ? top + 8 : full.height() - reserved - toast_->height() - 8);
  if (taskView_ != nullptr && taskView_->isVisible()) taskView_->setGeometry(desktop_->geometry());
}

/// Auto-hide: the bar slides away when the pointer leaves it and returns when the pointer touches the screen edge.
void ShellWindow::pollAutoHide() {
  if (!taskbar_->autoHide()) {
    if (!barShown_) {
      barShown_ = true;
      relayout();
    }
    return;
  }
  const QPoint pos = mapFromGlobal(QCursor::pos());
  const bool top = taskbar_->atTop();
  const bool atEdge = rect().contains(pos) && (top ? pos.y() <= 1 : pos.y() >= height() - 2);
  const bool inBar = barRect(true).contains(pos);
  const bool busy = taskbar_->activeFlyout() != nullptr || startMenu_->isVisible() || center_->isVisible() || QApplication::activePopupWidget() != nullptr;
  bool want = barShown_;
  if (!barShown_ && atEdge) want = true;
  else if (barShown_ && !inBar && !busy && shownTimer_.elapsed() > 500) want = false;
  if (want == barShown_) return;
  barShown_ = want;
  if (want) shownTimer_.restart();
  const QRect target = barRect(want);
  const int ms = ctx_.themes().animationMs(160);
  if (ms <= 0) {
    taskbar_->setGeometry(target);
  } else {
    auto* a = new QPropertyAnimation(taskbar_, "geometry", this);
    a->setDuration(ms);
    a->setEasingCurve(QEasingCurve::OutCubic);
    a->setStartValue(taskbar_->geometry());
    a->setEndValue(target);
    a->start(QAbstractAnimation::DeleteWhenStopped);
  }
  taskbar_->raise();
}

namespace {
/// Opaque black cover that is removed when its fade ends.
class Curtain : public QWidget {
 public:
  explicit Curtain(QWidget* parent) : QWidget(parent) { setAttribute(Qt::WA_TransparentForMouseEvents); }
 protected:
  void paintEvent(QPaintEvent*) override { QPainter(this).fillRect(rect(), Qt::black); }
};
}  // namespace

void ShellWindow::playStartupFade() {
  const int ms = ctx_.themes().animationMs(900);
  if (ms <= 0) return;
  auto* curtain = new Curtain(this);
  curtain->setGeometry(rect());
  curtain->show();
  curtain->raise();
  fx::fadeOut(curtain, ms, [curtain] { curtain->hide(); curtain->deleteLater(); });
}

void ShellWindow::resizeEvent(QResizeEvent*) { relayout(); }

AppFrame* ShellWindow::frameFor(WindowId id) const {
  const auto it = frames_.find(id);
  return it == frames_.end() ? nullptr : it->second;
}

int ShellWindow::visibleFrameCount() const {
  int n = 0;
  for (const auto& [id, f] : frames_) n += f->isVisible() ? 1 : 0;
  return n;
}

WindowId ShellWindow::openApp(const QString& appId, const QString& argument) {
  const AppDescriptor* app = ctx_.registry().find(appId);
  if (app != nullptr) {  // remember for Start > Recommended (latest first, at most 6)
    QStringList recent = QString::fromStdString(ctx_.themes().config().getString("start.recent_apps")).split(',', Qt::SkipEmptyParts);
    recent.removeAll(appId);
    recent.prepend(appId);
    while (recent.size() > 6) recent.removeLast();
    ctx_.themes().setSetting("start.recent_apps", recent.join(',').toStdString());
  }
  if (app == nullptr) {
    launchExternal(appId);
    return desktop::kNoWindow;
  }
  if (app->singleInstance) {
    const auto existing = ctx_.windows().windowsOfApp(appId.toStdString());
    if (!existing.empty()) {
      ctx_.windows().focus(existing.front());
      return existing.front();
    }
  }
  ctx_.pendingArgument = argument;
  QWidget* content = app->create(ctx_);
  ctx_.pendingArgument.clear();
  if (content == nullptr) {
    showNotification("Cannot open " + app->name, "The application could not be created.");
    return desktop::kNoWindow;
  }
  const desktop::Rect work = ctx_.windows().workArea();
  desktop::WindowSpec spec;
  spec.appId = appId.toStdString();
  spec.title = app->name.toStdString();
  spec.minWidth = app->minimumSize.width() + AppFrame::kExtraW;
  spec.minHeight = app->minimumSize.height() + AppFrame::kExtraH;
  spec.resizable = app->resizable;
  const int step = 24 * (cascade_++ % 8);
  const PlacedRect pr = placeInWorkArea(work.x, work.y, work.w, work.h, app->defaultSize.width() + AppFrame::kExtraW,
                                        app->defaultSize.height() + AppFrame::kExtraH, step);
  spec.geometry = {pr.x, pr.y, pr.w, pr.h};
  pendingContent_ = content;
  const WindowId id = ctx_.windows().create(spec);
  pendingContent_ = nullptr;
  if (id == desktop::kNoWindow) delete content;
  return id;
}

bool ShellWindow::closeWindow(WindowId id) {
  AppFrame* f = frameFor(id);
  if (f != nullptr) {
    if (auto* closable = dynamic_cast<ClosableApp*>(f->content())) {
      if (!closable->canClose()) return false;
    }
  }
  return ctx_.windows().close(id);
}

void ShellWindow::onWindowEvent(const WindowEvent& e) {
  if (taskView_ != nullptr && taskView_->isVisible()) QTimer::singleShot(0, taskView_, [this] { taskView_->refresh(); });
  switch (e.kind) {
    case WindowEvent::Created: {
      if (pendingContent_ == nullptr) break;
      auto* frame = new AppFrame(ctx_, e.id, pendingContent_, desktop_);
      pendingContent_ = nullptr;
      frames_[e.id] = frame;
      connect(frame, &AppFrame::snapPreview, desktop_, &DesktopView::setSnapPreview);
      connect(frame, &AppFrame::activated, this, [this](WindowId id) { ctx_.windows().focus(id); });
      connect(frame, &AppFrame::closeRequested, this, [this](WindowId id) { closeWindow(id); });
      // The app's own window title (e.g. "Untitled - Notepad") becomes the title bar and taskbar text.
      connect(frame->content(), &QWidget::windowTitleChanged, this, [this, id = e.id](const QString& t) {
        if (!t.isEmpty()) ctx_.windows().setTitle(id, t.toStdString());
      });
      if (!frame->content()->windowTitle().isEmpty()) ctx_.windows().setTitle(e.id, frame->content()->windowTitle().toStdString());
      frame->syncFromModel();
      taskbar_->refresh();
      break;
    }
    case WindowEvent::Closed: {
      const auto it = frames_.find(e.id);
      if (it != frames_.end()) {
        AppFrame* f = it->second;
        frames_.erase(it);
        f->closeAndDelete();
      }
      taskbar_->refresh();
      break;
    }
    case WindowEvent::Focused: {
      if (AppFrame* f = frameFor(e.id)) {
        f->syncFromModel();
        f->raise();
      }
      for (auto& [id, f] : frames_) f->update();
      taskbar_->raise();
      taskbar_->refresh();
      break;
    }
    case WindowEvent::GeometryChanged:
    case WindowEvent::StateChanged: {
      if (AppFrame* f = frameFor(e.id)) f->syncFromModel(true);
      taskbar_->refresh();
      break;
    }
    case WindowEvent::TitleChanged:
    case WindowEvent::WorkspaceChanged: {
      if (AppFrame* f = frameFor(e.id)) f->syncFromModel();
      taskbar_->refresh();
      break;
    }
    case WindowEvent::CurrentWorkspaceChanged:
    case WindowEvent::WorkspaceCountChanged:
      for (auto& [id, f] : frames_) f->syncFromModel();
      taskbar_->refresh();
      break;
  }
}

// ---- Start menu ------------------------------------------------------------------------------------

void ShellWindow::showTaskView() {
  taskbar_->closeFlyout();
  if (startMenu_->isVisible()) startMenu_->close();
  taskView_->setGeometry(desktop_->geometry());  // everything except the taskbar, which stays usable (its Task View button closes the overview)
  taskView_->open();
  taskView_->raise();
  taskbar_->raise();
}
void ShellWindow::toggleTaskView() {
  if (taskView_->isVisible()) taskView_->close();
  else showTaskView();
}

void ShellWindow::showStartMenu() {
  taskbar_->closeFlyout();
  taskbar_->setStartActive(true);
  if (taskbar_->autoHide() && !barShown_) {
    barShown_ = true;
    shownTimer_.restart();
    taskbar_->setGeometry(barRect(true));
  }
  startMenu_->openMenu(taskbar_->startRect().translated(taskbar_->pos()), taskbar_->atTop(), taskbar_->thickness());
  if (aiBar_ != nullptr && aiBar_->isVisible()) aiBar_->raise();
  if (aiCursor_ != nullptr) aiCursor_->raise();
}

void ShellWindow::showAppMenu(const QString& appId, const QPoint& globalPos) {
  const auto ids = ctx_.windows().windowsOfApp(appId.toStdString());
  QMenu menu(this);
  const AppDescriptor* d = ctx_.registry().find(appId);
  const QString name = d != nullptr ? d->name : appId.section('.', -1);
  if (ids.empty()) {
    menu.addAction("Open " + name, this, [this, appId] { openApp(appId); });
  } else {
    const auto& wm = ctx_.windows();
    for (const WindowId id : ids) {
      const desktop::Window* w = wm.find(id);
      if (w == nullptr) continue;
      QAction* a = menu.addAction(QString::fromStdString(w->title).left(40), this, [this, id] {
        auto& m = ctx_.windows();
        m.focus(id);
      });
      a->setCheckable(true);
      a->setChecked(wm.focused() == id);
    }
    if (d != nullptr && !d->singleInstance) menu.addAction("New window", this, [this, appId] { openApp(appId); });
    menu.addSeparator();
    const WindowId target = std::find(ids.begin(), ids.end(), ctx_.windows().focused()) != ids.end() ? ctx_.windows().focused() : ids.front();
    menu.addAction("Close window", this, [this, target] { closeWindow(target); });
  }
  menu.addSeparator();
  const bool pinned = readPinned(ctx_, "dock.pinned").contains(appId);
  QAction* pinAct = menu.addAction(pinned ? "Unpin from taskbar" : "Pin to taskbar", this, [this, appId, pinned] {
    QStringList l = readPinned(ctx_, "dock.pinned");
    l.removeAll(appId);
    if (!pinned) l << appId;
    writePinned(ctx_, "dock.pinned", l);
  });
  pinAct->setEnabled(!taskbarLocked());
  menu.exec(globalPos);
}

QStringList ShellWindow::powerCommand(PowerAction action) {
  switch (action) {
    case PowerAction::Restart: return {"systemctl", "reboot"};
    case PowerAction::ShutDown: return {"systemctl", "poweroff"};
    case PowerAction::Suspend: return {"systemctl", "suspend"};
    case PowerAction::Lock: {
      for (const char* locker : {"swaylock", "gtklock", "waylock"})
        if (!QStandardPaths::findExecutable(locker).isEmpty()) return {locker, "-f"};
      return {};
    }
    case PowerAction::LogOut: {
      const QString sid = qEnvironmentVariable("XDG_SESSION_ID");
      return sid.isEmpty() ? QStringList() : QStringList{"loginctl", "terminate-session", sid};
    }
    case PowerAction::ExitDesktop: return {};
  }
  return {};
}

void ShellWindow::requestPower(PowerAction action) {
  const bool dry = qEnvironmentVariableIntValue("SCREW_POWER_DRY_RUN") != 0;
  const QString what = action == PowerAction::Restart ? "restart the computer" : action == PowerAction::ShutDown ? "shut down the computer" : action == PowerAction::LogOut ? "log out" : "exit the SCREW desktop";
  const bool confirm = action == PowerAction::Restart || action == PowerAction::ShutDown || action == PowerAction::LogOut || action == PowerAction::ExitDesktop;
  if (!dry && confirm) {
    const auto answer = QMessageBox::question(this, "SCREW OS", "Do you want to " + what + "?\nUnsaved work in open applications will be lost.",
                                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes) return;
  }
  QStringList cmd = powerCommand(action);
  if (action == PowerAction::ExitDesktop || (action == PowerAction::LogOut && cmd.isEmpty())) {
    // No login-manager session to end: closing the desktop is the log-out.
    if (dry) showNotification("Dry run", "Would exit the desktop.");
    else emit ctx_.quitRequested();
    return;
  }
  if (cmd.isEmpty()) {
    showNotification("Lock screen unavailable", "No screen locker (swaylock, gtklock or waylock) is installed on this system.");
    return;
  }
  if (dry) {
    showNotification("Dry run", "Would run: " + cmd.join(' '));
    return;
  }
  // Uses the system's own login manager; if this session is not allowed to, systemctl reports it.
  auto* p = new QProcess(this);
  connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus) {
    if (code != 0) showNotification("Could not complete the request", QString::fromLocal8Bit(p->readAllStandardError()).trimmed());
    p->deleteLater();
  });
  connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError) {
    showNotification("Could not complete the request", p->errorString());
  });
  p->start(cmd.first(), cmd.mid(1));
}

// ---- taskbar menus ---------------------------------------------------------------------------------

void ShellWindow::showTaskMenu(WindowId id, const QPoint& globalPos) {
  auto& wm = ctx_.windows();
  const desktop::Window* w = wm.find(id);
  if (w == nullptr) return;
  QMenu menu(this);
  const bool minimized = w->state == WindowState::Minimized;
  menu.addAction("Restore", this, [&wm, id] { wm.restore(id); })->setEnabled(minimized || w->state == WindowState::Maximized);
  menu.addAction("Minimize", this, [&wm, id] { wm.minimize(id); })->setEnabled(!minimized);
  menu.addAction("Maximize", this, [&wm, id] { wm.toggleMaximize(id); })->setEnabled(w->state != WindowState::Maximized);
  menu.addSeparator();
  menu.addAction("Close", this, [this, id] { closeWindow(id); });
  menu.exec(globalPos);
}

void ShellWindow::showNotificationCenter() {
  toast_->hide();  // the center shows the same information
  taskbar_->closeFlyout();
  if (startMenu_->isVisible()) startMenu_->close();
  center_->openMenu(QRect(taskbar_->notifyAnchor().translated(taskbar_->pos())), taskbar_->atTop(), taskbar_->thickness());
}

QStringList ShellWindow::notificationHistory() const {
  QStringList out;
  for (const auto& n : notifications_->items()) out << QString("%1: %2").arg(n.title, n.body);
  return out;
}

bool ShellWindow::taskbarLocked() const { return ctx_.themes().config().getString("taskbar.locked") == "1"; }

void ShellWindow::runCommand(const QString& id) {
  // Only fixed command ids from the search engine are accepted; anything else is ignored.
  if (id == "cmd:shutdown") requestPower(PowerAction::ShutDown);
  else if (id == "cmd:restart") requestPower(PowerAction::Restart);
  else if (id == "cmd:exit") requestPower(PowerAction::ExitDesktop);
  else if (id == "cmd:showdesktop") showDesktop();
  else if (id == "cmd:quicksettings") taskbar_->openFlyout("quick");
  else if (id == "cmd:clipboard") taskbar_->openFlyout("clipboard");
  else if (id == "cmd:notifications") showNotificationCenter();
  else if (id == "cmd:dnd") ctx_.themes().setSetting("notify.dnd", ctx_.themes().config().getString("notify.dnd") == "1" ? "0" : "1");
  else if (id == "cmd:darkmode") {
    const bool toDark = ctx_.themes().theme().mode != desktop::ThemeMode::Dark;
    desktop::Theme t;
    if (desktop::themePreset(toDark ? "classic-dark" : "classic", t)) {
      const desktop::Theme cur = ctx_.themes().theme();
      t.wallpaper = cur.wallpaper;
      t.reducedGraphics = cur.reducedGraphics;
      ctx_.themes().setTheme(t);
    }
  }
}

void ShellWindow::openPath(const QString& path, bool isDir) {
  const QFileInfo fi(path);
  if (!fi.exists()) {
    showNotification("Not found", path);
    return;
  }
  if (isDir || fi.isDir()) {
    openApp("org.screwos.explorer", path);
    return;
  }
  const QString ext = fi.suffix().toLower();
  static const QStringList text = {"txt", "md", "log", "conf", "cfg", "ini", "json", "xml", "csv", "cpp", "h", "c", "py", "sh", "cmake", "yml", "yaml", "html", "css", "js", "toml"};
  static const QStringList images = {"png", "bmp", "jpg", "jpeg", "ppm"};
  if (text.contains(ext) || (ext.isEmpty() && fi.size() < 1024 * 1024)) openApp("org.screwos.notepad", path);
  else if (images.contains(ext)) openApp("org.screwos.paint", path);
  else openApp("org.screwos.explorer", fi.absolutePath());  // no viewer for this type: show where it is
}

void ShellWindow::showDesktop() {
  auto& wm = ctx_.windows();
  std::vector<WindowId> toHide;
  for (const WindowId id : wm.all()) {
    const desktop::Window* w = wm.find(id);
    if (w != nullptr && w->workspace == wm.currentWorkspace() && w->state != WindowState::Minimized) toHide.push_back(id);
  }
  if (!toHide.empty()) {
    hiddenByShowDesktop_ = toHide;
    for (const WindowId id : toHide) wm.minimize(id);
  } else {
    for (const WindowId id : hiddenByShowDesktop_) {
      if (wm.find(id) != nullptr) wm.restore(id);
    }
    hiddenByShowDesktop_.clear();
  }
  taskbar_->refresh();
}

void ShellWindow::showBarMenu(const QPoint& globalPos) {
  QMenu menu(this);
  menu.addAction("Taskbar settings", this, [this] { openApp("org.screwos.settings", "personalization.taskbar"); });
  menu.addAction("Task Manager", this, [this] { openApp("org.screwos.taskmanager"); });
  menu.addSeparator();
  menu.addAction("Search", this, [this] { showStartMenu(); });
  menu.addAction("Task View", this, [this] { showTaskView(); });
  menu.addAction("Show desktop", this, [this] { showDesktop(); });
  menu.addSeparator();
  QAction* lock = menu.addAction("Lock the taskbar", this, [this] {
    ctx_.themes().setSetting("taskbar.locked", taskbarLocked() ? "0" : "1");
    taskbar_->setLocked(taskbarLocked());
  });
  lock->setCheckable(true);
  lock->setChecked(taskbarLocked());
  lock->setToolTip("When locked, apps cannot be pinned, unpinned or reordered by drag");
  QAction* hide = menu.addAction("Automatically hide the taskbar", this, [this] { ctx_.themes().setSetting("taskbar.autohide", taskbar_->autoHide() ? "0" : "1"); });
  hide->setCheckable(true);
  hide->setChecked(taskbar_->autoHide());
  QMenu* pos = menu.addMenu("Taskbar position");
  for (const auto& [label, value] : {std::pair<const char*, const char*>{"Bottom", "bottom"}, {"Top", "top"}}) {
    QAction* a = pos->addAction(label, this, [this, v = std::string(value)] { ctx_.themes().setSetting("taskbar.position", v); });
    a->setCheckable(true);
    a->setChecked(taskbar_->atTop() == (std::string(value) == "top"));
  }
  menu.addSeparator();
  menu.addAction("Restart taskbar", this, [this] {
    if (startMenu_->isVisible()) startMenu_->close();
    if (center_->isVisible()) center_->close();
    taskbar_->reload();
  });
  menu.exec(globalPos);
}

// ---- external apps, notifications, shortcuts ------------------------------------------------------

void ShellWindow::launchExternal(const QString& appId) {
  if (appId.startsWith("desktop:")) {  // a system program listed through its .desktop launcher
    const QString file = appId.mid(8);
    for (const auto& app : settings::scanApplications(settings::defaultApplicationDirs(), settings::userApplicationsDir())) {
      if (app.id != file) continue;
      const QStringList argv = settings::execArgv(app.exec);
      if (argv.isEmpty() || !QProcess::startDetached(argv.first(), argv.mid(1))) showNotification("Cannot start " + app.name, argv.value(0));
      return;
    }
    showNotification("Cannot open application", file + " is not installed.");
    return;
  }
  auto* fs = ctx_.appfs();
  if (fs == nullptr || !fs->app_exists(appId.toStdString())) {
    showNotification("Cannot open application", appId + " is not installed.");
    return;
  }
  if (external_.count(appId) > 0) {
    showNotification("Already running", appId + " was started from this desktop.");
    return;
  }
  const auto r = fs->launch_app(appId.toStdString(), {});
  if (!r.ok()) {
    showNotification("Cannot start " + appId, QString::fromStdString(r.error()));
    return;
  }
  external_[appId] = static_cast<int>(r.value.pid);
}

void ShellWindow::reapExternal() {
  for (auto it = external_.begin(); it != external_.end();) {
    int status = 0;
    const pid_t r = ::waitpid(it->second, &status, WNOHANG);
    if (r == it->second || (r < 0 && errno == ECHILD)) it = external_.erase(it);
    else ++it;
  }
}

void ShellWindow::showNotification(const QString& title, const QString& body, const QString& app) {
  notifications_->add(app, title, body);
  if (ctx_.themes().config().getString("notify.dnd") == "1") return;  // Do not disturb: recorded, but no pop-up
  if (ctx_.sounds()) ctx_.sounds()->play(SoundPlayer::Event::Notification);
  toast_->setStyleSheet(style::themed("#toast{background:#14203A;color:#E6EAF2;border:1px solid #334163;border-radius:8px;}"));
  toast_->setText(QString("<b>%1</b><br>%2").arg(title.toHtmlEscaped(), body.toHtmlEscaped()));
  toast_->adjustSize();
  toast_->move(width() - toast_->width() - 8, taskbar_->atTop() ? taskbar_->height() + 8 : height() - (taskbar_->autoHide() ? 0 : taskbar_->height()) - toast_->height() - 8);
  toast_->raise();
  toast_->show();
  toastTimer_->start(static_cast<int>(std::clamp<std::int64_t>(ctx_.themes().config().getInt("notify.timeout", 5), 2, 30)) * 1000);
}

void ShellWindow::snapActiveWindow(int arrow) {
  auto& wm = ctx_.windows();
  const desktop::Window* w = wm.find(wm.focused());
  if (w == nullptr) return;
  const WindowId id = w->id;
  const auto r = ShortcutManager::arrowAction(w->state, w->snap, static_cast<ShortcutManager::Arrow>(arrow));
  using K = ShortcutManager::ArrowResult;
  switch (r.kind) {
    case K::Snap: wm.snapTo(id, r.snap); break;
    case K::Maximize: if (w->state != WindowState::Maximized) wm.toggleMaximize(id); break;
    case K::Restore: wm.restore(id); break;
    case K::Minimize: wm.minimize(id); break;
    case K::Nothing: break;
  }
}

void ShellWindow::showRunDialog() {
  if (startMenu_->isVisible()) startMenu_->close();
  taskbar_->closeFlyout();
  run_->openBox(taskbar_->startRect().translated(taskbar_->pos()), taskbar_->atTop());
  if (aiCursor_ != nullptr) aiCursor_->raise();
}

void ShellWindow::showQuickMenu() {
  QMenu menu(this);
  menu.addAction("Task Manager", this, [this] { openApp("org.screwos.taskmanager"); });
  menu.addAction("Settings", this, [this] { openApp("org.screwos.settings"); });
  menu.addAction("File Explorer", this, [this] { openApp("org.screwos.explorer"); });
  menu.addAction("Terminal", this, [this] { openApp("org.screwos.terminal"); });
  menu.addAction("Search", this, [this] { showStartMenu(); });
  menu.addAction("Run", this, [this] { showRunDialog(); });
  menu.addSeparator();
  menu.addAction("Display", this, [this] { openApp("org.screwos.settings", "system.display"); });
  menu.addAction("Network connections", this, [this] { openApp("org.screwos.settings", "network.wifi"); });
  menu.addAction("About this computer", this, [this] { openApp("org.screwos.settings", "system.about"); });
  menu.addSeparator();
  QMenu* power = menu.addMenu("Shut down or sign out");
  power->addAction("Lock", this, [this] { requestPower(PowerAction::Lock); });
  power->addAction("Log out", this, [this] { requestPower(PowerAction::LogOut); });
  power->addAction("Suspend", this, [this] { requestPower(PowerAction::Suspend); });
  power->addAction("Restart", this, [this] { requestPower(PowerAction::Restart); });
  power->addAction("Shut down", this, [this] { requestPower(PowerAction::ShutDown); });
  menu.addSeparator();
  menu.addAction("Show desktop", this, [this] { showDesktop(); });
  menu.setStyleSheet(style::flyoutStyleSheet());
  const QPoint a = taskbar_->startAnchor();
  const QSize sz = menu.sizeHint();
  menu.exec(taskbar_->atTop() ? QPoint(a.x(), a.y() + taskbar_->thickness()) : QPoint(a.x(), a.y() - sz.height()));
}

void ShellWindow::installShortcuts() {
  auto& sm = ctx_.shortcuts();
  auto& wm = ctx_.windows();
  auto bind = [&sm](const char* id, std::function<void()> fn) { sm.bind(id, std::move(fn)); };
  bind("ai.stop", [this] { aiControl_->stop(); });
  bind("start.toggle", [this] {
    if (startMenu_->isVisible()) startMenu_->close();
    else showStartMenu();
  });
  bind("search.open", [this] { showStartMenu(); });
  bind("run", [this] { showRunDialog(); });
  bind("lock", [this] { requestPower(PowerAction::Lock); });
  bind("explorer", [this] { openApp("org.screwos.explorer"); });
  bind("settings", [this] { openApp("org.screwos.settings"); });
  bind("quickmenu", [this] { showQuickMenu(); });
  bind("taskmanager", [this] { openApp("org.screwos.taskmanager"); });
  bind("terminal", [this] { openApp("org.screwos.terminal"); });
  bind("notifications", [this] {
    if (center_->isVisible()) center_->close();
    else showNotificationCenter();
  });
  bind("clipboard", [this] { taskbar_->openFlyout("clipboard"); });
  bind("display", [this] { openApp("org.screwos.settings", "system.display"); });
  bind("accessibility", [this] { openApp("org.screwos.settings", "accessibility.display"); });
  bind("about", [this] { openApp("org.screwos.settings", "system.about"); });
  bind("desktop.show", [this] { showDesktop(); });
  bind("window.minimizeAll", [this, &wm] {
    hiddenByShowDesktop_.clear();
    for (const WindowId id : wm.all()) {
      const desktop::Window* w = wm.find(id);
      if (w != nullptr && w->workspace == wm.currentWorkspace() && w->state != WindowState::Minimized) wm.minimize(id);
    }
    taskbar_->refresh();
  });
  bind("window.restoreAll", [this, &wm] {
    for (const WindowId id : wm.all()) {
      const desktop::Window* w = wm.find(id);
      if (w != nullptr && w->workspace == wm.currentWorkspace() && w->state == WindowState::Minimized) wm.restore(id);
    }
    hiddenByShowDesktop_.clear();
    taskbar_->refresh();
  });
  bind("window.switch", [this] { switcher_->step(true); });
  bind("window.switchBack", [this] { switcher_->step(false); });
  bind("taskview", [this] { toggleTaskView(); });
  bind("window.close", [this, &wm] { if (wm.focused() != desktop::kNoWindow) closeWindow(wm.focused()); });
  bind("window.fullscreen", [&wm] {
    if (const auto* w = wm.find(wm.focused())) wm.setFullscreen(w->id, w->state != WindowState::Fullscreen);
  });
  bind("window.snap.left", [this] { snapActiveWindow(0); });
  bind("window.snap.right", [this] { snapActiveWindow(1); });
  bind("window.snap.up", [this] { snapActiveWindow(2); });
  bind("window.snap.down", [this] { snapActiveWindow(3); });
  bind("vdesktop.new", [this, &wm] {
    if (wm.addWorkspace()) wm.switchWorkspace(wm.workspaceCount() - 1);
    else showNotification("Cannot add a desktop", "The limit of virtual desktops has been reached.");
  });
  bind("vdesktop.close", [this, &wm] {
    if (wm.workspaceCount() < 2) {
      showNotification("Cannot close the desktop", "At least one desktop must remain.");
      return;
    }
    wm.removeWorkspace(wm.currentWorkspace());
  });
  bind("vdesktop.next", [&wm] { wm.switchWorkspace(wm.currentWorkspace() + 1); });
  bind("vdesktop.prev", [&wm] { wm.switchWorkspace(wm.currentWorkspace() - 1); });
  bind("vdesktop.moveNext", [&wm] {
    const int to = wm.currentWorkspace() + 1;
    if (wm.focused() != desktop::kNoWindow && to < wm.workspaceCount()) {
      const WindowId id = wm.focused();
      wm.moveToWorkspace(id, to);
      wm.switchWorkspace(to);
      wm.focus(id);
    }
  });
  bind("vdesktop.movePrev", [&wm] {
    const int to = wm.currentWorkspace() - 1;
    if (wm.focused() != desktop::kNoWindow && to >= 0) {
      const WindowId id = wm.focused();
      wm.moveToWorkspace(id, to);
      wm.switchWorkspace(to);
      wm.focus(id);
    }
  });
  for (int i = 0; i < 9; ++i) bind(QString("taskbar.app.%1").arg(i + 1).toUtf8().constData(), [this, i] { taskbar_->activateAppAt(i); });
  // F11 etc. stay application-wide; the manager creates one QShortcut per key.
  sm.attach(this);
}

}  // namespace screw::shell
