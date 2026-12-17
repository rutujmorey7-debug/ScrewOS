#pragma once
#include <algorithm>

namespace screw::shell {

struct PlacedRect { int x, y, w, h; };

/// Initial window geometry: cascaded by `step`, but always fully inside the work area (a window that is as tall as the
/// work area used to hang below the taskbar once the cascade offset was added).
inline PlacedRect placeInWorkArea(int workX, int workY, int workW, int workH, int wantW, int wantH, int step) {
  const int w = std::min(wantW, workW);
  const int h = std::min(wantH, workH);
  int x = workX + std::max(0, (workW - w) / 4) + step;
  int y = workY + 16 + step;
  x = std::min(x, workX + workW - w);
  y = std::min(y, workY + workH - h);
  return {std::max(x, workX), std::max(y, workY), w, h};
}

}  // namespace screw::shell
