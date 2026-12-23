// Shell animations: fades run to their end state, leave no lasting effect, and do nothing when motion is off (ms <= 0).
#include <QApplication>
#include <QElapsedTimer>
#include <QGraphicsEffect>
#include <QWidget>
#include <cstdio>

#include "motion_fx.h"
#include "test_framework.h"

using namespace screw::shell;

namespace {
void ensureApp() {
  static int argc = 1;
  static char name[] = "test_motion_fx";
  static char* argv[] = {name, nullptr};
  static QApplication* a = new QApplication(argc, argv);
  (void)a;
}
void pump(int ms) {
  QElapsedTimer t;
  t.start();
  while (t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}
}  // namespace

SCREW_TEST(fx_fadeInZeroMsIsNoOp) {
  ensureApp();
  QWidget w;
  w.show();
  fx::fadeIn(&w, 0, 10);
  CHECK(w.graphicsEffect() == nullptr);
}

SCREW_TEST(fx_fadeInSlideEndsAtOriginalPositionWithoutEffect) {
  ensureApp();
  QWidget parent;  // a child, like every shell flyout and frame: top-level positions belong to the window system
  parent.resize(300, 300);
  parent.show();
  QWidget w(&parent);
  w.setGeometry(40, 50, 100, 80);
  w.show();
  fx::fadeIn(&w, 60, 14);
  CHECK(w.graphicsEffect() != nullptr);
  CHECK(w.pos() == QPoint(40, 64));  // starts offset
  pump(300);
  CHECK(w.graphicsEffect() == nullptr);
  CHECK(w.pos() == QPoint(40, 50));
}

SCREW_TEST(fx_fadeOutCallsDoneOnceAfterAnimation) {
  ensureApp();
  QWidget w;
  w.show();
  int calls = 0;
  fx::fadeOut(&w, 60, [&] { ++calls; });
  CHECK(calls == 0);
  pump(300);
  CHECK(calls == 1);
}

SCREW_TEST(fx_fadeOutImmediateWhenMotionOffOrHidden) {
  ensureApp();
  QWidget w;
  w.show();
  int calls = 0;
  fx::fadeOut(&w, 0, [&] { ++calls; });
  CHECK(calls == 1);
  QWidget hidden;
  fx::fadeOut(&hidden, 100, [&] { ++calls; });
  CHECK(calls == 2);
}
