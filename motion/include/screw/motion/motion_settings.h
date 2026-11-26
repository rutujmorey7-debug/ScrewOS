#pragma once

#include <string>

#include "screw/core/config.h"
#include "screw/core/status.h"
#include "screw/motion/easing.h"
#include "screw/motion/spring.h"

namespace screw::motion {

/// Overall character of motion. Affects spring bounce and which easing curves are used.
enum class MotionStyle { Subtle, Balanced, Expressive };

/// What an animation is for. Essential motion explains a change of state (a window appearing, a
/// focus change) and is kept, shortened, under reduced motion; decorative motion is dropped.
enum class MotionRole { Essential, Decorative };

/// User-facing animation settings, stored under "motion.*" in the SCREW configuration.
struct MotionSettings {
  bool enabled = true;          ///< Master switch: when false every animation snaps to its end state.
  double speed = 1.0;           ///< Duration divisor, clamped to [0.25, 4.0] (2.0 = twice as fast).
  bool reducedMotion = false;   ///< Accessibility: no springs, bounce, parallax or large movement.
  MotionStyle style = MotionStyle::Balanced;
  bool windowAnimations = true;
  bool dockMagnification = true;
  bool dockBounce = true;
  bool dockAutoHideAnimation = true;

  static constexpr double kMinSpeed = 0.25;
  static constexpr double kMaxSpeed = 4.0;
  /// Longest fade allowed under reduced motion, in milliseconds.
  static constexpr double kReducedMotionMaxMs = 120.0;

  /// Duration to actually use for an animation designed to take `baseMs`; 0 means "do not
  /// animate, jump to the end state". Never negative, never NaN.
  double effectiveDurationMs(double baseMs, MotionRole role = MotionRole::Essential) const noexcept;

  /// Whether movement/scale/bounce is allowed at all (false when disabled or reduced).
  bool allowsSpatialMotion() const noexcept { return enabled && !reducedMotion; }
  bool windowMotion() const noexcept { return enabled && windowAnimations; }
  /// Dock effects are spatial, so they are off under reduced motion regardless of the toggles.
  bool dockMagnificationActive() const noexcept { return allowsSpatialMotion() && dockMagnification; }
  bool dockBounceActive() const noexcept { return allowsSpatialMotion() && dockBounce && style != MotionStyle::Subtle; }
  bool dockHideAnimated() const noexcept { return enabled && dockAutoHideAnimation; }

  /// Easing to use for entrances: EaseOutBack only for Expressive without reduced motion.
  Easing entranceEasing() const noexcept;
  /// Spring tuned for the style (more damping for Subtle, less for Expressive). Under reduced
  /// motion this is critically damped (no overshoot).
  SpringParams windowSpring() const noexcept;

  /// Reads "motion.*" keys; invalid or out-of-range values fall back to defaults and are listed
  /// in `warnings` (when non-null) rather than being silently accepted.
  static MotionSettings fromConfig(const core::Config& config, std::string* warnings = nullptr);
  /// Writes all keys. Returns the first failure.
  core::Status saveTo(core::Config& config) const;
};

const char* toString(MotionStyle style) noexcept;
bool parseMotionStyle(const std::string& name, MotionStyle& out) noexcept;

}  // namespace screw::motion
