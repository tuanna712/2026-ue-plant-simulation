"""Leaf registry (config/leaf_ids.json): every leaflet's plant, area, outline, UV scale and neighbours.

UV follows the sim (Unreal texture convention): u across the leaflet, v along it, origin top-left, tip at small v.
A leaflet is not square: one UV unit is mm_per_u millimeters across and mm_per_v along. Leaf tissue is the inside
of its outline, a polygon in UV; the rest of the unit square is transparent texture.
"""

from __future__ import annotations

import json
import math
from collections.abc import Iterator
from dataclasses import dataclass
from functools import cached_property
from pathlib import Path

import numpy as np

from run_store import LeafRow

Uv = tuple[float, float]


@dataclass(frozen=True)
class Leaf:
    leaf_id: int  # value in the stencil image, 1..65535
    plant_id: int
    name: str
    area_mm2: float  # one side, flat
    mm_per_u: float  # millimeters per UV unit across the leaflet
    mm_per_v: float  # millimeters per UV unit along the leaflet
    outline: tuple[Uv, ...]  # closed polygon in UV (last point not repeated); leaf tissue inside
    neighbours: tuple[int, ...]  # leaves of the same plant close enough for spread

    def __post_init__(self) -> None:
        if self.mm_per_u <= 0 or self.mm_per_v <= 0:
            raise ValueError(f"leaf {self.leaf_id}: mm_per_u and mm_per_v must be > 0")
        if len(self.outline) < 3:
            raise ValueError(f"leaf {self.leaf_id}: outline needs at least 3 points")

    @property
    def mm_per_uv(self) -> float:
        """One scale for both axes (geometric mean), for readers that need a single number."""
        return math.sqrt(self.mm_per_u * self.mm_per_v)

    @cached_property
    def _outline_mm(self) -> np.ndarray:
        return np.asarray(self.outline, dtype=np.float64) * (self.mm_per_u, self.mm_per_v)

    def to_mm(self, uv: Uv) -> np.ndarray:
        return np.array((uv[0] * self.mm_per_u, uv[1] * self.mm_per_v))

    def distance_mm(self, a: Uv, b: Uv) -> float:
        """Distance on the (flat) leaflet between two UV points."""
        return math.hypot((a[0] - b[0]) * self.mm_per_u, (a[1] - b[1]) * self.mm_per_v)

    def offset_uv(self, uv: Uv, distance_mm: float, angle: float) -> Uv:
        """The UV point distance_mm away from uv in direction angle (radians, measured on the leaflet in mm)."""
        return (uv[0] + distance_mm * math.cos(angle) / self.mm_per_u, uv[1] + distance_mm * math.sin(angle) / self.mm_per_v)

    def contains(self, uv: Uv) -> bool:
        """True if uv is on leaf tissue (inside the outline)."""
        poly = self.outline
        u, v = uv
        inside = False
        j = len(poly) - 1
        for i in range(len(poly)):
            ui, vi = poly[i]
            uj, vj = poly[j]
            if (vi > v) != (vj > v) and u < (uj - ui) * (v - vi) / (vj - vi) + ui:
                inside = not inside
            j = i
        return inside

    def edge_distance_mm(self, uv: Uv) -> float:
        """Distance in mm from uv to the nearest point of the outline."""
        a = self._outline_mm
        ab = np.roll(a, -1, axis=0) - a
        p = self.to_mm(uv)
        t = np.clip(np.einsum("ij,ij->i", p - a, ab) / np.maximum(np.einsum("ij,ij->i", ab, ab), 1e-12), 0.0, 1.0)
        return float(np.min(np.linalg.norm(a + ab * t[:, None] - p, axis=1)))

    def random_point(self, rng: np.random.Generator, edge_margin_mm: float = 0.0, tries: int = 200) -> Uv:
        """A uniformly random point on the leaflet, at least edge_margin_mm inside the outline. On a leaflet too
        small for the margin, the margin is halved until a point fits, so every leaflet gets a point."""
        lo = np.min(self.outline, axis=0)
        hi = np.max(self.outline, axis=0)
        margin = edge_margin_mm
        while True:
            for _ in range(tries):
                u, v = rng.uniform(lo, hi)
                uv = (float(u), float(v))
                if self.contains(uv) and (margin <= 0 or self.edge_distance_mm(uv) >= margin):
                    return uv
            if margin <= 0:
                raise ValueError(f"leaf {self.leaf_id}: no point found inside the outline")
            margin = margin / 2 if margin > 0.25 else 0.0


OLD_FORMAT = (
    "leaf registry {path} has no mm_per_u / mm_per_v / outline (the format before step B1b.5); "
    "re-export it from Unreal with greenhouse-sim/Content/Python/make_greenhouse_row.py"
)


class LeafRegistry:
    def __init__(self, leaves: list[Leaf]) -> None:
        self._leaves = {leaf.leaf_id: leaf for leaf in leaves}
        if len(self._leaves) != len(leaves):
            raise ValueError("leaf registry has duplicate leaf_id values")
        for leaf in leaves:
            if not 1 <= leaf.leaf_id <= 65535:
                raise ValueError(f"leaf_id {leaf.leaf_id} outside the stencil range 1..65535")
            unknown = [n for n in leaf.neighbours if n not in self._leaves]
            if unknown:
                raise ValueError(f"leaf {leaf.leaf_id} has unknown neighbours {unknown}")

    @classmethod
    def load(cls, path: Path) -> LeafRegistry:
        doc = json.loads(Path(path).read_text())
        outlines = [tuple((float(u), float(v)) for u, v in o) for o in doc.get("outlines", ())]
        leaves = []
        for w in doc["leaves"]:
            if "mm_per_u" not in w or "mm_per_v" not in w or "outline" not in w:
                raise ValueError(OLD_FORMAT.format(path=path))
            index = int(w["outline"])
            if not 0 <= index < len(outlines):
                raise ValueError(f"leaf {w['leaf_id']}: outline {index} is not one of the {len(outlines)} outlines in {path}")
            leaves.append(
                Leaf(
                    leaf_id=int(w["leaf_id"]),
                    plant_id=int(w["plant_id"]),
                    name=str(w.get("name", "")),
                    area_mm2=float(w["area_mm2"]),
                    mm_per_u=float(w["mm_per_u"]),
                    mm_per_v=float(w["mm_per_v"]),
                    outline=outlines[index],
                    neighbours=tuple(int(n) for n in w.get("neighbours", ())),
                )
            )
        return cls(leaves)

    def __len__(self) -> int:
        return len(self._leaves)

    def __getitem__(self, leaf_id: int) -> Leaf:
        return self._leaves[leaf_id]

    def __iter__(self) -> Iterator[Leaf]:
        return iter(sorted(self._leaves.values(), key=lambda leaf: leaf.leaf_id))

    def plants(self) -> dict[int, list[Leaf]]:
        by_plant: dict[int, list[Leaf]] = {}
        for leaf in self:
            by_plant.setdefault(leaf.plant_id, []).append(leaf)
        return by_plant

    def rows(self) -> list[LeafRow]:
        return [LeafRow(l.leaf_id, l.plant_id, l.area_mm2, l.mm_per_uv) for l in self]
