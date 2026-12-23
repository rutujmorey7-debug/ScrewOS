#include "motion_fx.h"

#include <QEasingCurve>
#include <QGraphicsOpacityEffect>
#include <QParallelAnimationGroup>
#include <QPointer>
#include <QPropertyAnimation>

namespace screw::shell::fx {

void fadeIn(QWidget* w, int ms, int slidePx) {
  if (w == nullptr || ms <= 0) return;
  auto* effect = new QGraphicsOpacityEffect(w);
  effect->setOpacity(0.0);
  w->setGraphicsEffect(effect);  // the widget owns and deletes the effect
  auto* group = new QParallelAnimationGroup(w);
  auto* fade = new QPropertyAnimation(effect, "opacity", group);
  fade->setDuration(ms);
  fade->setStartValue(0.0);
  fade->setEndValue(1.0);
  fade->setEasingCurve(QEasingCurve::OutCubic);
  if (slidePx != 0) {
    const QPoint end = w->pos();
    auto* slide = new QPropertyAnimation(w, "pos", group);
    slide->setDuration(ms);
    slide->setStartValue(end + QPoint(0, slidePx));
    slide->setEndValue(end);
    slide->setEasingCurve(QEasingCurve::OutCubic);
    w->move(end + QPoint(0, slidePx));
  }
  QPointer<QWidget> guard(w);
  QObject::connect(group, &QAbstractAnimation::finished, w, [guard] {
    if (guard) guard->setGraphicsEffect(nullptr);
  });
  group->start(QAbstractAnimation::DeleteWhenStopped);
}

void fadeOut(QWidget* w, int ms, std::function<void()> done) {
  if (w == nullptr || ms <= 0 || !w->isVisible()) {
    if (done) done();
    return;
  }
  auto* effect = new QGraphicsOpacityEffect(w);
  effect->setOpacity(1.0);
  w->setGraphicsEffect(effect);
  auto* a = new QPropertyAnimation(effect, "opacity", w);
  a->setDuration(ms);
  a->setStartValue(1.0);
  a->setEndValue(0.0);
  a->setEasingCurve(QEasingCurve::InCubic);
  QObject::connect(a, &QAbstractAnimation::finished, w, [done = std::move(done)] {
    if (done) done();
  });
  a->start(QAbstractAnimation::DeleteWhenStopped);
}

}  // namespace screw::shell::fx
