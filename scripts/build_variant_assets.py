import argparse
import colorsys
from collections import deque
import io
import os
import re
import string
import struct
import xml.etree.ElementTree as ET
import zipfile
import numpy as np
from PIL import Image, ImageDraw, ImageEnhance, ImageFilter, ImageOps

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
ASSETS_VARIANTS_DIR = os.path.join(REPO_ROOT, "assets", "variants")
PREVIEW_DIR = os.path.join(REPO_ROOT, "build", "previews")
SCRATCH_PREVIEW_PATH = os.path.join(PREVIEW_DIR, "variant_preview.png")
MOTHERSHIP_PREVIEW_PATH = os.path.join(PREVIEW_DIR, "mothership_factions_preview.png")
MOTHERSHIP_EMBLEMS_PREVIEW_PATH = os.path.join(PREVIEW_DIR, "mothership_emblems_preview.png")


def detect_default_game_data_dir() -> str:
    env_dir = os.environ.get("SW_GAME_DATA", "").strip()
    if env_dir and os.path.isfile(os.path.join(env_dir, "Data.dat")):
        return env_dir
    for drv in string.ascii_uppercase:
        for rel in (
            os.path.join("SteamLibrary", "steamapps", "common", "Star Wolves", "DATA"),
            os.path.join("Program Files (x86)", "Steam", "steamapps", "common", "Star Wolves", "DATA"),
            os.path.join("Program Files", "Steam", "steamapps", "common", "Star Wolves", "DATA"),
            os.path.join("GOG Games", "Star Wolves", "DATA"),
        ):
            cand = f"{drv}:\\{rel}"
            if os.path.isfile(os.path.join(cand, "Data.dat")):
                return cand
    return ""


GAME_DATA_DIR = detect_default_game_data_dir()
DATA_DAT_PATH = os.path.join(GAME_DATA_DIR, "Data.dat") if GAME_DATA_DIR else ""

HERO_MAP = [
    ("Hero",    "Data/TEXTURE/Interface/Pilot/128/Hero-1-.dds"),
    ("Ace",     "Data/TEXTURE/Interface/Pilot/128/Ace.dds"),
    ("Corsair", "Data/TEXTURE/Interface/Pilot/128/Corsair.dds"),
    ("Phantom", "Data/TEXTURE/Interface/Pilot/128/Phantom.dds"),
    ("Viper",   "Data/TEXTURE/Interface/Pilot/128/viper.dds"),
    ("Astra",   "Data/TEXTURE/Interface/Pilot/128/Astra.dds"),
    ("Heretic", "Data/TEXTURE/Interface/Pilot/128/Heretic.dds"),
    ("El",      "Data/TEXTURE/Interface/Pilot/128/El.dds"),
]
MOTHERSHIP_DDS = "Data/TEXTURE/Interface/Carcass/128/mothership_icon.dds"
MOTHERSHIP_IMD = "Data/OBJECT/mothership.IMD"
MOTHERSHIP_TEX_ID1 = "Data/TEXTURE/mship_diffuse_id1.dds"
MOTHERSHIP_TEX_ID2 = "Data/TEXTURE/mship_diffuse_id2.dds"
MOTHERSHIP_ADDGEAR_IMD = "Data/OBJECT/mship_addgear02.IMD"
MOTHERSHIP_ADDGEAR_TEX = "Data/TEXTURE/mship_addgear02.dds"

# Verified UV decal zones (x0, y0, x1, y1, flip_h, flip_v, rot_deg, opacity) from mothership.IMD geometry
ID2_DECAL_ZONES = [
    (574, 54, 714, 105, False, False, 0, 0.90),   # Upper Flank Port (-X)
    (574, 194, 714, 244, True, False, 0, 0.90),   # Upper Flank Starboard (+X)
    (554, 696, 634, 758, True, False, 0, 0.88),   # Lower-Aft Flank Port (-X)
    (700, 318, 780, 380, False, False, 0, 0.88),  # Lower-Aft Flank Starboard (+X)
    (174, 408, 272, 464, False, False, 180, 0.90),# Top Dorsal Mid Deck (+Y)
    (314, 392, 412, 444, False, False, 180, 0.90),# Top Bow Deck (+Y)
]
ID1_DECAL_ZONES = [
    (542, 514, 626, 600, False, False, 90, 0.88), # Rear Dorsal Deck Starboard (+Y)
    (648, 344, 734, 430, False, False, 90, 0.88), # Rear Dorsal Deck Port (+Y)
]

FACTION_MOTHERSHIPS = [
    {
        "key": "tri",
        "cap": "Tri",
        "tag7": "TRIADA1",
        "hull_mul": (1.32, 1.24, 1.18),
        "hull_add": (16.0, 12.0, 10.0),
        "target_hue": 4.0,
        "sat_scale": 1.35,
        "sat_min": 0.58,
        "val_scale": 1.22,
    },
    {
        "key": "pir",
        "cap": "Pir",
        "tag7": "PIRATE1",
        "hull_mul": (0.74, 0.72, 0.72),
        "hull_add": (0.0, 0.0, 0.0),
        "target_hue": 354.0,
        "sat_scale": 1.45,
        "sat_min": 0.65,
        "val_scale": 1.28,
    },
    {
        "key": "pat",
        "cap": "Pat",
        "tag7": "PATROL1",
        "hull_mul": (1.08, 1.10, 1.12),
        "hull_add": (6.0, 6.0, 8.0),
        "target_hue": 46.0,
        "sat_scale": 1.35,
        "sat_min": 0.60,
        "val_scale": 1.35,
    },
    {
        "key": "nav",
        "cap": "Nav",
        "tag7": "NAVY001",
        "hull_mul": (0.94, 1.04, 0.86),
        "hull_add": (2.0, 6.0, 0.0),
        "target_hue": 82.0,
        "sat_scale": 1.05,
        "sat_min": 0.40,
        "val_scale": 1.18,
    },
    {
        "key": "ino",
        "cap": "Ino",
        "tag7": "INOCO01",
        "hull_mul": (1.22, 1.25, 1.28),
        "hull_add": (12.0, 14.0, 18.0),
        "target_hue": 202.0,
        "sat_scale": 1.45,
        "sat_min": 0.65,
        "val_scale": 1.25,
    },
    {
        "key": "uss",
        "cap": "Uss",
        "tag7": "USS0001",
        "hull_mul": (1.14, 1.04, 0.88),
        "hull_add": (10.0, 6.0, 0.0),
        "target_hue": 32.0,
        "sat_scale": 1.18,
        "sat_min": 0.50,
        "val_scale": 1.22,
    },
    {
        "key": "lan",
        "cap": "Lan",
        "tag7": "LLANOW1",
        "hull_mul": (0.94, 1.04, 0.98),
        "hull_add": (0.0, 4.0, 2.0),
        "target_hue": 148.0,
        "sat_scale": 1.35,
        "sat_min": 0.55,
        "val_scale": 1.20,
    },
]


def encode_dds_dxt(img_rgba: Image.Image, pixel_format: str = "DXT3") -> bytes:
    """Encode an RGBA PIL image as DXT3 or DXT5 DDS with full mipmaps and a valid 128-byte header."""
    w, h = img_rgba.size
    src = img_rgba.convert("RGBA")

    mip_blobs = []
    cw, ch = w, h
    while True:
        mip_img = src if (cw == w and ch == h) else src.resize((cw, ch), Image.Resampling.LANCZOS)
        buf = io.BytesIO()
        mip_img.save(buf, format="DDS", pixel_format=pixel_format)
        raw = buf.getvalue()
        if len(raw) <= 128:
            raise RuntimeError(f"Unexpected Pillow DDS output len={len(raw)} for {cw}x{ch}")
        mip_blobs.append(raw[128:])
        if cw == 1 and ch == 1:
            break
        cw = max(1, cw >> 1)
        ch = max(1, ch >> 1)

    mip_count = len(mip_blobs)
    fourcc = pixel_format.encode("ascii")
    # Match Star Wolves Data.dat DXT3/DXT5 flags cleanly:
    # DDSD_CAPS(0x1) | DDSD_HEIGHT(0x2) | DDSD_WIDTH(0x4) | DDSD_PIXELFORMAT(0x1000) | DDSD_MIPMAPCOUNT(0x20000)
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000
    # DDPF_FOURCC(0x4)
    ddpf = struct.pack("<II4sIIIII", 32, 0x4, fourcc, 0, 0, 0, 0, 0)
    # DDSCAPS_COMPLEX(0x8) | DDSCAPS_TEXTURE(0x1000) | DDSCAPS_MIPMAP(0x400000) + dwReserved2 = 0 (5 DWORDs -> total header = 128 bytes!)
    caps = struct.pack("<5I", 0x401008, 0, 0, 0, 0)
    header = struct.pack(
        "<4sIIIIIII11I",
        b"DDS ",
        124,
        flags,
        h,
        w,
        0,
        0,
        mip_count,
        *([0] * 11),
    ) + ddpf + caps
    assert len(header) == 128
    return header + b"".join(mip_blobs)


def transform_heretic_hull_texture(orig_rgba: Image.Image) -> Image.Image:
    """Shift cool blue/cyan hull panels & lights on mship_HERETIC_id1/2 into dark gunmetal + crimson-amber."""
    arr = np.array(orig_rgba.convert("RGBA"), dtype=np.float32)
    r, g, b, a = arr[..., 0], arr[..., 1], arr[..., 2], arr[..., 3]

    # Hue approximation: cool cyan/blue when b > r or g > r + 8
    cool_mask = (b > r + 6.0) | (g > r + 10.0)
    lum = 0.299 * r + 0.587 * g + 0.114 * b

    # Cool glowing vents/stripes -> fiery crimson/amber-orange
    nr = np.where(cool_mask, np.clip(lum * 1.35 + (b - r) * 0.9 + 24.0, 0, 255), np.clip(r * 0.92 + 12.0, 0, 255))
    ng = np.where(cool_mask, np.clip(lum * 0.52 + 6.0, 0, 255), np.clip(g * 0.68, 0, 255))
    nb = np.where(cool_mask, np.clip(lum * 0.25, 0, 255), np.clip(b * 0.64, 0, 255))

    out = np.stack([nr, ng, nb, a], axis=-1).astype(np.uint8)
    return Image.fromarray(out, "RGBA")


def draw_squadron2_badge(img: Image.Image) -> Image.Image:
    """Draw a subtle, crisp Squadron II crimson/gold corner chevron + 'II' emblem."""
    out = img.copy()
    w, h = out.size
    overlay = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(overlay)

    # Bottom-right beveled corner badge
    bx0, by0 = w - 26, h - 22
    bx1, by1 = w - 3, h - 3
    poly = [(bx0 + 4, by0), (bx1, by0), (bx1, by1 - 3), (bx1 - 3, by1), (bx0, by1), (bx0, by0 + 4)]
    d.polygon(poly, fill=(24, 10, 12, 225), outline=(228, 166, 62, 235))

    # Crisp 'II' bars in warm gold with crimson inner glow
    bar_col = (248, 206, 108, 255)
    trim_col = (205, 48, 52, 255)
    d.rectangle([bx0 + 6, by0 + 4, bx0 + 8, by1 - 4], fill=trim_col)
    d.rectangle([bx0 + 7, by0 + 5, bx0 + 9, by1 - 5], fill=bar_col)
    d.rectangle([bx0 + 13, by0 + 4, bx0 + 15, by1 - 4], fill=trim_col)
    d.rectangle([bx0 + 14, by0 + 5, bx0 + 16, by1 - 5], fill=bar_col)

    return Image.alpha_composite(out, overlay)


def transform_pilot_variant_b(orig_rgba: Image.Image) -> Image.Image:
    """Mirror pilot horizontally + apply Squadron II warm crimson-gold tactical palette shift while preserving skin tones."""
    mirrored = ImageOps.mirror(orig_rgba.convert("RGBA"))
    w, h = mirrored.size
    src = mirrored.load()
    out = Image.new("RGBA", (w, h))
    dst = out.load()

    for y in range(h):
        for x in range(w):
            r, g, b, a = src[x, y]
            if a == 0:
                dst[x, y] = (0, 0, 0, 0)
                continue

            rf, gf, bf = r / 255.0, g / 255.0, b / 255.0
            hue, sat, val = colorsys.rgb_to_hsv(rf, gf, bf)

            # Detect natural warm skin tones roughly in red/orange/yellow hue band (0.0..0.13 or >= 0.94)
            is_skin = (hue <= 0.13 or hue >= 0.94) and (0.14 <= sat <= 0.68) and (val >= 0.25)

            # Directional rim highlight along left/top edge to emphasize mirrored dramatic lighting
            edge_dist = min(x / float(w), y / float(h))
            rim = max(0.0, 1.0 - edge_dist * 4.2)

            if is_skin:
                # Keep skin recognizable, slight warm golden contrast
                nr = min(255, int(r * 1.03 + rim * 18))
                ng = min(255, int(g * 0.98 + rim * 9))
                nb = min(255, int(b * 0.92 + rim * 4))
            else:
                # Cool cyan/teal/blue/green suits & backgrounds shift toward Squadron II crimson-amber / dark gunmetal
                if 0.22 <= hue <= 0.72:
                    # Map cyan/blue/green -> crimson/rust-gold (hue around 0.98..0.06)
                    new_hue = 0.985 if hue > 0.48 else 0.045
                    new_sat = min(0.88, max(0.28, sat * 1.15))
                    new_val = min(1.0, val * 0.96)
                    rr, gg, bb = colorsys.hsv_to_rgb(new_hue % 1.0, new_sat, new_val)
                    nr = int(rr * 255)
                    ng = int(gg * 255)
                    nb = int(bb * 255)
                else:
                    # Neutral armor / dark shadows get subtle warm crimson-steel grade
                    nr = min(255, int(r * 1.12 + 10))
                    ng = min(255, int(g * 0.90 + 3))
                    nb = min(255, int(b * 0.84))

                nr = min(255, int(nr + rim * 36))
                ng = min(255, int(ng + rim * 14))
                nb = min(255, int(nb + rim * 6))

            dst[x, y] = (nr, ng, nb, a)

    out = ImageEnhance.Contrast(out).enhance(1.10)
    out = ImageEnhance.Sharpness(out).enhance(1.12)
    return draw_squadron2_badge(out)


def transform_mothership_heretic(orig_rgba: Image.Image) -> Image.Image:
    """Recolor warm orange-brown panels on mothership_icon.dds into cool Heretic blue-steel matching MSHIP_hERETIC.IMD."""
    src_img = orig_rgba.convert("RGBA")
    w, h = src_img.size
    src = src_img.load()
    out = Image.new("RGBA", (w, h))
    dst = out.load()

    for y in range(h):
        for x in range(w):
            r, g, b, a = src[x, y]
            if a == 0:
                dst[x, y] = (0, 0, 0, 0)
                continue

            rf, gf, bf = r / 255.0, g / 255.0, b / 255.0
            hue, sat, val = colorsys.rgb_to_hsv(rf, gf, bf)

            # Warm orange/brown/rust armor stripes on standard Mothership -> Heretic steel-blue (hue ~0.555)
            if (hue <= 0.16 or hue >= 0.90) and sat >= 0.18:
                new_hue = 0.555
                new_sat = min(0.85, max(0.45, sat * 1.12))
                new_val = min(1.0, val * 1.02)
                rr, gg, bb = colorsys.hsv_to_rgb(new_hue, new_sat, new_val)
                nr, ng, nb = int(rr * 255), int(gg * 255), int(bb * 255)
            else:
                # Neutral steel hull -> slightly cooler slate-blue metallic tone
                nr = max(0, int(r * 0.90))
                ng = min(255, int(g * 0.96 + 2))
                nb = min(255, int(b * 1.08 + 6))

            dst[x, y] = (nr, ng, nb, a)

    out = ImageEnhance.Contrast(out).enhance(1.08)
    out = ImageEnhance.Sharpness(out).enhance(1.10)
    return out


def transform_mothership_faction(orig_rgba: Image.Image, spec: dict) -> Image.Image:
    """Vectorized HSV/RGB transform of Mothership textures/icons for a faction palette."""
    arr = np.asarray(orig_rgba.convert("RGBA"), dtype=np.float32)
    r = arr[..., 0] / 255.0
    g = arr[..., 1] / 255.0
    b = arr[..., 2] / 255.0
    a = arr[..., 3]

    mx = np.maximum(np.maximum(r, g), b)
    mn = np.minimum(np.minimum(r, g), b)
    diff = mx - mn
    sat = np.where(mx > 1e-4, diff / np.maximum(mx, 1e-4), 0.0)
    val = mx

    hue = np.zeros_like(mx)
    nz = diff > 1e-4
    mr = (mx == r) & nz
    mg = (mx == g) & nz
    mb = (mx == b) & nz
    hue[mr] = (60.0 * ((g[mr] - b[mr]) / diff[mr])) % 360.0
    hue[mg] = (60.0 * ((b[mg] - r[mg]) / diff[mg]) + 120.0) % 360.0
    hue[mb] = (60.0 * ((r[mb] - g[mb]) / diff[mb]) + 240.0) % 360.0

    def smoothstep(edge0: float, edge1: float, x: np.ndarray) -> np.ndarray:
        t = np.clip((x - edge0) / (edge1 - edge0), 0.0, 1.0)
        return t * t * (3.0 - 2.0 * t)

    # Warm orange-rust painted panels on base Mothership: hue in [345, 360] U [0, 55]
    is_warm = (hue >= 345.0) | (hue <= 55.0)
    hue_weight = np.where(
        is_warm,
        np.where(hue >= 345.0, smoothstep(345.0, 355.0, hue), 1.0 - smoothstep(42.0, 55.0, hue)),
        0.0,
    )
    sat_weight = smoothstep(0.14, 0.28, sat)
    # Preserve very bright neutral white specular/lights and cyan-blue thruster glows
    is_white_light = (
        ((sat < 0.10) & (val > 0.88))
        | ((hue >= 185.0) & (hue <= 225.0) & (val > 0.72) & (sat > 0.10))
    )
    paint_mask = np.where(is_white_light, 0.0, hue_weight * sat_weight)

    # Target accent RGB from HSV
    th = (spec["target_hue"] % 360.0) / 60.0
    new_sat = np.clip(np.maximum(spec["sat_min"], sat * spec["sat_scale"]), 0.0, 1.0)
    new_val = np.clip(val * spec["val_scale"], 0.0, 1.0)
    c = new_val * new_sat
    x = c * (1.0 - np.abs((th % 2.0) - 1.0))
    m = new_val - c
    sector = int(th) % 6
    if sector == 0:
        ar, ag, ab = c + m, x + m, m
    elif sector == 1:
        ar, ag, ab = x + m, c + m, m
    elif sector == 2:
        ar, ag, ab = m, c + m, x + m
    elif sector == 3:
        ar, ag, ab = m, x + m, c + m
    elif sector == 4:
        ar, ag, ab = x + m, m, c + m
    else:
        ar, ag, ab = c + m, m, x + m

    # Hull tone adjustment (skip pure transparent / bright specular lights)
    hm = spec["hull_mul"]
    ha = spec["hull_add"]
    hull_weight = np.where(is_white_light, 0.0, 1.0)
    hr = np.clip((r * 255.0 * hm[0] + ha[0]) * hull_weight + r * 255.0 * (1.0 - hull_weight), 0.0, 255.0) / 255.0
    hg = np.clip((g * 255.0 * hm[1] + ha[1]) * hull_weight + g * 255.0 * (1.0 - hull_weight), 0.0, 255.0) / 255.0
    hb = np.clip((b * 255.0 * hm[2] + ha[2]) * hull_weight + b * 255.0 * (1.0 - hull_weight), 0.0, 255.0) / 255.0

    or_f = paint_mask * ar + (1.0 - paint_mask) * hr
    og_f = paint_mask * ag + (1.0 - paint_mask) * hg
    ob_f = paint_mask * ab + (1.0 - paint_mask) * hb

    out = np.stack(
        [
            np.clip(or_f * 255.0, 0.0, 255.0),
            np.clip(og_f * 255.0, 0.0, 255.0),
            np.clip(ob_f * 255.0, 0.0, 255.0),
            a,
        ],
        axis=-1,
    ).astype(np.uint8)
    res = Image.fromarray(out, "RGBA")
    res = ImageEnhance.Contrast(res).enhance(1.06)
    return res


def _smoothstep(edge0: float, edge1: float, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - edge0) / (edge1 - edge0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def _tight_crop_rgba(img: Image.Image, alpha_thresh: int = 8) -> Image.Image:
    a = np.asarray(img.getchannel("A"))
    ys, xs = np.where(a > alpha_thresh)
    if len(xs) == 0 or len(ys) == 0:
        return img
    return img.crop((int(xs.min()), int(ys.min()), int(xs.max()) + 1, int(ys.max()) + 1))


def _build_pirate_skull_emblem(size: int = 256) -> Image.Image:
    """Draw a high-contrast Pirate Skull & Crossbones hull stencil in bone-white, charcoal, and crimson."""
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    s = size / 256.0

    bone = (237, 230, 218, 255)
    bone_shadow = (196, 184, 168, 255)
    charcoal = (26, 22, 24, 255)
    crimson = (204, 34, 38, 255)

    # Crossed bones behind the skull
    for sign in (-1, 1):
        cx0, cy0 = 128 - sign * 86, 178 - 44
        cx1, cy1 = 128 + sign * 86, 178 + 44
        d.line([(cx0 * s, cy0 * s), (cx1 * s, cy1 * s)], fill=charcoal, width=int(26 * s))
        d.line([(cx0 * s, cy0 * s), (cx1 * s, cy1 * s)], fill=bone_shadow, width=int(18 * s))
        for bx, by in ((cx0, cy0), (cx1, cy1)):
            for ox, oy in ((-7, -6), (7, 6)):
                r = 12 * s
                d.ellipse([(bx + ox) * s - r, (by + oy) * s - r, (bx + ox) * s + r, (by + oy) * s + r],
                          fill=bone_shadow, outline=charcoal, width=max(2, int(3 * s)))

    # Cranium outer crimson halo + charcoal rim + bone dome
    d.ellipse([54 * s, 26 * s, 202 * s, 162 * s], fill=bone, outline=crimson, width=max(3, int(5 * s)))
    d.ellipse([58 * s, 30 * s, 198 * s, 158 * s], fill=bone, outline=charcoal, width=max(2, int(3 * s)))

    # Cheekbones + lower jaw
    d.polygon([
        (68 * s, 118 * s), (188 * s, 118 * s),
        (174 * s, 158 * s), (160 * s, 196 * s),
        (96 * s, 196 * s), (82 * s, 158 * s),
    ], fill=bone, outline=charcoal)
    # Jaw teeth vertical cuts & horizontal gum line
    d.rectangle([98 * s, 160 * s, 158 * s, 192 * s], fill=bone_shadow, outline=charcoal, width=max(2, int(3 * s)))
    for tx in (110, 122, 134, 146):
        d.line([(tx * s, 160 * s), (tx * s, 192 * s)], fill=charcoal, width=max(2, int(3 * s)))
    d.line([(98 * s, 176 * s), (158 * s, 176 * s)], fill=charcoal, width=max(2, int(3 * s)))

    # Eye sockets + crimson pupil glint
    d.ellipse([76 * s, 84 * s, 118 * s, 126 * s], fill=charcoal, outline=crimson, width=max(2, int(2 * s)))
    d.ellipse([138 * s, 84 * s, 180 * s, 126 * s], fill=charcoal, outline=crimson, width=max(2, int(2 * s)))

    # Nasal cavity (inverted heart / triangle)
    d.polygon([(128 * s, 116 * s), (116 * s, 144 * s), (126 * s, 140 * s), (130 * s, 140 * s), (140 * s, 144 * s)],
              fill=charcoal)

    # Crimson forehead Pirate bandana/scar accent
    d.polygon([(88 * s, 46 * s), (112 * s, 40 * s), (132 * s, 72 * s), (118 * s, 76 * s)], fill=crimson)
    d.arc([70 * s, 42 * s, 186 * s, 94 * s], start=195, end=345, fill=crimson, width=max(3, int(5 * s)))

    return _tight_crop_rgba(img)


def build_faction_emblems(z: zipfile.ZipFile) -> dict[str, Image.Image]:
    """Extract or synthesize crisp RGBA hull emblems for all 7 Mothership factions."""
    emblems: dict[str, Image.Image] = {}

    # 1. Triada: Triada_Logo.dds
    tri = Image.open(io.BytesIO(z.read("Data/TEXTURE/Triada_Logo.dds"))).convert("RGBA")
    tri = tri.crop((12, 12, 244, 244))
    arr = np.asarray(tri, dtype=np.float32)
    mx = np.max(arr[..., :3], axis=-1)
    arr[..., 3] = _smoothstep(16.0, 42.0, mx) * 255.0
    tri = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), "RGBA")
    tri = ImageEnhance.Contrast(tri).enhance(1.08)
    emblems["tri"] = _tight_crop_rgba(tri)

    # 2. INOCO: InoCo_Logo.dds
    ino = Image.open(io.BytesIO(z.read("Data/TEXTURE/InoCo_Logo.dds"))).convert("RGBA")
    ino = ino.crop((10, 70, 246, 186))
    arr = np.asarray(ino, dtype=np.float32)
    mx = np.max(arr[..., :3], axis=-1)
    arr[..., 3] = _smoothstep(14.0, 38.0, mx) * 255.0
    ino = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), "RGBA")
    emblems["ino"] = _tight_crop_rgba(ino)

    # 3. USS: USS_Logo.dds (feathered plate edge)
    uss = Image.open(io.BytesIO(z.read("Data/TEXTURE/USS_Logo.dds"))).convert("RGBA")
    uss = uss.crop((16, 82, 496, 442))
    uw, uh = uss.size
    mask = Image.new("L", (uw, uh), 0)
    md = ImageDraw.Draw(mask)
    md.rectangle([4, 4, uw - 5, uh - 5], fill=255)
    mask = mask.filter(ImageFilter.GaussianBlur(radius=2.5))
    arr = np.asarray(uss, dtype=np.uint8).copy()
    arr[..., 3] = np.asarray(mask, dtype=np.uint8)
    emblems["uss"] = _tight_crop_rgba(Image.fromarray(arr, "RGBA"))

    # 4. Patrol: Patrol.dds (extract white winged circle interior via bottom-edge flood removal + 3px dark outline ring)
    pat_rgb = Image.open(io.BytesIO(z.read("Data/TEXTURE/Patrol.dds"))).convert("RGB")
    lum = np.asarray(pat_rgb.convert("L"), dtype=np.float32)
    pw, ph = pat_rgb.size
    white = lum > 225.0
    bg_bot = np.zeros((ph, pw), dtype=bool)
    q = deque()
    for x in range(pw):
        if white[ph - 1, x]:
            bg_bot[ph - 1, x] = True
            q.append((ph - 1, x))
    while q:
        cy, cx = q.popleft()
        for ny, nx in ((cy - 1, cx), (cy + 1, cx), (cy, cx - 1), (cy, cx + 1)):
            if 0 <= ny < ph and 0 <= nx < pw and not bg_bot[ny, nx] and lum[ny, nx] > 180.0:
                bg_bot[ny, nx] = True
                q.append((ny, nx))
    pat_interior = white & (~bg_bot)
    pat_outline_zone = np.asarray(
        Image.fromarray((pat_interior.astype(np.uint8) * 255), "L").filter(ImageFilter.MaxFilter(7))
    ) > 0
    pat_fg = pat_interior | (pat_outline_zone & (lum < 180.0))
    pa = np.zeros((ph, pw, 4), dtype=np.uint8)
    pa[pat_fg, :3] = np.where(
        pat_interior[pat_fg, None],
        np.array([255, 240, 185], dtype=np.uint8),
        np.array([24, 24, 28], dtype=np.uint8),
    )
    pa_alpha = Image.fromarray((pat_fg.astype(np.uint8) * 255), "L").filter(ImageFilter.GaussianBlur(radius=0.4))
    pa[..., 3] = np.asarray(pa_alpha, dtype=np.uint8)
    emblems["pat"] = _tight_crop_rgba(Image.fromarray(pa, "RGBA"))

    # 5. Marynarka (Imperial Navy): walrus_navy.dds golden circular Y-pillar crest
    wn = Image.open(io.BytesIO(z.read("Data/TEXTURE/walrus_navy.dds"))).convert("RGBA")
    nav = wn.crop((50, 815, 185, 945))
    narr = np.asarray(nav, dtype=np.float32)
    nr, ng, nb = narr[..., 0], narr[..., 1], narr[..., 2]
    nlum = 0.299 * nr + 0.587 * ng + 0.114 * nb
    yy, xx = np.ogrid[:narr.shape[0], :narr.shape[1]]
    in_circ = ((xx - 67) ** 2 + (yy - 65) ** 2) <= 58 ** 2
    gold = ((nr - nb) > 12.0) & ((ng - nb) > 5.0) & (nr > 75.0) & in_circ
    gold_d = np.asarray(Image.fromarray((gold.astype(np.uint8) * 255), "L").filter(ImageFilter.MaxFilter(5))) > 0
    nav_fg = gold | (gold_d & (nlum < 95.0))
    na = np.zeros((narr.shape[0], narr.shape[1], 4), dtype=np.uint8)
    na[..., :3] = np.clip(np.stack([nr * 1.25 + 15.0, ng * 1.18 + 10.0, nb * 0.92], axis=-1), 0, 255).astype(np.uint8)
    na[nav_fg & (~gold), :3] = (24, 24, 22)
    na_alpha = Image.fromarray((nav_fg.astype(np.uint8) * 255), "L").filter(ImageFilter.GaussianBlur(radius=0.4))
    na[..., 3] = np.asarray(na_alpha, dtype=np.uint8)
    emblems["nav"] = _tight_crop_rgba(Image.fromarray(na, "RGBA"))

    # 6. Llanowar: Excalibur_Llanovar.dds LS + arrowhead crest (cropped tight to remove hull brackets)
    el = Image.open(io.BytesIO(z.read("Data/TEXTURE/Excalibur_Llanovar.dds"))).convert("RGBA")
    lan = el.crop((160, 65, 325, 315)).rotate(-90, expand=True).crop((8, 22, 240, 152))
    larr = np.asarray(lan, dtype=np.float32)
    lr, lg, lb = larr[..., 0], larr[..., 1], larr[..., 2]
    lmx = np.maximum(np.maximum(lr, lg), lb)
    lan_core = (lmx < 45.0) | ((lb > lr + 10.0) & (lmx < 160.0))
    lh, lw = lan_core.shape
    vis = np.zeros_like(lan_core)
    lan_fg = np.zeros_like(lan_core)
    for sy in range(lh):
        for sx in range(lw):
            if lan_core[sy, sx] and not vis[sy, sx]:
                cq = deque([(sy, sx)])
                vis[sy, sx] = True
                pts = []
                while cq:
                    cy, cx = cq.popleft()
                    pts.append((cy, cx))
                    for ny, nx in ((cy - 1, cx), (cy + 1, cx), (cy, cx - 1), (cy, cx + 1)):
                        if 0 <= ny < lh and 0 <= nx < lw and lan_core[ny, nx] and not vis[ny, nx]:
                            vis[ny, nx] = True
                            cq.append((ny, nx))
                if len(pts) > 400:
                    for py, px in pts:
                        lan_fg[py, px] = True
    la = np.zeros((lh, lw, 4), dtype=np.uint8)
    arrow = lan_fg & (lb > lr + 10.0) & (lmx >= 45.0)
    la[lan_fg, :3] = np.clip(larr[lan_fg, :3], 0, 255).astype(np.uint8)
    la[arrow, 0] = np.clip(lr[arrow] * 0.55, 0, 255).astype(np.uint8)
    la[arrow, 1] = np.clip(lg[arrow] * 1.18 + 18.0, 0, 255).astype(np.uint8)
    la[arrow, 2] = np.clip(lb[arrow] * 0.95 + 8.0, 0, 255).astype(np.uint8)
    la[lan_fg, 3] = 255
    rim = (
        np.asarray(Image.fromarray((lan_fg.astype(np.uint8) * 255), "L").filter(ImageFilter.MaxFilter(5))) > 0
    ) & (~lan_fg)
    la[rim] = (210, 232, 222, 220)
    emblems["lan"] = _tight_crop_rgba(Image.fromarray(la, "RGBA"))

    # 7. Piraci: Procedural high-res Pirate Skull & Crossbones stencil
    emblems["pir"] = _build_pirate_skull_emblem(256)

    return emblems


def stamp_hull_emblem(
    base_rgba: Image.Image,
    emblem_rgba: Image.Image,
    box: tuple[int, int, int, int],
    flip_h: bool = False,
    flip_v: bool = False,
    rot_deg: int = 0,
    opacity: float = 0.90,
) -> None:
    """Stamp a faction emblem onto a flat UV hull box while preserving seams/grime and original alpha."""
    x0, y0, x1, y1 = box
    bw, bh = x1 - x0, y1 - y0
    if bw <= 4 or bh <= 4:
        return

    dec = emblem_rgba.copy()
    if flip_h:
        dec = ImageOps.mirror(dec)
    if flip_v:
        dec = ImageOps.flip(dec)
    if rot_deg:
        dec = dec.rotate(rot_deg, expand=True, resample=Image.Resampling.BICUBIC)

    dw, dh = dec.size
    pad_w = bw * 0.92
    pad_h = bh * 0.92
    scale = min(pad_w / max(1, dw), pad_h / max(1, dh))
    tw = max(1, int(round(dw * scale)))
    th = max(1, int(round(dh * scale)))
    dec = dec.resize((tw, th), Image.Resampling.LANCZOS)

    px = x0 + (bw - tw) // 2
    py = y0 + (bh - th) // 2

    base_arr = np.asarray(base_rgba, dtype=np.float32).copy()
    dec_arr = np.asarray(dec, dtype=np.float32)

    patch = base_arr[py:py + th, px:px + tw, :3]
    hull_lum = (0.299 * patch[..., 0] + 0.587 * patch[..., 1] + 0.114 * patch[..., 2]) / 255.0
    med_lum = float(np.median(hull_lum))
    shade = np.clip(hull_lum / max(med_lum, 0.28), 0.50, 1.10)[..., None]

    eff_alpha = ((dec_arr[..., 3] / 255.0) * opacity)[..., None]
    dec_shaded = np.clip(dec_arr[..., :3] * shade, 0.0, 255.0)
    blended = eff_alpha * dec_shaded + (1.0 - eff_alpha) * patch
    base_arr[py:py + th, px:px + tw, :3] = np.clip(blended, 0.0, 255.0)
    # Write RGB only, preserving original specular/glow alpha channel intact
    base_rgba.paste(Image.fromarray(base_arr.astype(np.uint8), "RGBA"))


def build_faction_imd(orig_imd: bytes, tag7: str) -> bytes:
    """Create a binary-identical length .IMD pointing mship_diffuse_id1/2.dds and Module:mship_addgear02 -> tag7 variants."""
    if len(tag7) != 7:
        raise ValueError(f"IMD texture tag must be exactly 7 chars, got '{tag7}'")
    tag7_b = tag7.encode("ascii")
    if len(tag7_b) != 7:
        raise ValueError(f"IMD texture tag must be 7 ASCII bytes, got '{tag7}'")

    c1 = orig_imd.count(b"mship_diffuse_id1.dds")
    c2 = orig_imd.count(b"mship_diffuse_id2.dds")
    c_ag = orig_imd.count(b"Module:mship_addgear02")
    if c1 != 4 or c2 != 4 or (c1 + c2) != 8:
        raise RuntimeError(f"Unexpected mothership.IMD texture count: id1={c1}, id2={c2}")
    if c_ag != 1:
        raise RuntimeError(f"Unexpected mothership.IMD Module:mship_addgear02 count: {c_ag}")

    out = orig_imd.replace(b"mship_diffuse_id1.dds", b"mship_" + tag7_b + b"_id1.dds")
    out = out.replace(b"mship_diffuse_id2.dds", b"mship_" + tag7_b + b"_id2.dds")
    out = out.replace(b"Module:mship_addgear02", b"Module:mship_" + tag7_b + b"_e")
    if len(out) != len(orig_imd):
        raise RuntimeError("IMD size changed after texture/module tag replacement")
    return out


def build_faction_addgear_imd(orig_addgear_imd: bytes, tag7: str) -> bytes:
    """Create a binary-identical length addgear .IMD pointing mship_addgear02.dds -> mship_<tag7>_e.dds."""
    if len(tag7) != 7:
        raise ValueError(f"Addgear IMD texture tag must be exactly 7 chars, got '{tag7}'")
    tag7_b = tag7.encode("ascii")
    if len(tag7_b) != 7:
        raise ValueError(f"Addgear IMD texture tag must be 7 ASCII bytes, got '{tag7}'")

    c_tex = orig_addgear_imd.count(b"mship_addgear02.dds")
    if c_tex != 3:
        raise RuntimeError(f"Unexpected mship_addgear02.IMD texture count: {c_tex}")

    out = orig_addgear_imd.replace(b"mship_addgear02.dds", b"mship_" + tag7_b + b"_e.dds")
    if len(out) != len(orig_addgear_imd):
        raise RuntimeError("Addgear IMD size changed after texture tag replacement")
    return out


def write_dds_sizes(img128: Image.Image, folder_base: str, filename: str) -> None:
    for sz in (128, 64, 32):
        sub_dir = os.path.join(folder_base, str(sz))
        os.makedirs(sub_dir, exist_ok=True)
        resized = img128 if sz == 128 else img128.resize((sz, sz), Image.Resampling.LANCZOS)
        out_path = os.path.join(sub_dir, filename)
        with open(out_path, "wb") as f:
            f.write(encode_dds_dxt(resized, "DXT3"))


def generate_loose_carcasses_xml(raw_xml: bytes) -> None:
    text = raw_xml.decode("utf-8", errors="replace")
    pat = re.compile(
        r'(<BigShip\s+name="Mothership_heretic">.*?<flat_image>)([^<]+)(</flat_image>.*?</BigShip>)',
        re.S,
    )
    patched, count = pat.subn(r"\1MP_Mship_Heretic\3", text, count=1)
    if count != 1:
        raise RuntimeError("Failed to patch Mothership_heretic <flat_image> in Carcasses.xml")

    mship_pat = re.compile(r'<BigShip\s+name="Mothership">.*?</BigShip>', re.S)
    mship_match = mship_pat.search(patched)
    if not mship_match:
        raise RuntimeError("Failed to locate <BigShip name=\"Mothership\"> in Carcasses.xml")
    base_block = mship_match.group(0)

    clones = []
    for spec in FACTION_MOTHERSHIPS:
        el = ET.fromstring(base_block)
        el.attrib["name"] = f"Mothership_{spec['key']}"
        mesh_el = el.find("mesh_name")
        if mesh_el is None:
            mesh_el = ET.SubElement(el, "mesh_name")
        mesh_el.text = f"mship_{spec['tag7']}"
        flat_el = el.find("flat_image")
        if flat_el is None:
            flat_el = ET.SubElement(el, "flat_image")
        flat_el.text = f"MP_Mship_{spec['cap']}"
        ET.indent(el, space="\t", level=1)
        clones.append("\t" + ET.tostring(el, encoding="unicode").strip())

    closing_idx = patched.rfind("</Carcasses>")
    if closing_idx < 0:
        raise RuntimeError("</Carcasses> tag missing in Data/Game/Carcasses.xml")
    patched = (
        patched[:closing_idx]
        + "\r\n\t<!-- StarWolvesMP Faction Mothership Variants -->\r\n"
        + "\r\n".join(clones).replace("\n", "\r\n")
        + "\r\n"
        + patched[closing_idx:]
    )
    ET.fromstring(patched)

    game_dir = os.path.join(GAME_DATA_DIR, "Game")
    os.makedirs(game_dir, exist_ok=True)
    out_xml_path = os.path.join(game_dir, "Carcasses.xml")
    with open(out_xml_path, "wb") as f:
        f.write(patched.encode("utf-8"))
    print(f"Wrote {out_xml_path} (Mothership_heretic + {len(clones)} faction Mothership variants)")


def generate_loose_pilots_xml(raw_xml: bytes) -> None:
    text = raw_xml.decode("utf-8", errors="replace")
    root = ET.fromstring(text)

    hero_names = [name for name, _ in HERO_MAP]
    by_name = {el.attrib.get("name", ""): el for el in root.findall("GamePilot")}

    snippets = []
    for name in hero_names:
        alt_name = f"MP_{name}_B"
        if alt_name in by_name:
            continue
        orig = by_name.get(name)
        if orig is None:
            raise RuntimeError(f"GamePilot '{name}' missing in Data/Game/Pilots.xml")
        clone = ET.fromstring(ET.tostring(orig, encoding="unicode"))
        clone.attrib["name"] = alt_name
        face = clone.find("face_texture")
        if face is not None:
            face.text = alt_name
        else:
            ft = ET.SubElement(clone, "face_texture")
            ft.text = alt_name
        ET.indent(clone, space="\t", level=1)
        snippets.append("\t" + ET.tostring(clone, encoding="unicode").strip())

    # Add MP_BasePilot_Heretic + MP_BasePilot_<Cap> so each Mothership variant displays its colored icon in the HUD
    base_orig = by_name.get("BasePilot")
    if base_orig is not None:
        base_entries = [("MP_BasePilot_Heretic", "MP_Mship_Heretic")] + [
            (f"MP_BasePilot_{spec['cap']}", f"MP_Mship_{spec['cap']}") for spec in FACTION_MOTHERSHIPS
        ]
        for pilot_name, face_tex in base_entries:
            if pilot_name in by_name:
                continue
            bclone = ET.fromstring(ET.tostring(base_orig, encoding="unicode"))
            bclone.attrib["name"] = pilot_name
            bface = bclone.find("face_texture")
            if bface is not None:
                bface.text = face_tex
            else:
                ft = ET.SubElement(bclone, "face_texture")
                ft.text = face_tex
            ET.indent(bclone, space="\t", level=1)
            snippets.append("\t" + ET.tostring(bclone, encoding="unicode").strip())

    closing_idx = text.rfind("</Pilots>")
    if closing_idx < 0:
        raise RuntimeError("</Pilots> tag missing in Data/Game/Pilots.xml")

    xml_out = (
        text[:closing_idx]
        + "\r\n\t<!-- StarWolvesMP Squadron II Variant B Heroes & Base Pilots -->\r\n"
        + "\r\n".join(snippets).replace("\n", "\r\n")
        + "\r\n"
        + text[closing_idx:]
    )
    # Re-parse check before writing
    ET.fromstring(xml_out)

    game_dir = os.path.join(GAME_DATA_DIR, "Game")
    os.makedirs(game_dir, exist_ok=True)
    out_xml_path = os.path.join(game_dir, "Pilots.xml")
    with open(out_xml_path, "wb") as f:
        f.write(xml_out.encode("utf-8"))
    print(f"Wrote {out_xml_path} (+{len(snippets)} MP pilot entries)")


def main() -> None:
    global GAME_DATA_DIR, DATA_DAT_PATH
    parser = argparse.ArgumentParser(description="Generate StarWolvesMP variant assets and mod_data files.")
    parser.add_argument("--game-data", default=GAME_DATA_DIR, help="Path to Star Wolves DATA directory containing Data.dat")
    parser.add_argument("--out-data", default=os.path.join(REPO_ROOT, "mod_data"), help="Output DATA directory for generated mod files")
    args = parser.parse_args()

    if args.game_data:
        GAME_DATA_DIR = args.game_data
        DATA_DAT_PATH = os.path.join(GAME_DATA_DIR, "Data.dat")
    if not DATA_DAT_PATH or not os.path.isfile(DATA_DAT_PATH):
        raise FileNotFoundError("Could not locate Data.dat. Pass --game-data <Star Wolves/DATA> or set SW_GAME_DATA.")
    out_data_dir = args.out_data
    GAME_DATA_DIR = out_data_dir

    os.makedirs(ASSETS_VARIANTS_DIR, exist_ok=True)
    pilot_tex_base = os.path.join(out_data_dir, "TEXTURE", "Interface", "Pilot")
    carcass_tex_base = os.path.join(out_data_dir, "TEXTURE", "Interface", "Carcass")
    tex_root = os.path.join(out_data_dir, "TEXTURE")
    obj_root = os.path.join(out_data_dir, "OBJECT")
    os.makedirs(tex_root, exist_ok=True)
    os.makedirs(obj_root, exist_ok=True)

    preview_rows = []
    with zipfile.ZipFile(DATA_DAT_PATH, "r") as z:
        for name, dds_path in HERO_MAP:
            orig = Image.open(io.BytesIO(z.read(dds_path))).convert("RGBA")
            var_b = transform_pilot_variant_b(orig)
            png_path = os.path.join(ASSETS_VARIANTS_DIR, f"{name}_b.png")
            var_b.save(png_path, "PNG")
            write_dds_sizes(var_b, pilot_tex_base, f"MP_{name}_B.dds")
            preview_rows.append((name, orig, var_b))
            print(f"Generated {name}_b.png + MP_{name}_B.dds (32/64/128)")

        mship_orig = Image.open(io.BytesIO(z.read(MOTHERSHIP_DDS))).convert("RGBA")
        mship_her = transform_mothership_heretic(mship_orig)
        mship_her.save(os.path.join(ASSETS_VARIANTS_DIR, "Mothership_heretic.png"), "PNG")
        write_dds_sizes(mship_her, carcass_tex_base, "MP_Mship_Heretic.dds")
        write_dds_sizes(mship_her, pilot_tex_base, "MP_Mship_Heretic.dds")
        preview_rows.append(("Mothership_heretic", mship_orig, mship_her))
        print("Generated Mothership_heretic.png + MP_Mship_Heretic.dds (32/64/128 DXT3+mips, blue-steel)")

        # Generate 7 faction Mothership models, rear engine pods, 1024x1024 DXT5 hull/pod textures, and 32/64/128 icons
        orig_imd = z.read(MOTHERSHIP_IMD)
        orig_id1 = Image.open(io.BytesIO(z.read(MOTHERSHIP_TEX_ID1))).convert("RGBA")
        orig_id2 = Image.open(io.BytesIO(z.read(MOTHERSHIP_TEX_ID2))).convert("RGBA")
        orig_addgear_imd = z.read(MOTHERSHIP_ADDGEAR_IMD)
        orig_addgear_tex = Image.open(io.BytesIO(z.read(MOTHERSHIP_ADDGEAR_TEX))).convert("RGBA")
        emblems = build_faction_emblems(z)

        faction_tiles = [("Standard (pl)", mship_orig, orig_id1, orig_addgear_tex), ("Heretic", mship_her, None, None)]
        emblem_preview_rows = []
        for spec in FACTION_MOTHERSHIPS:
            tag7 = spec["tag7"]
            emblem = emblems[spec["key"]]
            imd_bytes = build_faction_imd(orig_imd, tag7)
            imd_path = os.path.join(obj_root, f"mship_{tag7}.IMD")
            with open(imd_path, "wb") as f:
                f.write(imd_bytes)

            ag_imd_bytes = build_faction_addgear_imd(orig_addgear_imd, tag7)
            ag_imd_path = os.path.join(obj_root, f"mship_{tag7}_e.IMD")
            with open(ag_imd_path, "wb") as f:
                f.write(ag_imd_bytes)

            tex1 = transform_mothership_faction(orig_id1, spec)
            tex2 = transform_mothership_faction(orig_id2, spec)
            for x0, y0, x1, y1, fh, fv, rot, op in ID1_DECAL_ZONES:
                stamp_hull_emblem(tex1, emblem, (x0, y0, x1, y1), flip_h=fh, flip_v=fv, rot_deg=rot, opacity=op)
            for x0, y0, x1, y1, fh, fv, rot, op in ID2_DECAL_ZONES:
                stamp_hull_emblem(tex2, emblem, (x0, y0, x1, y1), flip_h=fh, flip_v=fv, rot_deg=rot, opacity=op)

            tex_ag = transform_mothership_faction(orig_addgear_tex, spec)
            with open(os.path.join(tex_root, f"mship_{tag7}_id1.dds"), "wb") as f:
                f.write(encode_dds_dxt(tex1, "DXT5"))
            with open(os.path.join(tex_root, f"mship_{tag7}_id2.dds"), "wb") as f:
                f.write(encode_dds_dxt(tex2, "DXT5"))
            with open(os.path.join(tex_root, f"mship_{tag7}_e.dds"), "wb") as f:
                f.write(encode_dds_dxt(tex_ag, "DXT5"))

            emblem_preview_rows.append((spec["key"], emblem, tex2.convert("RGB"), tex1.convert("RGB")))

            icon = transform_mothership_faction(mship_orig, spec)
            icon.save(os.path.join(ASSETS_VARIANTS_DIR, f"Mothership_{spec['key']}.png"), "PNG")
            icon_dds = f"MP_Mship_{spec['cap']}.dds"
            write_dds_sizes(icon, carcass_tex_base, icon_dds)
            write_dds_sizes(icon, pilot_tex_base, icon_dds)

            faction_tiles.append((f"{spec['key']} ({tag7})", icon, tex1, tex_ag))
            print(f"Generated Mothership_{spec['key']} -> {imd_path}, {ag_imd_path}, mship_{tag7}_{{id1,id2,e}}.dds, {icon_dds}")

        # Remove any legacy custom 3D hull overrides so Star Wolves uses its native blue MSHIP_hERETIC textures
        for tex_name in ("mship_HERETIC_id1.dds", "mship_HERETIC_id2.dds"):
            old_p = os.path.join(tex_root, tex_name)
            if os.path.exists(old_p):
                os.remove(old_p)
                print(f"Removed unused loose override {old_p}")

        generate_loose_pilots_xml(z.read("Data/Game/Pilots.xml"))
        generate_loose_carcasses_xml(z.read("Data/Game/Carcasses.xml"))

    # Contact sheet preview for verification
    os.makedirs(os.path.dirname(SCRATCH_PREVIEW_PATH), exist_ok=True)
    cols = 3
    rows = 3
    cell_w, cell_h = 272, 144
    sheet = Image.new("RGBA", (cols * cell_w, rows * cell_h), (12, 20, 24, 255))
    for idx, (label, orig, alt) in enumerate(preview_rows):
        cx = (idx % cols) * cell_w + 8
        cy = (idx // cols) * cell_h + 8
        sheet.alpha_composite(orig, (cx, cy))
        sheet.alpha_composite(alt, (cx + 132, cy))
    sheet.save(SCRATCH_PREVIEW_PATH, "PNG")
    print(f"Saved preview sheet to {SCRATCH_PREVIEW_PATH}")

    # Visual verification sheet for all 9 Mothership variants + 1024x1024 id1 hull & engine pod thumbnails
    ms_cols = 3
    ms_rows = 3
    ms_cw, ms_ch = 416, 152
    ms_sheet = Image.new("RGBA", (ms_cols * ms_cw, ms_rows * ms_ch), (12, 20, 24, 255))
    draw = ImageDraw.Draw(ms_sheet)
    for idx, (label, icon_im, tex_im, ag_im) in enumerate(faction_tiles):
        cx = (idx % ms_cols) * ms_cw + 8
        cy = (idx // ms_cols) * ms_ch + 20
        draw.text((cx, cy - 16), label, fill=(220, 235, 245, 255))
        ms_sheet.alpha_composite(icon_im, (cx, cy))
        if tex_im is not None:
            thumb = tex_im.resize((128, 128), Image.Resampling.LANCZOS)
            ms_sheet.alpha_composite(thumb, (cx + 136, cy))
        if ag_im is not None:
            ag_thumb = ag_im.resize((128, 128), Image.Resampling.LANCZOS)
            ms_sheet.alpha_composite(ag_thumb, (cx + 268, cy))
    ms_sheet.save(MOTHERSHIP_PREVIEW_PATH, "PNG")
    print(f"Saved mothership faction preview sheet to {MOTHERSHIP_PREVIEW_PATH}")

    # Dedicated verification sheet for all 7 extracted emblems + zoomed flank/top/rear deck hull crops
    row_h = 112
    sheet_w = 820
    em_sheet = Image.new("RGBA", (sheet_w, len(emblem_preview_rows) * row_h + 16), (22, 26, 32, 255))
    ed = ImageDraw.Draw(em_sheet)
    for idx, (fkey, emb, t2_rgb, t1_rgb) in enumerate(emblem_preview_rows):
        ry = idx * row_h + 8
        ed.text((8, ry + 4), fkey.upper(), fill=(230, 238, 245, 255))
        # 1. Extracted transparent emblem on dark slate checkerboard tile
        tile = Image.new("RGBA", (96, 96), (34, 38, 46, 255))
        td = ImageDraw.Draw(tile)
        for cy_c in range(0, 96, 12):
            for cx_c in range(0, 96, 12):
                if ((cx_c // 12) + (cy_c // 12)) % 2 == 1:
                    td.rectangle([cx_c, cy_c, cx_c + 11, cy_c + 11], fill=(44, 48, 56, 255))
        sc = min(88.0 / max(1, emb.width), 88.0 / max(1, emb.height))
        eth = emb.resize((max(1, int(emb.width * sc)), max(1, int(emb.height * sc))), Image.Resampling.LANCZOS)
        tile.alpha_composite(eth, ((96 - eth.width) // 2, (96 - eth.height) // 2))
        em_sheet.alpha_composite(tile, (56, ry + 8))

        # 2. id2 Upper Flank Port (550, 40, 740, 120) -> resize to height 96
        c_flank = t2_rgb.crop((550, 40, 740, 120)).resize((228, 96), Image.Resampling.LANCZOS).convert("RGBA")
        em_sheet.alpha_composite(c_flank, (164, ry + 8))

        # 3. id2 Top Mid+Bow Deck (150, 380, 435, 475) -> resize to height 96
        c_top = t2_rgb.crop((150, 380, 435, 475)).resize((288, 96), Image.Resampling.LANCZOS).convert("RGBA")
        em_sheet.alpha_composite(c_top, (404, ry + 8))

        # 4. id1 Rear Dorsal Deck (530, 505, 640, 610) -> resize to 100x96
        c_rear = t1_rgb.crop((530, 505, 640, 610)).resize((100, 96), Image.Resampling.LANCZOS).convert("RGBA")
        em_sheet.alpha_composite(c_rear, (704, ry + 8))

    em_sheet.save(MOTHERSHIP_EMBLEMS_PREVIEW_PATH, "PNG")
    print(f"Saved mothership emblems preview sheet to {MOTHERSHIP_EMBLEMS_PREVIEW_PATH}")


if __name__ == "__main__":
    main()
