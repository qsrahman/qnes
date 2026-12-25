#!/usr/bin/env python3
"""Draws the app icon and writes frontend/qnes.icns (macOS only: it runs `iconutil`).

The icon is a rounded square with a pixel-art game pad on it, drawn here in code so it can be
changed and redrawn; the .icns is the committed result. Needs Pillow:

    python3 tools/make_icon.py

Pass --png FILE to write the 1024 px picture only, to look at it.
"""
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

SIZE = 1024
TILE = 824          # Apple's icon grid: the shape fills 824 of the 1024
RADIUS = 185
CELL = 20           # one pixel of the pad's pixel art

TOP = (52, 58, 120)       # the background's gradient, top and bottom
BOTTOM = (20, 23, 56)
BODY = (230, 232, 240)
BODY_SHADE = (176, 180, 200)
PANEL = (38, 42, 82)
KEY = (236, 238, 246)
AMBER = (255, 176, 46)
CYAN = (64, 204, 220)
PILL = (140, 148, 190)

def pad_cells():
    """The pad on a 34 x 20 grid, as {(x, y): color}: the body, the dark panel, the cross, the
    Select and Start pills, and the B and A buttons."""
    width, height = 34, 20
    cells = {}

    def put(x, y, color):
        cells[(x, y)] = color

    # Body with its corners cut two cells deep, and a shade along the bottom.
    cut = {(0, 0), (1, 0), (0, 1)}
    cut |= {(width - 1 - x, y) for x, y in cut}
    cut |= {(x, height - 1 - y) for x, y in cut}
    for y in range(height):
        for x in range(width):
            if (x, y) not in cut:
                put(x, y, BODY_SHADE if y >= height - 2 else BODY)
    # The dark panel, with a margin of three cells.
    for y in range(3, height - 4):
        for x in range(3, width - 3):
            put(x, y, PANEL)
    # The cross: arms three cells thick.
    cx, cy = 8, 9
    for dy in range(-3, 4):
        for dx in range(-1, 2):
            put(cx + dx, cy + dy, KEY)
    for dx in range(-3, 4):
        for dy in range(-1, 2):
            put(cx + dx, cy + dy, KEY)
    # Select and Start, a little below the middle.
    for x0 in (13, 17):
        for x in range(x0, x0 + 3):
            for y in range(11, 13):
                put(x, y, PILL)
    # B and A: four-by-four discs with the corners off.
    for ox, color in ((21, CYAN), (26, AMBER)):
        for dy in range(4):
            for dx in range(4):
                if dx in (0, 3) and dy in (0, 3):
                    continue
                put(ox + dx, 8 + dy, color)
    return cells, width, height


def background():
    """The rounded square with a vertical gradient and a soft shadow, on a transparent canvas."""
    scale = 4
    mask = Image.new("L", (SIZE * scale, SIZE * scale), 0)
    left = (SIZE - TILE) // 2 * scale
    box = (left, left, left + TILE * scale, left + TILE * scale)

    ImageDraw.Draw(mask).rounded_rectangle(box, RADIUS * scale, fill=255)
    mask = mask.resize((SIZE, SIZE), Image.LANCZOS)
    gradient = Image.new("RGB", (SIZE, SIZE))
    draw = ImageDraw.Draw(gradient)

    for y in range(SIZE):
        t = y / (SIZE - 1)
        draw.line([(0, y), (SIZE, y)], fill=tuple(round(a + (b - a) * t) for a, b in zip(TOP, BOTTOM)))
    shadow = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))

    shadow.putalpha(mask.point(lambda v: v * 90 // 255))
    shadow = shadow.filter(ImageFilter.GaussianBlur(14))
    canvas = Image.new("RGBA", (SIZE, SIZE), (0, 0, 0, 0))

    canvas.alpha_composite(shadow, (0, 10))
    tile = gradient.convert("RGBA")

    tile.putalpha(mask)
    canvas.alpha_composite(tile)
    return canvas


def render():
    canvas = background()
    cells, width, height = pad_cells()
    draw = ImageDraw.Draw(canvas)
    left = (SIZE - width * CELL) // 2
    top = (SIZE - height * CELL) // 2 + 6

    for (x, y), color in cells.items():
        draw.rectangle([left + x * CELL, top + y * CELL, left + (x + 1) * CELL - 1,
                        top + (y + 1) * CELL - 1], fill=color)
    return canvas


def write_icns(picture, out):
    with tempfile.TemporaryDirectory() as tmp:
        iconset = Path(tmp) / "qnes.iconset"

        iconset.mkdir()
        for size in (16, 32, 128, 256, 512):
            picture.resize((size, size), Image.LANCZOS).save(iconset / f"icon_{size}x{size}.png")
            picture.resize((size * 2, size * 2), Image.LANCZOS).save(
                iconset / f"icon_{size}x{size}@2x.png")
        subprocess.run(["iconutil", "-c", "icns", str(iconset), "-o", str(out)], check=True)


if __name__ == "__main__":
    picture = render()

    if len(sys.argv) == 3 and sys.argv[1] == "--png":
        picture.save(sys.argv[2])
    else:
        write_icns(picture, Path(__file__).resolve().parent.parent / "frontend" / "qnes.icns")
