"""Disease model settings (config/disease_settings.yaml). Every value comes from the file."""

from __future__ import annotations

from dataclasses import asdict, dataclass, fields
from pathlib import Path
from typing import Any

import yaml


@dataclass(frozen=True)
class SeedSpec:
    per_plant: int  # active lesions placed on random leaves of each plant on the first day
    day: int  # sim day the season starts
    leaves: tuple[int, ...] = ()  # if set: one seed lesion on each of these leaves instead of the random picks


@dataclass(frozen=True)
class DiseaseSettings:
    r_s_mm_per_day: float  # r_s
    spread_distance_mm: float  # d
    latent_days: int  # L
    r_spray_mm: float  # r_spray
    infection_prob_per_day: float  # P
    spray_efficacy: float
    protection_days: int
    max_radius_mm: float
    initial_radius_mm: float
    neighbour_spread_share: float
    leaf_death_severity: float
    seeds: SeedSpec

    def __post_init__(self) -> None:
        for name in ("infection_prob_per_day", "spray_efficacy", "neighbour_spread_share", "leaf_death_severity"):
            value = getattr(self, name)
            if not 0.0 <= value <= 1.0:
                raise ValueError(f"{name} must be in [0, 1], got {value}")
        if self.latent_days < 0 or self.protection_days < 0:
            raise ValueError("latent_days and protection_days must be >= 0")

    @classmethod
    def load(cls, path: Path) -> DiseaseSettings:
        raw = yaml.safe_load(Path(path).read_text()) or {}
        return cls.from_dict(raw)

    @classmethod
    def from_dict(cls, raw: dict[str, Any]) -> DiseaseSettings:
        values: dict[str, Any] = {}
        for f in fields(cls):
            if f.name not in raw:
                raise KeyError(f"disease settings are missing '{f.name}'")
            values[f.name] = raw[f.name]
        seeds = values["seeds"]
        values["seeds"] = SeedSpec(
            per_plant=int(seeds["per_plant"]),
            day=int(seeds["day"]),
            leaves=tuple(int(i) for i in seeds.get("leaves") or ()),
        )
        for name in ("latent_days", "protection_days"):
            values[name] = int(values[name])
        for f in fields(cls):
            if f.name not in ("seeds", "latent_days", "protection_days"):
                values[f.name] = float(values[f.name])
        return cls(**values)

    def to_dict(self) -> dict[str, Any]:
        return asdict(self)
