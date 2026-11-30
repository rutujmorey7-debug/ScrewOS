#include "app_frame.h"

#include <QMouseEvent>
#include <QPainter>

#include "shell_context.h"

namespace screw::shell {

namespace {
using desktop::Rect;
constexpr int kGrip = 5;
constexpr int kBtnW = 16, kBtnH = 14, kBtnGap = 2;

QRect toQ(const Rect& r) { return QRect(r.x, r.y, r.w, r.h); }

/// Classic 3-D rectangle: `raised` = light top-left / dark bottom-right (inverted when sunken).
void bevel(QPainter& p, const QRect& r, bool raised, const QColor& face) {
  const QColor light = Qt::white;
  const QColor shadow = face.darker(160);
  const QColor mid = face.darker(125);
  const QColor tl = raised ? light : shadow;
  const QColor br = raised ? shadow : light;
  p.setPen(tl);
  p.drawLine(r.topLeft(), r.topRight());
  p.drawLine(r.topLeft(), r.bottomLeft());
  p.setPen(br);
  p.drawLine(r.bottomLeft(), r.bottomRight());
  p.drawLine(r.topRight(), r.bottomRight());
  const QRect in = r.adjusted(1, 1, -1, -1);
  p.setPen(raised ? face.lighter(110) : mid);
  p.drawLine(in.topLeft(), in.topRight());
  p.drawLine(in.topLeft(), in.bottomLeft());
  p.setPen(raised ? mid : face.lighter(110));
  p.drawLine(in.bottomLeft(), in.bottomRight());
  p.drawLine(in.topRight(), in.bottomRight());
}
}  // namespace

AppFrame::AppFrame(ShellContext& context, desktop::WindowId id, QWidget* content, QWidget* parent)
    : QWidget(parent), ctx_(context), id_(id), content_(content) {
  setMouseTracking(true);
  content_->setParent(this);
  content_->setMouseTracking(true);
  content_->installEventFilter(this);
  content_->show();
  connect(&ctx_.themes(), &ThemeManager::themeChanged, this, [this] {
    layoutContent();
    update();
  });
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
  const int y = t.top() + (kTitleH - kBtnH) / 2;
  const int right = t.right() - 2;
  switch (which) {
    case Hit::Close: return QRect(right - kBtnW + 1, y, kBtnW, kBtnH);
    case Hit::Maximize: return QRect(right - 2 * kBtnW - kBtnGap - 1, y, kBtnW, kBtnH);
    case Hit::Minimize: return QRect(right - 3 * kBtnW - kBtnGap - 1 - kBtnGap + 1, y, kBtnW, kBtnH);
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
  const core::Palette pal = desktop::resolvePalette(ctx_.themes().effective());
  const QColor face(QString::fromStdString(pal.background));
  const QColor accent(QString::fromStdString(pal.accent));
  const bool focused = ctx_.windows().focused() == id_;
  QPainter p(this);
  p.fillRect(rect(), face);
  if (!hasChrome()) return;
  const int b = border();
  if (b > 0) {
    bevel(p, rect().adjusted(0, 0, -1, -1), true, face);
  }
  // Title bar: accent gradient when active, grey when not.
  const QRect t = titleRect();
  QLinearGradient g(t.topLeft(), t.topRight());
  if (focused) {
    g.setColorAt(0, accent);
    g.setColorAt(1, accent.lighter(190));
  } else {
    g.setColorAt(0, QColor("#808080"));
    g.setColorAt(1, QColor("#B8B8B8"));
  }
  p.fillRect(t, g);
  QFont f = p.font();
  f.setBold(true);
  p.setFont(f);
  p.setPen(Qt::white);
  const QRect textRect(t.left() + 6, t.top(), buttonRect(Hit::Minimize).left() - t.left() - 10, t.height());
  p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, p.fontMetrics().elidedText(QString::fromStdString(w->title), Qt::ElideRight, textRect.width()));
  // System buttons.
  for (const Hit h : {Hit::Minimize, Hit::Maximize, Hit::Close}) {
    const QRect r = buttonRect(h);
    const bool down = pressedButton_ == h && hoverButton_ == h;
    p.fillRect(r, face);
    bevel(p, r.adjusted(0, 0, -1, -1), !down, face);
    p.setPen(QPen(Qt::black, 1));
    const QPoint off = down ? QPoint(1, 1) : QPoint(0, 0);
    const QRect g2 = r.adjusted(4, 3, -5, -4).translated(off);
    if (h == Hit::Minimize) {
      p.fillRect(QRect(g2.left(), g2.bottom() - 1, 6, 2), Qt::black);
    } else if (h == Hit::Maximize) {
      if (w->state == desktop::WindowState::Maximized) {
        p.drawRect(QRect(g2.left() + 2, g2.top(), 5, 4));
        p.drawLine(g2.left() + 2, g2.top() + 1, g2.left() + 7, g2.top() + 1);
        p.drawRect(QRect(g2.left(), g2.top() + 3, 5, 4));
        p.drawLine(g2.left(), g2.top() + 4, g2.left() + 5, g2.top() + 4);
      } else {
        p.drawRect(QRect(g2.left(), g2.top(), 7, 6));
        p.drawLine(g2.left(), g2.top() + 1, g2.left() + 7, g2.top() + 1);
      }
    } else {
      QPen pen(Qt::black, 2);
      pen.setCapStyle(Qt::FlatCap);
      p.setPen(pen);
      p.drawLine(g2.left() + 1, g2.top(), g2.left() + 6, g2.top() + 6);
      p.drawLine(g2.left() + 6, g2.top(), g2.left() + 1, g2.top() + 6);
    }
  }
}

void AppFrame::layoutContent() {
  const int b = border();
  const int top = hasChrome() ? b + kTitleH : 0;
  content_->setGeometry(b, top, std::max(0, width() - 2 * b), std::max(0, height() - top - b));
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

void AppFrame::syncFromModel() {
  const desktop::Window* w = ctx_.windows().find(id_);
  if (w == nullptr) return;
  const bool shouldShow = w->state != desktop::WindowState::Minimized && w->workspace == ctx_.windows().currentWorkspace();
  if (!shouldShow) {
    hide();
    return;
  }
  setGeometry(toQ(w->geometry));
  layoutContent();
  show();
  update();
}

void AppFrame::closeAndDelete() {
  hide();
  deleteLater();
}

}  // namespace screw::shell
