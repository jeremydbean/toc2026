"""Make the light-theme logo from the dark one (owner, Dec 6, 2026).

Run: python3 scripts/make_light_logo.py webadmin/static/toc-logo.webp webadmin/static/toc-logo-light.webp
(and the same for toc-logo-720.webp -> toc-logo-720-light.webp).

The dark logo's letters are light pixels at partial opacity: they read as
silver only over black. So work from how it looks on black (premultiplied),
and on a light page draw the bright parts dark and solid: silver becomes
dark iron (its highlights the darkest), the embers stay red, deepened.
"""
import sys
import numpy as np
from PIL import Image


def light_logo(src, dst):
    a = np.asarray(Image.open(src).convert("RGBA")).astype(np.float32) / 255.0
    c = a[..., :3] * a[..., 3:]                      # as it shows on black
    mx = c.max(axis=2, keepdims=True)
    mn = c.min(axis=2, keepdims=True)
    lum = c.mean(axis=2, keepdims=True)
    sat = np.where(mx > 1e-4, (mx - mn) / np.maximum(mx, 1e-4), 0)
    w = np.clip((sat - 0.20) / 0.30, 0, 1)           # 0 silver .. 1 ember
    iron_v = 0.30 - 0.22 * np.clip(lum / 0.85, 0, 1)
    iron = np.concatenate([iron_v * 1.05, iron_v, iron_v * 0.95], axis=2)
    hue = c / np.maximum(mx, 1e-4)
    ember = hue * 0.80
    rgb = iron * (1 - w) + ember * w
    alpha = np.clip(np.maximum(lum * (1 - w), mx * w) * 1.9, 0, 1)
    out = np.concatenate([np.clip(rgb, 0, 1), alpha], axis=2)
    Image.fromarray((out * 255 + 0.5).astype(np.uint8), "RGBA").save(
        dst, "WEBP", quality=90, method=6)


if __name__ == "__main__":
    light_logo(sys.argv[1], sys.argv[2])
