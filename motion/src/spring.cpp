#include "screw/motion/spring.h"

#include <algorithm>
#include <cmath>

namespace screw::motion {

double SpringParams::dampingRatio() const noexcept {
  const double denom = 2.0 * std::sqrt(stiffness * mass);
  return denom > 0.0 ? damping / denom : 1.0;
}

SpringParams SpringParams::fromSettleTime(double settleSeconds, double ratio) noexcept {
  settleSeconds = std::min(5.0, std::max(0.05, std::isnan(settleSeconds) ? 0.3 : settleSeconds));
  ratio = std::min(2.0, std::max(0.2, std::isnan(ratio) ? 1.0 : ratio));
  // Calibrate numerically: time scales as 1/omega0, so simulate a unit spring (omega0 = 1) once,
  // find the last moment it is more than 2 % from the target, and rescale to the requested time.
  Spring unit(0.0, SpringParams{1.0, 2.0 * ratio, 1.0});
  unit.setTarget(1.0);
  double lastOutside = 0.0;
  constexpr double kDt = 1.0 / 200.0;
  for (int i = 1; i <= 200 * 60; ++i) {  // up to 60 time units; heavily overdamped springs are capped
    unit.step(kDt);
    if (std::fabs(unit.position() - 1.0) > 0.02) lastOutside = i * kDt;
  }
  const double omega0 = std::max(lastOutside, 0.1) / settleSeconds;
  SpringParams p;
  p.mass = 1.0;
  p.stiffness = omega0 * omega0;
  p.damping = 2.0 * ratio * omega0;
  return p;
}

Spring::Spring(double initial, SpringParams params) noexcept : position_(initial), target_(initial), params_(params) {}

void Spring::snapTo(double value) noexcept {
  position_ = target_ = value;
  velocity_ = 0.0;
}

void Spring::step(double dt) noexcept {
  if (!(dt > 0.0)) return;  // also rejects NaN
  dt = std::min(dt, 0.25);
  constexpr double kMaxSub = 1.0 / 240.0;
  const int steps = std::max(1, static_cast<int>(std::ceil(dt / kMaxSub)));
  const double h = dt / steps;
  const double mass = params_.mass > 0.0 ? params_.mass : 1.0;
  for (int i = 0; i < steps; ++i) {
    const double force = -params_.stiffness * (position_ - target_) - params_.damping * velocity_;
    velocity_ += (force / mass) * h;  // semi-implicit: update velocity first
    position_ += velocity_ * h;
  }
  if (settled(1e-6, 1e-6)) {  // exact rest only; UI code decides when "visually settled" via settled()
    position_ = target_;
    velocity_ = 0.0;
  }
}

bool Spring::settled(double posEps, double velEps) const noexcept {
  return std::fabs(position_ - target_) <= posEps && std::fabs(velocity_) <= velEps;
}

}  // namespace screw::motion
