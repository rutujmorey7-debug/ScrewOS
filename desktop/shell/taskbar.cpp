#include "taskbar.h"

#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>

#include "screw/desktop/system_status.h"
#include "shell_context.h"

namespace screw::shell {

namespace {
constexpr int kMaxTaskWidth = 160;
constexpr int kMinTaskWidth = 48;
}  // namespace

Taskbar::Taskbar(ShellContext& context, QWidget* parent) : QWidget(parent), ctx_(context) {
  setObjectName("taskbar");
  auto* row = new QHBoxLayout(this);
  row->setContentsMargins(2, 3, 2, 2);
  row->setSpacing(3);

  start_ = new QPushButton("Start", this);
  start_->setToolTip("Open the Start menu (Meta)");
  QFont f = start_->font();
  f.setBold(true);
  start_->setFont(f);
  start_->setFixedWidth(62);
  start_->setFocusPolicy(Qt::NoFocus);
  connect(start_, &QPushButton::clicked, this, &Taskbar::startClicked);
  row->addWidget(start_);

  auto* sep = new QFrame(this);
  sep->setFrameShape(QFrame::VLine);
  sep->setFrameShadow(QFrame::Sunken);
  row->addWidget(sep);

  tasks_ = new QWidget(this);
  tasks_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  row->addWidget(tasks_, 1);

  tray_ = new QFrame(this);
  tray_->setFrameShape(QFrame::Panel);
  tray_->setFrameShadow(QFrame::Sunken);
  auto* tl = new QHBoxLayout(tray_);
  tl->setContentsMargins(6, 0, 6, 0);
  tl->setSpacing(8);
  net_ = new QLabel(tray_);
  snd_ = new QLabel("Vol", tray_);
  notify_ = new QToolButton(tray_);
  notify_->setText("!");
  notify_->setAutoRaise(true);
  notify_->setToolTip("Notifications");
  notify_->setFocusPolicy(Qt::NoFocus);
  clock_ = new QLabel(tray_);
  tl->addWidget(net_);
  tl->addWidget(snd_);
  tl->addWidget(notify_);
  tl->addWidget(clock_);
  row->addWidget(tray_);
  connect(notify_, &QToolButton::clicked, this, &Taskbar::notificationsClicked);

  timer_ = new QTimer(this);
  connect(timer_, &QTimer::timeout, this, [this] { updateTray(); });
  timer_->start(5000);  // clock and sysfs reads are cheap; 5 s keeps the minute display accurate enough
  updateTray();
}

void Taskbar::paintEvent(QPaintEvent*) {
  QPainter p(this);
  const core::Palette pal = desktop::resolvePalette(ctx_.themes().effective());
  p.fillRect(rect(), QColor(QString::fromStdString(pal.background)));
  p.setPen(Qt::white);
  p.drawLine(0, 0, width(), 0);  // classic highlight along the top edge
}

void Taskbar::resizeEvent(QResizeEvent*) { layoutButtons(); }

void Taskbar::updateTray() {
  clock_->setText(QDateTime::currentDateTime().toString("HH:mm"));
  clock_->setToolTip(QDateTime::currentDateTime().toString("dddd, d MMMM yyyy"));
  const auto nets = desktop::readNetworks();
  if (nets.empty()) {
    net_->hide();
  } else {
    const desktop::NetworkStatus* up = nullptr;
    QStringList lines;
    for (const auto& n : nets) {
      lines << QString::fromStdString(n.interface) + (n.up ? " - connected" : " - down");
      if (n.up && up == nullptr) up = &n;
    }
    net_->setText(up == nullptr ? "Offline" : (up->wireless ? "Wi-Fi" : "LAN"));
    net_->setToolTip(lines.join("\n"));
    net_->show();
  }
  const auto cards = desktop::readSoundCards();
  if (cards.empty()) {
    snd_->hide();
  } else {
    snd_->setToolTip("Sound card: " + QString::fromStdString(cards.front()) + "\n(status only: SCREW has no volume control yet)");
    snd_->show();
  }
}

QString Taskbar::clockText() const { return clock_->text(); }
QString Taskbar::networkText() const { return net_->isHidden() ? QString() : net_->text(); }
bool Taskbar::soundIndicatorVisible() const { return !snd_->isHidden(); }
QPoint Taskbar::startAnchor() const { return start_->mapToGlobal(QPoint(0, 0)); }

void Taskbar::setNotificationCount(int count) {
  notify_->setText(count > 0 ? QString("! %1").arg(count) : QString("!"));
}

QPushButton* Taskbar::buttonFor(desktop::WindowId id) const {
  const auto it = buttons_.find(id);
  return it == buttons_.end() ? nullptr : it->second;
}

void Taskbar::refresh() {
  const auto& wm = ctx_.windows();
  std::vector<desktop::WindowId> wanted;
  for (const desktop::WindowId id : wm.all()) {
    const desktop::Window* w = wm.find(id);
    if (w != nullptr && w->workspace == wm.currentWorkspace()) wanted.push_back(id);
  }
  // Drop buttons of windows that are gone or on another desktop.
  for (auto it = buttons_.begin(); it != buttons_.end();) {
    if (std::find(wanted.begin(), wanted.end(), it->first) == wanted.end()) {
      delete it->second;
      it = buttons_.erase(it);
    } else {
      ++it;
    }
  }
  for (const desktop::WindowId id : wanted) {
    if (buttons_.count(id) > 0) continue;
    auto* b = new QPushButton(tasks_);
    b->setCheckable(true);
    b->setFocusPolicy(Qt::NoFocus);
    b->setContextMenuPolicy(Qt::CustomContextMenu);
    b->setStyleSheet("text-align:left;padding-left:4px;padding-right:4px;");
    connect(b, &QPushButton::clicked, this, [this, id] { emit taskClicked(id); });
    connect(b, &QPushButton::customContextMenuRequested, this, [this, id, b](const QPoint& p) { emit taskContextMenu(id, b->mapToGlobal(p)); });
    b->show();
    buttons_[id] = b;
  }
  order_ = wanted;
  for (const desktop::WindowId id : wanted) {
    const desktop::Window* w = wm.find(id);
    QPushButton* b = buttons_[id];
    b->setProperty("fullTitle", QString::fromStdString(w->title));
    b->setToolTip(QString::fromStdString(w->title));
    b->setChecked(wm.focused() == id && w->state != desktop::WindowState::Minimized);
  }
  layoutButtons();
}

void Taskbar::layoutButtons() {
  const int n = static_cast<int>(order_.size());
  if (n == 0) return;
  const int gap = 3;
  const int avail = tasks_->width();
  const int w = std::clamp((avail - gap * (n - 1)) / n, kMinTaskWidth, kMaxTaskWidth);
  int x = 0;
  for (const desktop::WindowId id : order_) {
    QPushButton* b = buttons_[id];
    b->setGeometry(x, 0, w, tasks_->height());
    b->setText(b->fontMetrics().elidedText(b->property("fullTitle").toString(), Qt::ElideRight, w - 12));
    x += w + gap;
  }
}

}  // namespace screw::shell
