#include "screw/motion/motion_settings.h"

#include <algorithm>
#include <cmath>

namespace screw::motion {

const char* toString(MotionStyle s) noexcept {
  switch (s) {
    case MotionStyle::Subtle: return "subtle";
    case MotionStyle::Balanced: return "balanced";
    case MotionStyle::Expressive: return "expressive";
  }
  return "balanced";
}

bool parseMotionStyle(const std::string& name, MotionStyle& out) noexcept {
  for (const auto s : {MotionStyle::Subtle, MotionStyle::Balanced, MotionStyle::Expressive}) {
    if (name == toString(s)) {
      out = s;
      return true;
    }
  }
  return false;
}

double MotionSettings::effectiveDurationMs(double baseMs, MotionRole role) const noexcept {
  if (!enabled || !(baseMs > 0.0)) return 0.0;  // NaN and negatives also land here
  if (reducedMotion) {
    if (role == MotionRole::Decorative) return 0.0;
    return std::min(baseMs, kReducedMotionMaxMs);
  }
  const double s = std::min(kMaxSpeed, std::max(kMinSpeed, std::isnan(speed) ? 1.0 : speed));
  return baseMs / s;
}

Easing MotionSettings::entranceEasing() const noexcept {
  if (reducedMotion) return Easing::EaseOutCubic;
  return style == MotionStyle::Expressive ? Easing::EaseOutBack : Easing::Standard;
}

SpringParams MotionSettings::windowSpring() const noexcept {
  if (reducedMotion) return SpringParams::fromSettleTime(0.15, 1.0);
  switch (style) {
    case MotionStyle::Subtle: return SpringParams::fromSettleTime(0.30, 1.0);
    case MotionStyle::Balanced: return SpringParams::fromSettleTime(0.38, 0.8);
    case MotionStyle::Expressive: return SpringParams::fromSettleTime(0.50, 0.55);
  }
  return {};
}

MotionSettings MotionSettings::fromConfig(const core::Config& config, std::string* warnings) {
  MotionSettings s;
  const auto warn = [&](const std::string& message) {
    if (warnings != nullptr) *warnings += message + "\n";
  };
  const auto readBool = [&](const char* key, bool& field) {
    if (const auto raw = config.get(key)) {
      if (*raw == "true" || *raw == "false") {
        field = *raw == "true";
      } else {
        warn(std::string(key) + ": expected true/false, got '" + *raw + "'; using default");
      }
    }
  };
  readBool("motion.enabled", s.enabled);
  readBool("motion.reduced", s.reducedMotion);
  readBool("motion.window_animations", s.windowAnimations);
  readBool("motion.dock_magnification", s.dockMagnification);
  readBool("motion.dock_bounce", s.dockBounce);
  readBool("motion.dock_autohide_animation", s.dockAutoHideAnimation);
  if (const auto raw = config.get("motion.speed")) {
    char* end = nullptr;
    const double v = std::strtod(raw->c_str(), &end);
    if (end != raw->c_str() && *end == '\0' && std::isfinite(v) && v >= kMinSpeed && v <= kMaxSpeed) {
      s.speed = v;
    } else {
      warn("motion.speed: '" + *raw + "' is not a number between 0.25 and 4; using 1.0");
    }
  }
  if (const auto raw = config.get("motion.style")) {
    if (!parseMotionStyle(*raw, s.style)) warn("motion.style: unknown style '" + *raw + "'; using balanced");
  }
  return s;
}

core::Status MotionSettings::saveTo(core::Config& config) const {
  const std::pair<const char*, bool> bools[] = {
      {"motion.enabled", enabled},
      {"motion.reduced", reducedMotion},
      {"motion.window_animations", windowAnimations},
      {"motion.dock_magnification", dockMagnification},
      {"motion.dock_bounce", dockBounce},
      {"motion.dock_autohide_animation", dockAutoHideAnimation}};
  for (const auto& [key, value] : bools) {
    if (auto st = config.setBool(key, value); !st.isOk()) return st;
  }
  if (auto st = config.setDouble("motion.speed", std::min(kMaxSpeed, std::max(kMinSpeed, speed))); !st.isOk()) return st;
  return config.set("motion.style", toString(style));
}

}  // namespace screw::motion
