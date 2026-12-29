"""Lesion detectors behind one interface: oracle (ground truth), fake (degraded ground truth), http (a model server).

The http backend speaks docs/detector-api.md, the contract with the model owner.
"""

from detector.base import (
    API_VERSION,
    LESION_LABEL,
    Detector,
    DetectorInfo,
    DetectorUnavailable,
    DetectResult,
    clean_detections,
    detection_to_json,
)
from detector.fake import FakeDetector, iou
from detector.http_client import HttpDetector, encode_png
from detector.oracle import OracleDetector
from profiles import DetectorSettings


def make_detector(settings: DetectorSettings, seed: int = 0) -> Detector:
    """The backend the profile's detector section names; seed only matters for "fake"."""
    if settings.backend == "oracle":
        return OracleDetector(min_size_px=settings.min_size_px)
    if settings.backend == "fake":
        return FakeDetector(settings.fake, seed=seed, min_size_px=settings.min_size_px, score_threshold=settings.score_threshold)
    if settings.backend == "http":
        return HttpDetector(settings.url, timeout_s=settings.timeout_s, score_threshold=settings.score_threshold)
    raise ValueError(f"unknown detector backend {settings.backend!r}")


__all__ = [
    "API_VERSION",
    "LESION_LABEL",
    "Detector",
    "DetectorInfo",
    "DetectorUnavailable",
    "DetectResult",
    "FakeDetector",
    "HttpDetector",
    "OracleDetector",
    "clean_detections",
    "detection_to_json",
    "encode_png",
    "iou",
    "make_detector",
]
