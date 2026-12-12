#pragma once
// The SCREW OS screw-head mark: a ring, a faint inner bevel ring and a cross-shaped slot, all one flat colour. The geometry below is the
// same as assets/logo/screw-head.svg (64x64 viewBox); a test checks that the two agree. It is drawn with QPainter so no SVG runtime
// library is needed on the desktop.
#include <QColor>
#include <QRectF>

class QPainter;

namespace screw::shell::logo {
inline constexpr double kBox = 64, kCentre = 32;
inline constexpr double kRingRadius = 29, kRingStroke = 5;
inline constexpr double kBevelRadius = 20.5, kBevelStroke = 2, kBevelOpacity = 0.55;
inline constexpr double kSlotLong = 42, kSlotShort = 8, kSlotRadius = 4;  // slot bars: 42 x 8, rounded
}  // namespace screw::shell::logo

namespace screw::shell {

/// Draws the logo into `target`, rotated by `degrees` around its centre, in one flat colour.
void paintScrewLogo(QPainter& p, const QRectF& target, const QColor& color, double degrees = 0.0);

}  // namespace screw::shell
