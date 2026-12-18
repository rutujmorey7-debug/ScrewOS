#include "screw/motion/tween.h"

#include <cmath>

namespace screw::motion {

Tween::Tween(double from, double to, double durationMs, Easing easing) noexcept
    : from_(from), to_(to), duration_(durationMs > 0.0 ? durationMs : 0.0), elapsed_(0.0), easing_(easing) {}

void Tween::advance(double dtMs) noexcept {
  if (!(dtMs > 0.0)) return;
  elapsed_ += dtMs;
  if (elapsed_ > duration_) elapsed_ = duration_;
}

double Tween::value() const noexcept {
  if (duration_ <= 0.0 || elapsed_ >= duration_) return to_;
  return from_ + (to_ - from_) * ease(easing_, elapsed_ / duration_);
}

void Tween::retarget(double to, double durationMs, Easing easing) noexcept {
  const double current = value();
  *this = Tween(current, to, durationMs, easing);
}

}  // namespace screw::motion
