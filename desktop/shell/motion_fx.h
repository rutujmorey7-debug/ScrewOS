#pragma once

#include <QWidget>
#include <functional>

namespace screw::shell::fx {

/// Fades `w` in over `ms` (and slides it `slidePx` pixels along y from its current spot when slidePx != 0). Does nothing when ms <= 0.
/// The temporary opacity effect is removed again when the animation ends, so there is no lasting rendering cost.
void fadeIn(QWidget* w, int ms, int slidePx = 0);
/// Fades `w` out over `ms`, then calls `done` (always called exactly once; immediately when ms <= 0 or w is hidden).
void fadeOut(QWidget* w, int ms, std::function<void()> done);

}  // namespace screw::shell::fx
