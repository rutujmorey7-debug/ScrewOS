#include "top_bar.h"

#include <QCheckBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include "screw/desktop/system_status.h"
#include "shell_context.h"

namespace screw::shell {

using desktop::Snap;
using desktop::WindowState;

// ---- QuickSettings ---------------------------------------------------------------------------

QuickSettings::QuickSettings(ShellContext& context, QWidget* parent) : QFrame(parent, Qt::Popup), ctx_(context) {
  setObjectName("quickSettings");
  setStyleSheet("#quickSettings{border:1px solid rgba(255,255,255,0.15);border-radius:12px;}");
  auto* col = new QVBoxLayout(this);
  col->setContentsMargins(14, 12, 14, 12);
  col->setSpacing(8);
  auto* title = new QLabel("<b>Quick settings</b>");
  col->addWidget(title);

  toggles_ = new QWidget;
  auto* tl = new QVBoxLayout(toggles_);
  tl->setContentsMargins(0, 0, 0, 0);
  auto addToggle = [&](const QString& text, std::function<bool()> get, std::function<void(bool)> set) {
    auto* box = new QCheckBox(text);
    box->setChecked(get());
    connect(box, &QCheckBox::toggled, this, [set](bool on) { set(on); });
    tl->addWidget(box);
    sync_.emplace_back(box, get);
  };
  auto& themes = ctx_.themes();
  addToggle("Dark mode", [&themes] { return themes.theme().mode == desktop::ThemeMode::Dark; },
            [&themes](bool on) {
              desktop::Theme t = themes.theme();
              t.mode = on ? desktop::ThemeMode::Dark : desktop::ThemeMode::Light;
              themes.setTheme(t);
            });
  addToggle("Animations", [&themes] { return themes.motion().enabled; },
            [&themes](bool on) {
              auto m = themes.motion();
              m.enabled = on;
              themes.setMotion(m);
            });
  addToggle("Reduce motion", [&themes] { return themes.motion().reducedMotion; },
            [&themes](bool on) {
              auto m = themes.motion();
              m.reducedMotion = on;
              themes.setMotion(m);
            });
  addToggle("Reduced graphics (low-end mode)", [&themes] { return themes.theme().reducedGraphics; },
            [&themes](bool on) {
              desktop::Theme t = themes.theme();
              t.reducedGraphics = on;
              themes.setTheme(t);
            });
  col->addWidget(toggles_);

  network_ = new QLabel;
  battery_ = new QLabel;
  backlight_ = new QLabel;
  for (auto* l : {network_, battery_, backlight_}) {
    l->setWordWrap(true);
    col->addWidget(l);
  }
  auto* more = new QPushButton("Appearance…");
  connect(more, &QPushButton::clicked, this, [this] {
    hide();
    emit ctx_.openRequested("org.screwos.appearance", {});
  });
  auto* sys = new QPushButton("System settings…");
  connect(sys, &QPushButton::clicked, this, [this] {
    hide();
    emit ctx_.openRequested("org.screwos.system", {});
  });
  auto* row = new QHBoxLayout;
  row->addWidget(more);
  row->addWidget(sys);
  col->addLayout(row);
  setMinimumWidth(300);
}

void QuickSettings::refresh() {
  for (auto& [box, get] : sync_) {
    const QSignalBlocker blocker(box);
    box->setChecked(get());
  }
  const auto nets = desktop::readNetworks();
  if (nets.empty()) {
    network_->setText("Network: no network interface reported by the kernel");
  } else {
    QStringList parts;
    for (const auto& n : nets) parts << QString("%1 (%2%3)").arg(QString::fromStdString(n.interface), n.wireless ? "Wi-Fi, " : "", n.up ? "connected" : "down");
    network_->setText("Network: " + parts.join(", ") + "<br><small>Read-only: connection management is not built yet.</small>");
  }
  if (const auto b = desktop::readBattery()) battery_->setText(QString("Battery: %1% (%2)").arg(b->percent).arg(QString::fromStdString(b->state)));
  else battery_->setText("Battery: none reported");
  if (const auto bl = desktop::readBacklight()) backlight_->setText(QString("Brightness: %1% (read-only; use your hardware keys)").arg(bl->percent));
  else backlight_->setText("Brightness: no controllable backlight reported");
}

void QuickSettings::showBelow(const QPoint& globalPoint) {
  refresh();
  adjustSize();
  move(globalPoint.x() - width(), globalPoint.y());
  show();
}

// ---- TopBar ----------------------------------------------------------------------------------

TopBar::TopBar(ShellContext& context, QWidget* parent) : QWidget(parent), ctx_(context) {
  setAttribute(Qt::WA_StyledBackground, false);
  auto* row = new QHBoxLayout(this);
  row->setContentsMargins(10, 0, 10, 0);
  row->setSpacing(10);

  auto flat = [](QToolButton* b) {
    b->setAutoRaise(true);
    b->setStyleSheet("QToolButton{background:transparent;border:none;padding:2px 8px;border-radius:6px;} QToolButton:hover{background:rgba(255,255,255,0.10);} QToolButton::menu-indicator{image:none;}");
    b->setPopupMode(QToolButton::InstantPopup);
  };

  logo_ = new QToolButton;
  logo_->setText("SCREW");
  QFont lf = logo_->font();
  lf.setBold(true);
  lf.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
  logo_->setFont(lf);
  flat(logo_);
  auto* sysMenu = new QMenu(logo_);
  sysMenu->addAction("About SCREW OS", this, [this] { emit ctx_.openRequested("org.screwos.about", {}); });
  sysMenu->addSeparator();
  sysMenu->addAction("System settings…", this, [this] { emit ctx_.openRequested("org.screwos.system", {}); });
  sysMenu->addAction("Appearance…", this, [this] { emit ctx_.openRequested("org.screwos.appearance", {}); });
  sysMenu->addAction("Task Manager…", this, [this] { emit ctx_.openRequested("org.screwos.taskmanager", {}); });
  sysMenu->addSeparator();
  sysMenu->addAction("Quit desktop", this, [this] { emit ctx_.quitRequested(); });
  logo_->setMenu(sysMenu);
  row->addWidget(logo_);

  appName_ = new QLabel("Desktop");
  QFont af = appName_->font();
  af.setBold(true);
  appName_->setFont(af);
  row->addWidget(appName_);

  windowMenu_ = new QToolButton;
  windowMenu_->setText("Window");
  flat(windowMenu_);
  row->addWidget(windowMenu_);
  auto* help = new QToolButton;
  help->setText("Help");
  flat(help);
  auto* helpMenu = new QMenu(help);
  helpMenu->addAction("About SCREW OS", this, [this] { emit ctx_.openRequested("org.screwos.about", {}); });
  help->setMenu(helpMenu);
  row->addWidget(help);

  row->addStretch(1);

  workspaceHost_ = new QWidget;
  workspaceRow_ = new QHBoxLayout(workspaceHost_);
  workspaceRow_->setContentsMargins(0, 0, 0, 0);
  workspaceRow_->setSpacing(2);
  row->addWidget(workspaceHost_);

  network_ = new QLabel;
  battery_ = new QLabel;
  row->addWidget(network_);
  row->addWidget(battery_);
  ai_ = new QToolButton;
  ai_->setText("AI");
  ai_->setToolTip("SCREW AI (Ctrl+Shift+A)");
  ai_->setCheckable(true);
  flat(ai_);
  connect(ai_, &QToolButton::clicked, this, &TopBar::aiRequested);
  row->addWidget(ai_);
  bell_ = new QToolButton;
  bell_->setText("Notifications");
  flat(bell_);
  bell_->setPopupMode(QToolButton::DelayedPopup);
  connect(bell_, &QToolButton::clicked, this, &TopBar::notificationsRequested);
  row->addWidget(bell_);
  controls_ = new QToolButton;
  controls_->setText("Controls");
  flat(controls_);
  controls_->setPopupMode(QToolButton::DelayedPopup);
  quick_ = new QuickSettings(ctx_, this);
  connect(controls_, &QToolButton::clicked, this, [this] { quick_->showBelow(controls_->mapToGlobal(QPoint(controls_->width(), controls_->height() + 4))); });
  row->addWidget(controls_);
  clock_ = new QLabel;
  row->addWidget(clock_);

  clockTimer_ = new QTimer(this);
  connect(clockTimer_, &QTimer::timeout, this, &TopBar::updateClock);
  clockTimer_->start(1000);  // cheap: the label is only touched when the minute changes
  statusTimer_ = new QTimer(this);
  connect(statusTimer_, &QTimer::timeout, this, &TopBar::refreshIndicators);
  statusTimer_->start(30000);
  updateClock();
  refreshIndicators();
  refreshFromModel();
  connect(&ctx_.themes(), &ThemeManager::themeChanged, this, [this] {
    setFixedHeight(ctx_.themes().theme().topBarHeight);
    update();
  });
  setFixedHeight(ctx_.themes().theme().topBarHeight);
}

QString TopBar::clockText() const { return clock_->text(); }
QString TopBar::appName() const { return appName_->text(); }

void TopBar::updateClock() {
  const QString text = QDateTime::currentDateTime().toString("ddd d MMM  HH:mm");
  if (text != clock_->text()) clock_->setText(text);
}

void TopBar::refreshIndicators() {
  if (const auto b = desktop::readBattery()) {
    battery_->setText(QString("%1%%2").arg(b->percent).arg(b->state == "Charging" ? " +" : ""));
    battery_->setToolTip(QString::fromStdString("Battery " + b->device + ": " + b->state));
    battery_->show();
  } else {
    battery_->hide();  // no battery reported: show nothing rather than a fake one
  }
  const auto nets = desktop::readNetworks();
  if (nets.empty()) {
    network_->hide();
  } else {
    const auto up = std::find_if(nets.begin(), nets.end(), [](const desktop::NetworkStatus& n) { return n.up; });
    network_->setText(up == nets.end() ? "Offline" : (up->wireless ? "Wi-Fi" : "Wired"));
    network_->setToolTip(up == nets.end() ? "No interface is up" : QString::fromStdString(up->interface));
    network_->show();
  }
}

void TopBar::setAiActive(bool active) { ai_->setChecked(active); }

void TopBar::setNotifications(const QStringList& history) {
  bell_->setText(history.isEmpty() ? "Notifications" : QString("Notifications (%1)").arg(history.size()));
}

void TopBar::paintEvent(QPaintEvent*) {
  const desktop::Theme t = ctx_.themes().effective();
  const core::Palette pal = desktop::resolvePalette(t);
  QPainter p(this);
  QColor bg(QString::fromStdString(pal.background));
  bg.setAlphaF(t.topBarTranslucent ? 0.72 : 1.0);
  p.fillRect(rect(), bg);
  QColor line(QString::fromStdString(pal.text));
  line.setAlphaF(0.10);
  p.setPen(line);
  p.drawLine(0, height() - 1, width(), height() - 1);
}

void TopBar::refreshFromModel() {
  auto& wm = ctx_.windows();
  const desktop::Window* focused = wm.find(wm.focused());
  QString name = "Desktop";
  if (focused != nullptr) {
    if (const auto* app = ctx_.registry().find(QString::fromStdString(focused->appId))) name = app->name;
    else name = QString::fromStdString(focused->title);
  }
  appName_->setText(name);
  rebuildWindowMenu();

  while (QLayoutItem* item = workspaceRow_->takeAt(0)) {
    delete item->widget();
    delete item;
  }
  for (int i = 0; i < wm.workspaceCount(); ++i) {
    auto* b = new QToolButton;
    b->setText(QString::number(i + 1));
    b->setCheckable(true);
    b->setChecked(i == wm.currentWorkspace());
    b->setToolTip(QString("Desktop %1 (right-click to remove)").arg(i + 1));
    b->setStyleSheet(QString("QToolButton{background:%1;border:none;border-radius:4px;padding:1px 7px;} QToolButton:hover{background:rgba(255,255,255,0.15);}")
                         .arg(i == wm.currentWorkspace() ? QString::fromStdString(desktop::rgba(ctx_.themes().theme().accent, 0.55)) : "transparent"));
    b->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(b, &QToolButton::clicked, this, [this, i] { ctx_.windows().switchWorkspace(i); });
    connect(b, &QToolButton::customContextMenuRequested, this, [this, i] { ctx_.windows().removeWorkspace(i); });
    workspaceRow_->addWidget(b);
  }
  auto* add = new QToolButton;
  add->setText("+");
  add->setToolTip("New desktop");
  add->setStyleSheet("QToolButton{background:transparent;border:none;padding:1px 7px;} QToolButton:hover{background:rgba(255,255,255,0.15);border-radius:4px;}");
  connect(add, &QToolButton::clicked, this, [this] { ctx_.windows().addWorkspace(); });
  workspaceRow_->addWidget(add);
}

void TopBar::rebuildWindowMenu() {
  auto& wm = ctx_.windows();
  auto* old = windowMenu_->menu();
  auto* menu = new QMenu(windowMenu_);
  const desktop::WindowId id = wm.focused();
  const desktop::Window* w = wm.find(id);
  const bool has = w != nullptr;
  auto act = [&](const QString& text, bool enabled, std::function<void()> fn, const QKeySequence& keys = {}) {
    QAction* a = menu->addAction(text, this, std::move(fn));
    a->setEnabled(enabled);
    if (!keys.isEmpty()) a->setShortcut(keys);
    a->setShortcutVisibleInContextMenu(true);
    return a;
  };
  act("Minimize", has, [this, id] { ctx_.windows().minimize(id); });
  act(has && w->state == WindowState::Maximized ? "Restore" : "Maximize", has && w->resizable, [this, id] { ctx_.windows().toggleMaximize(id); });
  act(has && w->state == WindowState::Fullscreen ? "Exit full screen" : "Enter full screen", has,
      [this, id, w] { ctx_.windows().setFullscreen(id, w == nullptr || w->state != WindowState::Fullscreen); }, QKeySequence(Qt::Key_F11));
  menu->addSeparator();
  const std::pair<const char*, Snap> snaps[] = {{"Snap left", Snap::Left},         {"Snap right", Snap::Right},
                                               {"Snap top left", Snap::TopLeft},   {"Snap top right", Snap::TopRight},
                                               {"Snap bottom left", Snap::BottomLeft}, {"Snap bottom right", Snap::BottomRight}};
  for (const auto& [text, snap] : snaps) act(text, has && w->resizable, [this, id, snap = snap] { ctx_.windows().snapTo(id, snap); });
  menu->addSeparator();
  if (wm.workspaceCount() > 1) {
    auto* move = menu->addMenu("Move to desktop");
    move->setEnabled(has);
    for (int i = 0; i < wm.workspaceCount(); ++i) {
      move->addAction(QString("Desktop %1").arg(i + 1), this, [this, id, i] { ctx_.windows().moveToWorkspace(id, i); });
    }
    menu->addSeparator();
  }
  act("Close window", has, [this, id] { ctx_.windows().close(id); }, QKeySequence(Qt::ALT | Qt::Key_F4));
  const auto ids = wm.all();
  if (!ids.empty()) menu->addSeparator();
  for (const desktop::WindowId other : ids) {
    const desktop::Window* ow = wm.find(other);
    QAction* a = menu->addAction(QString::fromStdString(ow->title) + (ow->state == WindowState::Minimized ? " (minimized)" : ""), this,
                                 [this, other] { ctx_.windows().focus(other); });
    a->setCheckable(true);
    a->setChecked(other == id);
  }
  windowMenu_->setMenu(menu);
  delete old;
}

}  // namespace screw::shell
