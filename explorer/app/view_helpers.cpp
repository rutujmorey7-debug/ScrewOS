#include "view_helpers.h"

#include <QEvent>
#include <QMouseEvent>

#include "explorer_state.h"

namespace screw::explorer_app {

static bool g_motionAllowed = true;
void setMotionAllowed(bool on) { g_motionAllowed = on; }
int animMs(int ms) { return g_motionAllowed && Prefs::instance().getBool("animations", true) ? ms : 0; }

HoverFader::HoverFader(QAbstractItemView* view) : QObject(view), view_(view) {
  view->setMouseTracking(true);
  view->viewport()->installEventFilter(this);
  anim_.setStartValue(0.0);
  anim_.setEndValue(1.0);
  connect(&anim_, &QVariantAnimation::valueChanged, this, [this] { view_->viewport()->update(); });
}

static bool same(const QModelIndex& a, const QModelIndex& b) {
  return a.isValid() && b.isValid() && a.row() == b.row() && a.parent() == b.parent();
}

qreal HoverFader::alpha(const QModelIndex& idx) const {
  const qreal t = anim_.state() == QAbstractAnimation::Running ? anim_.currentValue().toReal() : 1.0;
  if (same(idx, cur_)) return t;
  if (same(idx, prev_)) return 1.0 - t;
  return 0.0;
}

void HoverFader::setHover(const QModelIndex& idx) {
  if (same(idx, cur_) || (!idx.isValid() && !cur_.isValid())) return;
  prev_ = cur_;
  cur_ = idx;
  anim_.stop();
  anim_.setDuration(animMs(130));
  if (anim_.duration() > 0) anim_.start();
  view_->viewport()->update();
}

bool HoverFader::eventFilter(QObject* o, QEvent* e) {
  if (o == view_->viewport()) {
    if (e->type() == QEvent::MouseMove) setHover(view_->indexAt(static_cast<QMouseEvent*>(e)->position().toPoint()));
    else if (e->type() == QEvent::Leave) setHover({});
  }
  return QObject::eventFilter(o, e);
}

}  // namespace screw::explorer_app
