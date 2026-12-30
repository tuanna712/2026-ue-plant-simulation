"""Turn a lesion seen in a frame into a nozzle target in the world.

Depth is aligned to the RGB camera (see docs/protocol-spec.md), so an RGB
pixel maps to a depth pixel by scaling, and both share the RGB pose.
"""

from __future__ import annotations

import numpy as np

from protocol import FrameMsg, Intrinsics, Pose

DEPTH_PATCH = 5  # pixels per side of the patch whose median depth is used


def rotate(q: tuple[float, float, float, float], v: np.ndarray) -> np.ndarray:
    """Rotate vector v by unit quaternion q = (x, y, z, w)."""
    u = np.array(q[:3], dtype=float)
    w = float(q[3])
    return 2.0 * np.dot(u, v) * u + (w * w - np.dot(u, u)) * v + 2.0 * w * np.cross(u, v)


def backproject(u: float, v: float, depth_m: float, k: Intrinsics, pose: Pose) -> np.ndarray:
    """World point of pixel (u, v) at depth_m along the optical axis."""
    camera_point = np.array([(u - k.cx) / k.fx * depth_m, (v - k.cy) / k.fy * depth_m, depth_m])
    return rotate(pose.orientation, camera_point) + np.array(pose.position, dtype=float)


def depth_at(frame: FrameMsg, u: float, v: float) -> float | None:
    """Median depth in meters around RGB pixel (u, v), ignoring holes; None if all holes."""
    rk, dk = frame.rgb_intrinsics, frame.depth_intrinsics
    du = int(u * dk.width / rk.width)
    dv = int(v * dk.height / rk.height)
    half = DEPTH_PATCH // 2
    patch = frame.depth[
        max(dv - half, 0) : min(dv + half + 1, dk.height),
        max(du - half, 0) : min(du + half + 1, dk.width),
    ]
    valid = patch[patch > 0]
    if valid.size == 0:
        return None
    return float(np.median(valid)) / 1000.0


def quat_multiply(a: tuple[float, float, float, float], b: tuple[float, float, float, float]) -> tuple[float, float, float, float]:
    """Hamilton product a * b of (x, y, z, w) quaternions: rotate by b, then by a."""
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
        aw * bw - ax * bx - ay * by - az * bz,
    )


def turn_between(a: np.ndarray, b: np.ndarray) -> tuple[float, float, float, float]:
    """Smallest rotation (x, y, z, w) taking unit vector a onto unit vector b (a and b not opposite)."""
    axis = np.cross(a, b)
    q = np.array([*axis, 1.0 + float(np.dot(a, b))])
    q /= np.linalg.norm(q)
    return tuple(float(c) for c in q)


def nozzle_pose(target: np.ndarray, camera_pose: Pose, standoff_m: float) -> Pose:
    """Nozzle standoff_m before the target on the camera-to-target ray, spraying (z) along that ray.

    The orientation is the camera's turned by the smallest rotation that points its optical axis at the target, so the
    spray lands on the lesion wherever it is in the image; the roll about the spray axis does not matter.
    """
    camera = np.array(camera_pose.position, dtype=float)
    ray = target - camera
    direction = ray / np.linalg.norm(ray)
    position = target - standoff_m * direction
    axis = rotate(camera_pose.orientation, np.array([0.0, 0.0, 1.0]))
    orientation = quat_multiply(turn_between(axis, direction), camera_pose.orientation)
    return Pose(tuple(float(c) for c in position), orientation)
