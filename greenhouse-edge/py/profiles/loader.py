"""Load a run profile (config/profiles/<name>.yaml) into typed settings.

Relative paths in a profile are resolved against the greenhouse-edge/ folder,
so the same profile works on every machine. Sections not modelled here
(camera, detector, scene) are kept for later tasks and ignored for now.
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
from typing import Any
from urllib.parse import urlsplit

import yaml

EDGE_ROOT = Path(__file__).resolve().parents[2]


@dataclass(frozen=True)
class LinkSettings:
    sim_to_edge_endpoint: str
    edge_to_sim_endpoint: str
    ack_timeout_s: float


@dataclass(frozen=True)
class OracleSettings:
    box_jitter_px: float
    dropout: float
    spray_duration_s: float
    spray_standoff_m: float
    frames_per_day: int
    seed: int
    min_size_px: int = 0  # GT lesions smaller than this (visible pixels) are not "detected", as a detector would miss them


@dataclass(frozen=True)
class SeasonSettings:
    days: int
    seeds: tuple[int, ...]


@dataclass(frozen=True)
class DataSettings:
    plantseg_dir: Path
    lesion_stamps_dir: Path
    leaflets_dir: Path
    detector_onnx: Path


@dataclass(frozen=True)
class Profile:
    name: str
    link: LinkSettings
    oracle: OracleSettings
    season: SeasonSettings
    data: DataSettings
    lesion_schedule: Path
    disease_settings: Path
    leaf_registry: Path
    logs_dir: Path


def _section(raw: dict[str, Any], key: str, path: Path) -> dict[str, Any]:
    if key not in raw or not isinstance(raw[key], dict):
        raise KeyError(f"profile {path} is missing section '{key}'")
    return raw[key]


def _value(section: dict[str, Any], key: str, where: str) -> Any:
    if key not in section:
        raise KeyError(f"profile is missing '{where + '.' if where else ''}{key}'")
    return section[key]


def load_profile(name: str, root: Path = EDGE_ROOT) -> Profile:
    path = root / "config" / "profiles" / f"{name}.yaml"
    if not path.is_file():
        raise FileNotFoundError(f"profile not found: {path}")
    raw = yaml.safe_load(path.read_text())
    if not isinstance(raw, dict):
        raise ValueError(f"profile {path} must be a YAML mapping")

    def p(value: Any) -> Path:
        return (root / str(value)).resolve()

    link = _section(raw, "link", path)
    oracle = _section(raw, "oracle", path)
    season = _section(raw, "season", path)
    data = _section(raw, "data", path)
    top = raw

    return Profile(
        name=str(_value(top, "profile", "")),
        link=LinkSettings(
            sim_to_edge_endpoint=str(_value(link, "sim_to_edge_endpoint", "link")),
            edge_to_sim_endpoint=str(_value(link, "edge_to_sim_endpoint", "link")),
            ack_timeout_s=float(_value(link, "ack_timeout_s", "link")),
        ),
        oracle=OracleSettings(
            box_jitter_px=float(_value(oracle, "box_jitter_px", "oracle")),
            dropout=float(_value(oracle, "dropout", "oracle")),
            spray_duration_s=float(_value(oracle, "spray_duration_s", "oracle")),
            spray_standoff_m=float(_value(oracle, "spray_standoff_m", "oracle")),
            frames_per_day=int(_value(oracle, "frames_per_day", "oracle")),
            seed=int(_value(oracle, "seed", "oracle")),
            min_size_px=int(oracle.get("min_size_px", 0)),
        ),
        season=SeasonSettings(
            days=int(_value(season, "days", "season")),
            seeds=tuple(int(s) for s in _value(season, "seeds", "season")),
        ),
        data=DataSettings(
            plantseg_dir=p(_value(data, "plantseg_dir", "data")),
            lesion_stamps_dir=p(_value(data, "lesion_stamps_dir", "data")),
            leaflets_dir=p(_value(data, "leaflets_dir", "data")),
            detector_onnx=p(_value(data, "detector_onnx", "data")),
        ),
        lesion_schedule=p(_value(top, "lesion_schedule", "")),
        disease_settings=p(_value(top, "disease_settings", "")),
        leaf_registry=p(_value(top, "leaf_registry", "")),
        logs_dir=p(_value(top, "logs_dir", "")),
    )


def bind_endpoint(connect_endpoint: str) -> str:
    """Turn the edge's connect endpoint into the sim's bind endpoint: tcp://host:port -> tcp://*:port."""
    parts = urlsplit(connect_endpoint)
    if parts.scheme != "tcp" or parts.port is None:
        raise ValueError(f"expected tcp://host:port, got {connect_endpoint!r}")
    return f"tcp://*:{parts.port}"
