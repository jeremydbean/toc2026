"""Build mudlet/toc-banner-480x120.png (Mudlet listing banner) from the package icon.

Usage: python3 tools/build_mudlet_banner.py mudlet/package/.mudlet/Icon/toc-icon.png mudlet/toc-banner-480x120.png
"""
import sys
from PIL import Image, ImageDraw, ImageFilter, ImageChops, ImageFont
src = Image.open(sys.argv[1]).convert("RGB")
W, H = 480, 120
# background: the logo's dark red glow, widened
bg = Image.new("RGB", (W, H), (8, 4, 5))
glow = Image.new("L", (W, H), 0)
ImageDraw.Draw(glow).ellipse((60, -60, 420, 180), fill=255)
glow = glow.filter(ImageFilter.GaussianBlur(45))
bg = Image.composite(Image.new("RGB", (W, H), (48, 10, 10)), bg, glow)
def cut(box, height):
    piece = src.crop(box)
    # alpha from brightness above the background, so no seams
    lum = piece.convert("L").point(lambda v: max(0, min(255, (v - 22) * 4)))
    piece.putalpha(lum.filter(ImageFilter.GaussianBlur(0.6)))
    w = round(piece.width * height / piece.height)
    return piece.resize((w, height), Image.LANCZOS)
dragon = cut((150, 88, 372, 222), 100)
word = cut((72, 222, 442, 362), 76)
x = (W - dragon.width - word.width - 10) // 2
out = bg.convert("RGBA")
out.alpha_composite(dragon, (x, (H - dragon.height) // 2))
out.alpha_composite(word, (x + dragon.width + 10, 10))
d = ImageDraw.Draw(out)
try:
    f = ImageFont.truetype("/System/Library/Fonts/Supplemental/Georgia.ttf", 13)
except OSError:
    f = ImageFont.load_default()
tag = "timesofchaos.com  ·  port 9000"
tw = d.textlength(tag, font=f)
d.text((x + dragon.width + 10 + (word.width - tw) / 2, 92), tag, font=f, fill=(200, 190, 185))
out.convert("RGB").save(sys.argv[2], optimize=True)
