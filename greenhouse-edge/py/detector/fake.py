"""Backend "fake": ground truth degraded like a real model, to study spraying with an imperfect detector.

Per GT lesion: detected with recall_by_size(size_px) (interpolated), box edges jittered, score ~ N(score_mean_tp, score_sd).
Per frame: Poisson(false_positives_per_frame) boxes where there is no lesion (IoU < 0.1 with every GT box), on the
leaves if the ground truth carries a stencil, with score ~ N(score_mean_fp, score_sd). Randomness is seeded per
(seed, frame_id), so a frame always gets the same detections, whatever the order frames come in.
"""

from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from detector.base import LESION_LABEL, DetectorInfo, DetectResult
from profiles import FakeDetectorSettings
from protocol import Box, Detection, FrameMsg, GroundTruthMsg

FP_MAX_IOU = 0.1
FP_TRIES = 20
FP_SIDE_MEDIAN_PX = 25.0  # false-positive boxes: lesion-sized
FP_SIDE_LOG_SD = 0.5


def iou(a: Box, b: Box) -> float:
    w = min(a.x_max, b.x_max) - max(a.x_min, b.x_min)
    h = min(a.y_max, b.y_max) - max(a.y_min, b.y_min)
    if w <= 0 or h <= 0:
        return 0.0
    inter = w * h
    union = (a.x_max - a.x_min) * (a.y_max - a.y_min) + (b.x_max - b.x_min) * (b.y_max - b.y_min) - inter
    return inter / union if union > 0 else 0.0


@dataclass
class FakeDetector:
    settings: FakeDetectorSettings
    seed: int = 0
    min_size_px: int = 0
    score_threshold: float = 0.0

    def info(self) -> DetectorInfo:
        return DetectorInfo(name="fake", version=f"seed-{self.seed}")

    def recall(self, size_px: float) -> float:
        sizes, recalls = zip(*self.settings.recall_by_size)
        return float(np.interp(size_px, sizes, recalls))

    def detect(self, frame: FrameMsg, gt: GroundTruthMsg | None) -> DetectResult:
        if gt is None:
            return DetectResult(error="the fake detector needs the frame's ground truth")
        s = self.settings
        rng = np.random.default_rng([self.seed, frame.frame_id])
        width, height = frame.rgb.shape[1], frame.rgb.shape[0]
        found: list[Detection] = []
        for lesion in gt.lesions:
            # Draw every number for every lesion, so one lesion's outcome does not shift the others'.
            hit = rng.random() < self.recall(lesion.size_px)
            jitter = rng.normal(0.0, s.box_jitter_px, 4) if s.box_jitter_px > 0 else np.zeros(4)
            score = rng.normal(s.score_mean_tp, s.score_sd)
            if not hit or lesion.size_px < self.min_size_px:
                continue
            box = _clipped(lesion.box.to_wire() + jitter, width, height)
            if box is not None:
                found.append(Detection(box, _score(score), LESION_LABEL))
        gt_boxes = [l.box for l in gt.lesions]
        for _ in range(rng.poisson(s.false_positives_per_frame)):
            box = _false_positive(rng, width, height, gt_boxes, gt.stencil)
            score = rng.normal(s.score_mean_fp, s.score_sd)
            if box is not None:
                found.append(Detection(box, _score(score), LESION_LABEL))
        return DetectResult(tuple(d for d in found if d.score >= self.score_threshold))


def _score(value: float) -> float:
    return float(np.clip(value, 0.01, 1.0))


def _clipped(xyxy: np.ndarray, width: int, height: int, min_side: float = 1.0) -> Box | None:
    """Box from jittered edges: edges sorted, at least min_side wide and high (grown around the centre), clipped to
    the image. None if nothing of it is left inside the image."""
    edges = []
    for lo, hi, size in ((xyxy[0], xyxy[2], width), (xyxy[1], xyxy[3], height)):
        lo, hi = sorted((float(lo), float(hi)))
        if hi - lo < min_side:
            mid = (lo + hi) / 2
            lo, hi = mid - min_side / 2, mid + min_side / 2
        lo, hi = max(0.0, lo), min(float(size), hi)
        if hi - lo <= 0.0:
            return None
        edges.append((lo, hi))
    (x_min, x_max), (y_min, y_max) = edges
    return Box(x_min, y_min, x_max, y_max)


def _false_positive(
    rng: np.random.Generator, width: int, height: int, gt_boxes: list[Box], stencil: np.ndarray | None
) -> Box | None:
    leaf_pixels = np.flatnonzero(stencil) if stencil is not None else None
    for _ in range(FP_TRIES):
        w, h = FP_SIDE_MEDIAN_PX * np.exp(rng.normal(0.0, FP_SIDE_LOG_SD, 2))
        if leaf_pixels is not None and leaf_pixels.size:
            cy, cx = divmod(int(leaf_pixels[rng.integers(leaf_pixels.size)]), stencil.shape[1])
        else:
            cx, cy = rng.uniform(0, width), rng.uniform(0, height)
        box = _clipped(np.array([cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2]), width, height)
        if box is not None and all(iou(box, g) < FP_MAX_IOU for g in gt_boxes):
            return box
    return None
