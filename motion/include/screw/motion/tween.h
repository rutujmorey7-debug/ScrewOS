#pragma once

#include "screw/motion/easing.h"

namespace screw::motion {

/// A time-based interpolation from `from` to `to`. Driven by the caller's clock (advance(dt)),
/// so it is deterministic and testable; the UI layer feeds it frame deltas.
class Tween {
 public:
  Tween() = default;
  /// `durationMs <= 0` makes the tween complete immediately at `to`.
  Tween(double from, double to, double durationMs, Easing easing = Easing::Standard) noexcept;

  void advance(double dtMs) noexcept;
  double value() const noexcept;
  bool finished() const noexcept { return elapsed_ >= duration_; }
  double progress() const noexcept { return duration_ <= 0.0 ? 1.0 : elapsed_ / duration_; }

  /// Starts a new tween from the *current* value, so interrupting an animation never jumps.
  void retarget(double to, double durationMs, Easing easing) noexcept;

 private:
  double from_ = 0.0;
  double to_ = 0.0;
  double duration_ = 0.0;
  double elapsed_ = 0.0;
  Easing easing_ = Easing::Standard;
};

}  // namespace screw::motion
