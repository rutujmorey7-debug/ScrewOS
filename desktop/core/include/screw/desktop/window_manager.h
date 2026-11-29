#pragma once

#include <cstdint>
#include <functional>
#include <ostream>
#include <string>
#include <vector>

namespace screw::desktop {

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  int right() const noexcept { return x + w; }
  int bottom() const noexcept { return y + h; }
  bool contains(int px, int py) const noexcept { return px >= x && px < right() && py >= y && py < bottom(); }
  bool operator==(const Rect& o) const noexcept { return x == o.x && y == o.y && w == o.w && h == o.h; }
  bool operator!=(const Rect& o) const noexcept { return !(*this == o); }
};

using WindowId = std::uint32_t;
constexpr WindowId kNoWindow = 0;

enum class WindowState { Normal, Minimized, Maximized, Fullscreen };
enum class Snap { None, Left, Right, Top, TopLeft, TopRight, BottomLeft, BottomRight };
const char* toString(WindowState state) noexcept;
const char* toString(Snap snap) noexcept;
inline std::ostream& operator<<(std::ostream& o, WindowState s) { return o << toString(s); }
inline std::ostream& operator<<(std::ostream& o, Snap s) { return o << toString(s); }

/// Bit mask of the edges being dragged in a resize.
enum Edge : unsigned { kEdgeLeft = 1, kEdgeRight = 2, kEdgeTop = 4, kEdgeBottom = 8 };

struct WindowSpec {
  std::string appId;
  std::string title;
  Rect geometry{80, 80, 800, 520};
  int minWidth = 240;
  int minHeight = 160;
  bool resizable = true;
  int workspace = -1;  ///< -1 = the current workspace.
};

struct Window {
  WindowId id = kNoWindow;
  std::string appId;
  std::string title;
  Rect geometry;        ///< What is shown now (full-screen/maximized/snapped rectangle, or the free one).
  Rect normalGeometry;  ///< The free-floating rectangle to return to.
  WindowState state = WindowState::Normal;
  WindowState stateBeforeMinimize = WindowState::Normal;
  WindowState stateBeforeFullscreen = WindowState::Normal;
  Snap snap = Snap::None;
  int minWidth = 240, minHeight = 160;
  bool resizable = true;
  int workspace = 0;
};

struct DragState {
  WindowId id = kNoWindow;
  double grabFraction = 0.5;  ///< Horizontal position of the pointer within the window when the drag began.
  int grabOffsetY = 0;
};

struct WindowEvent {
  enum Kind { Created, Closed, Focused, GeometryChanged, StateChanged, TitleChanged, WorkspaceChanged,
    CurrentWorkspaceChanged,  ///< The visible desktop changed (id = kNoWindow).
    WorkspaceCountChanged     ///< Desktops were added or removed (id = kNoWindow).
  } kind;
  WindowId id;
};

/// The desktop's window model: stacking, focus, minimize/maximize/fullscreen, snapping, resizing and
/// virtual desktops. It is pure logic (no toolkit), so the rules are unit-tested; the Qt shell only
/// draws the result and feeds pointer input in. Every operation returns false for unknown ids and
/// never leaves a window with a size below its minimum or a title bar that cannot be reached.
class WindowManager {
 public:
  static constexpr int kTitleBarHeight = 32;
  static constexpr int kSnapEdge = 8;      ///< Pointer distance from a screen edge that triggers a snap.
  static constexpr int kSnapCorner = 48;   ///< Distance from a corner that selects a quarter.
  static constexpr int kMaxWorkspaces = 16;

  WindowManager();

  /// `full` is the whole screen, `work` the part not covered by the top bar and dock.
  void setScreen(const Rect& full, const Rect& work);
  const Rect& fullScreenRect() const noexcept { return full_; }
  const Rect& workArea() const noexcept { return work_; }
  void setListener(std::function<void(const WindowEvent&)> listener) { listener_ = std::move(listener); }

  WindowId create(const WindowSpec& spec);
  bool close(WindowId id);
  const Window* find(WindowId id) const;
  std::vector<WindowId> all() const;                          ///< Creation order.
  std::vector<WindowId> windowsOfApp(const std::string& appId) const;
  bool setTitle(WindowId id, const std::string& title);

  // Focus and stacking
  WindowId focused() const noexcept { return focused_; }
  bool focus(WindowId id);              ///< Raises; restores if minimized; switches workspace if needed.
  WindowId cycleFocus(bool forward);    ///< Alt-Tab style over this workspace's non-minimized windows.
  /// Visible (non-minimized) windows of the current workspace, bottom to top.
  std::vector<WindowId> stack() const;

  // State
  bool minimize(WindowId id);
  bool restore(WindowId id);            ///< From minimized, maximized, snapped or fullscreen to the previous state.
  bool toggleMaximize(WindowId id);
  bool setFullscreen(WindowId id, bool on);
  bool snapTo(WindowId id, Snap snap);
  Rect snapRect(Snap snap) const;
  /// Which snap zone a pointer at (px, py) selects while dragging a window, or Snap::None.
  Snap snapZoneAt(int px, int py) const;

  // Geometry
  bool setGeometry(WindowId id, Rect geometry);   ///< Frees the window from maximize/snap; enforces minimum size.
  DragState beginDrag(WindowId id, int pointerX, int pointerY) const;
  /// Moves while dragging. A maximized or snapped window first returns to its free size under the
  /// pointer. The title bar stays reachable inside the work area.
  bool dragTo(const DragState& drag, int pointerX, int pointerY);
  /// Resizes from `startGeometry` by (dx, dy) on the given edges (not for fixed-size windows).
  bool resize(WindowId id, const Rect& startGeometry, unsigned edges, int dx, int dy);

  // Virtual desktops
  int workspaceCount() const noexcept { return workspaces_; }
  int currentWorkspace() const noexcept { return current_; }
  bool addWorkspace();
  bool removeWorkspace(int index);      ///< Needs at least two; its windows move to the previous one.
  bool switchWorkspace(int index);
  bool moveToWorkspace(WindowId id, int index);

 private:
  Window* mut(WindowId id);
  void fireEvent(WindowEvent::Kind kind, WindowId id);
  Rect clampTitleBar(Rect r) const;
  void freeFromSnap(Window& w);
  void focusTopmostOnCurrentWorkspace();
  void raise(WindowId id);

  Rect full_{0, 0, 1280, 800};
  Rect work_{0, 0, 1280, 800};
  std::vector<Window> windows_;       // creation order
  std::vector<WindowId> zorder_;      // bottom -> top, all workspaces
  WindowId focused_ = kNoWindow;
  WindowId nextId_ = 1;
  int workspaces_ = 1;
  int current_ = 0;
  std::function<void(const WindowEvent&)> listener_;
};

}  // namespace screw::desktop
