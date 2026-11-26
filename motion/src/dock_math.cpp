#include "screw/motion/dock_math.h"

#include <algorithm>
#include <cmath>

namespace screw::motion {

namespace {
constexpr double kPi = 3.14159265358979323846;
DockMagnification sanitized(DockMagnification m) {
  m.baseSize = std::max(1.0, std::isnan(m.baseSize) ? 48.0 : m.baseSize);
  m.maxScale = std::min(3.0, std::max(1.0, std::isnan(m.maxScale) ? 1.0 : m.maxScale));
  m.radius = std::max(1.0, std::isnan(m.radius) ? 1.0 : m.radius);
  m.spacing = std::max(0.0, std::isnan(m.spacing) ? 0.0 : m.spacing);
  return m;
}
}  // namespace

double magnificationScale(double distance, const DockMagnification& raw) noexcept {
  const DockMagnification m = sanitized(raw);
  const double d = std::fabs(std::isnan(distance) ? m.radius : distance);
  if (d >= m.radius) return 1.0;
  const double t = 0.5 * (1.0 + std::cos(kPi * d / m.radius));  // 1 at 0, 0 at radius
  return 1.0 + (m.maxScale - 1.0) * t;
}

std::vector<DockItemLayout> layoutDock(int count, const DockMagnification& raw, bool hasPointer, double pointerX) {
  const DockMagnification m = sanitized(raw);
  std::vector<DockItemLayout> items;
  if (count <= 0) return items;
  items.resize(static_cast<std::size_t>(count));
  const double restPitch = m.baseSize + m.spacing;
  for (int i = 0; i < count; ++i) {
    const double restCenter = i * restPitch + m.baseSize / 2.0;
    const double scale = hasPointer ? magnificationScale(restCenter - pointerX, m) : 1.0;
    items[static_cast<std::size_t>(i)].size = m.baseSize * scale;
  }
  double x = 0.0;
  for (auto& item : items) {
    item.x = x;
    x += item.size + m.spacing;
  }
  if (hasPointer) {
    // Keep the point of the row that was under the pointer under the pointer. At rest the pointer
    // lies at offset u inside cell idx (an icon of baseSize followed by a gap); map it onto the
    // grown icon proportionally, or past it by the same gap offset.
    const double restPos = pointerX / restPitch;
    const int idx = std::min(count - 1, std::max(0, static_cast<int>(std::floor(restPos))));
    const double u = pointerX - idx * restPitch;
    const auto& it = items[static_cast<std::size_t>(idx)];
    const double anchored = u <= m.baseSize ? it.x + (u / m.baseSize) * it.size : it.x + it.size + (u - m.baseSize);
    const double shift = pointerX - anchored;
    for (auto& item : items) item.x += shift;
  }
  return items;
}

double dockWidth(const std::vector<DockItemLayout>& items, const DockMagnification& m) noexcept {
  if (items.empty()) return 0.0;
  const auto& last = items.back();
  (void)m;
  return last.x + last.size - items.front().x;
}

}  // namespace screw::motion
