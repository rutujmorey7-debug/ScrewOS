#include "screw/motion/easing.h"

#include <algorithm>
#include <cmath>

namespace screw::motion {

namespace {
double clamp01(double t) noexcept { return std::isnan(t) ? 0.0 : std::min(1.0, std::max(0.0, t)); }
}  // namespace

double cubicBezier(double x1, double y1, double x2, double y2, double t) noexcept {
  x1 = clamp01(x1);
  x2 = clamp01(x2);
  t = clamp01(t);
  if (t == 0.0 || t == 1.0) return t;
  const auto bez = [](double a, double b, double s) {
    const double u = 1.0 - s;
    return 3.0 * u * u * s * a + 3.0 * u * s * s * b + s * s * s;
  };
  const auto dbez = [](double a, double b, double s) {
    const double u = 1.0 - s;
    return 3.0 * u * u * a + 6.0 * u * s * (b - a) + 3.0 * s * s * (1.0 - b);
  };
  double s = t;  // Newton from the identity guess
  for (int i = 0; i < 8; ++i) {
    const double err = bez(x1, x2, s) - t;
    if (std::fabs(err) < 1e-9) return bez(y1, y2, s);
    const double d = dbez(x1, x2, s);
    if (std::fabs(d) < 1e-6) break;
    s -= err / d;
  }
  double lo = 0.0, hi = 1.0;  // fall back to bisection (x(s) is monotonic for x1,x2 in [0,1])
  s = t;
  for (int i = 0; i < 60; ++i) {
    const double x = bez(x1, x2, s);
    if (std::fabs(x - t) < 1e-9) break;
    (x < t ? lo : hi) = s;
    s = 0.5 * (lo + hi);
  }
  return bez(y1, y2, s);
}

double ease(Easing easing, double t) noexcept {
  t = clamp01(t);
  switch (easing) {
    case Easing::Linear:
      return t;
    case Easing::EaseOutCubic:
      return 1.0 - std::pow(1.0 - t, 3.0);
    case Easing::EaseInOutCubic:
      return t < 0.5 ? 4.0 * t * t * t : 1.0 - std::pow(-2.0 * t + 2.0, 3.0) / 2.0;
    case Easing::EaseOutExpo:
      return t >= 1.0 ? 1.0 : 1.0 - std::pow(2.0, -10.0 * t);
    case Easing::EaseInOutQuart:
      return t < 0.5 ? 8.0 * t * t * t * t : 1.0 - std::pow(-2.0 * t + 2.0, 4.0) / 2.0;
    case Easing::EaseOutBack: {
      const double c1 = 1.20158, c3 = c1 + 1.0;  // peak overshoot ~ 10 %
      return 1.0 + c3 * std::pow(t - 1.0, 3.0) + c1 * std::pow(t - 1.0, 2.0);
    }
    case Easing::Standard:
      return cubicBezier(0.2, 0.0, 0.0, 1.0, t);
  }
  return t;
}

const char* toString(Easing e) noexcept {
  switch (e) {
    case Easing::Linear: return "linear";
    case Easing::EaseOutCubic: return "ease-out-cubic";
    case Easing::EaseInOutCubic: return "ease-in-out-cubic";
    case Easing::EaseOutExpo: return "ease-out-expo";
    case Easing::EaseInOutQuart: return "ease-in-out-quart";
    case Easing::EaseOutBack: return "ease-out-back";
    case Easing::Standard: return "standard";
  }
  return "linear";
}

bool parseEasing(std::string_view name, Easing& out) noexcept {
  for (const Easing e : {Easing::Linear, Easing::EaseOutCubic, Easing::EaseInOutCubic, Easing::EaseOutExpo,
                         Easing::EaseInOutQuart, Easing::EaseOutBack, Easing::Standard}) {
    if (name == toString(e)) {
      out = e;
      return true;
    }
  }
  return false;
}

}  // namespace screw::motion
