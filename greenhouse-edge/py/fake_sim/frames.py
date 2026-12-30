"""Frames the fake sim sends: synthetic (default) or loaded from PNG + JSON sidecar.

Synthetic scene: one flat leaf plane 0.5 m in front of the camera (identity
pose), green background, one disc per visible lesion at its UV position.
"""

from __future__ import annotations

import json
import math
from pathlib import Path

import numpy as np
from PIL import Image

from protocol import (
    Box,
    DayStateMsg,
    FrameMsg,
    GroundTruthMsg,
    Intrinsics,
    LesionGT,
    LesionStage,
    Pose,
)

PLANE_DEPTH_MM = 500
LEAF_RGB = (40, 140, 40)
LESION_RGB = {
    LesionStage.ACTIVE: (110, 70, 30),
    LesionStage.CONTROLLED: (70, 60, 45),
}


def _intrinsics(width: int, height: int, hfov_deg: float = 69.0) -> Intrinsics:
    fx = (width / 2) / math.tan(math.radians(hfov_deg) / 2)
    return Intrinsics(width=width, height=height, fx=fx, fy=fx, cx=width / 2, cy=height / 2)


DEFAULT_RGB_K = _intrinsics(320, 240)
DEFAULT_DEPTH_K = _intrinsics(160, 120)


def lesion_pixel(state_uv: tuple[float, float], k: Intrinsics) -> tuple[float, float]:
    """Pixel center of a lesion: UV maps straight onto the image in the synthetic scene."""
    return state_uv[0] * k.width, state_uv[1] * k.height


def lesion_point_m(state_uv: tuple[float, float], k: Intrinsics) -> np.ndarray:
    """3D point (camera = world frame) of a lesion on the synthetic plane."""
    u, v = lesion_pixel(state_uv, k)
    z = PLANE_DEPTH_MM / 1000
    return np.array([(u - k.cx) / k.fx * z, (v - k.cy) / k.fy * z, z])


def synthetic_pair(
    frame_id: int,
    sim_day: int,
    day_state: DayStateMsg,
    rgb_k: Intrinsics = DEFAULT_RGB_K,
    depth_k: Intrinsics = DEFAULT_DEPTH_K,
) -> tuple[FrameMsg, GroundTruthMsg]:
    rgb = np.empty((rgb_k.height, rgb_k.width, 3), dtype=np.uint8)
    rgb[:] = LEAF_RGB
    ys, xs = np.mgrid[0 : rgb_k.height, 0 : rgb_k.width]
    lesions = []
    for state in day_state.lesions:
        if state.stage == LesionStage.LATENT or state.radius_mm <= 0:
            continue
        cu, cv = lesion_pixel(state.uv, rgb_k)
        r_px = max(1.0, state.radius_mm * rgb_k.fx / PLANE_DEPTH_MM)
        mask = (xs + 0.5 - cu) ** 2 + (ys + 0.5 - cv) ** 2 <= r_px**2
        if not mask.any():
            continue
        rgb[mask] = LESION_RGB[state.stage]
        my, mx = np.nonzero(mask)
        box = Box(float(mx.min()), float(my.min()), float(mx.max() + 1), float(my.max() + 1))
        lesions.append(LesionGT(state.lesion_id, state.plant_id, state.leaf_id, box, int(mask.sum())))
    depth = np.full((depth_k.height, depth_k.width), PLANE_DEPTH_MM, dtype=np.uint16)
    frame = FrameMsg(
        frame_id=frame_id,
        sim_day=sim_day,
        sim_time_s=frame_id / 30,
        rgb=rgb,
        depth=depth,
        rgb_intrinsics=rgb_k,
        depth_intrinsics=depth_k,
        rgb_pose=Pose.identity(),
        depth_pose=Pose.identity(),
    )
    return frame, GroundTruthMsg(frame_id, tuple(lesions))


def load_pair(png_path: Path, frame_id: int, sim_day: int, depth_k: Intrinsics = DEFAULT_DEPTH_K) -> tuple[FrameMsg, GroundTruthMsg]:
    """A saved frame: <name>.png (RGB) + <name>.json ({"lesions": [LesionGT wire]}); flat depth."""
    png_path = Path(png_path)
    rgb = np.asarray(Image.open(png_path).convert("RGB"), dtype=np.uint8)
    rgb_k = _intrinsics(rgb.shape[1], rgb.shape[0])
    sidecar = json.loads(png_path.with_suffix(".json").read_text())
    frame = FrameMsg(
        frame_id=frame_id,
        sim_day=sim_day,
        sim_time_s=frame_id / 30,
        rgb=rgb,
        depth=np.full((depth_k.height, depth_k.width), PLANE_DEPTH_MM, dtype=np.uint16),
        rgb_intrinsics=rgb_k,
        depth_intrinsics=depth_k,
        rgb_pose=Pose.identity(),
        depth_pose=Pose.identity(),
    )
    gt = GroundTruthMsg(frame_id, tuple(LesionGT.from_wire(w) for w in sidecar["lesions"]))
    return frame, gt
