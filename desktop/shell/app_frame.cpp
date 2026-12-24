#include "app_frame.h"

#include "motion_fx.h"

#include <QBitmap>
#include <QGraphicsDropShadowEffect>
#include <QMouseEvent>
#include <QPointer>
#include <QPropertyAnimation>
#include <QPainter>
#include <QPainterPath>

#include "shell_context.h"
#include "shell_style.h"
#include "ui/fluent.h"

namespace screw::shell {

namespace {
using desktop::Rect;
constexpr int kGrip = 5;
constexpr int kBtnW = 46;  // Windows 11 caption buttons: 46 x title-bar height

QRect toQ(const Rect& r) { return QRect(r.x, r.y, r.w, r.h); }

QColor blend(const QColor& a, const QColor& b, double t) {
  return QColor(qRound(a.red() * (1 - t) + b.red() * t), qRound(a.green() * (1 - t) + b.green() * t), qRound(a.blue() * (1 - t) + b.blue() * t));
}
}  // namespace

AppFrame::AppFrame(ShellContext& context, desktop::WindowId id, QWidget* content, QWidget* parent)
    : QWidget(parent), ctx_(context), id_(id), content_(content) {
  setMouseTracking(true);
  content_->setParent(this);
  content_->setMouseTracking(true);
  content_->installEventFilter(this);
  content_->show();
  ui::applyFluentStyle(content_, ctx_);
  // Soft shadow around the window (skipped in low-end "reduced graphics" mode and when maximised; see layoutContent()).
  auto* shadow = new QGraphicsDropShadowEffect(this);
  shadow->setBlurRadius(22);
  shadow->setOffset(0, 5);
  shadow->setColor(QColor(0, 0, 0, 90));
  setGraphicsEffect(shadow);
  connect(&ctx_.themes(), &ThemeManager::themeChanged, this, [this] {
    layoutContent();
    update();
  });
}

bool AppFrame::rounded() const {
  const desktop::Window* w = ctx_.windows().find(id_);
  return w != nullptr && w->state == desktop::WindowState::Normal;
}

bool AppFrame::eventFilter(QObject* obj, QEvent* ev) {
  // Any click inside the content focuses the window; the click itself still reaches the content.
  if (obj == content_ && ev->type() == QEvent::MouseButtonPress) emit activated(id_);
  return QWidget::eventFilter(obj, ev);
}

bool AppFrame::hasChrome() const {
  const desktop::Window* w = ctx_.windows().find(id_);
  return w != nullptr && w->state != desktop::WindowState::Fullscreen;
}

int AppFrame::border() const {
  const desktop::Window* w = ctx_.windows().find(id_);
  if (w == nullptr || w->state == desktop::WindowState::Fullscreen || w->state == desktop::WindowState::Maximized) return 0;
  return kBorder;
}

QRect AppFrame::titleRect() const {
  const int b = border();
  return QRect(b, b, width() - 2 * b, kTitleH);
}

QRect AppFrame::buttonRect(Hit which) const {
  const QRect t = titleRect();
  const int right = t.right() + 1;
  switch (which) {
    case Hit::Close: return QRect(right - kBtnW, t.top(), kBtnW, kTitleH);
    case Hit::Maximize: return QRect(right - 2 * kBtnW, t.top(), kBtnW, kTitleH);
    case Hit::Minimize: return QRect(right - 3 * kBtnW, t.top(), kBtnW, kTitleH);
    default: return {};
  }
}

AppFrame::Hit AppFrame::hitTest(const QPoint& p, unsigned* edges) const {
  const desktop::Window* w = ctx_.windows().find(id_);
  if (edges != nullptr) *edges = 0;
  if (w == nullptr || !hasChrome()) return Hit::None;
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
  if (titleRect().contains(p)) {
    for (const Hit h : {Hit::Close, Hit::Maximize, Hit::Minimize}) {
      if (buttonRect(h).contains(p)) return h;
    }
    return Hit::Title;
  }
  return Hit::None;
}

void AppFrame::paintEvent(QPaintEvent*) {
  const desktop::Window* w = ctx_.windows().find(id_);
  if (w == nullptr) return;
  const ui::Tokens tk = ui::Tokens::forTheme(ctx_.themes().effective());
  const bool focused = ctx_.windows().focused() == id_;
  const bool round = rounded();
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  // Surface (mica-style base) with a hairline border; the border is a little stronger on the active window.
  const QColor edge = focused ? blend(tk.border, tk.muted, 0.35) : tk.border;
  const QRectF outer = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
  const double radius = round ? ui::kFrameRadius : 0;
  p.setPen(hasChrome() && border() > 0 ? QPen(edge, 1) : Qt::NoPen);
  p.setBrush(tk.window);
  p.drawRoundedRect(outer, radius, radius);
  if (!hasChrome()) return;

  const QRect t = titleRect();
  // App tile (same colours as the taskbar tile) + title.
  QString appName = QString::fromStdString(w->title);
  QString glyph;
  if (const AppDescriptor* app = ctx_.registry().find(QString::fromStdString(w->appId))) glyph = style::glyphFor(app->glyph, app->name);
  else glyph = style::glyphFor({}, appName);
  const QRect tile(t.left() + 12, t.top() + (kTitleH - 18) / 2, 18, 18);
  p.setPen(Qt::NoPen);
  if (!style::drawLogo(p, tile, QString::fromStdString(w->appId), devicePixelRatioF())) {
    p.setBrush(style::tileColor(QString::fromStdString(w->appId)));
    p.drawRoundedRect(tile, 5, 5);
    QFont gf = p.font();
    gf.setPixelSize(10);
    gf.setBold(true);
    p.setFont(gf);
    p.setPen(Qt::white);
    p.drawText(tile, Qt::AlignCenter, glyph);
  }

  QFont f = p.font();
  f.setBold(false);
  f.setPixelSize(12);
  p.setFont(f);
  p.setPen(focused ? tk.text : tk.muted);
  const QRect textRect(tile.right() + 9, t.top(), buttonRect(Hit::Minimize).left() - tile.right() - 14, t.height());
  p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, p.fontMetrics().elidedText(appName, Qt::ElideRight, textRect.width()));

  // Caption buttons: flat, hover fill, red close (as in Windows 11).
  for (const Hit h : {Hit::Minimize, Hit::Maximize, Hit::Close}) {
    QRect r = buttonRect(h);
    const bool hover = hoverButton_ == h, down = pressedButton_ == h && hover;
    QColor fg = focused ? tk.text : tk.muted;
    if (hover || down) {
      QColor bg = h == Hit::Close ? tk.danger : tk.cardHover;
      if (down) bg = h == Hit::Close ? tk.danger.darker(120) : tk.border;
      p.setPen(Qt::NoPen);
      p.setBrush(bg);
      if (h == Hit::Close && round) {  // keep the window's rounded top-right corner
        QPainterPath path;
        path.addRoundedRect(QRectF(r), ui::kFrameRadius - 1, ui::kFrameRadius - 1);
        path.addRect(QRectF(r.left(), r.top() + ui::kFrameRadius, r.width(), r.height() - ui::kFrameRadius));
        path.addRect(QRectF(r.left(), r.top(), r.width() - ui::kFrameRadius, r.height()));
        p.drawPath(path.simplified());
      } else {
        p.drawRect(r);
      }
      if (h == Hit::Close) fg = Qt::white;
    }
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(fg, 1.0));
    const QPointF c = QRectF(r).center();
    if (h == Hit::Minimize) {
      p.drawLine(QPointF(c.x() - 5, c.y() + 0.5), QPointF(c.x() + 5, c.y() + 0.5));
    } else if (h == Hit::Maximize) {
      if (w->state == desktop::WindowState::Maximized) {
        p.drawRoundedRect(QRectF(c.x() - 5, c.y() - 2.5, 7.5, 7.5), 1.5, 1.5);
        p.drawPolyline(QPolygonF({QPointF(c.x() - 2.5, c.y() - 2.5), QPointF(c.x() - 2.5, c.y() - 5), QPointF(c.x() + 5, c.y() - 5), QPointF(c.x() + 5, c.y() + 2.5), QPointF(c.x() + 2.5, c.y() + 2.5)}));
      } else {
        p.drawRoundedRect(QRectF(c.x() - 5, c.y() - 5, 10, 10), 1.5, 1.5);
      }
    } else {
      p.drawLine(QPointF(c.x() - 5, c.y() - 5), QPointF(c.x() + 5, c.y() + 5));
      p.drawLine(QPointF(c.x() + 5, c.y() - 5), QPointF(c.x() - 5, c.y() + 5));
    }
  }
}

void AppFrame::layoutContent() {
  const int b = border();
  const int top = hasChrome() ? b + kTitleH : 0;
  content_->setGeometry(b, top, std::max(0, width() - 2 * b), std::max(0, height() - top - b));
  // Rounded bottom corners for the content (the frame itself is painted anti-aliased); none when maximised/fullscreen.
  if (rounded() && content_->width() > 2 * ui::kFrameRadius && content_->height() > 2 * ui::kFrameRadius) {
    QBitmap mask(content_->size());
    mask.fill(Qt::color0);
    QPainter mp(&mask);
    mp.setRenderHint(QPainter::Antialiasing, false);
    mp.setBrush(Qt::color1);
    mp.setPen(Qt::NoPen);
    const int r = ui::kFrameRadius - 1;
    QPainterPath path;
    path.addRoundedRect(QRectF(content_->rect()).adjusted(0, -r - 1, 0, 0), r, r);  // top corners fall outside the mask
    mp.drawPath(path);
    mp.end();
    content_->setMask(mask);
  } else {
    content_->clearMask();
  }
  if (auto* fx = qobject_cast<QGraphicsDropShadowEffect*>(graphicsEffect())) fx->setEnabled(rounded() && !ctx_.themes().effective().reducedGraphics);
}

void AppFrame::resizeEvent(QResizeEvent*) { layoutContent(); }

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
  const Hit hb = (h == Hit::Close || h == Hit::Minimize || h == Hit::Maximize) ? h : Hit::None;
  if (hb != hoverButton_) {
    hoverButton_ = hb;
    update(titleRect());
  }
}

void AppFrame::leaveEvent(QEvent*) {
  hoverButton_ = Hit::None;
  update(titleRect());
}

void AppFrame::mousePressEvent(QMouseEvent* e) {
  if (e->button() != Qt::LeftButton) return;
  ctx_.windows().focus(id_);
  unsigned edges = 0;
  const Hit h = hitTest(e->position().toPoint(), &edges);
  const QPoint parentPos = mapToParent(e->position().toPoint());
  pressGlobal_ = parentPos;
  if (h == Hit::Close || h == Hit::Minimize || h == Hit::Maximize) {
    pressedButton_ = h;  // acts on release, like a real button
    update(titleRect());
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
  if (pressedButton_ != Hit::None) {
    const Hit pressed = pressedButton_;
    pressedButton_ = Hit::None;
    update(titleRect());
    if (hitTest(e->position().toPoint(), nullptr) == pressed) {
      if (pressed == Hit::Close) emit closeRequested(id_);
      else if (pressed == Hit::Minimize) ctx_.windows().minimize(id_);
      else ctx_.windows().toggleMaximize(id_);
    }
    return;
  }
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

void AppFrame::syncFromModel(bool animate) {
  const desktop::Window* w = ctx_.windows().find(id_);
  if (w == nullptr) return;
  const bool shouldShow = w->state != desktop::WindowState::Minimized && w->workspace == ctx_.windows().currentWorkspace();
  if (!shouldShow) {
    const int ms = animate ? ctx_.themes().animationMs(140) : 0;
    if (ms > 0 && isVisible()) {
      QPointer<AppFrame> self(this);
      fx::fadeOut(this, ms, [self] {
        if (!self) return;
        self->setGraphicsEffect(nullptr);
        // Only hide if the model still wants it minimized (the user may have restored it during the fade).
        const desktop::Window* m = self->ctx_.windows().find(self->id_);
        if (m != nullptr && (m->state == desktop::WindowState::Minimized || m->workspace != self->ctx_.windows().currentWorkspace())) self->hide();
        else self->syncFromModel();
      });
      return;
    }
    hide();
    return;
  }
  const QRect target = toQ(w->geometry);
  const int moveMs = animate && isVisible() && geometry() != target ? ctx_.themes().animationMs(180) : 0;
  if (moveMs > 0) {
    if (geomAnim_ != nullptr) geomAnim_->stop();
    geomAnim_ = new QPropertyAnimation(this, "geometry", this);
    geomAnim_->setDuration(moveMs);
    geomAnim_->setEasingCurve(QEasingCurve::OutCubic);
    geomAnim_->setStartValue(geometry());
    geomAnim_->setEndValue(target);
    geomAnim_->start(QAbstractAnimation::DeleteWhenStopped);
    return;
  }
  if (geomAnim_ != nullptr) geomAnim_->stop();
  setGraphicsEffect(nullptr);
  setGeometry(target);
  layoutContent();
  const bool wasHidden = !isVisible();
  show();
  update();
  if (wasHidden) fx::fadeIn(this, ctx_.themes().animationMs(140));
}

void AppFrame::closeAndDelete() {
  fx::fadeOut(this, ctx_.themes().animationMs(120), [this] {
    hide();
    deleteLater();
  });
}

}  // namespace screw::shell
