#include <cstdio>
#include "window_placement.h"
using screw::shell::placeInWorkArea;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
int main() {
  // Work area 1280x754 at (0,0): a window as tall as the work area, with a cascade step, must stay inside it.
  for (int step = 0; step <= 168; step += 24) {
    auto r = placeInWorkArea(0, 0, 1280, 754, 1100, 900, step);
    CHECK(r.h <= 754 && r.w <= 1280);
    CHECK(r.y >= 0 && r.y + r.h <= 754);
    CHECK(r.x >= 0 && r.x + r.w <= 1280);
  }
  auto s = placeInWorkArea(0, 0, 1280, 754, 400, 300, 24);  // small window keeps the cascade offset
  CHECK(s.y == 40 && s.w == 400 && s.h == 300);
  auto o = placeInWorkArea(0, 30, 800, 600, 300, 200, 0);   // work area not at the origin
  CHECK(o.y >= 30 && o.y + o.h <= 630);
  if (fails == 0) std::printf("PASS\n");
  return fails;
}
