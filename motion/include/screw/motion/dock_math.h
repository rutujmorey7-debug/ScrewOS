#pragma once

#include <vector>

namespace screw::motion {

struct DockMagnification {
  double baseSize = 48.0;      ///< Icon size at rest, in pixels.
  double maxScale = 1.7;       ///< Scale at the pointer; clamped to [1, 3].
  double radius = 120.0;       ///< Distance (px) over which magnification fades to 1; min 1.
  double spacing = 8.0;        ///< Gap between icons.
};

/// Scale factor for an icon whose centre is `distance` pixels from the pointer: a cosine falloff
/// from maxScale (distance 0) to 1 (distance >= radius). Smooth, symmetric, never below 1.
double magnificationScale(double distance, const DockMagnification& m) noexcept;

struct DockItemLayout {
  double x = 0.0;     ///< Left edge, relative to the dock's left content edge.
  double size = 0.0;  ///< Magnified size.
  double center() const noexcept { return x + size / 2.0; }
};

/// Lays `count` icons out in a row. With `pointerX` (same coordinate space as the row, i.e.
/// relative to the left edge of the *unmagnified* row) icons grow around the pointer; the row is
/// re-centred so that the icon under the pointer stays under it (the usual "dock" behaviour).
/// With no pointer (nullptr semantics: pass `hasPointer=false`) sizes equal baseSize.
std::vector<DockItemLayout> layoutDock(int count, const DockMagnification& m, bool hasPointer, double pointerX);

/// Total width of a laid-out row, including inter-icon spacing.
double dockWidth(const std::vector<DockItemLayout>& items, const DockMagnification& m) noexcept;

}  // namespace screw::motion
