#include <cmath>
#include <limits>

#include "screw/motion/dock_math.h"
#include "screw/motion/easing.h"
#include "screw/motion/motion_settings.h"
#include "screw/motion/spring.h"
#include "screw/motion/tween.h"
#include "test_framework.h"

using namespace screw::motion;

namespace {
bool near(double a, double b, double eps = 1e-6) { return std::fabs(a - b) <= eps; }
}  // namespace

SCREW_TEST(easing_endpointsAndMonotonicity) {
  for (const auto e : {Easing::Linear, Easing::EaseOutCubic, Easing::EaseInOutCubic, Easing::EaseOutExpo,
                       Easing::EaseInOutQuart, Easing::EaseOutBack, Easing::Standard}) {
    CHECK(near(ease(e, 0.0), 0.0, 1e-6));
    CHECK(near(ease(e, 1.0), 1.0, 1e-6));
    CHECK(near(ease(e, -5.0), 0.0, 1e-6));  // clamped
    CHECK(near(ease(e, 7.0), 1.0, 1e-6));
    CHECK(near(ease(e, std::numeric_limits<double>::quiet_NaN()), 0.0, 1e-6));
    if (e == Easing::EaseOutBack) continue;  // overshoot is intentionally non-monotonic
    double prev = -1.0;
    for (int i = 0; i <= 100; ++i) {
      const double v = ease(e, i / 100.0);
      CHECK(v >= prev - 1e-9);
      prev = v;
    }
  }
}

SCREW_TEST(easing_shapesAreWhatTheyClaim) {
  CHECK(ease(Easing::EaseOutCubic, 0.5) > 0.5);     // fast start
  CHECK(near(ease(Easing::EaseInOutCubic, 0.5), 0.5));
  CHECK(ease(Easing::EaseInOutCubic, 0.25) < 0.25);  // slow start
  double peak = 0.0;
  for (int i = 0; i <= 1000; ++i) peak = std::max(peak, ease(Easing::EaseOutBack, i / 1000.0));
  CHECK(peak > 1.05 && peak < 1.15);  // roughly 10 % overshoot
  CHECK(ease(Easing::Standard, 0.2) > 0.2);  // decelerating
}

SCREW_TEST(cubicBezier_matchesKnownCssCurves) {
  // CSS ease-in-out (0.42,0,0.58,1) is symmetric: f(0.5) = 0.5
  CHECK(near(cubicBezier(0.42, 0.0, 0.58, 1.0, 0.5), 0.5, 1e-4));
  // linear control points give the identity
  CHECK(near(cubicBezier(0.0, 0.0, 1.0, 1.0, 0.3), 0.3, 1e-4));
  // out-of-range x control points are clamped, not exploding
  const double v = cubicBezier(-3.0, 0.0, 9.0, 1.0, 0.5);
  CHECK(v >= 0.0 && v <= 1.0);
}

SCREW_TEST(easing_namesRoundTrip) {
  Easing out = Easing::Linear;
  CHECK(parseEasing("ease-out-back", out));
  CHECK(out == Easing::EaseOutBack);
  CHECK(!parseEasing("bounce", out));
  CHECK(out == Easing::EaseOutBack);  // unchanged on failure
  for (const auto e : {Easing::Linear, Easing::Standard, Easing::EaseOutExpo}) {
    Easing parsed = Easing::EaseOutBack;
    CHECK(parseEasing(toString(e), parsed));
    CHECK(parsed == e);
  }
}

SCREW_TEST(spring_convergesAndOvershootsOnlyWhenUnderdamped) {
  Spring critical(0.0, SpringParams::fromSettleTime(0.3, 1.0));
  critical.setTarget(100.0);
  double maxCritical = 0.0;
  int frames = 0;
  while (!critical.settled() && frames < 600) {
    critical.step(1.0 / 60.0);
    maxCritical = std::max(maxCritical, critical.position());
    ++frames;
  }
  CHECK(critical.settled());
  {  // the documented 2 % settle time holds
    Spring probe(0.0, SpringParams::fromSettleTime(0.3, 1.0));
    probe.setTarget(100.0);
    for (int i = 0; i < 18; ++i) probe.step(1.0 / 60.0);  // 0.3 s
    CHECK(std::fabs(probe.position() - 100.0) <= 3.0);  // ~2 % band; integrator error allows a little slack
  }
  CHECK(maxCritical <= 100.0 + 0.5);  // no meaningful overshoot
  CHECK(frames < 90);                 // fully at rest within ~3x the 0.3 s settle time
  CHECK(near(critical.position(), 100.0, 0.01));

  Spring bouncy(0.0, SpringParams::fromSettleTime(0.5, 0.4));
  bouncy.setTarget(100.0);
  double maxBouncy = 0.0;
  for (int i = 0; i < 300; ++i) {
    bouncy.step(1.0 / 60.0);
    maxBouncy = std::max(maxBouncy, bouncy.position());
  }
  CHECK(maxBouncy > 105.0);
  CHECK(bouncy.settled());
}

SCREW_TEST(spring_isFrameRateIndependentAndStableForHugeSteps) {
  const auto params = SpringParams::fromSettleTime(0.4, 0.7);
  Spring a(0.0, params), b(0.0, params);
  a.setTarget(50.0);
  b.setTarget(50.0);
  for (int i = 0; i < 30; ++i) a.step(1.0 / 60.0);   // 0.5 s at 60 fps
  for (int i = 0; i < 120; ++i) b.step(1.0 / 240.0); // 0.5 s at 240 fps
  CHECK(std::fabs(a.position() - b.position()) < 0.5);
  Spring c(0.0, params);
  c.setTarget(10.0);
  c.step(1e9);  // a stall must not blow the simulation up
  CHECK(std::isfinite(c.position()));
  c.step(std::numeric_limits<double>::quiet_NaN());
  c.step(-1.0);
  CHECK(std::isfinite(c.position()));
}

SCREW_TEST(spring_retargetKeepsVelocity_snapResets) {
  Spring s(0.0, SpringParams::fromSettleTime(0.4, 0.8));
  s.setTarget(100.0);
  for (int i = 0; i < 10; ++i) s.step(1.0 / 60.0);
  const double v = s.velocity();
  CHECK(v > 0.0);
  s.setTarget(0.0);
  CHECK_EQ(s.velocity(), v);  // interrupted motion stays continuous
  s.snapTo(7.0);
  CHECK_EQ(s.position(), 7.0);
  CHECK_EQ(s.velocity(), 0.0);
  CHECK(s.settled());
}

SCREW_TEST(tween_runsRetargetsAndHandlesZeroDuration) {
  Tween t(0.0, 100.0, 200.0, Easing::Linear);
  CHECK_EQ(t.value(), 0.0);
  t.advance(100.0);
  CHECK(near(t.value(), 50.0));
  t.retarget(0.0, 100.0, Easing::Linear);  // reverse from the current value, no jump
  CHECK(near(t.value(), 50.0));
  t.advance(50.0);
  CHECK(near(t.value(), 25.0));
  t.advance(1000.0);
  CHECK(t.finished());
  CHECK_EQ(t.value(), 0.0);
  Tween instant(3.0, 9.0, 0.0);
  CHECK(instant.finished());
  CHECK_EQ(instant.value(), 9.0);
  Tween neg(3.0, 9.0, -50.0);
  CHECK_EQ(neg.value(), 9.0);
}

SCREW_TEST(settings_durationRules) {
  MotionSettings s;
  CHECK(near(s.effectiveDurationMs(300.0), 300.0));
  s.speed = 2.0;
  CHECK(near(s.effectiveDurationMs(300.0), 150.0));
  s.speed = 100.0;  // out-of-range speeds are clamped, not honoured
  CHECK(near(s.effectiveDurationMs(400.0), 100.0));
  s.speed = 0.0;
  CHECK(near(s.effectiveDurationMs(100.0), 400.0));
  s.speed = std::numeric_limits<double>::quiet_NaN();
  CHECK(near(s.effectiveDurationMs(100.0), 100.0));
  s.speed = 1.0;
  s.reducedMotion = true;
  CHECK(near(s.effectiveDurationMs(600.0), MotionSettings::kReducedMotionMaxMs));
  CHECK(near(s.effectiveDurationMs(80.0), 80.0));
  CHECK_EQ(s.effectiveDurationMs(300.0, MotionRole::Decorative), 0.0);
  s.enabled = false;
  CHECK_EQ(s.effectiveDurationMs(300.0), 0.0);
  MotionSettings d;
  CHECK_EQ(d.effectiveDurationMs(-5.0), 0.0);
  CHECK_EQ(d.effectiveDurationMs(std::numeric_limits<double>::quiet_NaN()), 0.0);
}

SCREW_TEST(settings_reducedMotionDisablesSpatialEffects) {
  MotionSettings s;
  s.style = MotionStyle::Expressive;
  CHECK(s.dockMagnificationActive());
  CHECK(s.dockBounceActive());
  CHECK(s.entranceEasing() == Easing::EaseOutBack);
  s.reducedMotion = true;
  CHECK(!s.dockMagnificationActive());
  CHECK(!s.dockBounceActive());
  CHECK(s.entranceEasing() == Easing::EaseOutCubic);  // no overshoot
  CHECK(near(s.windowSpring().dampingRatio(), 1.0, 1e-6));
  s.reducedMotion = false;
  s.style = MotionStyle::Subtle;
  CHECK(!s.dockBounceActive());  // Subtle never bounces
  s.enabled = false;
  CHECK(!s.windowMotion());
  CHECK(!s.dockHideAnimated());
}

SCREW_TEST(settings_configRoundTripAndValidation) {
  screw::core::Config c = screw::core::Config::withDefaults();
  MotionSettings s;
  s.enabled = false;
  s.speed = 1.5;
  s.reducedMotion = true;
  s.style = MotionStyle::Expressive;
  s.dockBounce = false;
  CHECK(s.saveTo(c).isOk());
  std::string warnings;
  const MotionSettings loaded = MotionSettings::fromConfig(c, &warnings);
  CHECK(warnings.empty());
  CHECK(!loaded.enabled);
  CHECK(near(loaded.speed, 1.5));
  CHECK(loaded.reducedMotion);
  CHECK(loaded.style == MotionStyle::Expressive);
  CHECK(!loaded.dockBounce);

  screw::core::Config bad;
  CHECK(bad.set("motion.speed", "fast").isOk());
  CHECK(bad.set("motion.style", "wobbly").isOk());
  CHECK(bad.set("motion.enabled", "maybe").isOk());
  warnings.clear();
  const MotionSettings fallback = MotionSettings::fromConfig(bad, &warnings);
  CHECK(near(fallback.speed, 1.0));
  CHECK(fallback.style == MotionStyle::Balanced);
  CHECK(fallback.enabled);
  CHECK(warnings.find("motion.speed") != std::string::npos);
  CHECK(warnings.find("motion.style") != std::string::npos);
  CHECK(warnings.find("motion.enabled") != std::string::npos);
  screw::core::Config range;
  CHECK(range.set("motion.speed", "99").isOk());
  CHECK(near(MotionSettings::fromConfig(range).speed, 1.0));  // out of range is rejected, not clamped silently
}

SCREW_TEST(dock_magnificationFalloff) {
  DockMagnification m;
  CHECK(near(magnificationScale(0.0, m), m.maxScale));
  CHECK(near(magnificationScale(m.radius, m), 1.0));
  CHECK(near(magnificationScale(m.radius * 5, m), 1.0));
  CHECK(near(magnificationScale(-30.0, m), magnificationScale(30.0, m)));  // symmetric
  double prev = 10.0;
  for (int d = 0; d <= 120; d += 10) {  // monotonically decreasing with distance
    const double v = magnificationScale(d, m);
    CHECK(v <= prev + 1e-9);
    CHECK(v >= 1.0);
    prev = v;
  }
  DockMagnification weird;
  weird.maxScale = 99.0;
  weird.radius = -5.0;
  CHECK(magnificationScale(0.0, weird) <= 3.0);
}

SCREW_TEST(dock_layoutKeepsPointerAnchored) {
  DockMagnification m;
  const auto rest = layoutDock(6, m, false, 0.0);
  CHECK_EQ(rest.size(), static_cast<std::size_t>(6));
  for (const auto& i : rest) CHECK(near(i.size, m.baseSize));
  const double pitch = m.baseSize + m.spacing;
  const double pointer = 2 * pitch + m.baseSize / 2.0;  // centre of icon 2
  const auto grown = layoutDock(6, m, true, pointer);
  CHECK(grown[2].size > grown[0].size);
  CHECK(grown[2].size > grown[5].size);
  CHECK(near(grown[2].size, m.baseSize * m.maxScale, 1e-6));
  CHECK(near(grown[2].center(), pointer, 1e-6));  // the hovered icon stays under the pointer
  for (std::size_t i = 1; i < grown.size(); ++i) {  // icons never overlap
    CHECK(grown[i].x >= grown[i - 1].x + grown[i - 1].size - 1e-9);
  }
  CHECK(layoutDock(0, m, true, 10.0).empty());
  CHECK(dockWidth(grown, m) > dockWidth(rest, m));
  CHECK_EQ(dockWidth({}, m), 0.0);
  // pointer far outside the row must not crash or produce NaN
  for (const auto& i : layoutDock(4, m, true, -5000.0)) CHECK(std::isfinite(i.x) && std::isfinite(i.size));
  for (const auto& i : layoutDock(4, m, true, 5000.0)) CHECK(std::isfinite(i.x) && std::isfinite(i.size));
}
