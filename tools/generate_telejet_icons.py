#!/usr/bin/env python3
"""
Generate all cross-platform TeleJet application icons (Windows, macOS, Linux)
from the master transparent logo (Telegram/Resources/art/telejet_master_logo.png).
"""

import math
import os
import shutil
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter

REPO_ROOT = Path(__file__).resolve().parent.parent
ART_DIR = REPO_ROOT / "Telegram" / "Resources" / "art"
MAC_APPICONSET = REPO_ROOT / "Telegram" / "Telegram" / "Images.xcassets" / "Icon.appiconset"
MAC_ICONSET = REPO_ROOT / "Telegram" / "Telegram" / "Images.xcassets" / "Icon.iconset"
MASTER_LOGO = ART_DIR / "telejet_master_logo.png"


def crop_trimmed(im: Image.Image) -> Image.Image:
    bbox = im.getbbox()
    return im.crop(bbox) if bbox else im


def place_centered(logo: Image.Image, canvas_size: int, fill_ratio: float, offset_y_ratio: float = 0.0) -> Image.Image:
    canvas = Image.new("RGBA", (canvas_size, canvas_size), (0, 0, 0, 0))
    target = max(1, int(round(canvas_size * fill_ratio)))
    lw, lh = logo.size
    scale = min(target / lw, target / lh)
    nw = max(1, int(round(lw * scale)))
    nh = max(1, int(round(lh * scale)))
    resized = logo.resize((nw, nh), Image.Resampling.LANCZOS)
    x = (canvas_size - nw) // 2
    y = (canvas_size - nh) // 2 + int(round(canvas_size * offset_y_ratio))
    canvas.alpha_composite(resized, (x, y))
    return canvas


def make_squircle_mask(size: int, margin: int, power: float = 5.0) -> Image.Image:
    """High-res anti-aliased macOS continuous-curve squircle mask."""
    supersample = 2
    s = size * supersample
    m = margin * supersample
    half = (s - 2 * m) / 2.0
    cx = s / 2.0
    cy = s / 2.0

    mask = Image.new("L", (s, s), 0)
    px = mask.load()
    for y in range(s):
        dy = abs((y + 0.5 - cy) / half)
        if dy > 1.05:
            continue
        dy_p = dy ** power
        for x in range(s):
            dx = abs((x + 0.5 - cx) / half)
            if dx > 1.05:
                continue
            val = (dx ** power) + dy_p
            if val <= 0.98:
                px[x, y] = 255
            elif val < 1.02:
                # smooth AA ramp
                t = (1.02 - val) / 0.04
                px[x, y] = int(max(0, min(255, round(t * 255))))
    return mask.resize((size, size), Image.Resampling.LANCZOS)


def render_macos_icon_1024(logo: Image.Image) -> Image.Image:
    """Render 1024x1024 Apple HIG macOS icon: clean pearl-ice squircle + drop shadow + TeleJet jet."""
    size = 1024
    margin = 100  # Apple HIG ~824x824 squircle inside 1024x1024 canvas
    mask = make_squircle_mask(size, margin, power=4.8)

    # Subtle vertical cool-white/ice gradient so the electric blue/cyan jet pops in light & dark Dock
    bg = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    draw = ImageDraw.Draw(bg)
    top_rgb = (252, 254, 255)
    bot_rgb = (232, 241, 252)
    for y in range(size):
        t = max(0.0, min(1.0, (y - margin) / max(1, (size - 2 * margin - 1))))
        r = int(round(top_rgb[0] * (1 - t) + bot_rgb[0] * t))
        g = int(round(top_rgb[1] * (1 - t) + bot_rgb[1] * t))
        b = int(round(top_rgb[2] * (1 - t) + bot_rgb[2] * t))
        draw.line([(0, y), (size, y)], fill=(r, g, b, 255))
    bg.putalpha(mask)

    # Soft ambient drop shadow beneath the squircle
    shadow = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    shadow_alpha = mask.point(lambda a: int(a * 0.24))
    shadow_fill = Image.new("RGBA", (size, size), (10, 25, 55, 255))
    shadow_fill.putalpha(shadow_alpha)
    shadow.alpha_composite(shadow_fill, (0, 18))
    shadow = shadow.filter(ImageFilter.GaussianBlur(radius=22))

    canvas = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    canvas.alpha_composite(shadow)
    canvas.alpha_composite(bg)

    # Subtle subtle top inner highlight border
    jet_layer = place_centered(logo, size, fill_ratio=0.62, offset_y_ratio=-0.01)

    # Soft drop shadow behind the jet for depth
    jet_shadow = Image.new("RGBA", (size, size), (0, 45, 130, 0))
    ja = jet_layer.getchannel("A").point(lambda a: int(a * 0.16))
    jet_shadow_color = Image.new("RGBA", (size, size), (0, 45, 130, 255))
    jet_shadow_color.putalpha(ja)
    jet_shadow.alpha_composite(jet_shadow_color, (0, 14))
    jet_shadow = jet_shadow.filter(ImageFilter.GaussianBlur(radius=14))

    canvas.alpha_composite(jet_shadow)
    canvas.alpha_composite(jet_layer)
    return canvas


def render_round_badge_1024(logo: Image.Image) -> Image.Image:
    """Render 1024x1024 clean circular badge icon (used for icon_round512@2x)."""
    size = 1024
    margin = 24
    supersample = 2
    s = size * supersample
    m = margin * supersample

    mask = Image.new("L", (s, s), 0)
    d = ImageDraw.Draw(mask)
    d.ellipse([m, m, s - m, s - m], fill=255)
    mask = mask.resize((size, size), Image.Resampling.LANCZOS)

    bg = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    draw = ImageDraw.Draw(bg)
    top_rgb = (252, 254, 255)
    bot_rgb = (232, 241, 252)
    for y in range(size):
        t = max(0.0, min(1.0, (y - margin) / max(1, (size - 2 * margin - 1))))
        r = int(round(top_rgb[0] * (1 - t) + bot_rgb[0] * t))
        g = int(round(top_rgb[1] * (1 - t) + bot_rgb[1] * t))
        b = int(round(top_rgb[2] * (1 - t) + bot_rgb[2] * t))
        draw.line([(0, y), (size, y)], fill=(r, g, b, 255))
    bg.putalpha(mask)

    jet = place_centered(logo, size, fill_ratio=0.72)
    bg.alpha_composite(jet)
    return bg


def main() -> None:
    if not MASTER_LOGO.exists():
        raise FileNotFoundError(f"Master logo missing: {MASTER_LOGO}")

    master = Image.open(MASTER_LOGO).convert("RGBA")
    trimmed = crop_trimmed(master)

    # 1. Bare transparent TeleJet icon (for Windows/Linux taskbar, window icon, intro & about logo)
    bare_1024 = place_centered(trimmed, 1024, fill_ratio=0.90)
    bare_no_margin_256 = place_centered(trimmed, 256, fill_ratio=0.96)

    art_sizes = {
        "icon16.png": 16,
        "icon16@2x.png": 32,
        "icon32.png": 32,
        "icon32@2x.png": 64,
        "icon48.png": 48,
        "icon48@2x.png": 96,
        "icon64.png": 64,
        "icon64@2x.png": 128,
        "icon128.png": 128,
        "icon128@2x.png": 256,
        "icon256.png": 256,
        "icon256@2x.png": 512,
        "icon512.png": 512,
        "icon512@2x.png": 1024,
        "logo_256.png": 256,
    }
    for name, px in art_sizes.items():
        img = bare_1024.resize((px, px), Image.Resampling.LANCZOS)
        img.save(ART_DIR / name, format="PNG", optimize=True)

    bare_no_margin_256.save(ART_DIR / "logo_256_no_margin.png", format="PNG", optimize=True)

    # 2. Round icon (1024x1024)
    round_1024 = render_round_badge_1024(trimmed)
    round_1024.save(ART_DIR / "icon_round512@2x.png", format="PNG", optimize=True)

    # 3. Windows multi-resolution .ico
    ico_sizes = [(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)]
    bare_1024.save(ART_DIR / "icon256.ico", format="ICO", sizes=ico_sizes)

    # 4. macOS HIG squircle icon sets
    mac_1024 = render_macos_icon_1024(trimmed)
    mac_appicon_sizes = {
        "icon16.png": 16,
        "icon16@2x.png": 32,
        "icon32.png": 32,
        "icon32@2x.png": 64,
        "icon128.png": 128,
        "icon128@2x.png": 256,
        "icon256.png": 256,
        "icon256@2x.png": 512,
        "icon512.png": 512,
        "icon512@2x.png": 1024,
    }
    for name, px in mac_appicon_sizes.items():
        img = mac_1024.resize((px, px), Image.Resampling.LANCZOS)
        img.save(MAC_APPICONSET / name, format="PNG", optimize=True)

    mac_iconset_sizes = {
        "icon_16x16.png": 16,
        "icon_16x16@2x.png": 32,
        "icon_32x32.png": 32,
        "icon_32x32@2x.png": 64,
        "icon_128x128.png": 128,
        "icon_128x128@2x.png": 256,
        "icon_256x256.png": 256,
        "icon_256x256@2x.png": 512,
        "icon_512x512.png": 512,
        "icon_512x512@2x.png": 1024,
    }
    for name, px in mac_iconset_sizes.items():
        img = mac_1024.resize((px, px), Image.Resampling.LANCZOS)
        img.save(MAC_ICONSET / name, format="PNG", optimize=True)

    print("Successfully generated all TeleJet icons for Windows, macOS, and Linux!")


if __name__ == "__main__":
    main()
