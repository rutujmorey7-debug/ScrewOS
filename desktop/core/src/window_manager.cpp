#include "screw/desktop/window_manager.h"

#include <algorithm>

namespace screw::desktop {

const char* toString(WindowState s) noexcept {
  switch (s) {
    case WindowState::Normal: return "normal";
    case WindowState::Minimized: return "minimized";
    case WindowState::Maximized: return "maximized";
    case WindowState::Fullscreen: return "fullscreen";
  }
  return "?";
}
const char* toString(Snap s) noexcept {
  switch (s) {
    case Snap::None: return "none";
    case Snap::Left: return "left";
    case Snap::Right: return "right";
    case Snap::Top: return "top";
    case Snap::TopLeft: return "top-left";
    case Snap::TopRight: return "top-right";
    case Snap::BottomLeft: return "bottom-left";
    case Snap::BottomRight: return "bottom-right";
  }
  return "?";
}

WindowManager::WindowManager() = default;

void WindowManager::setScreen(const Rect& full, const Rect& work) {
  if (full.w <= 0 || full.h <= 0) return;
  full_ = full;
  work_ = (work.w > 0 && work.h > 0) ? work : full;
  for (auto& w : windows_) {  // keep maximized/snapped/fullscreen windows matching the new screen
    Rect target = w.geometry;
    if (w.state == WindowState::Fullscreen) target = full_;
    else if (w.state == WindowState::Maximized) target = snapRect(Snap::Top);
    else if (w.snap != Snap::None) target = snapRect(w.snap);
    else target = clampTitleBar(w.geometry);
    if (target != w.geometry) {
      w.geometry = target;
      fireEvent(WindowEvent::GeometryChanged, w.id);
    }
  }
}

Window* WindowManager::mut(WindowId id) {
  for (auto& w : windows_) {
    if (w.id == id) return &w;
  }
  return nullptr;
}
const Window* WindowManager::find(WindowId id) const {
  for (const auto& w : windows_) {
    if (w.id == id) return &w;
  }
  return nullptr;
}

void WindowManager::fireEvent(WindowEvent::Kind kind, WindowId id) {
  if (listener_) listener_(WindowEvent{kind, id});
}

Rect WindowManager::clampTitleBar(Rect r) const {
  // The title bar must stay grabbable: at least 64 px horizontally, fully vertically inside the work area.
  const int keep = 64;
  r.y = std::max(work_.y, std::min(r.y, work_.bottom() - kTitleBarHeight));
  r.x = std::max(work_.x - r.w + keep, std::min(r.x, work_.right() - keep));
  return r;
}

WindowId WindowManager::create(const WindowSpec& spec) {
  if (spec.workspace >= workspaces_) return kNoWindow;
  Window w;
  w.id = nextId_++;
  w.appId = spec.appId;
  w.title = spec.title;
  w.minWidth = std::max(1, spec.minWidth);
  w.minHeight = std::max(1, spec.minHeight);
  w.resizable = spec.resizable;
  w.workspace = spec.workspace < 0 ? current_ : spec.workspace;
  Rect g = spec.geometry;
  g.w = std::max(g.w, w.minWidth);
  g.h = std::max(g.h, w.minHeight);
  g.w = std::min(g.w, work_.w);
  g.h = std::min(g.h, work_.h);
  w.geometry = w.normalGeometry = clampTitleBar(g);
  windows_.push_back(w);
  zorder_.push_back(w.id);
  fireEvent(WindowEvent::Created, w.id);
  if (w.workspace == current_) focus(w.id);
  return w.id;
}

bool WindowManager::close(WindowId id) {
  const auto it = std::find_if(windows_.begin(), windows_.end(), [&](const Window& w) { return w.id == id; });
  if (it == windows_.end()) return false;
  const int ws = it->workspace;
  windows_.erase(it);
  zorder_.erase(std::remove(zorder_.begin(), zorder_.end(), id), zorder_.end());
  fireEvent(WindowEvent::Closed, id);
  if (focused_ == id) {
    focused_ = kNoWindow;
    if (ws == current_) focusTopmostOnCurrentWorkspace();
    else fireEvent(WindowEvent::Focused, kNoWindow);
  }
  return true;
}

std::vector<WindowId> WindowManager::all() const {
  std::vector<WindowId> ids;
  for (const auto& w : windows_) ids.push_back(w.id);
  return ids;
}
std::vector<WindowId> WindowManager::windowsOfApp(const std::string& appId) const {
  std::vector<WindowId> ids;
  for (const auto& w : windows_) {
    if (w.appId == appId) ids.push_back(w.id);
  }
  return ids;
}
bool WindowManager::setTitle(WindowId id, const std::string& title) {
  Window* w = mut(id);
  if (w == nullptr) return false;
  if (w->title != title) {
    w->title = title;
    fireEvent(WindowEvent::TitleChanged, id);
  }
  return true;
}

std::vector<WindowId> WindowManager::stack() const {
  std::vector<WindowId> out;
  for (const WindowId id : zorder_) {
    const Window* w = find(id);
    if (w != nullptr && w->workspace == current_ && w->state != WindowState::Minimized) out.push_back(id);
  }
  return out;
}

void WindowManager::raise(WindowId id) {
  zorder_.erase(std::remove(zorder_.begin(), zorder_.end(), id), zorder_.end());
  zorder_.push_back(id);
}

void WindowManager::focusTopmostOnCurrentWorkspace() {
  const auto s = stack();
  if (s.empty()) {
    if (focused_ != kNoWindow) {
      focused_ = kNoWindow;
      fireEvent(WindowEvent::Focused, kNoWindow);
    }
    return;
  }
  focus(s.back());
}

bool WindowManager::focus(WindowId id) {
  Window* w = mut(id);
  if (w == nullptr) return false;
  if (w->workspace != current_) switchWorkspace(w->workspace);
  if (w->state == WindowState::Minimized) restore(id);
  raise(id);
  if (focused_ != id) {
    focused_ = id;
    fireEvent(WindowEvent::Focused, id);
  }
  return true;
}

WindowId WindowManager::cycleFocus(bool forward) {
  const auto s = stack();
  if (s.size() < 2) return focused_;
  // Raising reorders the stack, so cycle by position in a stable (creation) order instead.
  std::vector<WindowId> order;
  for (const auto& w : windows_) {
    if (std::find(s.begin(), s.end(), w.id) != s.end()) order.push_back(w.id);
  }
  std::size_t index = static_cast<std::size_t>(std::find(order.begin(), order.end(), focused_) - order.begin());
  if (index >= order.size()) index = 0;
  index = forward ? (index + 1) % order.size() : (index + order.size() - 1) % order.size();
  focus(order[index]);
  return focused_;
}

void WindowManager::freeFromSnap(Window& w) {
  w.snap = Snap::None;
  if (w.state == WindowState::Maximized) w.state = WindowState::Normal;
}

bool WindowManager::minimize(WindowId id) {
  Window* w = mut(id);
  if (w == nullptr) return false;
  if (w->state == WindowState::Minimized) return true;
  w->stateBeforeMinimize = w->state;
  w->state = WindowState::Minimized;
  fireEvent(WindowEvent::StateChanged, id);
  if (focused_ == id) {
    focused_ = kNoWindow;
    focusTopmostOnCurrentWorkspace();
  }
  return true;
}

bool WindowManager::restore(WindowId id) {
  Window* w = mut(id);
  if (w == nullptr) return false;
  switch (w->state) {
    case WindowState::Minimized:
      w->state = w->stateBeforeMinimize == WindowState::Minimized ? WindowState::Normal : w->stateBeforeMinimize;
      raise(id);
      break;
    case WindowState::Fullscreen:
      w->state = w->stateBeforeFullscreen;
      w->geometry = w->state == WindowState::Maximized ? snapRect(Snap::Top) : (w->snap != Snap::None ? snapRect(w->snap) : w->normalGeometry);
      break;
    case WindowState::Maximized:
      w->state = WindowState::Normal;
      w->snap = Snap::None;
      w->geometry = clampTitleBar(w->normalGeometry);
      break;
    case WindowState::Normal:
      if (w->snap == Snap::None) return true;
      w->snap = Snap::None;
      w->geometry = clampTitleBar(w->normalGeometry);
      break;
  }
  fireEvent(WindowEvent::StateChanged, id);
  fireEvent(WindowEvent::GeometryChanged, id);
  return true;
}

bool WindowManager::toggleMaximize(WindowId id) {
  Window* w = mut(id);
  if (w == nullptr) return false;
  if (w->state == WindowState::Maximized) return restore(id);
  if (!w->resizable || w->state == WindowState::Fullscreen) return false;
  if (w->state == WindowState::Minimized) restore(id);
  if (w->snap == Snap::None) w->normalGeometry = w->geometry;
  w->state = WindowState::Maximized;
  w->snap = Snap::None;
  w->geometry = snapRect(Snap::Top);
  fireEvent(WindowEvent::StateChanged, id);
  fireEvent(WindowEvent::GeometryChanged, id);
  return true;
}

bool WindowManager::setFullscreen(WindowId id, bool on) {
  Window* w = mut(id);
  if (w == nullptr) return false;
  if (on) {
    if (w->state == WindowState::Fullscreen) return true;
    if (w->state == WindowState::Minimized) restore(id);
    if (w->state == WindowState::Normal && w->snap == Snap::None) w->normalGeometry = w->geometry;
    w->stateBeforeFullscreen = w->state;
    w->state = WindowState::Fullscreen;
    w->geometry = full_;
    raise(id);
    fireEvent(WindowEvent::StateChanged, id);
    fireEvent(WindowEvent::GeometryChanged, id);
    return true;
  }
  if (w->state != WindowState::Fullscreen) return true;
  return restore(id);
}

Rect WindowManager::snapRect(Snap snap) const {
  const Rect& a = work_;
  const int hw = a.w / 2, hh = a.h / 2;
  switch (snap) {
    case Snap::None: return a;
    case Snap::Top: return a;
    case Snap::Left: return {a.x, a.y, hw, a.h};
    case Snap::Right: return {a.x + hw, a.y, a.w - hw, a.h};
    case Snap::TopLeft: return {a.x, a.y, hw, hh};
    case Snap::TopRight: return {a.x + hw, a.y, a.w - hw, hh};
    case Snap::BottomLeft: return {a.x, a.y + hh, hw, a.h - hh};
    case Snap::BottomRight: return {a.x + hw, a.y + hh, a.w - hw, a.h - hh};
  }
  return a;
}

Snap WindowManager::snapZoneAt(int px, int py) const {
  const Rect& a = work_;
  const bool left = px < a.x + kSnapEdge, right = px >= a.right() - kSnapEdge;
  const bool top = py < a.y + kSnapEdge, bottom = py >= a.bottom() - kSnapEdge;
  const bool nearLeft = px < a.x + kSnapCorner, nearRight = px >= a.right() - kSnapCorner;
  const bool nearTop = py < a.y + kSnapCorner, nearBottom = py >= a.bottom() - kSnapCorner;
  if ((left && nearTop) || (top && nearLeft)) return Snap::TopLeft;
  if ((right && nearTop) || (top && nearRight)) return Snap::TopRight;
  if ((left && nearBottom) || (bottom && nearLeft)) return Snap::BottomLeft;
  if ((right && nearBottom) || (bottom && nearRight)) return Snap::BottomRight;
  if (left) return Snap::Left;
  if (right) return Snap::Right;
  if (top) return Snap::Top;
  return Snap::None;
}

bool WindowManager::snapTo(WindowId id, Snap snap) {
  Window* w = mut(id);
  if (w == nullptr || !w->resizable) return false;
  if (snap == Snap::None) return restore(id);
  if (snap == Snap::Top) return toggleMaximize(id) || (w->state == WindowState::Maximized);
  if (w->state == WindowState::Fullscreen) return false;
  if (w->state == WindowState::Minimized) restore(id);
  if (w->state == WindowState::Normal && w->snap == Snap::None) w->normalGeometry = w->geometry;
  w->state = WindowState::Normal;
  w->snap = snap;
  w->geometry = snapRect(snap);
  fireEvent(WindowEvent::StateChanged, id);
  fireEvent(WindowEvent::GeometryChanged, id);
  return true;
}

bool WindowManager::setGeometry(WindowId id, Rect g) {
  Window* w = mut(id);
  if (w == nullptr || w->state == WindowState::Fullscreen) return false;
  if (!w->resizable) {
    g.w = w->geometry.w;
    g.h = w->geometry.h;
  }
  g.w = std::max(g.w, w->minWidth);
  g.h = std::max(g.h, w->minHeight);
  freeFromSnap(*w);
  w->geometry = w->normalGeometry = clampTitleBar(g);
  fireEvent(WindowEvent::GeometryChanged, id);
  return true;
}

DragState WindowManager::beginDrag(WindowId id, int pointerX, int pointerY) const {
  DragState d;
  const Window* w = find(id);
  if (w == nullptr) return d;
  d.id = id;
  d.grabFraction = w->geometry.w > 0 ? std::clamp(static_cast<double>(pointerX - w->geometry.x) / w->geometry.w, 0.0, 1.0) : 0.5;
  d.grabOffsetY = std::clamp(pointerY - w->geometry.y, 0, kTitleBarHeight - 1);
  return d;
}

bool WindowManager::dragTo(const DragState& drag, int px, int py) {
  Window* w = mut(drag.id);
  if (w == nullptr || w->state == WindowState::Fullscreen || w->state == WindowState::Minimized) return false;
  Rect g = w->geometry;
  if (w->state == WindowState::Maximized || w->snap != Snap::None) {
    g.w = w->normalGeometry.w;
    g.h = w->normalGeometry.h;
    freeFromSnap(*w);
    w->state = WindowState::Normal;
    fireEvent(WindowEvent::StateChanged, w->id);
  }
  g.x = px - static_cast<int>(drag.grabFraction * g.w);
  g.y = py - drag.grabOffsetY;
  w->geometry = w->normalGeometry = clampTitleBar(g);
  fireEvent(WindowEvent::GeometryChanged, w->id);
  return true;
}

bool WindowManager::resize(WindowId id, const Rect& start, unsigned edges, int dx, int dy) {
  Window* w = mut(id);
  if (w == nullptr || !w->resizable || w->state == WindowState::Fullscreen) return false;
  Rect g = start;
  if (edges & kEdgeRight) g.w = start.w + dx;
  if (edges & kEdgeBottom) g.h = start.h + dy;
  if (edges & kEdgeLeft) {
    g.w = start.w - dx;
    if (g.w < w->minWidth) g.w = w->minWidth;
    g.x = start.right() - g.w;  // the opposite edge stays put
  }
  if (edges & kEdgeTop) {
    g.h = start.h - dy;
    if (g.h < w->minHeight) g.h = w->minHeight;
    g.y = start.bottom() - g.h;
  }
  g.w = std::max(g.w, w->minWidth);
  g.h = std::max(g.h, w->minHeight);
  freeFromSnap(*w);
  w->geometry = w->normalGeometry = clampTitleBar(g);
  fireEvent(WindowEvent::GeometryChanged, id);
  return true;
}

bool WindowManager::addWorkspace() {
  if (workspaces_ >= kMaxWorkspaces) return false;
  ++workspaces_;
  fireEvent(WindowEvent::WorkspaceCountChanged, kNoWindow);
  return true;
}

bool WindowManager::removeWorkspace(int index) {
  if (workspaces_ < 2 || index < 0 || index >= workspaces_) return false;
  const int target = index == 0 ? 0 : index - 1;
  for (auto& w : windows_) {
    if (w.workspace == index) {
      w.workspace = target;
      fireEvent(WindowEvent::WorkspaceChanged, w.id);
    }
  }
  for (auto& w : windows_) {
    if (w.workspace > index) --w.workspace;
  }
  --workspaces_;
  const int wasCurrent = current_;
  if (current_ > index || current_ >= workspaces_) --current_;
  if (current_ < 0) current_ = 0;
  fireEvent(WindowEvent::WorkspaceCountChanged, kNoWindow);
  if (wasCurrent == index || current_ != wasCurrent) {
    focused_ = kNoWindow;
    fireEvent(WindowEvent::CurrentWorkspaceChanged, kNoWindow);
    focusTopmostOnCurrentWorkspace();
  }
  return true;
}

bool WindowManager::switchWorkspace(int index) {
  if (index < 0 || index >= workspaces_) return false;
  if (index == current_) return true;
  current_ = index;
  focused_ = kNoWindow;
  fireEvent(WindowEvent::CurrentWorkspaceChanged, kNoWindow);
  focusTopmostOnCurrentWorkspace();
  return true;
}

bool WindowManager::moveToWorkspace(WindowId id, int index) {
  Window* w = mut(id);
  if (w == nullptr || index < 0 || index >= workspaces_) return false;
  if (w->workspace == index) return true;
  w->workspace = index;
  fireEvent(WindowEvent::WorkspaceChanged, id);
  if (focused_ == id && index != current_) {
    focused_ = kNoWindow;
    focusTopmostOnCurrentWorkspace();
  }
  return true;
}

}  // namespace screw::desktop
