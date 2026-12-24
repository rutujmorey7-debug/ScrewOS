#include "flyout.h"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>

#include "motion_fx.h"
#include "shell_style.h"

namespace screw::shell {

namespace {
std::function<int(double)>& motionProvider() {
  static std::function<int(double)> p;
  return p;
}
}  // namespace

void Flyout::setMotionProvider(std::function<int(double)> provider) { motionProvider() = std::move(provider); }

Flyout::Flyout(QWidget* shell, bool solid) : QWidget(shell), solid_(solid) {
  setAttribute(Qt::WA_StyledBackground, false);
  hide();
}

Flyout::~Flyout() {
  if (isVisible()) qApp->removeEventFilter(this);
}

void Flyout::openAbove(const QRect& anchor, bool alignRight) { openNear(anchor, alignRight ? 1 : 0, false); }

void Flyout::openNear(const QRect& anchor, int align, bool below) {
  const QSize s = sizeHint().expandedTo(minimumSize());
  QWidget* p = parentWidget();
  int x = align == 1 ? anchor.right() - s.width() + 1 : align == 2 ? (p->width() - s.width()) / 2 : anchor.left();
  x = qBound(8, x, p->width() - s.width() - 8);
  const int y = below ? qMin(p->height() - s.height() - 8, anchor.bottom() + 9) : qMax(8, anchor.top() - s.height() - 8);
  setGeometry(x, y, s.width(), s.height());
  raise();
  show();
  qApp->installEventFilter(this);
  if (motionProvider()) fx::fadeIn(this, motionProvider()(170));
}

void Flyout::close() {
  if (!isVisible()) return;
  qApp->removeEventFilter(this);
  hide();
  emit closed();
}

void Flyout::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(QPen(style::panelBorder(), 1));
  p.setBrush(style::panel(solid_));
  p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), style::kRadius, style::kRadius);
}

bool Flyout::eventFilter(QObject* watched, QEvent* e) {
  if (!isVisible()) return false;
  if (e->type() == QEvent::MouseButtonPress) {
    // Clicks inside another top-level window (a context menu opened from this panel) are not "outside".
    const auto* w = qobject_cast<QWidget*>(watched);
    if (w != nullptr && w->window() != parentWidget()->window()) return false;
    auto* m = static_cast<QMouseEvent*>(e);
    if (!geometry().contains(parentWidget()->mapFromGlobal(m->globalPosition().toPoint()))) {
      sinceClosed_.start();
      close();
    }
  } else if (e->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape) {
    sinceClosed_.start();
    close();
    return true;
  }
  return QWidget::eventFilter(watched, e);
}

}  // namespace screw::shell
