#include "shell_window.h"

#include <signal.h>
#include <sys/wait.h>

#include <QApplication>
#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QMenu>
#include <QPropertyAnimation>
#include <QResizeEvent>
#include <QScreen>
#include <QShortcut>
#include <QTimer>

#include "ai_panel.h"
#include "ai_service.h"
#include "app_frame.h"
#include "desktop_view.h"
#include "dock.h"
#include "shell_context.h"
#include "top_bar.h"

namespace screw::shell {

using desktop::WindowEvent;
using desktop::WindowId;
using desktop::WindowState;

ShellWindow::ShellWindow(ShellContext& context, QWidget* parent) : QWidget(parent), ctx_(context) {
  setObjectName("shellWindow");
  desktop_ = new DesktopView(ctx_, this);
  top_ = new TopBar(ctx_, this);
  dock_ = new Dock(ctx_, this);
  aiService_ = new AiService(ctx_.themes(), this);
  aiPanel_ = new AiPanel(ctx_, *aiService_, this);
  aiPanel_->hide();
  connect(aiPanel_, &AiPanel::closeRequested, this, [this] { setAiOpen(false); });
  connect(aiPanel_, &AiPanel::layoutPreferenceChanged, this, [this] {
    if (!aiAnim_.isNull()) aiAnim_->stop();  // a stale animation target must not win over the new layout
    relayout();
  });
  connect(top_, &TopBar::aiRequested, this, [this] { setAiOpen(!aiOpen_); });
  toast_ = new QLabel(this);
  toast_->setObjectName("toast");
  toast_->setWordWrap(true);
  toast_->setMargin(12);
  toast_->setFixedWidth(320);
  toast_->hide();
  toastTimer_ = new QTimer(this);
  toastTimer_->setSingleShot(true);
  connect(toastTimer_, &QTimer::timeout, toast_, &QLabel::hide);
  reapTimer_ = new QTimer(this);
  connect(reapTimer_, &QTimer::timeout, this, [this] { reapExternal(); });
  reapTimer_->start(1500);

  ctx_.windows().setListener([this](const WindowEvent& e) { onWindowEvent(e); });
  connect(&ctx_, &ShellContext::openRequested, this, [this](const QString& id, const QString& arg) { openApp(id, arg); });
  connect(&ctx_, &ShellContext::notify, this, [this](const QString& t, const QString& b) { showNotification(t, b); });
  connect(&ctx_, &ShellContext::quitRequested, qApp, &QApplication::quit);
  connect(dock_, &Dock::launchRequested, this, [this](const QString& id, bool nw) { launchFromDock(id, nw); });
  connect(dock_, &Dock::pinToggled, this, [this](const QString& id) {
    QStringList pinned = effectivePinned();
    if (pinned.contains(id)) pinned.removeAll(id);
    else pinned << id;
    ctx_.themes().setDockPinned(pinned);
  });
  connect(dock_, &Dock::pinnedReordered, this, [this](const QStringList& order) { ctx_.themes().setDockPinned(order); });
  connect(dock_, &Dock::closeWindowsRequested, this, [this](const QString& id) {
    for (const WindowId w : ctx_.windows().windowsOfApp(id.toStdString())) ctx_.windows().close(w);
  });
  connect(top_, &TopBar::notificationsRequested, this, [this] {
    QMenu menu(this);
    if (history_.isEmpty()) menu.addAction("No notifications")->setEnabled(false);
    for (const QString& h : history_) menu.addAction(h)->setEnabled(false);
    if (!history_.isEmpty()) {
      menu.addSeparator();
      menu.addAction("Clear all", this, [this] {
        history_.clear();
        top_->setNotifications(history_);
      });
    }
    menu.exec(QCursor::pos());
  });
  connect(&ctx_.themes(), &ThemeManager::themeChanged, this, [this] {
    rebuildDock();
    relayout();
    update();
  });
  connect(&ctx_.themes(), &ThemeManager::motionChanged, this, [this] { updateAmbient(); });
  installShortcuts();
  rebuildDock();
  relayout();
}

QStringList ShellWindow::effectivePinned() const {
  if (ctx_.themes().config().has("dock.pinned")) return ctx_.themes().dockPinned();
  QStringList defaults;
  for (const auto& a : ctx_.registry().all()) {
    if (a.pinnedByDefault) defaults << a.id;
  }
  return defaults;
}

void ShellWindow::rebuildDock() {
  std::vector<DockEntry> entries;
  std::set<QString> seen;
  auto running = [this](const QString& id) {
    return !ctx_.windows().windowsOfApp(id.toStdString()).empty() || external_.count(id) > 0;
  };
  const QStringList pinned = effectivePinned();
  for (const QString& id : pinned) {
    if (!seen.insert(id).second) continue;
    if (const auto* app = ctx_.registry().find(id)) {
      entries.push_back({app->id, app->name, app->glyph, true, running(id), false});
    } else if (auto* fs = ctx_.appfs()) {  // an installed ScrewAppFS app (only consulted if one is pinned)
      const auto info = fs->get_app_info(id.toStdString());
      if (info.ok()) {
        const QString name = QString::fromStdString(info.value.manifest.name);
        entries.push_back({id, name, name.left(1).toUpper(), true, running(id), true});
      }
    }
  }
  for (const auto& app : ctx_.registry().all()) {
    if (!seen.count(app.id) && running(app.id)) entries.push_back({app.id, app.name, app.glyph, false, true, false});
  }
  dock_->setEntries(std::move(entries));
  relayout();
}

void ShellWindow::relayout() {
  const QRect full = rect();
  if (full.width() <= 0 || full.height() <= 0) return;
  desktop_->setGeometry(full);
  const int topH = ctx_.themes().theme().topBarHeight;
  top_->setGeometry(0, 0, full.width(), topH);
  const desktop::Theme t = ctx_.themes().effective();
  const QSize ds = dock_->preferredSize();
  dock_->resize(ds);
  const int margin = 6;
  // The AI panel takes a strip on one side while open; windows and the dock stay out of it.
  int leftReserve = 0;
  int rightReserve = 0;
  if (aiOpen_) {
    (aiPanel_->side() == AiPanel::Side::Left ? leftReserve : rightReserve) = aiPanel_->panelWidth();
    aiPanel_->setFixedWidth(aiPanel_->panelWidth());
    aiPanel_->setFixedHeight(full.height() - topH);
    if (aiAnim_.isNull() || aiAnim_->state() != QAbstractAnimation::Running) {
      aiPanel_->move(aiPanel_->side() == AiPanel::Side::Left ? 0 : full.width() - aiPanel_->panelWidth(), topH);
    }
  }
  const int freeLeft = leftReserve;
  const int freeWidth = full.width() - leftReserve - rightReserve;
  switch (t.dockPosition) {
    case desktop::DockPosition::Bottom: dock_->move(freeLeft + (freeWidth - ds.width()) / 2, full.height() - ds.height() - margin); break;
    case desktop::DockPosition::Left: dock_->move(freeLeft + margin, topH + (full.height() - topH - ds.height()) / 2); break;
    case desktop::DockPosition::Right: dock_->move(full.width() - rightReserve - ds.width() - margin, topH + (full.height() - topH - ds.height()) / 2); break;
  }
  // Windows maximize into the area the dock does not cover (the dock at rest, not its magnified size).
  const int reserve = t.dockSize + 2 * 10 + 8 + margin;
  desktop::Rect work{0, topH, full.width(), full.height() - topH};
  if (t.dockPosition == desktop::DockPosition::Bottom) work.h -= reserve;
  else if (t.dockPosition == desktop::DockPosition::Left) { work.x += reserve; work.w -= reserve; }
  else work.w -= reserve;
  work.x += leftReserve;
  work.w -= leftReserve + rightReserve;
  ctx_.windows().setScreen({0, 0, full.width(), full.height()}, work);
  for (auto& [id, frame] : frames_) frame->syncFromModel(false);
  dock_->raise();
  if (aiOpen_) aiPanel_->raise();
  top_->raise();
  toast_->move(full.width() - toast_->width() - 14, topH + 10);
}

void ShellWindow::setAiOpen(bool open) {
  if (open == aiOpen_) return;
  aiOpen_ = open;
  top_->setAiActive(open);
  ctx_.themes().setSetting("ai.panel.open", open ? "1" : "0");
  const int topH = ctx_.themes().theme().topBarHeight;
  if (!aiAnim_.isNull()) aiAnim_->stop();
  if (open) {
    aiPanel_->show();
    relayout();  // reserves the strip and places the panel at its final position
    const QPoint target = aiPanel_->pos();
    const int off = aiPanel_->side() == AiPanel::Side::Left ? -aiPanel_->width() : width();
    const int ms = ctx_.themes().animationMs(220);
    if (ms > 0) {
      aiPanel_->move(off, topH);
      aiAnim_ = new QPropertyAnimation(aiPanel_, "pos", this);
      aiAnim_->setDuration(ms);
      aiAnim_->setStartValue(QPoint(off, topH));
      aiAnim_->setEndValue(target);
      aiAnim_->setEasingCurve(QEasingCurve::OutCubic);
      connect(aiAnim_, &QPropertyAnimation::finished, this, [this] { if (aiOpen_) relayout(); });
      aiAnim_->start(QAbstractAnimation::DeleteWhenStopped);
    }
    aiPanel_->focusInput();
  } else {
    const int ms = ctx_.themes().animationMs(180);
    if (ms > 0) {
      const int off = aiPanel_->side() == AiPanel::Side::Left ? -aiPanel_->width() : width();
      aiAnim_ = new QPropertyAnimation(aiPanel_, "pos", this);
      aiAnim_->setDuration(ms);
      aiAnim_->setStartValue(aiPanel_->pos());
      aiAnim_->setEndValue(QPoint(off, topH));
      aiAnim_->setEasingCurve(QEasingCurve::InCubic);
      connect(aiAnim_, &QPropertyAnimation::finished, this, [this] {
        if (!aiOpen_) aiPanel_->hide();
      });
      aiAnim_->start(QAbstractAnimation::DeleteWhenStopped);
    } else {
      aiPanel_->hide();
    }
    relayout();
  }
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
  spec.minWidth = app->minimumSize.width();
  spec.minHeight = app->minimumSize.height() + desktop::WindowManager::kTitleBarHeight;
  spec.resizable = app->resizable;
  const int w = std::min(app->defaultSize.width(), work.w);
  const int h = std::min(app->defaultSize.height() + desktop::WindowManager::kTitleBarHeight, work.h);
  const int step = 30 * (cascade_++ % 8);
  spec.geometry = {work.x + std::max(0, (work.w - w) / 2 - 60) + step, work.y + 20 + step, w, h};
  pendingContent_ = content;
  const WindowId id = ctx_.windows().create(spec);
  pendingContent_ = nullptr;
  if (id == desktop::kNoWindow) {
    delete content;
    return id;
  }
  return id;
}

void ShellWindow::onWindowEvent(const WindowEvent& e) {
  switch (e.kind) {
    case WindowEvent::Created: {
      if (pendingContent_ == nullptr) break;
      auto* frame = new AppFrame(ctx_, e.id, pendingContent_, desktop_);
      pendingContent_ = nullptr;
      frames_[e.id] = frame;
      connect(frame, &AppFrame::snapPreview, desktop_, &DesktopView::setSnapPreview);
      connect(frame, &AppFrame::activated, this, [this](WindowId id) { ctx_.windows().focus(id); });
      frame->syncFromModel(false);
      rebuildDock();
      updateAmbient();
      break;
    }
    case WindowEvent::Closed: {
      const auto it = frames_.find(e.id);
      if (it != frames_.end()) {
        AppFrame* f = it->second;
        frames_.erase(it);
        f->playCloseAndDelete();
      }
      rebuildDock();
      top_->refreshFromModel();
      updateAmbient();
      break;
    }
    case WindowEvent::Focused: {
      if (AppFrame* f = frameFor(e.id)) f->raise();
      for (auto& [id, f] : frames_) f->update();
      dock_->raise();
      top_->raise();
      top_->refreshFromModel();
      break;
    }
    case WindowEvent::GeometryChanged: {
      if (AppFrame* f = frameFor(e.id)) f->syncFromModel(true);
      updateAmbient();
      break;
    }
    case WindowEvent::StateChanged: {
      AppFrame* f = frameFor(e.id);
      const desktop::Window* w = ctx_.windows().find(e.id);
      if (f != nullptr && w != nullptr) {
        if (w->state == WindowState::Minimized) f->playMinimize(dock_->tileCenter(QString::fromStdString(w->appId)));
        else f->syncFromModel(true);
      }
      top_->refreshFromModel();
      updateAmbient();
      break;
    }
    case WindowEvent::TitleChanged:
    case WindowEvent::WorkspaceChanged:
      if (AppFrame* f = frameFor(e.id)) f->syncFromModel(false);
      top_->refreshFromModel();
      break;
    case WindowEvent::CurrentWorkspaceChanged:
    case WindowEvent::WorkspaceCountChanged:
      for (auto& [id, f] : frames_) f->syncFromModel(false);
      top_->refreshFromModel();
      rebuildDock();
      updateAmbient();
      break;
  }
}

void ShellWindow::updateAmbient() {
  // The animated wallpaper is invisible when something covers the whole work area; stop drawing it then.
  bool covered = false;
  for (const WindowId id : ctx_.windows().stack()) {
    const desktop::Window* w = ctx_.windows().find(id);
    if (w != nullptr && (w->state == WindowState::Maximized || w->state == WindowState::Fullscreen)) covered = true;
  }
  desktop_->setAmbientAllowed(!covered);
}

void ShellWindow::launchFromDock(const QString& appId, bool newWindow) {
  const AppDescriptor* app = ctx_.registry().find(appId);
  if (app == nullptr) {
    launchExternal(appId);
    return;
  }
  const auto existing = ctx_.windows().windowsOfApp(appId.toStdString());
  if (!existing.empty() && !newWindow) {
    // Click on a running app: bring its most recently used window forward (restoring if minimized).
    WindowId pick = existing.front();
    const auto stack = ctx_.windows().stack();
    for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
      if (std::find(existing.begin(), existing.end(), *it) != existing.end()) {
        pick = *it;
        break;
      }
    }
    ctx_.windows().focus(pick);
    return;
  }
  openApp(appId);
}

bool ShellWindow::launchExternal(const QString& appId) {
  auto* fs = ctx_.appfs();
  if (fs == nullptr || !fs->app_exists(appId.toStdString())) {
    showNotification("Cannot open application", appId + " is not installed.");
    return false;
  }
  if (external_.count(appId) > 0) {
    showNotification("Already running", appId + " was started from this desktop.");
    return true;
  }
  const auto r = fs->launch_app(appId.toStdString(), {});
  if (!r.ok()) {
    showNotification("Cannot start " + appId, QString::fromStdString(r.error()));
    return false;
  }
  external_[appId] = static_cast<int>(r.value.pid);
  rebuildDock();
  return true;
}

void ShellWindow::reapExternal() {
  bool changed = false;
  for (auto it = external_.begin(); it != external_.end();) {
    int status = 0;
    const pid_t r = ::waitpid(it->second, &status, WNOHANG);
    if (r == it->second || (r < 0 && errno == ECHILD)) {
      it = external_.erase(it);
      changed = true;
    } else {
      ++it;
    }
  }
  if (changed) rebuildDock();
}

void ShellWindow::showNotification(const QString& title, const QString& body) {
  history_.prepend(QString("%1: %2").arg(title, body));
  while (history_.size() > 30) history_.removeLast();
  top_->setNotifications(history_);
  const core::Palette pal = desktop::resolvePalette(ctx_.themes().effective());
  toast_->setStyleSheet(QString("#toast{background:%1;color:%2;border:1px solid %3;border-radius:12px;}")
                            .arg(QString::fromStdString(pal.surface), QString::fromStdString(pal.text), QString::fromStdString(pal.accent)));
  toast_->setText(QString("<b>%1</b><br>%2").arg(title.toHtmlEscaped(), body.toHtmlEscaped()));
  toast_->adjustSize();
  toast_->move(width() - toast_->width() - 14, ctx_.themes().theme().topBarHeight + 10);
  toast_->raise();
  toast_->show();
  const int ms = ctx_.themes().animationMs(200);
  if (ms > 0) {
    auto* effect = new QGraphicsOpacityEffect(toast_);
    toast_->setGraphicsEffect(effect);
    auto* a = new QPropertyAnimation(effect, "opacity", toast_);
    a->setDuration(ms);
    a->setStartValue(0.0);
    a->setEndValue(1.0);
    connect(a, &QPropertyAnimation::finished, toast_, [this] { toast_->setGraphicsEffect(nullptr); });
    a->start(QAbstractAnimation::DeleteWhenStopped);
  }
  toastTimer_->start(4500);
}

void ShellWindow::installShortcuts() {
  auto add = [this](const QKeySequence& keys, std::function<void()> fn) {
    auto* sc = new QShortcut(keys, this);
    sc->setContext(Qt::ApplicationShortcut);
    connect(sc, &QShortcut::activated, this, std::move(fn));
  };
  auto& wm = ctx_.windows();
  add(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A), [this] { setAiOpen(!aiOpen_); });
  add(QKeySequence(Qt::ALT | Qt::Key_Tab), [&wm] { wm.cycleFocus(true); });
  add(QKeySequence(Qt::ALT | Qt::SHIFT | Qt::Key_Tab), [&wm] { wm.cycleFocus(false); });
  add(QKeySequence(Qt::ALT | Qt::Key_F4), [&wm] { if (wm.focused() != desktop::kNoWindow) wm.close(wm.focused()); });
  add(QKeySequence(Qt::Key_F11), [&wm] {
    if (const auto* w = wm.find(wm.focused())) wm.setFullscreen(w->id, w->state != WindowState::Fullscreen);
  });
  add(QKeySequence(Qt::META | Qt::Key_Left), [&wm] { wm.snapTo(wm.focused(), desktop::Snap::Left); });
  add(QKeySequence(Qt::META | Qt::Key_Right), [&wm] { wm.snapTo(wm.focused(), desktop::Snap::Right); });
  add(QKeySequence(Qt::META | Qt::Key_Up), [&wm] { wm.toggleMaximize(wm.focused()); });
  add(QKeySequence(Qt::META | Qt::Key_Down), [&wm] {
    const auto* w = wm.find(wm.focused());
    if (w == nullptr) return;
    if (w->state == WindowState::Normal && w->snap == desktop::Snap::None) wm.minimize(w->id);
    else wm.restore(w->id);
  });
  add(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Left), [&wm] { wm.switchWorkspace(wm.currentWorkspace() - 1); });
  add(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_Right), [&wm] { wm.switchWorkspace(wm.currentWorkspace() + 1); });
}

}  // namespace screw::shell
