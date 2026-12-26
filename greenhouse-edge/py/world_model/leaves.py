"""Leaf registry (config/leaf_ids.json): every leaflet's plant, area, UV scale and neighbours."""

from __future__ import annotations

import json
from collections.abc import Iterator
from dataclasses import dataclass
from pathlib import Path

from run_store import LeafRow


@dataclass(frozen=True)
class Leaf:
    leaf_id: int  # value in the stencil image, 1..65535
    plant_id: int
    name: str
    area_mm2: float
    mm_per_uv: float  # millimeters per UV unit
    neighbours: tuple[int, ...]  # leaves of the same plant close enough for spread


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
        return cls(
            [
                Leaf(
                    leaf_id=int(w["leaf_id"]),
                    plant_id=int(w["plant_id"]),
                    name=str(w.get("name", "")),
                    area_mm2=float(w["area_mm2"]),
                    mm_per_uv=float(w["mm_per_uv"]),
                    neighbours=tuple(int(n) for n in w.get("neighbours", ())),
                )
                for w in doc["leaves"]
            ]
        )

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
