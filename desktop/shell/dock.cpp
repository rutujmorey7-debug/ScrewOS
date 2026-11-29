#include "dock.h"

#include <QEnterEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QVariantAnimation>
#include <cmath>

#include "screw/motion/dock_math.h"
#include "shell_context.h"

namespace screw::shell {

namespace {
constexpr double kPad = 10.0;
constexpr double kIndicator = 8.0;
}  // namespace

Dock::Dock(ShellContext& context, QWidget* parent) : QWidget(parent), ctx_(context) {
  setMouseTracking(true);
  setAttribute(Qt::WA_TranslucentBackground);
  connect(&ctx_.themes(), &ThemeManager::themeChanged, this, [this] {
    resize(preferredSize());
    update();
  });
}

bool Dock::vertical() const { return ctx_.themes().theme().dockPosition != desktop::DockPosition::Bottom; }

QSize Dock::preferredSize() const {
  const desktop::Theme t = ctx_.themes().effective();
  const motion::DockMagnification m{static_cast<double>(t.dockSize), ctx_.themes().motion().dockMagnificationActive() ? t.dockMagnification : 1.0,
                                    120.0, static_cast<double>(t.dockSpacing)};
  const int n = std::max<int>(1, static_cast<int>(entries_.size()));
  const double rest = motion::dockWidth(motion::layoutDock(n, m, false, 0), m);
  const double reserve = m.baseSize * (m.maxScale - 1.0) * 3.0;
  const double length = rest + reserve + 2 * kPad;
  const double thickness = m.baseSize * m.maxScale + 2 * kPad + kIndicator;
  return vertical() ? QSize(static_cast<int>(thickness), static_cast<int>(length)) : QSize(static_cast<int>(length), static_cast<int>(thickness));
}

void Dock::setEntries(std::vector<DockEntry> entries) {
  entries_ = std::move(entries);
  hover_ = -1;
  resize(preferredSize());
  update();
}

QPointF Dock::toWidget(double along, double across) const {
  // `across` is measured from the screen edge the dock sits on (0 = at the edge).
  switch (ctx_.themes().theme().dockPosition) {
    case desktop::DockPosition::Bottom: return {along, height() - across};
    case desktop::DockPosition::Left: return {across, along};
    case desktop::DockPosition::Right: return {width() - across, along};
  }
  return {along, height() - across};
}

double Dock::axisPos(const QPointF& p) const { return vertical() ? p.y() : p.x(); }

void Dock::layoutFor(double pointerAlong, bool hasPointer, std::vector<double>& centers, std::vector<double>& sizes, double& start, double& length) const {
  const desktop::Theme t = ctx_.themes().effective();
  const double maxScale = ctx_.themes().motion().dockMagnificationActive() ? 1.0 + (t.dockMagnification - 1.0) * magnify_ : 1.0;
  const motion::DockMagnification m{static_cast<double>(t.dockSize), maxScale, 120.0, static_cast<double>(t.dockSpacing)};
  const int n = static_cast<int>(entries_.size());
  // Lay out relative to the dock's content edge, then centre the result in the widget.
  const double widgetLen = vertical() ? height() : width();
  const auto restItems = motion::layoutDock(n, m, false, 0);
  const double restStart = (widgetLen - motion::dockWidth(restItems, m)) / 2.0;
  const auto items = motion::layoutDock(n, m, hasPointer, pointerAlong - restStart);
  length = motion::dockWidth(items, m);
  start = (widgetLen - length) / 2.0;
  centers.clear();
  sizes.clear();
  for (const auto& it : items) {
    centers.push_back(start + it.center());
    sizes.push_back(it.size);
  }
}

QPoint Dock::tileCenter(const QString& appId) const {
  for (std::size_t i = 0; i < entries_.size(); ++i) {
    if (entries_[i].appId != appId) continue;
    std::vector<double> c, s;
    double start = 0, length = 0;
    layoutFor(0, false, c, s, start, length);
    const double across = kPad + ctx_.themes().effective().dockSize / 2.0;
    return mapToParent(toWidget(c[i], across).toPoint());
  }
  return mapToParent(rect().center());
}

int Dock::indexAt(const QPointF& p) const {
  std::vector<double> c, s;
  double start = 0, length = 0;
  layoutFor(axisPos(p), hasPointer_, c, s, start, length);
  for (std::size_t i = 0; i < c.size(); ++i) {
    if (std::abs(axisPos(p) - c[i]) <= s[i] / 2.0) return static_cast<int>(i);
  }
  return -1;
}

void Dock::setMagnify(double target) {
  if (magnifyAnim_ != nullptr) {
    magnifyAnim_->stop();
    magnifyAnim_->deleteLater();
    magnifyAnim_ = nullptr;
  }
  const int ms = ctx_.themes().animationMs(120);
  if (ms <= 0) {
    magnify_ = target;
    update();
    return;
  }
  magnifyAnim_ = new QVariantAnimation(this);
  magnifyAnim_->setDuration(ms);
  magnifyAnim_->setStartValue(magnify_);
  magnifyAnim_->setEndValue(target);
  connect(magnifyAnim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
    magnify_ = v.toDouble();
    update();
  });
  connect(magnifyAnim_, &QVariantAnimation::finished, this, [this] { magnifyAnim_ = nullptr; });
  magnifyAnim_->start(QAbstractAnimation::DeleteWhenStopped);
}

void Dock::enterEvent(QEnterEvent*) {
  hasPointer_ = true;
  setMagnify(1.0);
}

void Dock::leaveEvent(QEvent*) {
  hasPointer_ = false;
  hover_ = -1;
  setMagnify(0.0);
}

void Dock::bounce(const QString& appId) {
  if (!ctx_.themes().motion().dockBounceActive()) return;
  bounceId_ = appId;
  auto* a = new QVariantAnimation(this);
  a->setDuration(ctx_.themes().animationMs(700));
  a->setStartValue(0.0);
  a->setEndValue(1.0);
  connect(a, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
    bounceT_ = v.toDouble();
    update();
  });
  connect(a, &QVariantAnimation::finished, this, [this] {
    bounceId_.clear();
    update();
  });
  a->start(QAbstractAnimation::DeleteWhenStopped);
}

void Dock::paintEvent(QPaintEvent*) {
  if (entries_.empty()) return;
  const desktop::Theme t = ctx_.themes().effective();
  const core::Palette pal = desktop::resolvePalette(t);
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  std::vector<double> centers, sizes;
  double start = 0, length = 0;
  layoutFor(pointer_, hasPointer_, centers, sizes, start, length);
  const double thickness = t.dockSize + 2 * kPad;
  // Pill behind the tiles.
  QColor pill(QString::fromStdString(pal.surface));
  pill.setAlphaF(t.dockOpacity);
  QColor border(QString::fromStdString(pal.text));
  border.setAlphaF(0.12);
  const QPointF a = toWidget(start - kPad, 0), b = toWidget(start + length + kPad, thickness);
  const QRectF pillRect = QRectF(a, b).normalized();
  p.setPen(QPen(border, 1));
  p.setBrush(pill);
  p.drawRoundedRect(pillRect, t.windowRadius + 4, t.windowRadius + 4);

  for (std::size_t i = 0; i < entries_.size(); ++i) {
    const auto& e = entries_[i];
    double along = centers[i];
    double size = sizes[i];
    if (reordering_ && static_cast<int>(i) == pressIndex_) along = dragAlong_;
    double lift = 0;
    if (e.appId == bounceId_) lift = std::abs(std::sin(bounceT_ * 3.14159265 * 2.0)) * t.dockSize * 0.45 * (1.0 - bounceT_);
    // The tile grows away from the screen edge: its base stays on the dock floor.
    const QPointF tileCentre = toWidget(along, kPad + size / 2.0 + lift);
    const QRectF tile(tileCentre.x() - size / 2.0, tileCentre.y() - size / 2.0, size, size);
    QLinearGradient g(tile.topLeft(), tile.bottomRight());
    QColor top(QString::fromStdString(pal.surface)), bottom(QString::fromStdString(pal.background));
    top = top.lighter(pal.dark ? 190 : 100);
    g.setColorAt(0, top);
    g.setColorAt(1, bottom);
    p.setPen(QPen(border, 1));
    p.setBrush(g);
    p.drawRoundedRect(tile, size * 0.24, size * 0.24);
    QFont f = font();
    f.setBold(true);
    f.setPixelSize(static_cast<int>(size * 0.42));
    p.setFont(f);
    p.setPen(QColor(QString::fromStdString(e.external ? pal.secondary : pal.accent)));
    p.drawText(tile, Qt::AlignCenter, e.glyph);
    if (e.running) {
      p.setPen(Qt::NoPen);
      p.setBrush(QColor(QString::fromStdString(pal.text)));
      const QPointF dot = toWidget(along, kPad / 2.0 - 1.0);
      p.drawEllipse(dot, 2.2, 2.2);
    }
  }
  if (hover_ >= 0 && hover_ < static_cast<int>(entries_.size()) && !reordering_) {
    QFont f = font();
    f.setPointSize(f.pointSize() - 1);
    p.setFont(f);
    const QString label = entries_[static_cast<std::size_t>(hover_)].name;
    const QFontMetrics fm(f);
    const QSize ts(fm.horizontalAdvance(label) + 16, fm.height() + 8);
    const QPointF anchor = toWidget(centers[static_cast<std::size_t>(hover_)], thickness + 6);
    QRectF tip(anchor.x() - ts.width() / 2.0, anchor.y() - ts.height(), ts.width(), ts.height());
    if (vertical()) tip = QRectF(ctx_.themes().theme().dockPosition == desktop::DockPosition::Left ? anchor.x() : anchor.x() - ts.width(), anchor.y() - ts.height() / 2.0, ts.width(), ts.height());
    tip.moveLeft(std::max(0.0, std::min<double>(tip.left(), width() - tip.width())));
    tip.moveTop(std::max(0.0, tip.top()));
    p.setPen(QPen(QColor(QString::fromStdString(pal.accent)), 1));
    p.setBrush(QColor(QString::fromStdString(pal.surface)));
    p.drawRoundedRect(tip, 6, 6);
    p.setPen(QColor(QString::fromStdString(pal.text)));
    p.drawText(tip, Qt::AlignCenter, label);
  }
}

void Dock::mousePressEvent(QMouseEvent* e) {
  hasPointer_ = true;
  pointer_ = axisPos(e->position());
  const int index = indexAt(e->position());
  if (e->button() == Qt::LeftButton) {
    pressIndex_ = index;
    pressPos_ = e->position();
    return;
  }
  if (e->button() == Qt::RightButton && index >= 0) {
    const DockEntry& entry = entries_[static_cast<std::size_t>(index)];
    QMenu menu(this);
    QAction* open = menu.addAction(entry.running ? "Open new window" : "Open");
    QAction* close = entry.running && !entry.external ? menu.addAction("Close all windows") : nullptr;
    menu.addSeparator();
    QAction* pin = entry.external && !entry.pinned ? menu.addAction("Keep in dock") : menu.addAction(entry.pinned ? "Remove from dock" : "Keep in dock");
    QAction* chosen = menu.exec(e->globalPosition().toPoint());
    if (chosen == open) emit launchRequested(entry.appId, true);
    else if (close != nullptr && chosen == close) emit closeWindowsRequested(entry.appId);
    else if (chosen == pin) emit pinToggled(entry.appId);
  }
}

void Dock::mouseMoveEvent(QMouseEvent* e) {
  pointer_ = axisPos(e->position());
  hasPointer_ = true;
  if (pressIndex_ >= 0 && (e->buttons() & Qt::LeftButton)) {
    const bool pinned = entries_[static_cast<std::size_t>(pressIndex_)].pinned;
    if (!reordering_ && pinned && std::abs(axisPos(e->position() - pressPos_)) > 8.0) reordering_ = true;
    if (reordering_) dragAlong_ = pointer_;
  }
  hover_ = indexAt(e->position());
  update();
}

void Dock::mouseReleaseEvent(QMouseEvent* e) {
  if (e->button() != Qt::LeftButton) return;
  const int from = pressIndex_;
  pressIndex_ = -1;
  if (reordering_) {
    reordering_ = false;
    std::vector<double> c, s;
    double start = 0, length = 0;
    layoutFor(0, false, c, s, start, length);
    int to = from;
    double best = 1e18;
    for (std::size_t i = 0; i < c.size(); ++i) {
      if (!entries_[i].pinned) continue;  // pinned items only reorder among pinned slots
      const double d = std::abs(pointer_ - c[i]);
      if (d < best) {
        best = d;
        to = static_cast<int>(i);
      }
    }
    if (from >= 0 && to != from) {
      auto moved = entries_[static_cast<std::size_t>(from)];
      entries_.erase(entries_.begin() + from);
      entries_.insert(entries_.begin() + to, moved);
      QStringList order;
      for (const auto& en : entries_) {
        if (en.pinned) order << en.appId;
      }
      emit pinnedReordered(order);
    }
    update();
    return;
  }
  const int index = indexAt(e->position());
  if (from >= 0 && index == from) {
    bounce(entries_[static_cast<std::size_t>(index)].appId);
    emit launchRequested(entries_[static_cast<std::size_t>(index)].appId, false);
  }
}

}  // namespace screw::shell
