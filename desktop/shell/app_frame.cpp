#include "app_frame.h"

#include <QGraphicsOpacityEffect>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRegion>
#include <QVariantAnimation>

#include "screw/motion/easing.h"
#include "shell_context.h"

namespace screw::shell {

namespace {
using desktop::Rect;
constexpr int kTitle = desktop::WindowManager::kTitleBarHeight;
constexpr int kGrip = 6;

QRect toQ(const Rect& r) { return QRect(r.x, r.y, r.w, r.h); }

qreal easeOutCubic(qreal t) { return motion::ease(motion::Easing::EaseOutCubic, t); }
qreal easeStandard(qreal t) { return motion::ease(motion::Easing::Standard, t); }

QEasingCurve curve(bool standard) {
  QEasingCurve c;
  c.setCustomType(standard ? easeStandard : easeOutCubic);
  return c;
}
}  // namespace

AppFrame::AppFrame(ShellContext& context, desktop::WindowId id, QWidget* content, QWidget* parent)
    : QWidget(parent), ctx_(context), id_(id), content_(content) {
  setMouseTracking(true);
  setAttribute(Qt::WA_StyledBackground, false);
  content_->setParent(this);
  content_->setMouseTracking(true);
  content_->installEventFilter(this);
  content_->show();
  connect(&ctx_.themes(), &ThemeManager::themeChanged, this, [this] {
    applyShape();
    update();
  });
}

bool AppFrame::eventFilter(QObject* obj, QEvent* ev) {
  // Any click inside the content focuses the window; the click itself still reaches the content.
  if (obj == content_ && ev->type() == QEvent::MouseButtonPress) emit activated(id_);
  return QWidget::eventFilter(obj, ev);
}

QRect AppFrame::buttonRect(int index) const {
  const int d = 13, gap = 8, left = 14;
  return QRect(left + index * (d + gap), (kTitle - d) / 2, d, d);
}

AppFrame::Hit AppFrame::hitTest(const QPoint& p, unsigned* edges) const {
  const desktop::Window* w = ctx_.windows().find(id_);
  if (edges != nullptr) *edges = 0;
  if (w == nullptr) return Hit::None;
  if (w->resizable && w->state == desktop::WindowState::Normal && edges != nullptr) {
    unsigned e = 0;
    if (p.x() < kGrip) e |= desktop::kEdgeLeft;
    if (p.x() >= width() - kGrip) e |= desktop::kEdgeRight;
    if (p.y() < kGrip) e |= desktop::kEdgeTop;
    if (p.y() >= height() - kGrip) e |= desktop::kEdgeBottom;
    if (e != 0) {
      *edges = e;
      return Hit::Resize;
    }
  }
  if (p.y() < kTitle) {
    for (int i = 0; i < 3; ++i) {
      if (buttonRect(i).adjusted(-3, -3, 3, 3).contains(p)) return i == 0 ? Hit::Close : i == 1 ? Hit::Minimize : Hit::Maximize;
    }
    return Hit::Title;
  }
  return Hit::None;
}

void AppFrame::paintEvent(QPaintEvent*) {
  const desktop::Window* w = ctx_.windows().find(id_);
  if (w == nullptr) return;
  const desktop::Theme t = ctx_.themes().effective();
  const core::Palette pal = desktop::resolvePalette(t);
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  const bool focused = ctx_.windows().focused() == id_;
  const bool square = w->state == desktop::WindowState::Maximized || w->state == desktop::WindowState::Fullscreen ||
                      w->snap != desktop::Snap::None;
  const int r = square ? 0 : t.windowRadius;
  QPainterPath path;
  path.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), r, r);
  p.fillPath(path, QColor(QString::fromStdString(pal.surface)));
  // Title bar
  QColor bar(QString::fromStdString(pal.background));
  bar.setAlphaF(t.style == desktop::SurfaceStyle::Glass ? t.windowOpacity : 1.0);
  p.save();
  p.setClipPath(path);
  p.fillRect(QRect(0, 0, width(), kTitle), bar);
  p.restore();
  QColor edge(QString::fromStdString(pal.text));
  edge.setAlphaF(focused ? 0.22 : 0.10);
  p.setPen(QPen(edge, 1));
  p.drawPath(path);
  if (w->state != desktop::WindowState::Fullscreen) {
    // Traffic lights; dimmed when the window is not focused.
    const QColor colors[3] = {QColor("#FF6A38"), QColor("#E8B84A"), QColor("#8DDAE5")};
    for (int i = 0; i < 3; ++i) {
      QColor c = focused ? colors[i] : QColor(QString::fromStdString(pal.mutedText));
      if (!focused) c.setAlphaF(0.4);
      p.setPen(Qt::NoPen);
      p.setBrush(c);
      p.drawEllipse(buttonRect(i));
      if (hoverButton_ == i) {
        p.setPen(QPen(QColor("#080A0B"), 1.4));
        const QRect b = buttonRect(i);
        const QPoint ctr = b.center();
        if (i == 0) {
          p.drawLine(ctr + QPoint(-2, -2), ctr + QPoint(2, 2));
          p.drawLine(ctr + QPoint(-2, 2), ctr + QPoint(2, -2));
        } else if (i == 1) {
          p.drawLine(ctr + QPoint(-3, 0), ctr + QPoint(3, 0));
        } else {
          p.drawRect(QRect(ctr + QPoint(-2, -2), QSize(4, 4)));
        }
      }
    }
    p.setPen(QColor(QString::fromStdString(focused ? pal.text : pal.mutedText)));
    const QRect titleRect(buttonRect(2).right() + 16, 0, width() - buttonRect(2).right() - 32, kTitle);
    p.drawText(titleRect, Qt::AlignCenter, p.fontMetrics().elidedText(QString::fromStdString(w->title), Qt::ElideRight, titleRect.width()));
  }
}

void AppFrame::resizeEvent(QResizeEvent*) {
  const desktop::Window* w = ctx_.windows().find(id_);
  const int top = (w != nullptr && w->state == desktop::WindowState::Fullscreen) ? 0 : kTitle;
  content_->setGeometry(0, top, width(), height() - top);
  applyShape();
}

void AppFrame::applyShape() {
  const desktop::Window* w = ctx_.windows().find(id_);
  const desktop::Theme t = ctx_.themes().effective();
  const bool square = w == nullptr || w->state != desktop::WindowState::Normal || w->snap != desktop::Snap::None;
  if (square || t.windowRadius == 0) {
    clearMask();
    return;
  }
  QPainterPath path;
  path.addRoundedRect(QRectF(rect()), t.windowRadius, t.windowRadius);
  setMask(QRegion(path.toFillPolygon().toPolygon()));
}

void AppFrame::updateCursor(const QPoint& p) {
  unsigned edges = 0;
  const Hit h = hitTest(p, &edges);
  if (h == Hit::Resize) {
    const bool diag = ((edges & desktop::kEdgeLeft) && (edges & desktop::kEdgeTop)) || ((edges & desktop::kEdgeRight) && (edges & desktop::kEdgeBottom));
    const bool anti = ((edges & desktop::kEdgeRight) && (edges & desktop::kEdgeTop)) || ((edges & desktop::kEdgeLeft) && (edges & desktop::kEdgeBottom));
    if (diag) setCursor(Qt::SizeFDiagCursor);
    else if (anti) setCursor(Qt::SizeBDiagCursor);
    else if (edges & (desktop::kEdgeLeft | desktop::kEdgeRight)) setCursor(Qt::SizeHorCursor);
    else setCursor(Qt::SizeVerCursor);
  } else {
    unsetCursor();
  }
  int hb = -1;
  if (h == Hit::Close) hb = 0;
  else if (h == Hit::Minimize) hb = 1;
  else if (h == Hit::Maximize) hb = 2;
  if (hb != hoverButton_) {
    hoverButton_ = hb;
    update(QRect(0, 0, width(), kTitle));
  }
}

void AppFrame::mousePressEvent(QMouseEvent* e) {
  if (e->button() != Qt::LeftButton) return;
  ctx_.windows().focus(id_);
  unsigned edges = 0;
  const Hit h = hitTest(e->position().toPoint(), &edges);
  const QPoint parentPos = mapToParent(e->position().toPoint());
  pressGlobal_ = parentPos;
  if (h == Hit::Close) {
    ctx_.windows().close(id_);
  } else if (h == Hit::Minimize) {
    ctx_.windows().minimize(id_);
  } else if (h == Hit::Maximize) {
    ctx_.windows().toggleMaximize(id_);
  } else if (h == Hit::Title) {
    dragging_ = true;
    drag_ = ctx_.windows().beginDrag(id_, parentPos.x(), parentPos.y());
  } else if (h == Hit::Resize) {
    resizing_ = true;
    resizeEdges_ = edges;
    if (const auto* w = ctx_.windows().find(id_)) resizeStart_ = w->geometry;
  }
}

void AppFrame::mouseMoveEvent(QMouseEvent* e) {
  const QPoint parentPos = mapToParent(e->position().toPoint());
  if (dragging_) {
    ctx_.windows().dragTo(drag_, parentPos.x(), parentPos.y());
    emit snapPreview(ctx_.windows().snapZoneAt(parentPos.x(), parentPos.y()));
  } else if (resizing_) {
    ctx_.windows().resize(id_, resizeStart_, resizeEdges_, parentPos.x() - pressGlobal_.x(), parentPos.y() - pressGlobal_.y());
  } else {
    updateCursor(e->position().toPoint());
  }
}

void AppFrame::mouseReleaseEvent(QMouseEvent* e) {
  if (e->button() != Qt::LeftButton) return;
  if (dragging_) {
    const QPoint parentPos = mapToParent(e->position().toPoint());
    const desktop::Snap zone = ctx_.windows().snapZoneAt(parentPos.x(), parentPos.y());
    dragging_ = false;
    emit snapPreview(desktop::Snap::None);
    if (zone != desktop::Snap::None && pressGlobal_ != parentPos) ctx_.windows().snapTo(id_, zone);
  }
  resizing_ = false;
}

void AppFrame::mouseDoubleClickEvent(QMouseEvent* e) {
  if (e->button() == Qt::LeftButton && hitTest(e->position().toPoint(), nullptr) == Hit::Title) {
    dragging_ = false;
    ctx_.windows().toggleMaximize(id_);
  }
}

bool AppFrame::isAnimating() const { return anim_ != nullptr; }

void AppFrame::stopAnimation() {
  if (anim_ != nullptr) {
    anim_->stop();
    anim_->deleteLater();
    anim_ = nullptr;
  }
  setGraphicsEffect(nullptr);
}

void AppFrame::animateGeometry(const QRect& to) {
  const int ms = ctx_.themes().animationMs(180);
  stopAnimation();
  if (ms <= 0 || !isVisible() || geometry() == to) {
    setGeometry(to);
    return;
  }
  const QRect from = geometry();
  anim_ = new QVariantAnimation(this);
  anim_->setDuration(ms);
  anim_->setStartValue(from);
  anim_->setEndValue(to);
  anim_->setEasingCurve(curve(true));
  connect(anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) { setGeometry(v.toRect()); });
  connect(anim_, &QVariantAnimation::finished, this, [this, to] {
    anim_ = nullptr;
    setGeometry(to);
  });
  anim_->start(QAbstractAnimation::DeleteWhenStopped);
}

void AppFrame::syncFromModel(bool animate) {
  const desktop::Window* w = ctx_.windows().find(id_);
  if (w == nullptr) return;
  const bool shouldShow = w->state != desktop::WindowState::Minimized && w->workspace == ctx_.windows().currentWorkspace();
  if (!shouldShow) {
    if (isVisible() && !closing_) hide();
    return;
  }
  const QRect target = toQ(w->geometry);
  const bool wasHidden = !isVisible();
  if (wasHidden) {
    setGeometry(target);
    show();
    playOpen();
  } else if (animate && !dragging_ && !resizing_) {
    animateGeometry(target);
  } else {
    stopAnimation();
    setGeometry(target);
  }
  applyShape();
  update();
}

void AppFrame::playOpen() {
  const int ms = ctx_.themes().animationMs(160);
  if (ms <= 0) return;
  stopAnimation();
  auto* effect = new QGraphicsOpacityEffect(this);
  effect->setOpacity(0.0);
  setGraphicsEffect(effect);
  const QRect end = geometry();
  anim_ = new QVariantAnimation(this);
  anim_->setDuration(ms);
  anim_->setStartValue(0.0);
  anim_->setEndValue(1.0);
  anim_->setEasingCurve(curve(false));
  connect(anim_, &QVariantAnimation::valueChanged, this, [this, effect, end](const QVariant& v) {
    const qreal t = v.toReal();
    effect->setOpacity(t);
    move(end.x(), end.y() + static_cast<int>((1.0 - t) * 14));  // rises 14 px into place
  });
  connect(anim_, &QVariantAnimation::finished, this, [this, end] {
    anim_ = nullptr;
    setGraphicsEffect(nullptr);
    move(end.topLeft());
  });
  anim_->start(QAbstractAnimation::DeleteWhenStopped);
}

void AppFrame::playCloseAndDelete() {
  closing_ = true;
  const int ms = ctx_.themes().animationMs(130);
  stopAnimation();
  if (ms <= 0 || !isVisible()) {
    hide();
    deleteLater();
    return;
  }
  auto* effect = new QGraphicsOpacityEffect(this);
  setGraphicsEffect(effect);
  const QRect start = geometry();
  anim_ = new QVariantAnimation(this);
  anim_->setDuration(ms);
  anim_->setStartValue(1.0);
  anim_->setEndValue(0.0);
  anim_->setEasingCurve(curve(false));
  connect(anim_, &QVariantAnimation::valueChanged, this, [this, effect, start](const QVariant& v) {
    effect->setOpacity(v.toReal());
    move(start.x(), start.y() + static_cast<int>((1.0 - v.toReal()) * 10));
  });
  connect(anim_, &QVariantAnimation::finished, this, [this] {
    anim_ = nullptr;
    hide();
    deleteLater();
  });
  anim_->start(QAbstractAnimation::DeleteWhenStopped);
}

void AppFrame::playMinimize(const QPoint& dockTarget) {
  const int ms = ctx_.themes().animationMs(200);
  stopAnimation();
  if (ms <= 0 || !isVisible()) {
    hide();
    return;
  }
  auto* effect = new QGraphicsOpacityEffect(this);
  setGraphicsEffect(effect);
  const QRect start = geometry();
  anim_ = new QVariantAnimation(this);
  anim_->setDuration(ms);
  anim_->setStartValue(0.0);
  anim_->setEndValue(1.0);
  anim_->setEasingCurve(curve(true));
  connect(anim_, &QVariantAnimation::valueChanged, this, [this, effect, start, dockTarget](const QVariant& v) {
    const qreal t = v.toReal();
    effect->setOpacity(1.0 - t);
    const QPoint from = start.center();
    const QPoint c(from.x() + static_cast<int>((dockTarget.x() - from.x()) * t), from.y() + static_cast<int>((dockTarget.y() - from.y()) * t));
    move(c.x() - start.width() / 2, c.y() - start.height() / 2);
  });
  connect(anim_, &QVariantAnimation::finished, this, [this, start] {
    anim_ = nullptr;
    setGraphicsEffect(nullptr);
    hide();
    move(start.topLeft());  // model geometry is unchanged; restoring shows it where it was
  });
  anim_->start(QAbstractAnimation::DeleteWhenStopped);
}

}  // namespace screw::shell
