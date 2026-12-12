#include "screw_logo.h"

#include <QPainter>

namespace screw::shell {

void paintScrewLogo(QPainter& p, const QRectF& target, const QColor& color, double degrees) {
  using namespace logo;
  p.save();
  p.setRenderHint(QPainter::Antialiasing);
  p.translate(target.center());
  p.rotate(degrees);
  p.scale(target.width() / kBox, target.height() / kBox);
  p.translate(-kCentre, -kCentre);
  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(color, kRingStroke));
  p.drawEllipse(QPointF(kCentre, kCentre), kRingRadius, kRingRadius);
  QColor bevel = color;
  bevel.setAlphaF(color.alphaF() * kBevelOpacity);
  p.setPen(QPen(bevel, kBevelStroke));
  p.drawEllipse(QPointF(kCentre, kCentre), kBevelRadius, kBevelRadius);
  p.setPen(Qt::NoPen);
  p.setBrush(color);
  p.drawRoundedRect(QRectF(kCentre - kSlotShort / 2, kCentre - kSlotLong / 2, kSlotShort, kSlotLong), kSlotRadius, kSlotRadius);
  p.drawRoundedRect(QRectF(kCentre - kSlotLong / 2, kCentre - kSlotShort / 2, kSlotLong, kSlotShort), kSlotRadius, kSlotRadius);
  p.restore();
}

}  // namespace screw::shell
