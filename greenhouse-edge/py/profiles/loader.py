"""Load a run profile (config/profiles/<name>.yaml) into typed settings.

Relative paths in a profile are resolved against the greenhouse-edge/ folder,
so the same profile works on every machine. Sections not modelled here
(camera, scene) are kept for later tasks and ignored for now.
"""

from __future__ import annotations

from dataclasses import dataclass, field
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


DETECTOR_BACKENDS = ("oracle", "fake", "http")


@dataclass(frozen=True)
class FakeDetectorSettings:
    """Ground truth degraded like a real model (detector backend "fake")."""

    # [size_px, recall] points, linearly interpolated (flat beyond the last point): small lesions are missed more.
    recall_by_size: tuple[tuple[float, float], ...] = ((0.0, 0.0), (20.0, 0.3), (100.0, 0.8), (400.0, 0.95))
    false_positives_per_frame: float = 0.2  # mean of a Poisson count
    box_jitter_px: float = 3.0  # std dev added to each box edge
    score_mean_tp: float = 0.75
    score_mean_fp: float = 0.4
    score_sd: float = 0.12

    def __post_init__(self) -> None:
        sizes = [s for s, _ in self.recall_by_size]
        if not sizes or sizes != sorted(sizes) or any(not 0.0 <= r <= 1.0 for _, r in self.recall_by_size):
            raise ValueError("detector.fake.recall_by_size must be [size_px, recall] points, sizes increasing, recall in [0, 1]")
        if self.false_positives_per_frame < 0 or self.box_jitter_px < 0 or self.score_sd < 0:
            raise ValueError("detector.fake: false_positives_per_frame, box_jitter_px and score_sd must be >= 0")


@dataclass(frozen=True)
class DetectorSettings:
    """Which detector the edge app asks (docs/detector-api.md for "http")."""

    backend: str = "oracle"  # oracle (ground truth) | fake (degraded ground truth) | http (a model server)
    url: str = "http://localhost:8710"
    timeout_s: float = 2.0
    score_threshold: float = 0.25  # detections below are dropped (every backend)
    max_errors: int = 10  # consecutive failed requests before the run stops
    min_size_px: int = 0  # oracle and fake: GT lesions with fewer visible pixels are never detected
    fake: FakeDetectorSettings = field(default_factory=FakeDetectorSettings)

    def __post_init__(self) -> None:
        if self.backend not in DETECTOR_BACKENDS:
            raise ValueError(f"detector.backend must be one of {DETECTOR_BACKENDS}, got {self.backend!r}")
        if self.timeout_s <= 0 or self.max_errors < 1 or not 0.0 <= self.score_threshold <= 1.0:
            raise ValueError("detector: timeout_s > 0, max_errors >= 1 and score_threshold in [0, 1] are required")


def load_detector_settings(section: dict[str, Any] | None, legacy_min_size_px: int = 0) -> DetectorSettings:
    """The profile's detector section; every key is optional. min_size_px falls back to oracle.min_size_px."""
    d = dict(section or {})
    fake_raw = dict(d.get("fake") or {})
    fake_defaults = FakeDetectorSettings()
    fake = FakeDetectorSettings(
        recall_by_size=tuple(
            (float(s), float(r)) for s, r in fake_raw.get("recall_by_size", fake_defaults.recall_by_size)
        ),
        false_positives_per_frame=float(fake_raw.get("false_positives_per_frame", fake_defaults.false_positives_per_frame)),
        box_jitter_px=float(fake_raw.get("box_jitter_px", fake_defaults.box_jitter_px)),
        score_mean_tp=float(fake_raw.get("score_mean_tp", fake_defaults.score_mean_tp)),
        score_mean_fp=float(fake_raw.get("score_mean_fp", fake_defaults.score_mean_fp)),
        score_sd=float(fake_raw.get("score_sd", fake_defaults.score_sd)),
    )
    defaults = DetectorSettings()
    return DetectorSettings(
        backend=str(d.get("backend", defaults.backend)),
        url=str(d.get("url", defaults.url)),
        timeout_s=float(d.get("timeout_s", defaults.timeout_s)),
        score_threshold=float(d.get("score_threshold", defaults.score_threshold)),
        max_errors=int(d.get("max_errors", defaults.max_errors)),
        min_size_px=int(d.get("min_size_px", legacy_min_size_px)),
        fake=fake,
    )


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
    detector: DetectorSettings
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
        detector=load_detector_settings(raw.get("detector"), legacy_min_size_px=int(oracle.get("min_size_px", 0))),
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
