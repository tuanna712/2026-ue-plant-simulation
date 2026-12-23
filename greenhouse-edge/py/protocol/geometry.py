"""Geometry value types shared by several messages.

Conventions (SimBridge converts from Unreal before sending):
- World frame: ROS REP 103, right-handed, meters, x forward, y left, z up.
- Camera poses are the pose of the camera *optical* frame in the world
  (z forward, x right, y down), as in ROS `*_optical_frame`.
- Quaternions are (x, y, z, w).
- Image boxes are in pixels of the RGB image, (x_min, y_min, x_max, y_max),
  origin at the top-left pixel corner.
"""

from __future__ import annotations

import math
from dataclasses import dataclass
from typing import Any

Wire = dict[str, Any]


@dataclass(frozen=True, slots=True)
class Pose:
    position: tuple[float, float, float]
    orientation: tuple[float, float, float, float]  # quaternion (x, y, z, w)

    def __post_init__(self) -> None:
        if len(self.position) != 3 or len(self.orientation) != 4:
            raise ValueError("Pose needs 3 position and 4 orientation values")
        norm = math.sqrt(sum(q * q for q in self.orientation))
        if not math.isclose(norm, 1.0, abs_tol=1e-3):
            raise ValueError(f"Pose orientation must be a unit quaternion, norm={norm:.4f}")

    @classmethod
    def identity(cls) -> Pose:
        return cls((0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0))

    def to_wire(self) -> Wire:
        return {"position": list(self.position), "orientation": list(self.orientation)}

    @classmethod
    def from_wire(cls, w: Wire) -> Pose:
        return cls(tuple(map(float, w["position"])), tuple(map(float, w["orientation"])))


@dataclass(frozen=True, slots=True)
class Intrinsics:
    """Pinhole camera, no distortion (the sim renders an ideal pinhole)."""

    width: int
    height: int
    fx: float
    fy: float
    cx: float
    cy: float

    def __post_init__(self) -> None:
        if self.width <= 0 or self.height <= 0:
            raise ValueError("Intrinsics width and height must be positive")
        if self.fx <= 0 or self.fy <= 0:
            raise ValueError("Intrinsics focal lengths must be positive")

    def to_wire(self) -> Wire:
        return {
            "width": self.width,
            "height": self.height,
            "fx": self.fx,
            "fy": self.fy,
            "cx": self.cx,
            "cy": self.cy,
        }

    @classmethod
    def from_wire(cls, w: Wire) -> Intrinsics:
        return cls(
            int(w["width"]),
            int(w["height"]),
            float(w["fx"]),
            float(w["fy"]),
            float(w["cx"]),
            float(w["cy"]),
        )


@dataclass(frozen=True, slots=True)
class Box:
    x_min: float
    y_min: float
    x_max: float
    y_max: float

    def __post_init__(self) -> None:
        if self.x_max < self.x_min or self.y_max < self.y_min:
            raise ValueError(f"Box max must be >= min: {self}")

    def to_wire(self) -> list[float]:
        return [self.x_min, self.y_min, self.x_max, self.y_max]

    @classmethod
    def from_wire(cls, w: list[float]) -> Box:
        if len(w) != 4:
            raise ValueError("Box needs 4 values")
        return cls(*map(float, w))
