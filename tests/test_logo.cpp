// The screw-head logo: the SVG asset and the painted mark agree, the mark is a flat single colour, and it stays legible at small sizes.
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QRegularExpression>
#include <cstdio>

#include "screw_logo.h"
#include "test_framework.h"

using namespace screw::shell;

namespace {
void ensureApp() {
  static int argc = 1;
  static char name[] = "test_logo";
  static char* argv[] = {name, nullptr};
  static QGuiApplication* a = new QGuiApplication(argc, argv);
  (void)a;
}
QImage render(int px, const QColor& c, double deg = 0) {
  QImage img(px, px, QImage::Format_ARGB32);
  img.fill(Qt::transparent);
  QPainter p(&img);
  paintScrewLogo(p, QRectF(0, 0, px, px), c, deg);
  return img;
}
}  // namespace

SCREW_TEST(svg_asset_matches_the_painted_geometry) {
  QFile f(SCREW_LOGO_SVG);
  CHECK(f.open(QIODevice::ReadOnly));
  const QString svg = QString::fromUtf8(f.readAll());
  CHECK(svg.contains("viewBox=\"0 0 64 64\""));
  CHECK(svg.contains("r=\"29\"") && svg.contains("stroke-width=\"5\""));
  CHECK(svg.contains("r=\"20.5\"") && svg.contains("stroke-width=\"2\"") && svg.contains("opacity=\"0.55\""));
  CHECK(svg.contains("width=\"8\" height=\"42\" rx=\"4\"") && svg.contains("width=\"42\" height=\"8\" rx=\"4\""));
  CHECK(svg.contains("currentColor"));
  CHECK(!svg.contains("<text") && !svg.contains("<image"));  // a drawn symbol, not text or a bitmap
  CHECK(logo::kRingRadius == 29 && logo::kRingStroke == 5 && logo::kBevelRadius == 20.5 && logo::kSlotLong == 42 && logo::kSlotShort == 8);
}

SCREW_TEST(mark_is_a_ring_with_a_cross_slot_in_one_colour) {
  ensureApp();
  const QColor white(255, 255, 255);
  const QImage img = render(256, white);
  auto a = [&](int x, int y) { return qAlpha(img.pixel(x, y)); };
  CHECK(a(128, 128) == 255);        // slot crossing at the centre
  CHECK(a(128, 60) == 255);         // vertical slot arm
  CHECK(a(60, 128) == 255);         // horizontal slot arm
  CHECK(a(80, 80) == 0);            // between the arms (inside the ring) is empty
  CHECK(a(4, 4) == 0);              // outside the circle
  CHECK(a(128, 7) == 255);          // the ring itself (outer stroke)
  for (int y = 0; y < 256; ++y)
    for (int x = 0; x < 256; ++x) {
      const QRgb px = img.pixel(x, y);
      if (qAlpha(px) > 0) CHECK(qRed(px) == 255 && qGreen(px) == 255 && qBlue(px) == 255);  // flat: only the requested colour
    }
  const QImage dark = render(256, QColor(20, 24, 40));
  CHECK(qAlpha(dark.pixel(128, 128)) == 255 && qRed(dark.pixel(128, 128)) == 20);
}

SCREW_TEST(mark_survives_small_sizes_and_quarter_turn) {
  ensureApp();
  for (int px : {16, 20, 24, 32}) {
    const QImage img = render(px, Qt::white);
    CHECK(qAlpha(img.pixel(px / 2, px / 2)) > 200);                 // slot centre
    CHECK(qAlpha(img.pixel(px / 2, 1)) > 100);                      // ring
    CHECK(qAlpha(img.pixel(px / 4, px / 4)) < 100);                 // gap between slot arms
  }
  const QImage a = render(64, Qt::white, 0), b = render(64, Qt::white, 90);
  CHECK(a == b);  // a cross slot turned a quarter turn is the same picture, so the click animation ends exactly where it started
}
