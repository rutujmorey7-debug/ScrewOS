#pragma once

namespace screw::motion {

/// Damped harmonic oscillator parameters. Units: mass in arbitrary units, stiffness in 1/s^2*mass.
struct SpringParams {
  double stiffness = 220.0;
  double damping = 26.0;
  double mass = 1.0;

  /// damping ratio zeta = c / (2 sqrt(k m)): < 1 bounces, 1 is critically damped, > 1 is sluggish.
  double dampingRatio() const noexcept;
  /// Builds a spring that settles in roughly `settleSeconds` with the given damping ratio
  /// (0.4..1.2 is sensible; 1.0 = no overshoot). Values are clamped to sane ranges.
  static SpringParams fromSettleTime(double settleSeconds, double dampingRatio) noexcept;
};

/// A spring-driven scalar. Integrated with fixed sub-steps (semi-implicit Euler), so results do
/// not depend on frame rate beyond sub-step rounding and the simulation stays stable for large dt.
class Spring {
 public:
  explicit Spring(double initial = 0.0, SpringParams params = {}) noexcept;

  double position() const noexcept { return position_; }
  double velocity() const noexcept { return velocity_; }
  double target() const noexcept { return target_; }

  /// Retargets without resetting velocity, so interrupted motion stays continuous.
  void setTarget(double target) noexcept { target_ = target; }
  /// Jumps to `value` with zero velocity (used when animations are disabled).
  void snapTo(double value) noexcept;
  void setParams(SpringParams p) noexcept { params_ = p; }

  /// Advances the simulation. `dtSeconds` is clamped to [0, 0.25] to survive stalls.
  void step(double dtSeconds) noexcept;

  /// Defaults suit pixel values: 0.01 px and 0.1 px/s are invisible. (The position is within about 2 %
  /// of the target after the settle time given to SpringParams::fromSettleTime; fully at rest takes ~2-3x.)
  /// True once both the distance to target and the speed are below the thresholds. Callers should
  /// then stop their timer and snapTo(target()) so the end state is exact.
  bool settled(double positionEpsilon = 0.01, double velocityEpsilon = 0.1) const noexcept;

 private:
  double position_;
  double velocity_ = 0.0;
  double target_;
  SpringParams params_;
};

}  // namespace screw::motion
