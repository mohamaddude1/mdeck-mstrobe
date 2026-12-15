#!/usr/bin/env python3
"""release/icon.png: 256x256 RGBA, original artwork (dark tile,
amber bolt, MDECK wordmark). No third-party logo. Regenerate:
python3 tools/make_icon.py (needs Pillow)."""
import os
from PIL import Image, ImageDraw, ImageFont

APP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
img = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
d = ImageDraw.Draw(img)
d.rounded_rectangle([8, 8, 248, 248], 44, fill=(16, 20, 28, 255),
                    outline=(70, 90, 120, 255), width=4)
d.polygon([(142, 28), (72, 140), (118, 140), (102, 202), (184, 96),
           (134, 96)], fill=(255, 170, 0, 255))
try:
    font = ImageFont.truetype(
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 34)
except OSError:
    font = ImageFont.load_default()
d.text((128, 222), "MDECK", font=font, fill=(230, 238, 248, 255),
       anchor="mm")
out = os.path.join(APP, "release", "icon.png")
img.save(out)
print(out, os.path.getsize(out), "bytes")
