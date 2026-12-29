"""A stand-in lesion finder for the fake model server: brown blobs on the image, by colour only.

It sees what a server sees (the PNG), not the sim's ground truth, so it can test the whole http path. It is not a
model: it misses lesions in shadow and finds brown things that are not lesions. Its numbers mean nothing for the
report; use the "fake" backend in the edge app to study an imperfect detector.
"""

from __future__ import annotations

from collections import deque
from dataclasses import dataclass

import numpy as np

from detector.base import LESION_LABEL
from protocol import Box, Detection


@dataclass(frozen=True)
class BlobSettings:
    # Tuned on 140 frames of a season (scan seeds, 185 GT lesions of 20+ px): recall 0.64 at IoU 0.3, about 10 false
    # positives a frame (shaded fruit, yellowed leaves), all scores; 0.54 and 6.4 at score 0.4. Wider bands found more olive leaf; narrower lost lesions.
    hue_deg: tuple[float, float] = (15.0, 55.0)  # brown (red >= green); leaves are about 100 deg, olive leaf above 60
    min_saturation: float = 0.4  # grey shadows and the sky are below
    value: tuple[float, float] = (0.06, 0.42)  # dark-to-mid: lesions reach about 0.38, lit fruit is brighter
    min_area_px: int = 20
    max_area_px: int = 20000


def lesion_mask(rgb: np.ndarray, s: BlobSettings = BlobSettings()) -> np.ndarray:
    """Boolean (H, W): lesion-coloured pixels."""
    c = rgb.astype(np.float32) / 255.0
    r, g, b = c[..., 0], c[..., 1], c[..., 2]
    v = c.max(axis=-1)
    chroma = v - c.min(axis=-1)
    sat = np.where(v > 0, chroma / np.maximum(v, 1e-6), 0.0)
    safe = np.maximum(chroma, 1e-6)
    hue = np.where(
        v == r,
        ((g - b) / safe) % 6.0,
        np.where(v == g, (b - r) / safe + 2.0, (r - g) / safe + 4.0),
    ) * 60.0
    return (
        (chroma > 0)
        & (hue >= s.hue_deg[0])
        & (hue <= s.hue_deg[1])
        & (sat >= s.min_saturation)
        & (v >= s.value[0])
        & (v <= s.value[1])
    )


def components(mask: np.ndarray) -> list[tuple[int, int, int, int, int]]:
    """4-connected components of mask: (x_min, y_min, x_max, y_max, area) with exclusive max, in pixels."""
    height, width = mask.shape
    seen = np.zeros_like(mask, dtype=bool)
    out = []
    for start in np.flatnonzero(mask):
        y0, x0 = divmod(int(start), width)
        if seen[y0, x0]:
            continue
        seen[y0, x0] = True
        queue = deque([(y0, x0)])
        x_min = x_max = x0
        y_min = y_max = y0
        area = 0
        while queue:
            y, x = queue.popleft()
            area += 1
            x_min, x_max, y_min, y_max = min(x_min, x), max(x_max, x), min(y_min, y), max(y_max, y)
            for ny, nx in ((y - 1, x), (y + 1, x), (y, x - 1), (y, x + 1)):
                if 0 <= ny < height and 0 <= nx < width and mask[ny, nx] and not seen[ny, nx]:
                    seen[ny, nx] = True
                    queue.append((ny, nx))
        out.append((x_min, y_min, x_max + 1, y_max + 1, area))
    return out


def find_lesions(rgb: np.ndarray, s: BlobSettings = BlobSettings()) -> list[Detection]:
    """Lesion-coloured blobs of a plausible size, score rising with size and fill."""
    found = []
    for x_min, y_min, x_max, y_max, area in components(lesion_mask(rgb, s)):
        if not s.min_area_px <= area <= s.max_area_px:
            continue
        fill = area / ((x_max - x_min) * (y_max - y_min))
        score = float(np.clip(0.2 + 0.5 * min(1.0, area / 300.0) + 0.3 * fill, 0.0, 1.0))
        found.append(Detection(Box(float(x_min), float(y_min), float(x_max), float(y_max)), score, LESION_LABEL))
    return found
