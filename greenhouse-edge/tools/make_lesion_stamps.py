"""Make RGBA lesion stamps for the Unreal lesion system (checklist step B2.1).

From PlantSeg (training split only, so val/test images never leak into the simulator):
    uv run python tools/make_lesion_stamps.py --plantseg data/plantseg --count 40
Procedural stand-ins until PlantSeg is in data/plantseg/:
    uv run python tools/make_lesion_stamps.py --synthetic 30

PlantSeg layout expected: images/<split>/<name>.jpg|png and annotations/<split>/<name>.png,
where a non-zero mask pixel is lesion. Every 4-connected lesion region becomes one stamp:
a square crop centred on it, with alpha = the region's mask, resized to --size.
Size rule (Unreal relies on it): the opaque blotch spans OPAQUE_FRACTION of the stamp width along
its longest side, centred. Unreal draws a lesion of radius r as a stamp 2 r / OPAQUE_FRACTION wide.
Output: lesion_stamp_###.png plus stamps.json (source and box of every stamp).
Defaults come from the profile's data section (lesion_stamps_dir, plantseg_dir).
"""

from __future__ import annotations

import argparse
import json
import math
import sys
from collections import deque
from pathlib import Path

import numpy as np
from PIL import Image

from profiles import load_profile

TRAIN_SPLIT = "train"
IMAGE_SUFFIXES = (".jpg", ".jpeg", ".png")
STAMP_PATTERN = "lesion_stamp_{:03d}.png"
OPAQUE_FRACTION = 0.72  # opaque diameter / stamp width; keep in step with ALesionManager


def default_out_dir(profile: str) -> Path:
    return load_profile(profile).data.lesion_stamps_dir


def default_plantseg_dir(profile: str) -> Path:
    return load_profile(profile).data.plantseg_dir


def label_regions(mask: np.ndarray) -> list[np.ndarray]:
    """4-connected regions of mask > 0, in scan order; each as an (N, 2) array of (row, col)."""
    todo = mask > 0
    height, width = todo.shape
    regions = []
    for row, col in zip(*np.nonzero(todo)):
        if not todo[row, col]:
            continue
        todo[row, col] = False
        queue = deque([(row, col)])
        pixels = []
        while queue:
            r, c = queue.popleft()
            pixels.append((r, c))
            for nr, nc in ((r - 1, c), (r + 1, c), (r, c - 1), (r, c + 1)):
                if 0 <= nr < height and 0 <= nc < width and todo[nr, nc]:
                    todo[nr, nc] = False
                    queue.append((nr, nc))
        regions.append(np.array(pixels))
    return regions


def square_crop(rgb: np.ndarray, region: np.ndarray) -> np.ndarray:
    """RGBA square centred on the region, sized so the region's longest side is OPAQUE_FRACTION of it.
    Alpha is the region's mask; pixels beyond the image edge are transparent."""
    (r0, c0), (r1, c1) = region.min(axis=0), region.max(axis=0) + 1
    side = math.ceil(max(r1 - r0, c1 - c0) / OPAQUE_FRACTION)
    top = (r0 + r1 - side) // 2
    left = (c0 + c1 - side) // 2
    out = np.zeros((side, side, 4), np.uint8)
    ys, xs = slice(max(top, 0), min(top + side, rgb.shape[0])), slice(max(left, 0), min(left + side, rgb.shape[1]))
    out[ys.start - top:ys.stop - top, xs.start - left:xs.stop - left, :3] = rgb[ys, xs]
    out[region[:, 0] - top, region[:, 1] - left, 3] = 255
    return out


def write_index(out: Path, source: str, stamps: list[dict]) -> None:
    (out / "stamps.json").write_text(json.dumps({"source": source, "stamps": stamps}, indent=2) + "\n")


def cut_stamps(
    plantseg: Path,
    split: str,
    out: Path,
    count: int,
    size: int | None = 128,
    pad: int = 4,
    min_area: int = 64,
) -> list[Path]:
    """Cut up to count stamps from the training split. Returns the written files in order."""
    if split != TRAIN_SPLIT:
        raise ValueError(f"stamps come from the '{TRAIN_SPLIT}' split only, not '{split}' (keeps val/test out of the simulator)")
    images_dir = Path(plantseg) / "images" / split
    masks_dir = Path(plantseg) / "annotations" / split
    if not images_dir.is_dir() or not masks_dir.is_dir():
        raise FileNotFoundError(f"PlantSeg not found: need {images_dir} and {masks_dir} (images/{split}, annotations/{split})")
    out.mkdir(parents=True, exist_ok=True)

    written: list[Path] = []
    index: list[dict] = []
    for image_path in sorted(p for p in images_dir.iterdir() if p.suffix.lower() in IMAGE_SUFFIXES):
        mask_path = masks_dir / f"{image_path.stem}.png"
        if not mask_path.exists():
            continue
        rgb = np.asarray(Image.open(image_path).convert("RGB"))
        mask = np.asarray(Image.open(mask_path))
        if mask.ndim == 3:
            mask = mask[..., 0]
        if mask.shape != rgb.shape[:2]:
            continue
        for region in label_regions(mask):
            if len(region) < min_area:
                continue
            (r0, c0), (r1, c1) = region.min(axis=0), region.max(axis=0) + 1
            y0, x0 = max(0, r0 - pad), max(0, c0 - pad)
            y1, x1 = min(mask.shape[0], r1 + pad), min(mask.shape[1], c1 + pad)
            path = out / STAMP_PATTERN.format(len(written) + 1)
            if size is None:  # raw padded crop, for checking
                alpha = np.zeros((y1 - y0, x1 - x0), np.uint8)
                alpha[region[:, 0] - y0, region[:, 1] - x0] = 255
                Image.fromarray(np.dstack([rgb[y0:y1, x0:x1], alpha]), "RGBA").save(path)
            else:
                square = Image.fromarray(square_crop(rgb, region), "RGBA")
                square.resize((size, size), Image.Resampling.LANCZOS).save(path)
            written.append(path)
            index.append({
                "file": path.name,
                "source": image_path.relative_to(plantseg).as_posix(),
                "box": [int(x0), int(y0), int(x1), int(y1)],
                "area_px": int(len(region)),
            })
            if len(written) >= count:
                write_index(out, "plantseg", index)
                return written
    write_index(out, "plantseg", index)
    return written


def synthetic_stamp(rng: np.random.Generator, size: int) -> np.ndarray:
    """Irregular brown blotch: dark necrotic ring, lighter centre, faint yellow halo, soft alpha. RGBA uint8."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float64)
    centre = (size - 1) / 2
    dx, dy = xx - centre, yy - centre
    radius = np.hypot(dx, dy)
    theta = np.arctan2(dy, dx)

    # Outline: a few random harmonics so every blotch is lobed differently, scaled so the widest
    # point reaches OPAQUE_FRACTION / 2 of the stamp (the size rule).
    outline = np.ones_like(theta)
    for k in range(2, 7):
        outline += rng.uniform(0.02, 0.10) / math.sqrt(k - 1) * np.cos(k * theta + rng.uniform(0, 2 * math.pi))
    base = (OPAQUE_FRACTION * size / 2) / outline.max()
    inside = radius <= base * outline
    rows, cols = np.nonzero(inside)
    extent = max(rows.max() - rows.min() + 1, cols.max() - cols.min() + 1)
    base *= OPAQUE_FRACTION * size / extent  # measured box, not the widest radius
    t = radius / (base * outline)  # 0 at the centre, 1 on the outline

    noise = rng.normal(0, 1, (size // 8 + 1, size // 8 + 1))
    noise = np.asarray(Image.fromarray(noise.astype(np.float32), "F").resize((size, size), Image.Resampling.BICUBIC))
    noise = noise / (np.abs(noise).max() + 1e-9)

    centre_rgb = np.array(rng.uniform([125, 85, 40], [150, 105, 55]))
    ring_rgb = np.array(rng.uniform([55, 35, 18], [75, 48, 25]))
    halo_rgb = np.array([165.0, 160.0, 60.0])
    ring = np.clip(1 - np.abs(t - 0.8) / 0.25, 0, 1)[..., None]
    rgb = centre_rgb * (1 - ring) + ring_rgb * ring
    rgb = rgb * (1 + 0.12 * noise[..., None])
    halo = np.clip((t - 1.0) / 0.25, 0, 1)[..., None]
    rgb = rgb * (1 - halo) + halo_rgb * halo

    # Alpha: opaque blotch, faint halo (below half alpha, so it never counts as lesion) fading out by t = 1.35.
    alpha = np.where(t <= 1.0, 1.0, np.clip(1 - (t - 1.0) / 0.35, 0, 1) * 0.45)
    rgba = np.dstack([np.clip(rgb, 0, 255), alpha * 255])
    return np.round(rgba).astype(np.uint8)


def synthetic_stamps(out: Path, count: int, size: int = 128, seed: int = 0) -> list[Path]:
    out.mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(seed)
    written, index = [], []
    for i in range(count):
        path = out / STAMP_PATTERN.format(i + 1)
        Image.fromarray(synthetic_stamp(rng, size), "RGBA").save(path)
        written.append(path)
        index.append({"file": path.name, "source": "synthetic", "seed": seed, "index": i})
    write_index(out, "synthetic", index)
    return written


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--profile", default="dev_mac", help="profile for default folders (default dev_mac)")
    parser.add_argument("--plantseg", type=Path, help="PlantSeg root (default: profile data.plantseg_dir)")
    parser.add_argument("--split", default=TRAIN_SPLIT, help="must be 'train'")
    parser.add_argument("--out", type=Path, help="output folder (default: profile data.lesion_stamps_dir)")
    parser.add_argument("--count", type=int, default=40, help="most stamps to cut (default 40)")
    parser.add_argument("--size", type=int, default=128, help="square stamp size in pixels (default 128)")
    parser.add_argument("--synthetic", type=int, metavar="N", help="write N procedural stamps instead of cutting PlantSeg")
    parser.add_argument("--seed", type=int, default=0, help="seed for --synthetic (default 0)")
    args = parser.parse_args(argv)

    if args.split != TRAIN_SPLIT:
        parser.error(f"--split must be '{TRAIN_SPLIT}': stamps never come from val/test images")
    out = args.out or default_out_dir(args.profile)
    if args.synthetic is not None:
        written = synthetic_stamps(out, args.synthetic, args.size, args.seed)
    else:
        plantseg = args.plantseg or default_plantseg_dir(args.profile)
        try:
            written = cut_stamps(plantseg, args.split, out, args.count, args.size)
        except FileNotFoundError as error:
            print(f"error: {error}\nUse --synthetic N until PlantSeg is downloaded.", file=sys.stderr)
            return 2
    print(f"wrote {len(written)} stamps to {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
