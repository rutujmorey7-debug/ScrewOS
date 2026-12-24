#!/usr/bin/env python3
"""Generates the original SCREW OS wallpapers (soft colour fields plus a faint screw-head mark). Reproducible: fixed seeds.
Usage: tools/gen_wallpapers.py <output-dir>"""
import sys, math
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

W, H = 2560, 1440
THEMES = {  # name: (base top-left, base bottom-right, blob colours)
    "screw-default":  ((10, 16, 48),  (26, 74, 160), [((60, 140, 255), .30, .35, .55), ((120, 80, 255), .75, .70, .50), ((0, 200, 255), .20, .85, .35)]),
    "screw-aurora":   ((6, 28, 36),   (16, 96, 96),  [((60, 255, 190), .30, .30, .50), ((40, 160, 255), .78, .65, .50), ((140, 255, 120), .25, .85, .30)]),
    "screw-ember":    ((38, 10, 24),  (140, 52, 40), [((255, 140, 60), .72, .30, .50), ((255, 70, 110), .25, .70, .50), ((255, 200, 90), .60, .90, .30)]),
    "screw-violet":   ((22, 10, 44),  (90, 46, 150), [((190, 110, 255), .30, .32, .50), ((255, 110, 200), .78, .70, .45), ((110, 120, 255), .25, .88, .35)]),
    "screw-forest":   ((8, 26, 20),   (30, 92, 66),  [((90, 220, 140), .72, .30, .50), ((40, 150, 120), .28, .72, .50), ((200, 240, 150), .55, .92, .25)]),
    "screw-graphite": ((14, 16, 20),  (58, 64, 76),  [((140, 160, 200), .30, .30, .45), ((90, 110, 150), .78, .72, .50), ((200, 210, 230), .55, .15, .25)]),
}

def field(c0, c1):
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    t = np.clip((x / W * 0.55 + y / H * 0.45), 0, 1)[..., None]
    return np.array(c0, np.float32) * (1 - t) + np.array(c1, np.float32) * t

def add_blob(img, col, cx, cy, r):
    y, x = np.mgrid[0:H, 0:W].astype(np.float32)
    d = np.sqrt(((x - cx * W) / (r * W)) ** 2 + ((y - cy * H) / (r * W)) ** 2)
    a = np.exp(-d * d * 2.2)[..., None] * 0.55
    return img * (1 - a) + np.array(col, np.float32) * a

def mark(img):
    """A large, faint screw head (ring, Phillips slot) bottom-right."""
    layer = Image.new("L", (W, H), 0)
    d = ImageDraw.Draw(layer)
    cx, cy, R = int(W * 0.80), int(H * 0.62), int(H * 0.36)
    for k, wd in ((1.00, 5), (0.82, 2)):
        d.ellipse((cx - R * k, cy - R * k, cx + R * k, cy + R * k), outline=255, width=wd)
    bar, ln = int(R * 0.11), int(R * 0.52)
    d.rounded_rectangle((cx - ln, cy - bar, cx + ln, cy + bar), radius=bar // 2, fill=255)
    d.rounded_rectangle((cx - bar, cy - ln, cx + bar, cy + ln), radius=bar // 2, fill=255)
    layer = layer.filter(ImageFilter.GaussianBlur(1.2))
    a = (np.asarray(layer, np.float32) / 255.0 * 0.10)[..., None]
    return img * (1 - a) + 255.0 * a

def main(out):
    for name, (c0, c1, blobs) in THEMES.items():
        img = field(c0, c1)
        for col, cx, cy, r in blobs:
            img = add_blob(img, col, cx, cy, r)
        img = mark(img)
        vy, vx = np.mgrid[0:H, 0:W].astype(np.float32)  # vignette
        v = 1 - 0.22 * (((vx / W - .5) ** 2 + (vy / H - .5) ** 2) * 2.2)
        img = img * v[..., None]
        rng = np.random.default_rng(7)  # light dither against banding
        img = img + rng.normal(0, 0.9, img.shape).astype(np.float32)
        Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).save(f"{out}/{name}.jpg", quality=90, subsampling=0)
        print("wrote", name)

if __name__ == "__main__":
    main(sys.argv[1])
