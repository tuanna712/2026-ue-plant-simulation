"""The detector interface every backend implements, and the checks on boxes a model returns."""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Any, Protocol

from protocol import Box, Detection, FrameMsg, GroundTruthMsg

API_VERSION = "1"
LESION_LABEL = "lesion"


@dataclass(frozen=True)
class DetectorInfo:
    name: str
    version: str
    api_version: str = API_VERSION
    classes: tuple[str, ...] = (LESION_LABEL,)


@dataclass(frozen=True)
class DetectResult:
    detections: tuple[Detection, ...] = ()
    error: str | None = None  # set when the backend could not answer; detections is then empty
    latency_ms: float = 0.0  # wall time of the call, as seen by the edge app
    dropped: int = 0  # boxes the backend returned that failed the checks (clean_detections)


class DetectorUnavailable(RuntimeError):
    """The detector cannot be used at all (no server, wrong API version)."""


class Detector(Protocol):
    def info(self) -> DetectorInfo:
        """Name and version; raises DetectorUnavailable if the detector cannot be reached."""
        ...

    def detect(self, frame: FrameMsg, gt: GroundTruthMsg | None) -> DetectResult:
        """Detections in frame's RGB image. Only the ground-truth backends read gt."""
        ...


@dataclass
class CleanDetections:
    detections: list[Detection] = field(default_factory=list)
    dropped: int = 0


def clean_detections(raw: Any, width: int, height: int, score_threshold: float = 0.0) -> CleanDetections:
    """Checks a model's detections (docs/detector-api.md, "Errors"): clip boxes to the image; drop boxes that are empty
    after clipping, values that are not finite numbers and scores outside 0..1 (counted in dropped); drop scores below
    score_threshold (not counted). raw is the "detections" list of the JSON answer."""
    out = CleanDetections()
    if not isinstance(raw, list):
        raise ValueError("detections must be a list")
    for item in raw:
        try:
            box = [float(v) for v in item["box"]]
            score = float(item["score"])
            label = str(item.get("label", LESION_LABEL))
        except (KeyError, TypeError, ValueError):
            out.dropped += 1
            continue
        if len(box) != 4 or not all(math.isfinite(v) for v in (*box, score)) or not 0.0 <= score <= 1.0:
            out.dropped += 1
            continue
        x_min, y_min = max(0.0, box[0]), max(0.0, box[1])
        x_max, y_max = min(float(width), box[2]), min(float(height), box[3])
        if x_min >= x_max or y_min >= y_max:
            out.dropped += 1
            continue
        if score < score_threshold:
            continue
        out.detections.append(Detection(Box(x_min, y_min, x_max, y_max), score, label))
    return out


def detection_to_json(d: Detection) -> dict[str, Any]:
    return {"box": d.box.to_wire(), "score": d.score, "label": d.label}
