#include "taskbar.h"

#include <QAbstractButton>
#include <QCalendarWidget>
#include <QDate>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSlider>
#include <QTextCharFormat>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

#include "app_registry.h"
#include "flyout.h"
#include "pinning.h"
#include "screw/desktop/system_status.h"
#include "shell_context.h"
#include "shell_style.h"
#include "volume_control.h"

namespace screw::shell {

namespace {
constexpr int kItemW = 44;
constexpr int kItemH = 40;
constexpr int kGap = 4;
constexpr int kMargin = 8;

QString appDisplayName(ShellContext& ctx, const QString& appId, const QString& fallback) {
  if (const AppDescriptor* d = ctx.registry().find(appId)) return d->name;
  if (!fallback.isEmpty()) return fallback;
  return appId.section('.', -1);
}
}  // namespace

// ---- Buttons ---------------------------------------------------------------------------------------

/// Start button, pinned/running application button: a rounded hover plate, an icon tile and a state indicator.
class AppButton : public QAbstractButton {
 public:
  enum class Kind { Start, App };
  explicit AppButton(Kind kind, QWidget* parent) : QAbstractButton(parent), kind_(kind) {
    setFocusPolicy(Qt::NoFocus);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setFixedSize(kItemW, kItemH);
    setCursor(Qt::PointingHandCursor);
  }
  void setApp(const QString& glyph, const QString& name) {
    glyph_ = style::glyphFor(glyph, name);
    color_ = style::tileColor(name);
    update();
  }
  void setState(int windows, bool active) {
    windows_ = windows;
    active_ = active;
    update();
  }
  void setStartActive(bool a) {
    active_ = a;
    update();
  }
  int windows() const { return windows_; }
  bool active() const { return active_; }
  QSize sizeHint() const override { return {kItemW, kItemH}; }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF plate = QRectF(rect()).adjusted(1, 1, -1, -1);
    if (isDown()) p.setBrush(style::pressed());
    else if (underMouse()) p.setBrush(style::hover());
    else if (active_ && kind_ == Kind::App) p.setBrush(QColor(30, 41, 70));
    else p.setBrush(Qt::NoBrush);
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(plate, style::kItemRadius, style::kItemRadius);
    const QPointF c = rect().center() - QPointF(0, kind_ == Kind::App ? 1.5 : 0);
    if (kind_ == Kind::Start) {
      // Four calm squares, the usual Start mark.
      const qreal s = 7, g = 2;
      p.setBrush(active_ ? QColor(147, 197, 253) : style::accent());
      for (int i = 0; i < 4; ++i) {
        const QPointF o(c.x() - s - g / 2 + (i % 2) * (s + g), c.y() - s - g / 2 + (i / 2) * (s + g));
        p.drawRoundedRect(QRectF(o, QSizeF(s, s)), 1.5, 1.5);
      }
      return;
    }
    const QRectF tile(c.x() - 13, c.y() - 13, 26, 26);
    p.setBrush(color_);
    p.drawRoundedRect(tile, 7, 7);
    p.setPen(Qt::white);
    p.setFont(style::uiFont(glyph_.size() > 1 ? 8 : 10, true));
    p.drawText(tile, Qt::AlignCenter, glyph_);
    if (windows_ > 0) {
      p.setPen(Qt::NoPen);
      p.setBrush(active_ ? style::accent() : style::muted());
      const qreal w = active_ ? 16 : 6;
      p.drawRoundedRect(QRectF(rect().center().x() - w / 2, height() - 5, w, 3), 1.5, 1.5);
    }
  }
  void enterEvent(QEnterEvent*) override { update(); }
  void leaveEvent(QEvent*) override { update(); }

 private:
  Kind kind_;
  QString glyph_;
  QColor color_ = style::accent();
  int windows_ = 0;
  bool active_ = false;
};

/// Tray indicator (network, volume, battery, notifications) or the clock: painted, no text widgets, no images.
class TrayButton : public QAbstractButton {
 public:
  enum class Icon { Network, Volume, Battery, Bell, Clock };
  TrayButton(Icon icon, QWidget* parent) : QAbstractButton(parent), icon_(icon) {
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
    setFixedHeight(kItemH);
    setFixedWidth(icon == Icon::Clock ? 76 : 34);
  }
  // Network
  void setNetwork(bool wireless, bool connected) {
    wireless_ = wireless;
    connected_ = connected;
    update();
  }
  // Volume
  void setVolume(int percent, bool muted, bool known) {
    percent_ = percent;
    muted_ = muted;
    known_ = known;
    update();
  }
  // Battery
  void setBattery(int percent, bool charging) {
    percent_ = percent;
    charging_ = charging;
    update();
  }
  void setCount(int n) {
    count_ = n;
    update();
  }
  void setTexts(const QString& top, const QString& bottom) {
    top_ = top;
    bottom_ = bottom;
    update();
  }
  QString topText() const { return top_; }
  bool wireless() const { return wireless_; }
  bool connected() const { return connected_; }
  int count() const { return count_; }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    if (isDown()) p.setBrush(style::pressed());
    else if (underMouse()) p.setBrush(style::hover());
    else p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(rect()).adjusted(1, 3, -1, -3), style::kItemRadius, style::kItemRadius);
    const QPointF c = rect().center();
    QPen pen(style::text(), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    switch (icon_) {
      case Icon::Network: paintNetwork(p, c, pen); break;
      case Icon::Volume: paintVolume(p, c, pen); break;
      case Icon::Battery: paintBattery(p, c, pen); break;
      case Icon::Bell: paintBell(p, c, pen); break;
      case Icon::Clock: {
        p.setFont(style::uiFont(9));
        const QRect r = rect().adjusted(4, 4, -4, -4);
        p.drawText(r.adjusted(0, 0, 0, -r.height() / 2), Qt::AlignCenter, top_);
        p.setPen(style::muted());
        p.setFont(style::uiFont(8));
        p.drawText(r.adjusted(0, r.height() / 2, 0, 0), Qt::AlignCenter, bottom_);
        break;
      }
    }
  }
  void enterEvent(QEnterEvent*) override { update(); }
  void leaveEvent(QEvent*) override { update(); }

 private:
  void paintNetwork(QPainter& p, QPointF c, QPen pen) {
    if (!connected_) pen.setColor(style::muted());
    p.setPen(pen);
    if (wireless_ || !connected_) {
      // Three arcs and a dot; a slash when there is no connection.
      for (int i = 1; i <= 3; ++i) {
        const qreal r = 4.0 * i;
        p.drawArc(QRectF(c.x() - r, c.y() + 5 - r, 2 * r, 2 * r), 45 * 16, 90 * 16);
      }
      p.setBrush(pen.color());
      p.drawEllipse(QPointF(c.x(), c.y() + 5), 1.4, 1.4);
      if (!connected_) {
        p.setPen(QPen(style::danger(), 1.8, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(c.x() - 8, c.y() + 8), QPointF(c.x() + 8, c.y() - 8));
      }
    } else {
      // Wired: a small monitor with a base.
      p.drawRoundedRect(QRectF(c.x() - 8, c.y() - 7, 16, 11), 2, 2);
      p.drawLine(QPointF(c.x(), c.y() + 4), QPointF(c.x(), c.y() + 8));
      p.drawLine(QPointF(c.x() - 5, c.y() + 8), QPointF(c.x() + 5, c.y() + 8));
    }
  }
  void paintVolume(QPainter& p, QPointF c, QPen pen) {
    if (!known_ || muted_ || percent_ == 0) pen.setColor(known_ ? style::text() : style::muted());
    p.setPen(pen);
    QPainterPath sp;
    sp.moveTo(c.x() - 8, c.y() - 3);
    sp.lineTo(c.x() - 4, c.y() - 3);
    sp.lineTo(c.x() + 1, c.y() - 7);
    sp.lineTo(c.x() + 1, c.y() + 7);
    sp.lineTo(c.x() - 4, c.y() + 3);
    sp.lineTo(c.x() - 8, c.y() + 3);
    sp.closeSubpath();
    p.setBrush(pen.color());
    p.drawPath(sp);
    p.setBrush(Qt::NoBrush);
    if (known_ && muted_) {
      p.drawLine(QPointF(c.x() + 4, c.y() - 3), QPointF(c.x() + 10, c.y() + 3));
      p.drawLine(QPointF(c.x() + 4, c.y() + 3), QPointF(c.x() + 10, c.y() - 3));
    } else if (!known_ || percent_ > 0) {
      p.drawArc(QRectF(c.x() - 3, c.y() - 4, 9, 8), -50 * 16, 100 * 16);
      if (known_ && percent_ > 50) p.drawArc(QRectF(c.x() - 4, c.y() - 8, 15, 16), -50 * 16, 100 * 16);
    }
  }
  void paintBattery(QPainter& p, QPointF c, QPen pen) {
    const QRectF body(c.x() - 9, c.y() - 5, 17, 10);
    p.setPen(pen);
    p.drawRoundedRect(body, 2, 2);
    p.setBrush(pen.color());
    p.drawRect(QRectF(c.x() + 8, c.y() - 2, 2, 4));
    const QColor fill = percent_ <= 15 && !charging_ ? style::danger() : percent_ <= 30 && !charging_ ? style::warn() : QColor(74, 222, 128);
    p.setPen(Qt::NoPen);
    p.setBrush(fill);
    p.drawRoundedRect(QRectF(body.left() + 2, body.top() + 2, std::max(1.0, 13.0 * percent_ / 100.0), 6), 1, 1);
    if (charging_) {
      p.setPen(QPen(QColor(15, 23, 42), 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      QPolygonF bolt;
      bolt << QPointF(c.x() + 1, c.y() - 4) << QPointF(c.x() - 3, c.y() + 1) << QPointF(c.x(), c.y() + 1) << QPointF(c.x() - 1, c.y() + 4);
      p.drawPolyline(bolt);
    }
  }
  void paintBell(QPainter& p, QPointF c, QPen pen) {
    p.setPen(pen);
    QPainterPath b;
    b.moveTo(c.x() - 6, c.y() + 4);
    b.lineTo(c.x() - 6, c.y() - 1);
    b.cubicTo(c.x() - 6, c.y() - 8, c.x() + 6, c.y() - 8, c.x() + 6, c.y() - 1);
    b.lineTo(c.x() + 6, c.y() + 4);
    b.closeSubpath();
    p.drawPath(b);
    p.drawLine(QPointF(c.x() - 2, c.y() + 7), QPointF(c.x() + 2, c.y() + 7));
    if (count_ > 0) {
      p.setPen(Qt::NoPen);
      p.setBrush(style::accent());
      p.drawEllipse(QPointF(c.x() + 7, c.y() - 7), 3.5, 3.5);
    }
  }

  Icon icon_;
  bool wireless_ = false, connected_ = false, muted_ = false, known_ = false, charging_ = false;
  int percent_ = 0, count_ = 0;
  QString top_, bottom_;
};

// ---- Taskbar ---------------------------------------------------------------------------------------

Taskbar::Taskbar(ShellContext& context, QWidget* parent) : QWidget(parent), ctx_(context) {
  setObjectName("taskbar");
  setAttribute(Qt::WA_StyledBackground, false);
  volume_ = new VolumeControl({}, {}, this);

  start_ = new AppButton(AppButton::Kind::Start, this);
  start_->setToolTip("Start (Meta or Ctrl+Esc)");
  connect(start_, &QAbstractButton::clicked, this, &Taskbar::startClicked);

  net_ = new TrayButton(TrayButton::Icon::Network, this);
  snd_ = new TrayButton(TrayButton::Icon::Volume, this);
  bat_ = new TrayButton(TrayButton::Icon::Battery, this);
  notify_ = new TrayButton(TrayButton::Icon::Bell, this);
  clock_ = new TrayButton(TrayButton::Icon::Clock, this);
  notify_->setToolTip("Notifications");
  connect(net_, &QAbstractButton::clicked, this, [this] { toggleFlyout("network", net_); });
  connect(snd_, &QAbstractButton::clicked, this, [this] { toggleFlyout("volume", snd_); });
  connect(clock_, &QAbstractButton::clicked, this, [this] { toggleFlyout("calendar", clock_); });
  connect(notify_, &QAbstractButton::clicked, this, &Taskbar::notificationsClicked);
  connect(volume_, &VolumeControl::changed, this, [this] { updateTray(); });

  timer_ = new QTimer(this);
  connect(timer_, &QTimer::timeout, this, [this] { updateTray(); });
  timer_->start(5000);  // clock and sysfs reads are cheap; 5 s keeps the minute display accurate enough
  volume_->refresh();
  updateTray();
}

Taskbar::~Taskbar() = default;

QAbstractButton* Taskbar::startButton() const noexcept { return start_; }

void Taskbar::paintEvent(QPaintEvent*) {
  QPainter p(this);
  const bool solid = ctx_.themes().effective().reducedGraphics;
  p.fillRect(rect(), style::bar(solid));
  p.setPen(style::panelBorder());
  p.drawLine(0, 0, width(), 0);
}

void Taskbar::resizeEvent(QResizeEvent*) { layoutItems(); }

void Taskbar::layoutItems() {
  const int y = (height() - kItemH) / 2;
  int x = kMargin;
  start_->move(x, y);
  x += kItemW + kGap + 4;
  for (AppItem& it : apps_) {
    it.button->move(x, y);
    x += kItemW + kGap;
  }
  // Tray, right to left.
  int r = width() - kMargin;
  for (TrayButton* t : {clock_, notify_, bat_, snd_, net_}) {
    if (t->isHidden()) continue;
    r -= t->width();
    t->move(r, (height() - t->height()) / 2);
    r -= 2;
  }
}

void Taskbar::updateTray() {
  const QDateTime now = QDateTime::currentDateTime();
  clockText_ = now.toString("HH:mm");
  clock_->setTexts(clockText_, now.toString("d/M/yyyy"));
  clock_->setToolTip(now.toString("dddd, d MMMM yyyy"));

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
    net_->setNetwork(up != nullptr && up->wireless, up != nullptr);
    net_->setProperty("label", up == nullptr ? "Offline" : (up->wireless ? "Wi-Fi" : "LAN"));
    net_->setToolTip(lines.join("\n"));
    net_->show();
  }

  const auto cards = desktop::readSoundCards();
  if (cards.empty()) {
    snd_->hide();
  } else {
    const auto st = volume_->state();
    snd_->setVolume(st.percent, st.muted, volume_->known());
    snd_->setToolTip(volume_->known() ? QString("Volume: %1%%%2").arg(st.percent).arg(st.muted ? " (muted)" : "")
                                      : "Sound card: " + QString::fromStdString(cards.front()) +
                                            (volume_->available() ? "\nVolume not readable" : "\nNo volume tool (wpctl/amixer) installed"));
    snd_->show();
  }

  if (const auto b = desktop::readBattery()) {
    const bool charging = b->state == "Charging";
    bat_->setBattery(b->percent, charging);
    bat_->setToolTip(QString("Battery: %1%% (%2)").arg(b->percent).arg(QString::fromStdString(b->state).toLower()));
    bat_->show();
  } else {
    bat_->hide();
  }
  layoutItems();
}

QString Taskbar::clockText() const { return clockText_; }
QString Taskbar::networkText() const { return net_->isHidden() ? QString() : net_->property("label").toString(); }
bool Taskbar::soundIndicatorVisible() const { return !snd_->isHidden(); }
bool Taskbar::batteryIndicatorVisible() const { return !bat_->isHidden(); }
QPoint Taskbar::startAnchor() const { return start_->mapToGlobal(QPoint(0, 0)); }
QRect Taskbar::startRect() const { return start_->geometry(); }
void Taskbar::setStartActive(bool active) { start_->setStartActive(active); }
void Taskbar::setNotificationCount(int count) {
  notify_->setCount(count);
  notify_->setToolTip(count > 0 ? QString("%1 notification(s)").arg(count) : "No new notifications");
}

QStringList Taskbar::pinnedAppIds() const {
  QStringList out;
  for (const AppItem& it : apps_) {
    if (it.pinned) out << it.appId;
  }
  return out;
}
QStringList Taskbar::runningAppIds() const {
  QStringList out;
  for (const AppItem& it : apps_) {
    if (!it.windows.empty()) out << it.appId;
  }
  return out;
}
QAbstractButton* Taskbar::buttonForApp(const QString& appId) const {
  for (const AppItem& it : apps_) {
    if (it.appId == appId) return it.button;
  }
  return nullptr;
}
QAbstractButton* Taskbar::buttonFor(desktop::WindowId id) const {
  for (const AppItem& it : apps_) {
    if (std::find(it.windows.begin(), it.windows.end(), id) != it.windows.end()) return it.button;
  }
  return nullptr;
}

void Taskbar::refresh() {
  const auto& wm = ctx_.windows();
  std::vector<AppItem> next;
  for (const QString& id : readPinned(ctx_, "dock.pinned")) {
    AppItem it;
    it.appId = id;
    it.pinned = true;
    next.push_back(std::move(it));
  }
  windowCount_ = 0;
  for (const desktop::WindowId id : wm.all()) {
    const desktop::Window* w = wm.find(id);
    if (w == nullptr || w->workspace != wm.currentWorkspace()) continue;
    ++windowCount_;
    const QString app = QString::fromStdString(w->appId);
    auto it = std::find_if(next.begin(), next.end(), [&](const AppItem& a) { return a.appId == app; });
    if (it == next.end()) {
      AppItem a;
      a.appId = app;
      next.push_back(std::move(a));
      it = next.end() - 1;
    }
    it->windows.push_back(id);
  }
  // Reuse the existing buttons by app id; delete the ones no longer needed.
  std::map<QString, AppButton*> old;
  for (AppItem& it : apps_) old[it.appId] = it.button;
  for (AppItem& it : next) {
    const auto f = old.find(it.appId);
    if (f != old.end()) {
      it.button = f->second;
      old.erase(f);
    } else {
      auto* b = new AppButton(AppButton::Kind::App, this);
      const QString appId = it.appId;
      connect(b, &QAbstractButton::clicked, this, [this, appId] { appClicked(appId); });
      connect(b, &QWidget::customContextMenuRequested, this, [this, appId, b](const QPoint& p) { emit appContextMenu(appId, b->mapToGlobal(p)); });
      b->show();
      it.button = b;
    }
  }
  for (auto& [id, b] : old) {
    (void)id;
    b->hide();
    b->deleteLater();
  }
  apps_ = std::move(next);
  const desktop::WindowId focused = wm.focused();
  for (AppItem& it : apps_) {
    const AppDescriptor* d = ctx_.registry().find(it.appId);
    QString title;
    bool active = false;
    for (const desktop::WindowId id : it.windows) {
      const desktop::Window* w = wm.find(id);
      if (w == nullptr) continue;
      if (title.isEmpty()) title = QString::fromStdString(w->title);
      if (id == focused && w->state != desktop::WindowState::Minimized) active = true;
    }
    const QString name = appDisplayName(ctx_, it.appId, title);
    it.button->setApp(d != nullptr ? d->glyph : QString(), name);
    it.button->setState(static_cast<int>(it.windows.size()), active);
    it.button->setToolTip(it.windows.size() > 1 ? QString("%1 (%2 windows)").arg(name).arg(it.windows.size())
                          : it.windows.empty()  ? name
                                                : QString("%1 - %2").arg(name, title));
  }
  layoutItems();
}

void Taskbar::appClicked(const QString& appId) {
  const AppItem* item = nullptr;
  for (const AppItem& it : apps_) {
    if (it.appId == appId) item = &it;
  }
  if (item == nullptr) return;
  if (item->windows.empty()) {
    emit launchRequested(appId);
    return;
  }
  const auto& wm = ctx_.windows();
  auto target = item->windows.front();
  if (item->windows.size() > 1) {
    // Several windows: if one of them is active, move on to the next one; otherwise bring the first forward.
    const auto cur = std::find(item->windows.begin(), item->windows.end(), wm.focused());
    const desktop::Window* w = wm.find(wm.focused());
    if (cur != item->windows.end() && w != nullptr && w->state != desktop::WindowState::Minimized) {
      const auto next = cur + 1 == item->windows.end() ? item->windows.begin() : cur + 1;
      target = *next;
    }
  }
  emit taskClicked(target);
}

// ---- Flyouts ---------------------------------------------------------------------------------------

void Taskbar::closeFlyout() {
  if (flyout_ != nullptr) {
    Flyout* f = flyout_;
    flyout_ = nullptr;
    flyoutKind_.clear();
    f->close();
    f->deleteLater();
  }
}

void Taskbar::openFlyout(const QString& which) {
  TrayButton* a = which == "network" ? net_ : which == "volume" ? snd_ : clock_;
  openFlyoutImpl(which, a->isHidden() ? clock_ : a);  // a hidden indicator has no position: anchor to the clock
}

void Taskbar::toggleFlyout(const QString& which, TrayButton* anchor) {
  // A click outside closes the open flyout first; if that click was on this button, treat it as "toggle off".
  const bool wasOpenHere = flyout_ != nullptr && flyoutKind_ == which;
  const bool justClosedHere = flyout_ == nullptr && closedKind_ == which && closedTimer_.isValid() && closedTimer_.elapsed() < 300;
  closeFlyout();
  if (wasOpenHere || justClosedHere) return;
  openFlyoutImpl(which, anchor);
}

void Taskbar::openFlyoutImpl(const QString& which, TrayButton* anchor) {
  closeFlyout();
  QWidget* shell = parentWidget();
  const bool solid = ctx_.themes().effective().reducedGraphics;
  auto* f = new Flyout(shell, solid);
  f->setStyleSheet(style::flyoutStyleSheet());
  auto* col = new QVBoxLayout(f);
  col->setContentsMargins(16, 14, 16, 14);
  col->setSpacing(8);
  auto title = [&](const QString& t) {
    auto* l = new QLabel(t, f);
    l->setFont(style::uiFont(11, true));
    col->addWidget(l);
  };
  auto muted = [&](const QString& t) {
    auto* l = new QLabel(t, f);
    l->setObjectName("muted");
    l->setWordWrap(true);
    col->addWidget(l);
  };
  if (which == "network") {
    f->setFixedWidth(300);
    title("Network");
    const auto nets = desktop::readNetworks();
    if (nets.empty()) muted("No network interface found.");
    for (const auto& n : nets) {
      auto* row = new QLabel(QString("%1  -  %2%3")
                                 .arg(QString::fromStdString(n.interface), n.wireless ? "Wi-Fi" : "Wired", n.up ? ", connected" : ", not connected"),
                             f);
      row->setObjectName(n.up ? "" : "muted");
      col->addWidget(row);
    }
    muted("Status only. Join Wi-Fi networks with nmtui or nmcli in the Terminal.");
  } else if (which == "volume") {
    f->setFixedWidth(300);
    title("Volume");
    if (!volume_->available()) {
      muted("No volume tool found (needs wpctl or amixer).");
    } else {
      auto* row = new QHBoxLayout();
      auto* mute = new QPushButton(volume_->state().muted ? "Unmute" : "Mute", f);
      mute->setObjectName("muteButton");
      mute->setFixedWidth(72);
      auto* slider = new QSlider(Qt::Horizontal, f);
      slider->setObjectName("volumeSlider");
      slider->setRange(0, 100);
      slider->setValue(volume_->state().percent);
      auto* pct = new QLabel(QString("%1%").arg(volume_->state().percent), f);
      pct->setObjectName("volumePercent");
      pct->setFixedWidth(40);
      pct->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
      row->addWidget(mute);
      row->addWidget(slider, 1);
      row->addWidget(pct);
      col->addLayout(row);
      connect(slider, &QSlider::valueChanged, f, [this, pct](int v) {
        pct->setText(QString("%1%").arg(v));
        volume_->setPercent(v);
      });
      connect(mute, &QPushButton::clicked, f, [this] { volume_->toggleMute(); });
      connect(volume_, &VolumeControl::changed, f, [this, mute, slider, pct] {
        mute->setText(volume_->state().muted ? "Unmute" : "Mute");
        if (!slider->isSliderDown() && slider->value() != volume_->state().percent) {
          QSignalBlocker b(slider);
          slider->setValue(volume_->state().percent);
          pct->setText(QString("%1%").arg(volume_->state().percent));
        }
      });
      if (!volume_->known()) muted("Could not read the current volume yet.");
      volume_->refresh();
    }
  } else {
    f->setFixedWidth(300);
    title(QDate::currentDate().toString("dddd, d MMMM yyyy"));
    auto* cal = new QCalendarWidget(f);
    cal->setGridVisible(false);
    cal->setNavigationBarVisible(false);
    cal->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
    cal->setHorizontalHeaderFormat(QCalendarWidget::ShortDayNames);
    cal->setFirstDayOfWeek(Qt::Monday);
    cal->setFixedHeight(200);
    QTextCharFormat head;
    head.setBackground(style::panel(true));
    head.setForeground(style::muted());
    cal->setHeaderTextFormat(head);
    QTextCharFormat day;
    day.setForeground(style::text());
    cal->setWeekdayTextFormat(Qt::Saturday, day);
    cal->setWeekdayTextFormat(Qt::Sunday, day);
    auto* nav = new QHBoxLayout();
    auto* prev = new QPushButton("<", f);
    auto* next = new QPushButton(">", f);
    for (auto* b2 : {prev, next}) {
      b2->setFixedWidth(34);
      b2->setStyleSheet("text-align:center;");
    }
    auto* month = new QLabel(f);
    month->setAlignment(Qt::AlignCenter);
    month->setObjectName("calendarMonth");
    auto updateMonth = [cal, month] { month->setText(QDate(cal->yearShown(), cal->monthShown(), 1).toString("MMMM yyyy")); };
    updateMonth();
    connect(cal, &QCalendarWidget::currentPageChanged, f, updateMonth);
    connect(prev, &QPushButton::clicked, cal, &QCalendarWidget::showPreviousMonth);
    connect(next, &QPushButton::clicked, cal, &QCalendarWidget::showNextMonth);
    nav->addWidget(prev);
    nav->addWidget(month, 1);
    nav->addWidget(next);
    col->addLayout(nav);
    col->addWidget(cal);
  }
  f->adjustSize();
  connect(f, &Flyout::closed, this, [this, f, which] {
    if (flyout_ == f) {
      flyout_ = nullptr;
      flyoutKind_.clear();
      closedKind_ = which;
      closedTimer_.start();
      f->deleteLater();
    }
  });
  flyout_ = f;
  flyoutKind_ = which;
  f->openAbove(QRect(anchor->mapTo(shell, QPoint(0, 0)), anchor->size()), true);
}

}  // namespace screw::shell
