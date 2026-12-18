#pragma once

#include <string_view>

namespace screw::motion {

/// Easing curves mapping progress t in [0,1] to eased progress. Inputs outside [0,1] are clamped.
enum class Easing {
  Linear,
  EaseOutCubic,    ///< Default for most UI: fast start, gentle landing.
  EaseInOutCubic,
  EaseOutExpo,
  EaseInOutQuart,
  EaseOutBack,     ///< Slight overshoot (about 10 %); skipped under reduced motion.
  Standard         ///< cubic-bezier(0.2, 0, 0, 1): the Material/"emphasized decelerate" feel.
};

double ease(Easing easing, double t) noexcept;

/// CSS-style cubic Bézier timing function with control points (x1,y1) and (x2,y2); x values are
/// clamped to [0,1] so the curve stays a function of time. Solved numerically (Newton, then bisection).
double cubicBezier(double x1, double y1, double x2, double y2, double t) noexcept;

const char* toString(Easing easing) noexcept;
/// Parses names produced by toString(); returns false and leaves `out` unchanged otherwise.
bool parseEasing(std::string_view name, Easing& out) noexcept;

}  // namespace screw::motion
