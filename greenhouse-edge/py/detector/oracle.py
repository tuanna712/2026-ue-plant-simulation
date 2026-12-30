"""Backend "oracle": every ground-truth lesion big enough to see is detected, with score 1 (the upper bound)."""

from __future__ import annotations

from dataclasses import dataclass

from detector.base import LESION_LABEL, DetectorInfo, DetectResult
from protocol import Detection, FrameMsg, GroundTruthMsg


@dataclass
class OracleDetector:
    min_size_px: int = 0

    def info(self) -> DetectorInfo:
        return DetectorInfo(name="oracle", version="ground-truth")

    def detect(self, frame: FrameMsg, gt: GroundTruthMsg | None) -> DetectResult:
        if gt is None:
            return DetectResult(error="the oracle needs the frame's ground truth")
        return DetectResult(
            tuple(Detection(l.box, 1.0, LESION_LABEL) for l in gt.lesions if l.size_px >= self.min_size_px)
        )
