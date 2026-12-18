#include <algorithm>
#include <set>

#include "screw/desktop/window_manager.h"
#include "test_framework.h"

using namespace screw::desktop;

namespace {
WindowManager makeWm() {
  WindowManager wm;
  wm.setScreen({0, 0, 1280, 800}, {0, 28, 1280, 700});  // top bar 28, dock 72
  return wm;
}
WindowId open(WindowManager& wm, const char* app, Rect g = {100, 100, 600, 400}) {
  WindowSpec s;
  s.appId = app;
  s.title = app;
  s.geometry = g;
  return wm.create(s);
}
}  // namespace

SCREW_TEST(wm_createFocusesAndStacksNewestOnTop) {
  auto wm = makeWm();
  const WindowId a = open(wm, "a"), b = open(wm, "b");
  CHECK(a != kNoWindow && b != kNoWindow && a != b);
  CHECK_EQ(wm.focused(), b);
  CHECK(wm.stack() == (std::vector<WindowId>{a, b}));
  CHECK(wm.focus(a));
  CHECK(wm.stack() == (std::vector<WindowId>{b, a}));
  CHECK_EQ(wm.focused(), a);
  CHECK(!wm.focus(999));
  CHECK(wm.windowsOfApp("a") == std::vector<WindowId>{a});
}

SCREW_TEST(wm_closeFocusesNextTopmostAndHandlesUnknown) {
  auto wm = makeWm();
  const WindowId a = open(wm, "a"), b = open(wm, "b"), c = open(wm, "c");
  CHECK(wm.close(c));
  CHECK_EQ(wm.focused(), b);
  CHECK(wm.close(b));
  CHECK_EQ(wm.focused(), a);
  CHECK(wm.close(a));
  CHECK_EQ(wm.focused(), kNoWindow);
  CHECK(!wm.close(a));
  CHECK(wm.all().empty());
}

SCREW_TEST(wm_minimizeRestoreKeepsPriorState) {
  auto wm = makeWm();
  const WindowId a = open(wm, "a"), b = open(wm, "b");
  CHECK(wm.toggleMaximize(b));
  CHECK(wm.minimize(b));
  CHECK_EQ(wm.find(b)->state, WindowState::Minimized);
  CHECK_EQ(wm.focused(), a);
  CHECK(wm.stack() == std::vector<WindowId>{a});
  CHECK(wm.focus(b));  // focusing a minimized window brings it back
  CHECK_EQ(wm.find(b)->state, WindowState::Maximized);  // as it was before minimizing
  CHECK(wm.find(b)->geometry == wm.workArea());
  CHECK_EQ(wm.focused(), b);
}

SCREW_TEST(wm_maximizeAndRestoreReturnToOriginalGeometry) {
  auto wm = makeWm();
  const Rect original{150, 120, 640, 420};
  const WindowId a = open(wm, "a", original);
  CHECK(wm.toggleMaximize(a));
  CHECK(wm.find(a)->geometry == wm.workArea());
  CHECK(wm.toggleMaximize(a));
  CHECK_EQ(wm.find(a)->state, WindowState::Normal);
  CHECK(wm.find(a)->geometry == original);
  // Repeated toggles never drift.
  for (int i = 0; i < 5; ++i) wm.toggleMaximize(a);
  wm.toggleMaximize(a);
  CHECK(wm.find(a)->geometry == original);
}

SCREW_TEST(wm_fullscreenCoversWholeScreenAndRestores) {
  auto wm = makeWm();
  const WindowId a = open(wm, "a");
  const Rect before = wm.find(a)->geometry;
  CHECK(wm.setFullscreen(a, true));
  CHECK(wm.find(a)->geometry == wm.fullScreenRect());
  CHECK(!wm.toggleMaximize(a));  // not while fullscreen
  CHECK(!wm.setGeometry(a, {0, 0, 10, 10}));
  CHECK(wm.setFullscreen(a, false));
  CHECK(wm.find(a)->geometry == before);
  // Fullscreen from maximized goes back to maximized.
  wm.toggleMaximize(a);
  wm.setFullscreen(a, true);
  wm.setFullscreen(a, false);
  CHECK_EQ(wm.find(a)->state, WindowState::Maximized);
  CHECK(wm.find(a)->geometry == wm.workArea());
}

SCREW_TEST(wm_snapLayoutsTileTheWorkAreaExactly) {
  auto wm = makeWm();
  const Rect w = wm.workArea();
  const Rect l = wm.snapRect(Snap::Left), r = wm.snapRect(Snap::Right);
  CHECK_EQ(l.w + r.w, w.w);  // no gap, no overlap, even for odd widths
  CHECK_EQ(r.x, l.right());
  const Rect tl = wm.snapRect(Snap::TopLeft), br = wm.snapRect(Snap::BottomRight);
  CHECK_EQ(tl.h + wm.snapRect(Snap::BottomLeft).h, w.h);
  CHECK_EQ(br.right(), w.right());
  CHECK_EQ(br.bottom(), w.bottom());
  const Rect original{200, 150, 500, 350};
  const WindowId a = open(wm, "a", original);
  CHECK(wm.snapTo(a, Snap::Left));
  CHECK(wm.find(a)->geometry == l);
  CHECK(wm.snapTo(a, Snap::BottomRight));  // snapping again keeps the free size to return to
  CHECK(wm.find(a)->geometry == br);
  CHECK(wm.restore(a));
  CHECK(wm.find(a)->geometry == original);
  CHECK_EQ(wm.find(a)->snap, Snap::None);
}

SCREW_TEST(wm_snapZonesFromPointerPosition) {
  auto wm = makeWm();
  const Rect w = wm.workArea();
  CHECK_EQ(wm.snapZoneAt(0, w.y + 300), Snap::Left);
  CHECK_EQ(wm.snapZoneAt(w.right() - 1, w.y + 300), Snap::Right);
  CHECK_EQ(wm.snapZoneAt(600, w.y), Snap::Top);
  CHECK_EQ(wm.snapZoneAt(2, w.y + 2), Snap::TopLeft);
  CHECK_EQ(wm.snapZoneAt(w.right() - 2, w.y + 2), Snap::TopRight);
  CHECK_EQ(wm.snapZoneAt(2, w.bottom() - 2), Snap::BottomLeft);
  CHECK_EQ(wm.snapZoneAt(w.right() - 2, w.bottom() - 2), Snap::BottomRight);
  CHECK_EQ(wm.snapZoneAt(600, 400), Snap::None);
}

SCREW_TEST(wm_draggingKeepsTitleBarReachable) {
  auto wm = makeWm();
  const WindowId a = open(wm, "a", {100, 100, 600, 400});
  auto d = wm.beginDrag(a, 300, 110);
  CHECK(wm.dragTo(d, 500, 300));
  CHECK_EQ(wm.find(a)->geometry.x, 500 - 200);  // grabbed one third across
  CHECK_EQ(wm.find(a)->geometry.y, 300 - 10);
  wm.dragTo(d, 100000, 100000);  // far off screen
  const Rect g = wm.find(a)->geometry;
  CHECK(g.x < wm.workArea().right());
  CHECK(g.right() > wm.workArea().x);
  CHECK(g.y <= wm.workArea().bottom() - WindowManager::kTitleBarHeight);
  wm.dragTo(d, -100000, -100000);
  CHECK(wm.find(a)->geometry.y >= wm.workArea().y);
  CHECK(wm.find(a)->geometry.right() >= 64);
}

SCREW_TEST(wm_draggingAMaximizedWindowRestoresItsSizeUnderThePointer) {
  auto wm = makeWm();
  const WindowId a = open(wm, "a", {100, 100, 600, 400});
  wm.toggleMaximize(a);
  auto d = wm.beginDrag(a, 640, 40);  // middle of the maximized title bar
  CHECK(wm.dragTo(d, 700, 200));
  const Window* w = wm.find(a);
  CHECK_EQ(w->state, WindowState::Normal);
  CHECK_EQ(w->geometry.w, 600);
  CHECK_EQ(w->geometry.h, 400);
  CHECK(w->geometry.contains(700, 200));
  CHECK_EQ(w->snap, Snap::None);
}

SCREW_TEST(wm_resizeEnforcesMinimumAndAnchorsOppositeEdge) {
  auto wm = makeWm();
  WindowSpec spec;
  spec.appId = "a";
  spec.geometry = {200, 200, 500, 400};
  spec.minWidth = 300;
  spec.minHeight = 200;
  const WindowId a = wm.create(spec);
  const Rect start = wm.find(a)->geometry;
  CHECK(wm.resize(a, start, kEdgeRight | kEdgeBottom, 100, 50));
  CHECK_EQ(wm.find(a)->geometry.w, 600);
  CHECK_EQ(wm.find(a)->geometry.h, 450);
  CHECK(wm.resize(a, start, kEdgeLeft, 100000, 0));  // shrink absurdly from the left
  CHECK_EQ(wm.find(a)->geometry.w, 300);
  CHECK_EQ(wm.find(a)->geometry.right(), start.right());  // right edge did not move
  CHECK(wm.resize(a, start, kEdgeTop, -50, -50));
  CHECK_EQ(wm.find(a)->geometry.bottom(), start.bottom());
  CHECK_EQ(wm.find(a)->geometry.h, 450);
  CHECK(wm.resize(a, start, kEdgeBottom, -100000, -100000));
  CHECK_EQ(wm.find(a)->geometry.h, 200);
}

SCREW_TEST(wm_fixedSizeWindowsCannotBeResizedMaximizedOrSnapped) {
  auto wm = makeWm();
  WindowSpec spec;
  spec.appId = "calc";
  spec.geometry = {100, 100, 320, 480};
  spec.resizable = false;
  const WindowId a = wm.create(spec);
  CHECK(!wm.resize(a, wm.find(a)->geometry, kEdgeRight, 50, 0));
  CHECK(!wm.toggleMaximize(a));
  CHECK(!wm.snapTo(a, Snap::Left));
  CHECK(wm.setGeometry(a, {300, 200, 999, 999}));  // may move, never change size
  CHECK_EQ(wm.find(a)->geometry.w, 320);
  CHECK_EQ(wm.find(a)->geometry.h, 480);
}

SCREW_TEST(wm_workspacesIsolateWindowsAndFollowFocus) {
  auto wm = makeWm();
  const WindowId a = open(wm, "a");
  CHECK(wm.addWorkspace());
  CHECK(wm.switchWorkspace(1));
  CHECK(wm.stack().empty());
  CHECK_EQ(wm.focused(), kNoWindow);
  const WindowId b = open(wm, "b");  // opens on the current workspace
  CHECK_EQ(wm.find(b)->workspace, 1);
  CHECK(wm.stack() == std::vector<WindowId>{b});
  CHECK(wm.focus(a));  // focusing a window elsewhere switches to its workspace
  CHECK_EQ(wm.currentWorkspace(), 0);
  CHECK(wm.moveToWorkspace(a, 1));
  CHECK_EQ(wm.focused(), kNoWindow);  // nothing left on workspace 0
  CHECK(!wm.moveToWorkspace(a, 7));
  CHECK(!wm.switchWorkspace(-1));
  WindowSpec bad;
  bad.workspace = 5;
  CHECK_EQ(wm.create(bad), kNoWindow);
}

SCREW_TEST(wm_removingAWorkspaceMovesItsWindowsAndShiftsIndices) {
  auto wm = makeWm();
  wm.addWorkspace();
  wm.addWorkspace();
  WindowSpec s;
  s.appId = "x";
  s.workspace = 0;
  const WindowId w0 = wm.create(s);
  s.workspace = 1;
  const WindowId w1 = wm.create(s);
  s.workspace = 2;
  const WindowId w2 = wm.create(s);
  CHECK(wm.removeWorkspace(1));
  CHECK_EQ(wm.workspaceCount(), 2);
  CHECK_EQ(wm.find(w0)->workspace, 0);
  CHECK_EQ(wm.find(w1)->workspace, 0);  // moved to the previous desktop
  CHECK_EQ(wm.find(w2)->workspace, 1);  // index shifted down
  CHECK(wm.removeWorkspace(0));
  CHECK_EQ(wm.workspaceCount(), 1);
  CHECK(!wm.removeWorkspace(0));  // never the last one
  for (const WindowId id : {w0, w1, w2}) CHECK_EQ(wm.find(id)->workspace, 0);
  for (int i = 0; i < 20; ++i) wm.addWorkspace();
  CHECK_EQ(wm.workspaceCount(), WindowManager::kMaxWorkspaces);
}

SCREW_TEST(wm_cycleFocusVisitsEveryVisibleWindowOnce) {
  auto wm = makeWm();
  const WindowId a = open(wm, "a"), b = open(wm, "b"), c = open(wm, "c");
  wm.minimize(b);
  std::vector<WindowId> seen;
  for (int i = 0; i < 4; ++i) seen.push_back(wm.cycleFocus(true));
  CHECK(std::find(seen.begin(), seen.end(), b) == seen.end());  // minimized windows are skipped
  CHECK(std::count(seen.begin(), seen.end(), a) == 2);
  CHECK(std::count(seen.begin(), seen.end(), c) == 2);
  CHECK(seen[0] != seen[1]);
  CHECK_EQ(wm.cycleFocus(false), seen[3] == a ? c : a);  // one step back lands on the other window
}

SCREW_TEST(wm_screenChangeKeepsMaximizedAndSnappedWindowsFitting) {
  auto wm = makeWm();
  const WindowId a = open(wm, "a"), b = open(wm, "b"), c = open(wm, "c", {1000, 600, 600, 400});
  wm.toggleMaximize(a);
  wm.snapTo(b, Snap::Left);
  wm.setFullscreen(c, true);
  wm.setScreen({0, 0, 1920, 1080}, {0, 28, 1920, 980});
  CHECK(wm.find(a)->geometry == wm.workArea());
  CHECK(wm.find(b)->geometry == wm.snapRect(Snap::Left));
  CHECK(wm.find(c)->geometry == wm.fullScreenRect());
  const WindowId d = open(wm, "d", {1700, 900, 500, 300});
  wm.setScreen({0, 0, 800, 600}, {0, 28, 800, 500});  // smaller screen
  CHECK(wm.find(d)->geometry.x < 800);
  CHECK(wm.find(d)->geometry.y <= 600 - WindowManager::kTitleBarHeight);
}

SCREW_TEST(wm_listenerReportsChanges) {
  auto wm = makeWm();
  std::vector<std::pair<int, WindowId>> events;
  wm.setListener([&](const WindowEvent& e) { events.emplace_back(static_cast<int>(e.kind), e.id); });
  const WindowId a = open(wm, "a");
  wm.setTitle(a, "Hello");
  wm.toggleMaximize(a);
  wm.close(a);
  auto has = [&](WindowEvent::Kind k) {
    return std::any_of(events.begin(), events.end(), [&](const auto& e) { return e.first == static_cast<int>(k) && e.second == a; });
  };
  CHECK(has(WindowEvent::Created));
  CHECK(has(WindowEvent::Focused));
  CHECK(has(WindowEvent::TitleChanged));
  CHECK(has(WindowEvent::StateChanged));
  CHECK(has(WindowEvent::GeometryChanged));
  CHECK(has(WindowEvent::Closed));
}

SCREW_TEST(wm_randomOperationsNeverBreakInvariants) {
  // Deterministic pseudo-random walk over every operation; invariants must hold after each step.
  auto wm = makeWm();
  wm.addWorkspace();
  unsigned seed = 12345;
  auto rnd = [&](unsigned n) {
    seed = seed * 1664525U + 1013904223U;
    return (seed >> 8) % n;
  };
  std::vector<WindowId> ids;
  for (int step = 0; step < 4000; ++step) {
    const WindowId id = ids.empty() ? 1 : ids[rnd(static_cast<unsigned>(ids.size()))];
    switch (rnd(14)) {
      case 0: if (ids.size() < 12) { WindowSpec s; s.appId = "r"; s.geometry = {static_cast<int>(rnd(1500)), static_cast<int>(rnd(900)), static_cast<int>(rnd(900)), static_cast<int>(rnd(700))}; const WindowId n = wm.create(s); if (n != kNoWindow) ids.push_back(n); } break;
      case 1: if (!ids.empty()) { wm.close(id); ids.erase(std::find(ids.begin(), ids.end(), id)); } break;
      case 2: wm.focus(id); break;
      case 3: wm.minimize(id); break;
      case 4: wm.restore(id); break;
      case 5: wm.toggleMaximize(id); break;
      case 6: wm.setFullscreen(id, rnd(2) == 0); break;
      case 7: wm.snapTo(id, static_cast<Snap>(rnd(8))); break;
      case 8: wm.setGeometry(id, {static_cast<int>(rnd(3000)) - 1000, static_cast<int>(rnd(3000)) - 1000, static_cast<int>(rnd(2000)) - 200, static_cast<int>(rnd(2000)) - 200}); break;
      case 9: { auto d = wm.beginDrag(id, static_cast<int>(rnd(1280)), static_cast<int>(rnd(800))); wm.dragTo(d, static_cast<int>(rnd(3000)) - 1000, static_cast<int>(rnd(3000)) - 1000); } break;
      case 10: if (const Window* w = wm.find(id)) wm.resize(id, w->geometry, rnd(16), static_cast<int>(rnd(2000)) - 1000, static_cast<int>(rnd(2000)) - 1000); break;
      case 11: wm.switchWorkspace(static_cast<int>(rnd(3))); break;
      case 12: wm.moveToWorkspace(id, static_cast<int>(rnd(3))); break;
      case 13: wm.cycleFocus(rnd(2) == 0); break;
    }
    for (const WindowId wid : wm.all()) {
      const Window* w = wm.find(wid);
      CHECK(w->geometry.w >= w->minWidth || w->state == WindowState::Fullscreen);
      CHECK(w->geometry.h >= w->minHeight || w->state == WindowState::Fullscreen);
      const bool fullscreenLike = w->state == WindowState::Fullscreen ||
                                  (w->state == WindowState::Minimized && w->stateBeforeMinimize == WindowState::Fullscreen);
      if (!fullscreenLike) {
        CHECK(w->geometry.y >= wm.workArea().y);
        CHECK(w->geometry.y <= wm.workArea().bottom() - WindowManager::kTitleBarHeight || w->geometry.y == wm.workArea().y);
        CHECK(w->geometry.right() > wm.workArea().x);
        CHECK(w->geometry.x < wm.workArea().right());
      }
      CHECK(w->workspace >= 0 && w->workspace < wm.workspaceCount());
    }
    const WindowId f = wm.focused();
    if (f != kNoWindow) {
      const Window* w = wm.find(f);
      CHECK(w != nullptr);
      CHECK(w->workspace == wm.currentWorkspace());
      CHECK(w->state != WindowState::Minimized);
    }
    const auto st = wm.stack();
    CHECK(std::set<WindowId>(st.begin(), st.end()).size() == st.size());
  }
}
