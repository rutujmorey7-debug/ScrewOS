#include "taskbar.h"

#include <QAbstractButton>
#include <QCalendarWidget>
#include <QContextMenuEvent>
#include <QDate>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <functional>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSlider>
#include <QStandardPaths>
#include <QGridLayout>
#include <memory>
#include <QTextCharFormat>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

#include "app_registry.h"
#include "flyout.h"
#include "pinning.h"
#include "screw_logo.h"
#include <QDir>
#include <QFile>
#include <QFontMetrics>
#include <QVariantAnimation>
#include "screw/desktop/system_status.h"
#include "shell_context.h"
#include "shell_style.h"
#include "system_controls.h"
#include "clipboard_history.h"
#include "volume_control.h"
#include "sound_player.h"
#include <QClipboard>
#include <QGuiApplication>
#include "screw/desktop/theme.h"
#include "theme_manager.h"
#include <QStackedWidget>
#include <QLineEdit>
#include <QScrollArea>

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
  enum class Kind { Start, Search, SearchBox, TaskView, Desktop, App };
  explicit AppButton(Kind kind, QWidget* parent) : QAbstractButton(parent), kind_(kind) {
    setFocusPolicy(Qt::NoFocus);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setFixedSize(kItemW, kItemH);
    setCursor(Qt::PointingHandCursor);
    setMouseTracking(true);
    hoverAnim_.setDuration(140);
    hoverAnim_.setEasingCurve(QEasingCurve::OutCubic);
    connect(&hoverAnim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) { hover_ = v.toDouble(); update(); });
    spinAnim_.setDuration(320);
    spinAnim_.setEasingCurve(QEasingCurve::OutCubic);
    spinAnim_.setStartValue(0.0);
    spinAnim_.setEndValue(90.0);
    connect(&spinAnim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) { rot_ = v.toDouble(); update(); });
    connect(&spinAnim_, &QVariantAnimation::finished, this, [this] { rot_ = 0.0; update(); });  // one quarter turn is the same picture
  }
  Kind kind() const { return kind_; }
  void setKind(Kind k) { kind_ = k; update(); }
  /// Sizes in pixels: button width/height and the icon tile edge.
  void setMetrics(int w, int h, int tile) {
    tile_ = tile;
    setFixedSize(w, h);
    update();
  }
  /// Maps a base animation time to the real one (0 = animations off or reduced); set by the taskbar from the motion settings.
  std::function<int(double)> animMs;
  double rotation() const { return rot_; }
  /// A single quarter turn of the Start logo (never continuous).
  void spin() {
    const int ms = animMs ? animMs(320) : 0;
    if (ms <= 0 || kind_ != Kind::Start) return;
    spinAnim_.setDuration(ms);
    spinAnim_.stop();
    spinAnim_.start();
  }
  QString placeholder;
  void setApp(const QString& glyph, const QString& name, const QString& logoKey = {}) {
    logo_ = logoKey;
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
  std::function<void()> onMiddleClick;
  QSize sizeHint() const override { return size(); }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF plate = QRectF(rect()).adjusted(1, 1, -1, -1);
    if (kind_ == Kind::SearchBox) {
      p.setPen(QPen(underMouse() ? style::accent() : style::panelBorder(), 1));
      p.setBrush(isDown() ? style::pressed() : style::field());
      p.drawRoundedRect(plate.adjusted(0.5, 3, -0.5, -3), style::kItemRadius, style::kItemRadius);
      const QPointF c(plate.left() + 18, plate.center().y() - 1);
      p.setPen(QPen(style::muted(), 1.6, Qt::SolidLine, Qt::RoundCap));
      p.setBrush(Qt::NoBrush);
      p.drawEllipse(QPointF(c.x() - 1, c.y() - 1), 5, 5);
      p.drawLine(QPointF(c.x() + 2.5, c.y() + 2.5), QPointF(c.x() + 6.5, c.y() + 6.5));
      p.setFont(style::uiFont(9));
      const QRectF tr(plate.left() + 34, plate.top(), plate.width() - 42, plate.height());
      p.drawText(tr, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(p.font()).elidedText(placeholder, Qt::ElideRight, static_cast<int>(tr.width())));
      return;
    }
    if (kind_ == Kind::Desktop) {
      p.setPen(Qt::NoPen);
      if (isDown()) p.setBrush(style::pressed());
      else if (underMouse()) p.setBrush(style::hover());
      else p.setBrush(Qt::NoBrush);
      p.drawRect(rect());
      p.setPen(QPen(style::panelBorder(), 1));
      p.drawLine(0, 6, 0, height() - 6);
      return;
    }
    if (kind_ == Kind::Start) {
      // Soft glow that fades in on hover, then the flat screw-head mark: smaller while pressed, one quarter turn after a click.
      const QPointF c0 = rect().center();
      if (hover_ > 0.01 || active_) {
        QRadialGradient g(c0, qMin(width(), height()) * 0.62);
        QColor a = style::accent();
        a.setAlphaF(qMax(hover_ * 0.45, active_ ? 0.30 : 0.0));
        g.setColorAt(0, a);
        a.setAlpha(0);
        g.setColorAt(1, a);
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawRect(rect());
      }
      const qreal edge = tile_ * (isDown() ? 0.78 : 0.92 + 0.08 * hover_);
      paintScrewLogo(p, QRectF(c0.x() - edge / 2, c0.y() - edge / 2, edge, edge), active_ ? style::accent() : style::text(), rot_);
      return;
    }
    p.setPen(Qt::NoPen);
    if (isDown()) p.setBrush(style::pressed());
    else if (underMouse()) p.setBrush(style::hover());
    else if (active_ && kind_ == Kind::App) p.setBrush(style::activePlate());
    else p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(plate, style::kItemRadius, style::kItemRadius);
    const QPointF c = rect().center() - QPointF(0, kind_ == Kind::App ? 1.5 : 0);
    if (kind_ == Kind::Search) {
      p.setPen(QPen(style::text(), 1.8, Qt::SolidLine, Qt::RoundCap));
      p.setBrush(Qt::NoBrush);
      p.drawEllipse(QPointF(c.x() - 2, c.y() - 2), 6, 6);
      p.drawLine(QPointF(c.x() + 2.5, c.y() + 2.5), QPointF(c.x() + 8, c.y() + 8));
      return;
    }
    if (kind_ == Kind::TaskView) {
      p.setPen(QPen(style::text(), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(Qt::NoBrush);
      p.drawRoundedRect(QRectF(c.x() - 9, c.y() - 7, 13, 10), 2, 2);
      p.drawRoundedRect(QRectF(c.x() - 4, c.y() - 3, 13, 10), 2, 2);
      return;
    }
    const QRectF tile(c.x() - tile_ / 2.0, c.y() - tile_ / 2.0, tile_, tile_);
    if (!style::drawLogo(p, tile, logo_, devicePixelRatioF())) {
      p.setBrush(color_);
      p.drawRoundedRect(tile, tile_ * 0.27, tile_ * 0.27);
      p.setPen(Qt::white);
      p.setFont(style::uiFont(glyph_.size() > 1 ? 8 : 10, true));
      p.drawText(tile, Qt::AlignCenter, glyph_);
    }
    if (windows_ > 0) {
      p.setPen(Qt::NoPen);
      p.setBrush(active_ ? style::accent() : style::muted());
      const qreal w = active_ ? 16 : 6;
      p.drawRoundedRect(QRectF(rect().center().x() - w / 2, height() - 5, w, 3), 1.5, 1.5);
    }
  }
  void mouseReleaseEvent(QMouseEvent* e) override {
    if (e->button() == Qt::MiddleButton && kind_ == Kind::App && rect().contains(e->pos())) {
      if (onMiddleClick) onMiddleClick();
      e->accept();
      return;
    }
    QAbstractButton::mouseReleaseEvent(e);
  }
  void enterEvent(QEnterEvent*) override { animateHover(1.0); }
  void leaveEvent(QEvent*) override { animateHover(0.0); }

 private:
  void animateHover(double to) {
    const int ms = animMs ? animMs(140) : 0;
    hoverAnim_.stop();
    if (ms <= 0) {
      hover_ = to;
      update();
      return;
    }
    hoverAnim_.setDuration(ms);
    hoverAnim_.setStartValue(hover_);
    hoverAnim_.setEndValue(to);
    hoverAnim_.start();
  }
  QVariantAnimation hoverAnim_, spinAnim_;
  double hover_ = 0.0, rot_ = 0.0;
  int tile_ = 26;
  Kind kind_;
  QString glyph_, logo_;
  QColor color_ = style::accent();
  int windows_ = 0;
  bool active_ = false;
};

/// Tray indicator (network, volume, battery, notifications) or the clock: painted, no text widgets, no images.
class TrayButton : public QAbstractButton {
 public:
  enum class Icon { Network, Volume, Battery, Bell, Clipboard, Clock, Keyboard, Bluetooth };
  TrayButton(Icon icon, QWidget* parent) : QAbstractButton(parent), icon_(icon) {
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
    setFixedHeight(kItemH);
    setFixedWidth(icon == Icon::Clock ? 88 : icon == Icon::Keyboard ? 40 : 34);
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
      case Icon::Clipboard:
        p.drawRoundedRect(QRectF(c.x() - 6, c.y() - 7, 12, 15), 2, 2);
        p.drawRect(QRectF(c.x() - 3, c.y() - 9, 6, 4));
        p.drawLine(QPointF(c.x() - 3, c.y() - 1), QPointF(c.x() + 3, c.y() - 1));
        p.drawLine(QPointF(c.x() - 3, c.y() + 3), QPointF(c.x() + 3, c.y() + 3));
        break;
      case Icon::Keyboard:
        p.setFont(style::uiFont(9, true));
        p.drawText(rect(), Qt::AlignCenter, top_);
        break;
      case Icon::Bluetooth: {
        // The rune: a vertical stroke with two arrow heads.
        QPainterPath b;
        b.moveTo(c.x() - 5, c.y() - 5);
        b.lineTo(c.x() + 5, c.y() + 5);
        b.lineTo(c.x(), c.y() + 9);
        b.lineTo(c.x(), c.y() - 9);
        b.lineTo(c.x() + 5, c.y() - 5);
        b.lineTo(c.x() - 5, c.y() + 5);
        p.drawPath(b);
        break;
      }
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
  controls_ = new SystemControls({}, this);

  start_ = new AppButton(AppButton::Kind::Start, this);
  start_->setToolTip("Start (Meta or Ctrl+Esc)");
  connect(start_, &QAbstractButton::clicked, this, &Taskbar::startClicked);
  connect(start_, &QAbstractButton::clicked, start_, &AppButton::spin);

  net_ = new TrayButton(TrayButton::Icon::Network, this);
  snd_ = new TrayButton(TrayButton::Icon::Volume, this);
  bat_ = new TrayButton(TrayButton::Icon::Battery, this);
  notify_ = new TrayButton(TrayButton::Icon::Bell, this);
  clip_ = new TrayButton(TrayButton::Icon::Clipboard, this);
  clip_->setToolTip("Clipboard history (Meta+V)");
  connect(clip_, &QAbstractButton::clicked, this, [this] { toggleFlyout("clipboard", clip_); });
  search_ = new AppButton(AppButton::Kind::SearchBox, this);
  search_->setToolTip("Search (Meta+S)");
  search_->placeholder = "Search for apps, settings and documents";
  connect(search_, &QAbstractButton::clicked, this, &Taskbar::searchClicked);
  taskview_ = new AppButton(AppButton::Kind::TaskView, this);
  taskview_->setToolTip("Task View (Meta+Tab)");
  connect(taskview_, &QAbstractButton::clicked, this, &Taskbar::taskViewClicked);
  desk_ = new AppButton(AppButton::Kind::Desktop, this);
  desk_->setToolTip("Show desktop (Meta+D)");
  connect(desk_, &QAbstractButton::clicked, this, &Taskbar::showDesktopClicked);
  kbd_ = new TrayButton(TrayButton::Icon::Keyboard, this);
  connect(kbd_, &QAbstractButton::clicked, this, [this] { emit ctx_.openRequested("org.screwos.settings", "time.language"); });
  bt_ = new TrayButton(TrayButton::Icon::Bluetooth, this);
  bt_->setToolTip("Bluetooth");
  connect(bt_, &QAbstractButton::clicked, this, [this] { emit ctx_.openRequested("org.screwos.settings", "devices.bluetooth"); });
  for (AppButton* b : {start_, search_, taskview_, desk_}) b->animMs = [this](double ms) { return ctx_.themes().animationMs(ms); };
  clipboard_ = new ClipboardHistory(this);
  clipboard_->setEnabled(ctx_.themes().config().getString("clipboard.enabled") != "0");
  if (const int n = static_cast<int>(ctx_.themes().config().getInt("clipboard.max", 25)); n > 0) clipboard_->setMaxEntries(n);
  if (QGuiApplication::clipboard() != nullptr) clipboard_->attach(QGuiApplication::clipboard());
  clock_ = new TrayButton(TrayButton::Icon::Clock, this);
  notify_->setToolTip("Notifications");
  connect(net_, &QAbstractButton::clicked, this, [this] { toggleFlyout("quick", net_); });
  connect(snd_, &QAbstractButton::clicked, this, [this] { toggleFlyout("quick", snd_); });
  connect(clock_, &QAbstractButton::clicked, this, [this] { toggleFlyout("calendar", clock_); });
  connect(notify_, &QAbstractButton::clicked, this, &Taskbar::notificationsClicked);
  connect(bat_, &QAbstractButton::clicked, this, [this] { toggleFlyout("quick", bat_); });
  connect(volume_, &VolumeControl::changed, this, [this] { updateTray(); });

  connect(&ctx_.themes(), &ThemeManager::settingChanged, this, [this](const QString& key) {
    if (key == "clipboard.enabled") clipboard_->setEnabled(ctx_.themes().config().getString("clipboard.enabled") != "0");
    else if (key == "clipboard.max") clipboard_->setMaxEntries(static_cast<int>(ctx_.themes().config().getInt("clipboard.max", 25)));
    else if (key == "taskbar.locked") setLocked(ctx_.themes().config().getString("taskbar.locked") == "1");
    if (key == "clock.format" || key.startsWith("taskbar.")) {
      applyMetrics();
      updateTray();
    }
  });
  connect(&ctx_, &ShellContext::clipboardClearRequested, clipboard_, &ClipboardHistory::clear);
  timer_ = new QTimer(this);
  connect(timer_, &QTimer::timeout, this, [this] { updateTray(); });
  timer_->start(5000);  // clock and sysfs reads are cheap; 5 s keeps the minute display accurate enough
  volume_->refresh();
  applyMetrics();
  updateTray();
}

Taskbar::~Taskbar() = default;

QAbstractButton* Taskbar::startButton() const noexcept { return start_; }

void Taskbar::paintEvent(QPaintEvent*) {
  QPainter p(this);
  const bool solid = ctx_.themes().effective().reducedGraphics;
  const int alpha = 90 + cfgInt("taskbar.transparency", 93, 0, 100) * 165 / 100;  // 0% = see-through-ish, 100% = opaque
  p.fillRect(rect(), style::bar(solid, alpha));
  p.setPen(style::panelBorder());
  const int edge = atTop() ? height() - 1 : 0;  // the line faces the desktop
  p.drawLine(0, edge, width(), edge);
}

int Taskbar::cfgInt(const char* key, int def, int lo, int hi) const {
  return static_cast<int>(std::clamp<std::int64_t>(ctx_.themes().config().getInt(key, def), lo, hi));
}
bool Taskbar::autoHide() const { return ctx_.themes().config().getString("taskbar.autohide") == "1"; }
QAbstractButton* Taskbar::taskViewButton() const noexcept { return taskview_; }
QAbstractButton* Taskbar::showDesktopButton() const noexcept { return desk_; }
QAbstractButton* Taskbar::searchButton() const noexcept { return search_; }
QAbstractButton* Taskbar::keyboardButton() const noexcept { return kbd_; }
QAbstractButton* Taskbar::bluetoothButton() const noexcept { return bt_; }
bool Taskbar::searchIsBox() const { return search_->kind() == AppButton::Kind::SearchBox; }
QString Taskbar::keyboardText() const { return kbd_->isHidden() ? QString() : kbd_->topText(); }

void Taskbar::applyMetrics() {
  const auto& cfg = ctx_.themes().config();
  thickness_ = cfgInt("taskbar.height", 46, 36, 64);
  position_ = cfg.getString("taskbar.position") == "top" ? Position::Top : Position::Bottom;
  itemH_ = thickness_ - 6;
  tile_ = std::min(cfgInt("taskbar.icon_size", 26, 16, 32), itemH_ - 8);
  itemW_ = tile_ + 18;
  const bool box = cfg.getString("taskbar.search") != "button";
  search_->setKind(box ? AppButton::Kind::SearchBox : AppButton::Kind::Search);
  search_->setMetrics(box ? 320 : itemW_, itemH_, tile_);
  start_->setMetrics(itemW_ + 6, itemH_, tile_ + 4);
  taskview_->setMetrics(itemW_, itemH_, tile_);
  desk_->setMetrics(12, thickness_, tile_);
  for (AppItem& it : apps_) it.button->setMetrics(itemW_, itemH_, tile_);
  for (TrayButton* t : {net_, snd_, bat_, notify_, clip_, clock_, kbd_, bt_}) t->setFixedHeight(itemH_);
  layoutItems();
  update();
}

void Taskbar::resizeEvent(QResizeEvent*) { layoutItems(); }

void Taskbar::contextMenuEvent(QContextMenuEvent* e) {
  emit barContextMenu(e->globalPos());
  e->accept();
}

void Taskbar::reload() {
  closeFlyout();
  volume_->refresh();
  refresh();
  updateTray();
  update();
}

void Taskbar::setLocked(bool locked) { locked_ = locked; }
QRect Taskbar::notifyAnchor() const { return notify_->geometry(); }

void Taskbar::layoutItems() {
  const int y = (height() - itemH_) / 2;
  const int bw = width();
  // Right side first: it decides how much room the application buttons have. Order, right to left: show-desktop strip,
  // notifications, clock, then the tray indicators.
  int r = bw;
  if (!desk_->isHidden()) {
    r -= desk_->width();
    desk_->move(r, 0);
  }
  r -= kMargin / 2;
  for (TrayButton* t : {notify_, clock_, bat_, snd_, bt_, net_, kbd_, clip_}) {
    if (t->isHidden()) continue;
    r -= t->width();
    t->move(r, (height() - t->height()) / 2);
    r -= 2;
  }
  // Left side: Start, search (a box when there is room, otherwise a button), Task View, then the applications.
  int x = kMargin;
  start_->move(x, y);
  x += start_->width() + kGap;
  const bool wantBox = ctx_.themes().config().getString("taskbar.search") != "button";
  const bool room = bw >= 1000;
  search_->setKind(wantBox && room ? AppButton::Kind::SearchBox : AppButton::Kind::Search);
  search_->setMetrics(wantBox && room ? 320 : itemW_, itemH_, tile_);
  if (!search_->isHidden()) {
    search_->move(x, y);
    x += search_->width() + kGap;
  }
  if (!taskview_->isHidden()) {
    taskview_->move(x, y);
    x += taskview_->width() + kGap;
  }
  x += 4;
  const int appsW = static_cast<int>(apps_.size()) * (itemW_ + kGap);
  if (ctx_.themes().config().getString("taskbar.align") == "center") {
    const int free = r - x;
    x += std::max(0, (free - appsW) / 2);
  }
  for (AppItem& it : apps_) {
    it.button->move(x, y);
    x += itemW_ + kGap;
  }
}

bool Taskbar::showItem(const char* name) const {
  return ctx_.themes().config().getString(std::string("taskbar.show.") + name) != "0";  // shown unless the user hid it
}

void Taskbar::updateTray() {
  const QDateTime now = QDateTime::currentDateTime();
  const bool twelve = ctx_.themes().config().getString("clock.format") == "12";
  clockText_ = now.toString(twelve ? "h:mm AP" : "HH:mm");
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
  // User choices: hide individual indicators and buttons (does not stop the underlying feature).
  if (!showItem("network")) net_->hide();
  if (!showItem("volume")) snd_->hide();
  if (!showItem("battery")) bat_->hide();
  notify_->setVisible(showItem("notifications"));
  clip_->setVisible(showItem("clipboard"));
  search_->setVisible(showItem("search"));
  taskview_->setVisible(showItem("taskview"));
  desk_->setVisible(showItem("desktop"));
  // Keyboard layout (from the system configuration; the shell has no live layout switcher) and Bluetooth (only if an adapter exists).
  QString layout = qEnvironmentVariable("XKB_DEFAULT_LAYOUT");
  if (QFile f("/etc/default/keyboard"); layout.isEmpty() && f.open(QIODevice::ReadOnly)) {
    for (const QByteArray& line : f.readAll().split('\n'))
      if (line.startsWith("XKBLAYOUT=")) layout = QString::fromUtf8(line.mid(10)).remove('"').trimmed();
  }
  layout = layout.section(',', 0, 0).trimmed();
  kbd_->setTexts(layout.left(3).toUpper(), {});
  kbd_->setToolTip(layout.isEmpty() ? QString() : "Keyboard layout: " + layout + " (system setting). Click to change language settings.");
  kbd_->setVisible(!layout.isEmpty());
  bt_->setVisible(!QDir("/sys/class/bluetooth").entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty());
  if (!showItem("tray")) {
    for (TrayButton* t : {net_, snd_, bat_, bt_, kbd_, clip_}) t->hide();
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
      b->onMiddleClick = [this, appId] { emit closeRequested(appId); };
      b->setMetrics(itemW_, itemH_, tile_);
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
    it.button->setApp(d != nullptr ? d->glyph : QString(), name, it.appId);
    it.button->setState(static_cast<int>(it.windows.size()), active);
    it.button->setToolTip(it.windows.size() > 1 ? QString("%1 (%2 windows)").arg(name).arg(it.windows.size())
                          : it.windows.empty()  ? name
                                                : QString("%1 - %2").arg(name, title));
  }
  layoutItems();
}

bool Taskbar::activateAppAt(int index) {
  if (index < 0 || index >= static_cast<int>(apps_.size())) return false;
  appClicked(apps_[static_cast<std::size_t>(index)].appId);
  return true;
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
  if (which == "clipboard") {
    openFlyoutImpl("clipboard", clip_->isHidden() ? clock_ : clip_);
    return;
  }
  const bool quick = which == "network" || which == "volume" || which == "quick";
  TrayButton* a = which == "network" ? net_ : which == "volume" ? snd_ : quick ? net_ : clock_;
  openFlyoutImpl(quick ? "quick" : which, a->isHidden() ? clock_ : a);  // a hidden indicator has no position: anchor to the clock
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
  if (which == "quick") {
    buildQuickPanel(f, col);
  } else if (which == "clipboard") {
    buildClipboardPanel(f, col);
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
    auto* tools = new QHBoxLayout();
    auto* today = new QPushButton("Today", f);
    today->setObjectName("calendarToday");
    auto* fmt = new QPushButton(f);
    fmt->setObjectName("clockFormat");
    auto updateFmt = [this, fmt] {
      fmt->setText(ctx_.themes().config().getString("clock.format") == "12" ? "12-hour clock" : "24-hour clock");
    };
    updateFmt();
    connect(today, &QPushButton::clicked, cal, [cal] {
      cal->setSelectedDate(QDate::currentDate());
      cal->showToday();
    });
    connect(fmt, &QPushButton::clicked, f, [this, updateFmt] {
      const bool toTwelve = ctx_.themes().config().getString("clock.format") != "12";
      ctx_.themes().setSetting("clock.format", toTwelve ? "12" : "24");
      updateFmt();
      updateTray();
    });
    tools->addWidget(today);
    tools->addWidget(fmt);
    tools->addStretch(1);
    // Hand over to an installed calendar application, if there is one.
    QString calApp;
    for (const char* name : {"gnome-calendar", "korganizer", "kalendar", "merkuro-calendar", "evolution"}) {
      calApp = QStandardPaths::findExecutable(name);
      if (!calApp.isEmpty()) break;
    }
    if (!calApp.isEmpty()) {
      auto* open = new QPushButton("Open calendar app", f);
      open->setObjectName("openCalendarApp");
      connect(open, &QPushButton::clicked, f, [calApp] { QProcess::startDetached(calApp, {}); });
      tools->addWidget(open);
    }
    col->addLayout(tools);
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
  f->openNear(QRect(anchor->mapTo(shell, QPoint(0, 0)), anchor->size()), 1, atTop());
}


void Taskbar::buildClipboardPanel(Flyout* f, QVBoxLayout* col) {
  f->setFixedWidth(360);
  col->setSpacing(8);
  auto* head = new QHBoxLayout();
  auto* title = new QLabel("Clipboard", f);
  title->setFont(style::uiFont(11, true));
  auto* enable = new QPushButton(f);
  enable->setObjectName("clipEnable");
  enable->setCheckable(true);
  auto* clear = new QPushButton("Clear all", f);
  clear->setObjectName("clipClear");
  head->addWidget(title);
  head->addStretch(1);
  head->addWidget(enable);
  head->addWidget(clear);
  col->addLayout(head);
  auto* find = new QLineEdit(f);
  find->setObjectName("clipSearch");
  find->setPlaceholderText("Search clipboard history");
  find->setClearButtonEnabled(true);
  col->addWidget(find);
  auto* area = new QScrollArea(f);
  area->setWidgetResizable(true);
  area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  area->setFixedHeight(280);
  area->viewport()->setAutoFillBackground(false);
  auto* host = new QWidget();
  auto* list = new QVBoxLayout(host);
  list->setContentsMargins(0, 0, 4, 0);
  list->setSpacing(2);
  area->setWidget(host);
  col->addWidget(area);
  auto* note = new QLabel("Text only. Kept in memory on this computer and forgotten when the desktop restarts. Password-manager copies and password-like text are not recorded.", f);
  note->setObjectName("muted");
  note->setWordWrap(true);
  col->addWidget(note);

  ClipboardHistory* h = clipboard_;
  auto rebuild = [h, host, list, find, enable, this] {
    {
      QSignalBlocker b(enable);
      enable->setChecked(h->enabled());
      enable->setText(h->enabled() ? "Recording: on" : "Recording: off");
    }
    while (QLayoutItem* it = list->takeAt(0)) {
      if (QWidget* w = it->widget()) {
        w->hide();
        w->deleteLater();
      }
      delete it;
    }
    const QList<int> hits = h->search(find->text());
    if (hits.isEmpty()) {
      auto* l = new QLabel(h->entries().isEmpty() ? (h->enabled() ? "Nothing copied yet." : "Clipboard history is off.") : "No matches.", host);
      l->setObjectName("muted");
      l->setContentsMargins(4, 8, 0, 0);
      list->addWidget(l);
    }
    for (const int idx : hits) {
      auto* row = new QWidget(host);
      auto* rl = new QHBoxLayout(row);
      rl->setContentsMargins(0, 0, 0, 0);
      rl->setSpacing(2);
      auto* b = new QPushButton(ClipboardHistory::preview(h->entries()[idx].text, 46), row);
      b->setObjectName(QString("clip:%1").arg(idx));
      b->setToolTip("Copy again\n\n" + h->entries()[idx].text.left(300));
      auto* x = new QPushButton("x", row);
      x->setObjectName("clipRemove");
      x->setFixedWidth(28);
      x->setStyleSheet("text-align:center;padding:6px 0;");
      QObject::connect(b, &QPushButton::clicked, b, [h, idx, this] {
        h->copyAgain(idx);
        closeFlyout();
      });
      QObject::connect(x, &QPushButton::clicked, x, [h, idx] { h->remove(idx); });
      rl->addWidget(b, 1);
      rl->addWidget(x);
      list->addWidget(row);
    }
    list->addStretch(1);
  };
  rebuild();
  connect(h, &ClipboardHistory::changed, f, rebuild);
  connect(find, &QLineEdit::textChanged, f, [rebuild](const QString&) { rebuild(); });
  connect(clear, &QPushButton::clicked, f, [h] { h->clear(); });
  connect(enable, &QPushButton::clicked, f, [this, h] {
    h->setEnabled(!h->enabled());
    ctx_.themes().setSetting("clipboard.enabled", h->enabled() ? "1" : "0");
  });
  find->setFocus();
}

void Taskbar::buildQuickPanel(Flyout* f, QVBoxLayout* col) {
  f->setFixedWidth(360);
  col->setSpacing(10);
  auto* stack = new QStackedWidget(f);
  col->addWidget(stack);
  auto* main = new QWidget(stack);
  auto* mv = new QVBoxLayout(main);
  mv->setContentsMargins(0, 0, 0, 0);
  mv->setSpacing(10);
  auto* title = new QLabel("Quick settings", main);
  title->setFont(style::uiFont(11, true));
  mv->addWidget(title);

  // ---- tiles ----
  struct Tile {
    QPushButton* b;
    std::function<void()> update;
  };
  auto* grid = new QGridLayout();
  grid->setSpacing(8);
  mv->addLayout(grid);
  auto addTile = [&](const QString& name, const QString& label, int idx) {
    auto* b = new QPushButton(main);
    b->setObjectName("tile");
    b->setProperty("tileName", name);
    b->setCheckable(true);
    b->setMinimumHeight(52);
    b->setToolTip(label);
    grid->addWidget(b, idx / 2, idx % 2);
    return b;
  };
  auto setTile = [](QPushButton* b, const QString& title2, const QString& sub, bool on, bool enabled) {
    b->setText(title2 + "\n" + sub);
    QSignalBlocker block(b);
    b->setChecked(on && enabled);
    b->setEnabled(enabled);
  };
  auto* wifi = addTile("wifi", "Wi-Fi", 0);
  auto* air = addTile("airplane", "Airplane mode", 1);
  auto* saver = addTile("batterysaver", "Battery saver", 2);
  auto* dark = addTile("darkmode", "Dark mode", 3);
  auto* dnd = addTile("dnd", "Do not disturb", 4);
  wifi->setObjectName("tile");
  auto* sc = controls_;
  auto updateTiles = [this, sc, wifi, air, saver, dark, dnd, setTile] {
    const QString noNm = "Not installed";
    if (!sc->networkAvailable()) {
      setTile(wifi, "Wi-Fi", noNm, false, false);
      setTile(air, "Airplane mode", noNm, false, false);
    } else if (!sc->networkKnown()) {
      setTile(wifi, "Wi-Fi", "Reading...", false, false);
      setTile(air, "Airplane mode", "Reading...", false, false);
    } else {
      setTile(wifi, "Wi-Fi", sc->wifiEnabled() ? (sc->activeSsid().isEmpty() ? "On, not connected" : sc->activeSsid()) : "Off", sc->wifiEnabled(), true);
      setTile(air, "Airplane mode", sc->airplane() ? "On" : "Off", sc->airplane(), true);
    }
    if (!sc->powerProfilesAvailable()) setTile(saver, "Battery saver", "Not installed", false, false);
    else if (!sc->powerProfileKnown()) setTile(saver, "Battery saver", "Reading...", false, false);
    else setTile(saver, "Battery saver", sc->batterySaver() ? "On" : "Off", sc->batterySaver(), true);
    const bool isDark = ctx_.themes().theme().mode == desktop::ThemeMode::Dark;
    setTile(dark, "Dark mode", isDark ? "On" : "Off", isDark, true);
    const bool isDnd = ctx_.themes().config().getString("notify.dnd") == "1";
    setTile(dnd, "Do not disturb", isDnd ? "On" : "Off", isDnd, true);
  };
  updateTiles();
  connect(sc, &SystemControls::changed, f, updateTiles);
  connect(wifi, &QPushButton::clicked, f, [sc, wifi] { sc->setWifiEnabled(wifi->isChecked()); });
  connect(air, &QPushButton::clicked, f, [sc, air] { sc->setAirplane(air->isChecked()); });
  connect(saver, &QPushButton::clicked, f, [sc, saver] { sc->setBatterySaver(saver->isChecked()); });
  connect(dark, &QPushButton::clicked, f, [this, updateTiles] {
    const bool toDark = ctx_.themes().theme().mode != desktop::ThemeMode::Dark;
    desktop::Theme t;
    if (desktop::themePreset(toDark ? "classic-dark" : "classic", t)) {
      const desktop::Theme cur = ctx_.themes().theme();
      t.wallpaper = cur.wallpaper;  // switching light/dark must not change the user's wallpaper or low-end mode
      t.reducedGraphics = cur.reducedGraphics;
      ctx_.themes().setTheme(t);
    }
    updateTiles();
  });
  connect(dnd, &QPushButton::clicked, f, [this, updateTiles] {
    const bool on = ctx_.themes().config().getString("notify.dnd") != "1";
    ctx_.themes().setSetting("notify.dnd", on ? "1" : "0");
    updateTiles();
  });

  // ---- Wi-Fi networks entry ----
  auto* wifiList = new QPushButton("Wi-Fi networks  >", main);
  wifiList->setObjectName("wifiNetworks");
  wifiList->setEnabled(sc->networkAvailable());
  mv->addWidget(wifiList);

  // ---- sliders ----
  auto sliderRow = [&](const QString& label, const char* sliderName) {
    auto* row = new QHBoxLayout();
    auto* l = new QLabel(label, main);
    l->setFixedWidth(70);
    auto* s = new QSlider(Qt::Horizontal, main);
    s->setObjectName(sliderName);
    s->setRange(0, 100);
    auto* pct = new QLabel("--", main);
    pct->setFixedWidth(40);
    pct->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    row->addWidget(l);
    row->addWidget(s, 1);
    row->addWidget(pct);
    mv->addLayout(row);
    return std::pair<QSlider*, QLabel*>(s, pct);
  };
  auto [vs, vp] = sliderRow("Volume", "volumeSlider");
  vp->setObjectName("volumePercent");
  auto* vnote = new QLabel(main);
  vnote->setObjectName("muted");
  vnote->setWordWrap(true);
  auto* mute = new QPushButton("Mute", main);
  mute->setObjectName("muteButton");
  mv->addWidget(vnote);
  mv->addWidget(mute);
  auto updateVolume = [this, vs, vp, vnote, mute] {
    const bool have = volume_->available();
    vs->setEnabled(have && volume_->known());
    mute->setEnabled(have && volume_->known());
    mute->setText(volume_->state().muted ? "Unmute" : "Mute");
    if (volume_->known()) {
      QSignalBlocker b(vs);
      if (!vs->isSliderDown()) vs->setValue(volume_->state().percent);
      vp->setText(QString("%1%").arg(vs->value()));
      vnote->hide();
    } else {
      vnote->setText(!have ? "No volume tool found (needs wpctl or amixer)." : "Volume not readable yet.");
      vnote->show();
    }
  };
  updateVolume();
  connect(volume_, &VolumeControl::changed, f, updateVolume);
  connect(vs, &QSlider::valueChanged, f, [this, vp](int v) {
    vp->setText(QString("%1%").arg(v));
    volume_->setPercent(v);
    if (ctx_.sounds()) ctx_.sounds()->play(SoundPlayer::Event::VolumeChange);
  });
  connect(mute, &QPushButton::clicked, f, [this] {
    const bool wasMuted = volume_->state().muted;
    volume_->toggleMute();
    if (wasMuted && ctx_.sounds()) ctx_.sounds()->play(SoundPlayer::Event::Unmute);
  });

  auto [bs, bp] = sliderRow("Brightness", "brightnessSlider");
  bp->setObjectName("brightnessPercent");
  auto* bnote = new QLabel(main);
  bnote->setObjectName("muted");
  bnote->setWordWrap(true);
  mv->addWidget(bnote);
  if (!brightness_.available()) {
    bs->setEnabled(false);
    bnote->setText("No screen backlight found (external monitor or virtual machine).");
  } else {
    bs->setValue(brightness_.percent());
    bp->setText(QString("%1%").arg(brightness_.percent()));
    if (!brightness_.writable()) {
      bs->setEnabled(false);
      bnote->setText("Brightness is read-only: this account may not write the backlight (needs a udev rule).");
    } else {
      bnote->hide();
      connect(bs, &QSlider::valueChanged, f, [this, bp, bnote](int v) {
        bp->setText(QString("%1%").arg(qMax(5, v)));
        const QString err = brightness_.setPercent(v);
        bnote->setVisible(!err.isEmpty());
        bnote->setText(err);
      });
    }
  }
  bnote->setVisible(!bnote->text().isEmpty());

  if (const auto b = desktop::readBattery()) {
    auto* bl = new QLabel(QString("Battery %1%, %2").arg(b->percent).arg(QString::fromStdString(b->state).toLower()), main);
    bl->setObjectName("batteryInfo");
    mv->addWidget(bl);
  }
  auto* status = new QLabel(main);
  status->setObjectName("qsStatus");
  status->setWordWrap(true);
  status->hide();
  mv->addWidget(status);
  connect(sc, &SystemControls::failed, f, [status](const QString& m) {
    status->setText(m);
    status->show();
  });

  // ---- Wi-Fi list page ----
  auto* page = new QWidget(stack);
  auto* pv = new QVBoxLayout(page);
  pv->setContentsMargins(0, 0, 0, 0);
  pv->setSpacing(8);
  auto* head = new QHBoxLayout();
  auto* back = new QPushButton("<  Back", page);
  back->setObjectName("wifiBack");
  auto* scanBtn = new QPushButton("Scan", page);
  scanBtn->setObjectName("wifiScan");
  head->addWidget(back);
  head->addStretch(1);
  head->addWidget(scanBtn);
  pv->addLayout(head);
  auto* area = new QScrollArea(page);
  area->setWidgetResizable(true);
  area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  area->setFixedHeight(220);
  auto* listHost = new QWidget();
  auto* listCol = new QVBoxLayout(listHost);
  listCol->setContentsMargins(0, 0, 4, 0);
  listCol->setSpacing(2);
  area->setWidget(listHost);
  pv->addWidget(area);
  auto* pw = new QLineEdit(page);
  pw->setObjectName("wifiPassword");
  pw->setEchoMode(QLineEdit::Password);
  pw->setPlaceholderText("Network password");
  pw->hide();
  auto* actionRow = new QHBoxLayout();
  auto* connectBtn = new QPushButton("Connect", page);
  connectBtn->setObjectName("wifiConnect");
  auto* disconnectBtn = new QPushButton("Disconnect", page);
  disconnectBtn->setObjectName("wifiDisconnect");
  connectBtn->hide();
  disconnectBtn->hide();
  actionRow->addWidget(connectBtn);
  actionRow->addWidget(disconnectBtn);
  pv->addWidget(pw);
  pv->addLayout(actionRow);
  auto* wstatus = new QLabel(page);
  wstatus->setObjectName("wifiStatus");
  wstatus->setWordWrap(true);
  pv->addWidget(wstatus);
  stack->addWidget(main);
  stack->addWidget(page);

  auto selected = std::make_shared<QString>();
  auto resize = [f, stack, col](QWidget* w) {
    stack->setCurrentWidget(w);
    const int h = w->sizeHint().height() + col->contentsMargins().top() + col->contentsMargins().bottom();
    const QRect g = f->geometry();
    f->setGeometry(g.x(), g.bottom() + 1 - h, g.width(), h);
    f->update();
  };
  auto rebuildList = [sc, listHost, listCol, pw, connectBtn, disconnectBtn, wstatus, selected] {
    while (QLayoutItem* it = listCol->takeAt(0)) {
      if (QWidget* w = it->widget()) {
        w->hide();
        w->deleteLater();
      }
      delete it;
    }
    if (!sc->wifiEnabled()) {
      auto* l = new QLabel("Wi-Fi is off. Turn it on from Quick settings.", listHost);
      l->setObjectName("muted");
      listCol->addWidget(l);
    } else if (sc->networks().isEmpty()) {
      auto* l = new QLabel("No networks found. Press Scan.", listHost);
      l->setObjectName("muted");
      listCol->addWidget(l);
    }
    for (const auto& n : sc->networks()) {
      auto* b = new QPushButton(QString("%1%2   %3%4").arg(n.active ? "* " : "", n.ssid).arg(n.signal).arg(n.security.isEmpty() ? "%" : "%  (secured)"), listHost);
      b->setObjectName("net:" + n.ssid);
      const QString ssid = n.ssid;
      const bool secured = !n.security.isEmpty(), active = n.active;
      QObject::connect(b, &QPushButton::clicked, b, [=] {
        *selected = ssid;
        wstatus->setText(active ? QString("Connected to %1.").arg(ssid) : QString("Selected %1.").arg(ssid));
        pw->setVisible(secured && !active);
        pw->clear();
        connectBtn->setVisible(!active);
        disconnectBtn->setVisible(active);
      });
      listCol->addWidget(b);
    }
    listCol->addStretch(1);
  };
  connect(sc, &SystemControls::networksChanged, f, rebuildList);
  connect(wifiList, &QPushButton::clicked, f, [=] {
    sc->scan();
    rebuildList();
    resize(page);
  });
  connect(back, &QPushButton::clicked, f, [=] { resize(main); });
  connect(scanBtn, &QPushButton::clicked, f, [sc, wstatus] {
    wstatus->setText("Scanning...");
    sc->scan();
  });
  connect(connectBtn, &QPushButton::clicked, f, [=] {
    if (selected->isEmpty()) return;
    wstatus->setText("Connecting to " + *selected + "...");
    sc->connectTo(*selected, pw->text());
  });
  connect(disconnectBtn, &QPushButton::clicked, f, [sc] { sc->disconnectWifi(); });
  connect(pw, &QLineEdit::returnPressed, connectBtn, &QPushButton::click);
  connect(sc, &SystemControls::connectFinished, f, [wstatus, pw](const QString& ssid, bool ok, const QString& msg) {
    wstatus->setText(ok ? "Connected to " + ssid + "." : "Could not connect to " + ssid + ": " + msg);
    if (ok) pw->clear();
  });
  connect(sc, &SystemControls::failed, f, [wstatus](const QString& m) { wstatus->setText(m); });

  sc->refresh();
  volume_->refresh();
}

}  // namespace screw::shell
