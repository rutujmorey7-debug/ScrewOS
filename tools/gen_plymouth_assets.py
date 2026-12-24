#!/usr/bin/env python3
"""Generates the SCREW OS boot-splash images (screw-head mark, wordmark, progress bar). Usage: tools/gen_plymouth_assets.py <theme-dir>"""
import sys
from PIL import Image, ImageDraw, ImageFont

def mark(path, n=256):
    S = 4; w = n * S
    im = Image.new("RGBA", (w, w), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    c, R = w // 2, int(w * 0.46)
    d.ellipse((c - R, c - R, c + R, c + R), outline=(255, 255, 255, 235), width=int(w * 0.028))
    r2 = int(R * 0.82); d.ellipse((c - r2, c - r2, c + r2, c + r2), outline=(255, 255, 255, 110), width=int(w * 0.010))
    bar, ln = int(R * 0.11), int(R * 0.52)
    d.rounded_rectangle((c - ln, c - bar, c + ln, c + bar), radius=bar, fill=(255, 255, 255, 235))
    d.rounded_rectangle((c - bar, c - ln, c + bar, c + ln), radius=bar, fill=(255, 255, 255, 235))
    im.resize((n, n), Image.LANCZOS).save(path)

def wordmark(path):
    f = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 44)
    text = "S C R E W   O S"
    d = ImageDraw.Draw(Image.new("RGBA", (1, 1)))
    box = d.textbbox((0, 0), text, font=f)
    im = Image.new("RGBA", (box[2] + 8, box[3] + 12), (0, 0, 0, 0))
    ImageDraw.Draw(im).text((4, 2), text, font=f, fill=(255, 255, 255, 235))
    im.save(path)

def bar(path, w, h, alpha):
    S = 4; im = Image.new("RGBA", (w * S, h * S), (0, 0, 0, 0))
    ImageDraw.Draw(im).rounded_rectangle((0, 0, w * S - 1, h * S - 1), radius=h * S // 2, fill=(255, 255, 255, alpha))
    im.resize((w, h), Image.LANCZOS).save(path)

def gradient(path):
    top, bot = (10, 15, 48), (26, 74, 160)
    im = Image.new("RGB", (4, 256))
    for y in range(256):
        t = y / 255
        for x in range(4): im.putpixel((x, y), tuple(round(top[i] * (1 - t) + bot[i] * t) for i in range(3)))
    im.save(path)

if __name__ == "__main__":
    out = sys.argv[1]
    mark(f"{out}/mark.png"); wordmark(f"{out}/wordmark.png")
    gradient(f"{out}/background.png")
    bar(f"{out}/bar-bg.png", 360, 6, 60); bar(f"{out}/bar-fill.png", 360, 6, 235)
