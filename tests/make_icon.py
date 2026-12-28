# SPDX-License-Identifier: MIT
"""Draws src/manager.ico (needs Pillow). The result is checked in."""
import sys
from PIL import Image, ImageDraw

N = 1024
WHITE = (244, 244, 244, 255)
image = Image.new("RGBA", (N, N))
draw = ImageDraw.Draw(image)
draw.rounded_rectangle((20, 20, N - 20, N - 20), 230, fill=(0, 0, 0, 255), outline=(70, 70, 70, 255), width=16)
S = (".###.", "#....", ".###.", "....#", "####.")      # an S of dots and a red one
for y, row in enumerate(S):
    for x, dot in enumerate(row):
        if dot == "#":
            cx, cy = 512 + (x - 2) * 150, 512 + (y - 2) * 150
            draw.ellipse((cx - 64, cy - 64, cx + 64, cy + 64), fill=WHITE)
cx, cy = 512 + 2 * 150, 512 - 2 * 150
draw.ellipse((cx - 64, cy - 64, cx + 64, cy + 64), fill=(215, 25, 33, 255))
image.save(sys.argv[1], sizes=[(s, s) for s in (16, 20, 24, 32, 48, 64, 128, 256)])
