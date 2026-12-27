"""Make tomato leaflet textures and outlines for the Unreal plant (checklist step B1b.2).

Generated leaflets (no photos needed):
    uv run python tools/make_leaflet_textures.py --generate 12

Each leaflet is drawn from tomato leaf traits: an ovate outline with a long pointed tip, 2-4 lobes
with pointed sinuses on the lower part, sharp serrations leaning towards the tip, slight asymmetry; a midrib
with curved side veins and a faint finer net; a darker front and a paler back; broad colour
blotches. Puckering between the veins goes into the normal map only: drawn into the colour it
reads as disease spots, so every base colour texture must pass lesion_like_regions().

Output (folder from the profile's data.leaflets_dir unless --out):
    leaflet_##_front.png, leaflet_##_back.png   RGBA, alpha = leaflet
    leaflet_##_normal.png                       RGB tangent-space normal (DirectX / Unreal: green = +v, down)
    leaflets.json                               outline and sizes of every leaflet
UV convention (Unreal): origin top-left, u right, v down; the tip is at the top (v = margin), the
base (where the leaflet stalk joins) at the bottom (v = 1 - margin). The leaflet's bounding box
fills [margin, 1 - margin] on both axes, so for a leaflet L mm long Unreal uses
mm_per_v = L / (1 - 2 margin) and mm_per_u = L * width_to_length / (1 - 2 margin).
Textures are size x size/2 pixels (v x u). Photo mode (real leaflet scans) comes with step B1b.1.
"""

from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

from make_lesion_stamps import label_regions
from profiles import load_profile

FILE_PATTERN = "leaflet_{:02d}_{}.png"
MARGIN = 1.0 / 64  # UV border around the leaflet's bounding box
POINTS_PER_SIDE = 120  # enough for sharp serrations; outline has 2 * (POINTS_PER_SIDE + 1) - 2 points
SUPERSAMPLE = 2  # alpha edge antialiasing

# lesion_like_regions: a connected patch of pixels that are clearly darker than their surroundings
# or not green (red >= NOT_GREEN * green: brown, yellow, grey) and bigger than MAX_SPOT_FRACTION of
# the leaflet is lesion-like. 0.05 % of a 1024 px leaflet is about 150 px, a spot of about 0.8 mm
# on a 60 mm leaflet, below the smallest lesion the simulator draws.
DARK_RATIO = 0.75
NOT_GREEN = 0.9
MAX_SPOT_FRACTION = 0.0005
LOCAL_RADIUS_PX = 24
EDGE_PX = 4


def default_out_dir(profile: str) -> Path:
    return load_profile(profile).data.leaflets_dir


# ---------- outline ----------

def leaflet_outline(rng: np.random.Generator) -> tuple[np.ndarray, float]:
    """Outline in UV (N x 2, positive orientation in (u, v)) and the real width / length ratio.

    Each side is a width x(t) along the midrib (t = 0 base, 1 tip), so it stays one width per height as FLeafletMesh
    needs. Tomato leaflets (B1b.9, reference photo): 2-4 rounded lobes with pointed sinuses, deepest near the base and
    gone before the long tip, and sharp serrations leaning towards the tip on every lobe.
    """
    half_width = rng.uniform(0.28, 0.36)  # of the length, at the widest point before lobes and teeth
    asym = rng.uniform(-0.05, 0.05)
    widest = rng.uniform(0.85, 1.0)  # envelope exponent: smaller puts the widest point nearer the base
    tip_start = rng.uniform(0.65, 0.75)
    sides = []
    for side in (-1.0, 1.0):
        lobes = rng.uniform(2.0, 4.0)  # lobes along the lobed part of the side
        lobe_phase = rng.uniform(0.0, 0.4)
        depth = rng.uniform(0.35, 0.6)  # sinus depth at the base, as a fraction of the width there
        teeth = rng.uniform(12, 18)
        phase = rng.uniform(0, 1)
        amp = rng.uniform(0.08, 0.16, 64)  # serration height, of the half width
        sides.append((side, lobes, lobe_phase, depth, teeth, phase, amp))

    def x_at(t: float, side: float, lobes: float, lobe_phase: float, depth: float, teeth: float, phase: float,
             amp: np.ndarray) -> float:
        env = math.sin(math.pi * t ** widest) ** 0.8 * (1 - 0.2 * t)
        env *= 1 - 0.6 * max(0.0, t - tip_start) / (1 - tip_start)  # long pointed tip
        # Lobes over the lower part: rounded, leaning towards the tip, with pointed sinuses between them.
        lobed = max(0.0, 1.0 - t / tip_start)
        g = (lobes * t / tip_start + lobe_phase) % 1.0
        lobe = math.sin(math.pi * g ** 1.6) ** 0.6
        env *= 1 - depth * lobed * (1 - lobe)
        # Serrations: a sawtooth that rises towards the tip and drops sharply, smaller in the sinuses.
        k, f = divmod(teeth * t + phase, 1.0)
        tooth = amp[int(k) % len(amp)] * f ** 1.5 * (0.4 + 0.6 * lobe)
        w = env * (1 + side * asym) + tooth * math.sin(math.pi * t) ** 0.5
        return side * half_width * max(w, 0.0)

    ts = np.linspace(0.0, 1.0, POINTS_PER_SIDE + 1)
    right = [(x_at(t, *sides[1]), t) for t in ts]
    left = [(x_at(t, *sides[0]), t) for t in ts[::-1]]
    # base (t = 0) and tip (t = 1) are on the midrib (x = 0) for both sides: drop the duplicates
    pts = np.array(right + left[1:-1])  # x across (real units of length), t along, base to tip
    x0, x1 = pts[:, 0].min(), pts[:, 0].max()
    width_to_length = float(x1 - x0)  # t spans exactly 0..1
    span = 1 - 2 * MARGIN
    u = MARGIN + (pts[:, 0] - x0) / (x1 - x0) * span
    v = MARGIN + (1 - pts[:, 1]) * span  # tip at the top
    poly = np.column_stack([u, v])
    if polygon_area(poly) < 0:
        poly = poly[::-1]
    return poly, width_to_length


def polygon_area(poly: np.ndarray) -> float:
    """Signed shoelace area in (u, v)."""
    u, v = poly[:, 0], poly[:, 1]
    return 0.5 * float(np.sum(u * np.roll(v, -1) - np.roll(u, -1) * v))


# ---------- textures ----------

def value_noise(rng: np.random.Generator, shape: tuple[int, int], cells: int) -> np.ndarray:
    """Smooth noise in 0..1 with about `cells` features along the first axis."""
    h, w = shape
    grid = rng.random((cells + 2, max(2, cells * w // h + 2))).astype(np.float32)
    img = Image.fromarray(grid, "F").resize((w, h), Image.Resampling.BICUBIC)
    return np.clip(np.asarray(img), 0.0, 1.0)


def box_mean(img: np.ndarray, r: int) -> np.ndarray:
    """Mean over a (2r+1)^2 window, edges clamped, via an integral image."""
    p = np.pad(img.astype(np.float64), r + 1, mode="edge")
    c = p.cumsum(0).cumsum(1)
    n = 2 * r + 1
    s = c[n:, n:] - c[:-n, n:] - c[n:, :-n] + c[:-n, :-n]
    return s[: img.shape[0], : img.shape[1]] / (n * n)


def to_px(poly: np.ndarray, w: int, h: int) -> list[tuple[float, float]]:
    return [(u * w, v * h) for u, v in poly]


def vein_height(rng: np.random.Generator, poly: np.ndarray, mask: np.ndarray, width_to_length: float) -> np.ndarray:
    """Height of the vein relief in 0..1: midrib, curved side veins, faint net."""
    h, w = mask.shape
    img = Image.new("L", (w, h), 0)
    draw = ImageDraw.Draw(img)
    span = 1 - 2 * MARGIN
    scale = h / 1024

    def px(x: float, t: float) -> tuple[float, float]:  # real coords (x across, t along) to pixels
        return ((MARGIN + (x / width_to_length + 0.5) * span) * w, (MARGIN + (1 - t) * span) * h)

    base, tip = px(0, 0), px(0, 1)
    draw.line([base, tip], fill=255, width=max(2, round(9 * scale)))
    n_side = int(rng.integers(6, 9))
    for k in range(n_side):
        t0 = 0.06 + 0.8 * (k + rng.uniform(-0.2, 0.2)) / n_side
        for side in (-1, 1):
            angle = math.radians(rng.uniform(40, 55))
            x, t, pts = 0.0, t0, []
            for _ in range(80):
                p = px(x, t)
                c, r = int(p[0]), int(p[1])
                if not (0 <= r < h and 0 <= c < w) or mask[r, c] < 0.5:
                    break
                pts.append(p)
                x += side * 0.008 * math.sin(angle)
                t += 0.008 * math.cos(angle)
                angle *= 0.975  # bends towards the tip
            if len(pts) > 2:
                draw.line(pts[:-2], fill=165, width=max(1, round(4 * scale)))
    veins = np.asarray(img, np.float32) / 255.0
    net = value_noise(rng, (h, w), 40)
    net = np.clip(1 - np.abs(net - 0.5) * 10, 0, 1) * 0.12
    height = np.maximum(veins, net)
    r = max(1, round(2 * scale))
    return box_mean(box_mean(height, r), r).astype(np.float32)  # about a Gaussian blur


def leaflet_textures(rng: np.random.Generator, poly: np.ndarray, width_to_length: float, size: int) -> dict[str, np.ndarray]:
    h, w = size, size // 2
    big = Image.new("L", (w * SUPERSAMPLE, h * SUPERSAMPLE), 0)
    ImageDraw.Draw(big).polygon(to_px(poly, w * SUPERSAMPLE, h * SUPERSAMPLE), fill=255)
    alpha = np.asarray(big.resize((w, h), Image.Resampling.BOX))
    mask = alpha.astype(np.float32) / 255.0

    veins = vein_height(rng, poly, mask, width_to_length)
    blotch = value_noise(rng, (h, w), 6)
    fine = value_noise(rng, (h, w), 120)
    pucker = value_noise(rng, (h, w), 28) * (1 - np.clip(veins * 3, 0, 1))

    hue = rng.uniform(-1, 1)  # leaflet to leaflet: a little more yellow or blue
    front = np.array([52 + 6 * hue, 98, 36 - 4 * hue], np.float32)  # upper side, deep green
    back = np.array([96 + 6 * hue, 134, 72 - 4 * hue], np.float32)  # lower side, paler
    vein_rgb = np.array([128, 160, 82], np.float32)
    shade = (0.86 + 0.22 * blotch + 0.08 * (fine - 0.5) + 0.05 * (pucker - 0.5))[..., None]
    out: dict[str, np.ndarray] = {}
    inside = mask > 0.5
    for name, base_rgb, vein_mix in (("front", front, 0.55), ("back", back, 0.8)):
        k = (vein_mix * np.clip(veins, 0, 1))[..., None]
        rgb = np.clip((base_rgb * shade) * (1 - k) + vein_rgb * k, 0, 255)
        rgb[~inside] = rgb[inside].mean(axis=0)  # no dark fringe in the mips
        out[name] = np.dstack([np.round(rgb), alpha]).astype(np.uint8)

    relief = (veins * 6.0 - pucker * 4.0) * (h / 1024)  # veins raised, areoles bulging
    d_row, d_col = np.gradient(relief)
    n = np.dstack([-d_col, -d_row, np.ones_like(relief)])  # DirectX: green follows +v (down)
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    out["normal"] = np.round((n * 0.5 + 0.5) * 255).astype(np.uint8)
    return out


# ---------- healthy-leaf check ----------

def lesion_like_regions(rgba: np.ndarray) -> list[dict]:
    """Connected patches on the leaflet that look like a spot: clearly darker than their
    surroundings, or not green, and bigger than MAX_SPOT_FRACTION of the leaflet.
    Returns [{"box": [x0, y0, x1, y1], "area_px": n}], largest first; [] for a healthy leaflet."""
    rgb = rgba[..., :3].astype(np.float64)
    leaf = rgba[..., 3] == 255
    if not leaf.any():
        return []
    core = box_mean(leaf.astype(np.float64), EDGE_PX) > 0.999  # skip the antialiased edge
    lum = rgb @ np.array([0.299, 0.587, 0.114])
    local = box_mean(lum * leaf, LOCAL_RADIUS_PX) / np.maximum(box_mean(leaf.astype(np.float64), LOCAL_RADIUS_PX), 1e-6)
    odd = core & ((lum < DARK_RATIO * local) | (rgb[..., 0] >= NOT_GREEN * rgb[..., 1]))
    limit = MAX_SPOT_FRACTION * leaf.sum()
    regions = []
    for region in label_regions(odd.astype(np.uint8)):
        if len(region) > limit:
            (r0, c0), (r1, c1) = region.min(axis=0), region.max(axis=0) + 1
            regions.append({"box": [int(c0), int(r0), int(c1), int(r1)], "area_px": int(len(region))})
    return sorted(regions, key=lambda r: -r["area_px"])


# ---------- generation ----------

def generate_leaflet(seed: int, index: int, size: int) -> tuple[dict, dict[str, np.ndarray]]:
    rng = np.random.default_rng([seed, index])  # a leaflet does not depend on how many are made
    poly, width_to_length = leaflet_outline(rng)
    images = leaflet_textures(rng, poly, width_to_length, size)
    tip_i = int(np.argmin(poly[:, 1]))
    base_i = int(np.argmax(poly[:, 1]))
    front_mean = images["front"][images["front"][..., 3] == 255, :3].mean(axis=0) / 255.0
    translucency = np.clip(front_mean * np.array([1.5, 1.6, 0.7]), 0, 1)  # light through the leaf: yellow-green
    entry = {
        "index": index,
        "front": FILE_PATTERN.format(index, "front"),
        "back": FILE_PATTERN.format(index, "back"),
        "normal": FILE_PATTERN.format(index, "normal"),
        "outline": [[round(float(u), 6), round(float(v), 6)] for u, v in poly],
        "tip_uv": [round(float(c), 6) for c in poly[tip_i]],
        "base_uv": [round(float(c), 6) for c in poly[base_i]],
        "margin": MARGIN,
        "width_to_length": round(width_to_length, 6),
        "translucency_rgb": [round(float(c), 4) for c in translucency],
    }
    entry["area_uv"] = round(polygon_area(np.array(entry["outline"])), 8)
    return entry, images


def generate_leaflets(out: Path, count: int, size: int = 1024, seed: int = 0) -> list[dict]:
    """Write `count` generated leaflets and leaflets.json to `out`. Returns the index entries.
    Raises RuntimeError if a texture fails the healthy-leaf check (a bug in the generator)."""
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    entries = []
    for index in range(1, count + 1):
        entry, images = generate_leaflet(seed, index, size)
        for key in ("front", "back"):
            spots = lesion_like_regions(images[key])
            if spots:
                raise RuntimeError(f"generated leaflet {index} ({key}) has lesion-like spots: {spots[:3]}")
        for key, mode in (("front", "RGBA"), ("back", "RGBA"), ("normal", "RGB")):
            Image.fromarray(images[key], mode).save(out / entry[key])
        entries.append(entry)
    index_doc = {"source": "generated", "seed": seed, "size": [size // 2, size], "leaflets": entries}
    (out / "leaflets.json").write_text(json.dumps(index_doc, indent=1) + "\n")
    return entries


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--profile", default="dev_mac", help="profile for the default folder (default dev_mac)")
    parser.add_argument("--out", type=Path, help="output folder (default: profile data.leaflets_dir)")
    parser.add_argument("--generate", type=int, metavar="N", help="write N generated leaflets")
    parser.add_argument("--size", type=int, default=1024, help="texture height in pixels, a power of two; width is half (default 1024)")
    parser.add_argument("--seed", type=int, default=0, help="seed (default 0)")
    args = parser.parse_args(argv)

    if args.generate is None:
        parser.error("give --generate N (photo mode comes with step B1b.1)")
    if args.size < 64 or args.size & (args.size - 1):
        parser.error("--size must be a power of two, at least 64")
    out = args.out or default_out_dir(args.profile)
    written = generate_leaflets(out, args.generate, args.size, args.seed)
    print(f"wrote {len(written)} leaflets to {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
