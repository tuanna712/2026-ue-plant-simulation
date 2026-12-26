"""Messages exchanged between the Unreal sim (SimBridge) and the edge app.

Every message has a wire `TYPE` string, a msgpack-able header and exactly two
binary blobs (empty when unused). `protocol.codec` turns them into ZeroMQ
multipart frames. See docs/protocol-spec.md for the wire format.

Sockets (Unreal binds, edge connects):
- sim -> edge, port 5555: FrameMsg, GroundTruthMsg, CommandResultMsg
- edge -> sim, port 5556: DayStateMsg, AckMsg, DetectionsMsg, CommandMsg
"""

from __future__ import annotations

from dataclasses import dataclass, field
from enum import StrEnum
from typing import Any, ClassVar

import numpy as np

from protocol.geometry import Box, Intrinsics, Pose

Header = dict[str, Any]
Blobs = tuple[bytes, bytes]
EMPTY_BLOBS: Blobs = (b"", b"")

RGB_DTYPE = np.dtype(np.uint8)
DEPTH_DTYPE = np.dtype("<u2")  # millimeters, little-endian, 0 = no depth
STENCIL_DTYPE = np.dtype("<u2")  # leaf id, little-endian, 0 = not a leaflet (uint16 since schema 3)


class ProtocolError(ValueError):
    """Raised when bytes on the wire do not form a valid message."""


def _image_from_bytes(data: bytes, dtype: np.dtype, shape: tuple[int, ...], name: str) -> np.ndarray:
    expected = int(np.prod(shape)) * dtype.itemsize
    if len(data) != expected:
        raise ProtocolError(f"{name}: expected {expected} bytes for shape {shape}, got {len(data)}")
    return np.frombuffer(data, dtype=dtype).reshape(shape)


def _check_image(arr: np.ndarray, dtype: np.dtype, shape: tuple[int, ...], name: str) -> None:
    # Byte order is not checked here: _image_to_bytes always writes little-endian.
    if arr.dtype.kind != dtype.kind or arr.dtype.itemsize != dtype.itemsize:
        raise ValueError(f"{name} must have dtype {dtype}, got {arr.dtype}")
    if arr.shape != shape:
        raise ValueError(f"{name} must have shape {shape}, got {arr.shape}")


def _image_to_bytes(arr: np.ndarray, dtype: np.dtype) -> bytes:
    return np.ascontiguousarray(arr, dtype=dtype).tobytes()


# --------------------------------------------------------------------------- sim -> edge


@dataclass(eq=False, slots=True)
class FrameMsg:
    """One RGB-D capture. Image shapes come from the intrinsics."""

    TYPE: ClassVar[str] = "frame"

    frame_id: int
    sim_day: int
    sim_time_s: float
    rgb: np.ndarray  # uint8, (rgb_intrinsics.height, rgb_intrinsics.width, 3), RGB order
    depth: np.ndarray  # uint16 mm, (depth_intrinsics.height, depth_intrinsics.width)
    rgb_intrinsics: Intrinsics
    depth_intrinsics: Intrinsics
    rgb_pose: Pose  # RGB optical frame in world
    depth_pose: Pose  # depth optical frame in world

    def __post_init__(self) -> None:
        ri, di = self.rgb_intrinsics, self.depth_intrinsics
        _check_image(self.rgb, RGB_DTYPE, (ri.height, ri.width, 3), "rgb")
        _check_image(self.depth, DEPTH_DTYPE, (di.height, di.width), "depth")

    def to_header(self) -> Header:
        return {
            "frame_id": self.frame_id,
            "sim_day": self.sim_day,
            "sim_time_s": self.sim_time_s,
            "rgb_intrinsics": self.rgb_intrinsics.to_wire(),
            "depth_intrinsics": self.depth_intrinsics.to_wire(),
            "rgb_pose": self.rgb_pose.to_wire(),
            "depth_pose": self.depth_pose.to_wire(),
        }

    def to_blobs(self) -> Blobs:
        return _image_to_bytes(self.rgb, RGB_DTYPE), _image_to_bytes(self.depth, DEPTH_DTYPE)

    @classmethod
    def from_wire(cls, h: Header, blobs: Blobs) -> FrameMsg:
        ri = Intrinsics.from_wire(h["rgb_intrinsics"])
        di = Intrinsics.from_wire(h["depth_intrinsics"])
        return cls(
            frame_id=int(h["frame_id"]),
            sim_day=int(h["sim_day"]),
            sim_time_s=float(h["sim_time_s"]),
            rgb=_image_from_bytes(blobs[0], RGB_DTYPE, (ri.height, ri.width, 3), "rgb"),
            depth=_image_from_bytes(blobs[1], DEPTH_DTYPE, (di.height, di.width), "depth"),
            rgb_intrinsics=ri,
            depth_intrinsics=di,
            rgb_pose=Pose.from_wire(h["rgb_pose"]),
            depth_pose=Pose.from_wire(h["depth_pose"]),
        )


@dataclass(frozen=True, slots=True)
class LesionGT:
    """Ground truth for one lesion visible in a frame."""

    lesion_id: int
    plant_id: int
    leaf_id: int
    box: Box  # pixels of the RGB image
    size_px: int  # visible lesion area in RGB pixels

    def to_wire(self) -> Header:
        return {
            "lesion_id": self.lesion_id,
            "plant_id": self.plant_id,
            "leaf_id": self.leaf_id,
            "box": self.box.to_wire(),
            "size_px": self.size_px,
        }

    @classmethod
    def from_wire(cls, w: Header) -> LesionGT:
        return cls(
            int(w["lesion_id"]),
            int(w["plant_id"]),
            int(w["leaf_id"]),
            Box.from_wire(w["box"]),
            int(w["size_px"]),
        )


@dataclass(eq=False, slots=True)
class GroundTruthMsg:
    """Ground truth for the FrameMsg with the same frame_id. Sent right after it."""

    TYPE: ClassVar[str] = "ground_truth"

    frame_id: int
    lesions: tuple[LesionGT, ...]
    stencil: np.ndarray | None = None  # optional uint8 (H, W) leaf stencil, same size as RGB

    def __post_init__(self) -> None:
        self.lesions = tuple(self.lesions)
        if self.stencil is not None:
            if self.stencil.ndim != 2:
                raise ValueError("stencil must be 2-D (H, W)")
            _check_image(self.stencil, STENCIL_DTYPE, self.stencil.shape, "stencil")

    def to_header(self) -> Header:
        return {
            "frame_id": self.frame_id,
            "lesions": [lesion.to_wire() for lesion in self.lesions],
            "stencil_shape": None if self.stencil is None else list(self.stencil.shape),
        }

    def to_blobs(self) -> Blobs:
        if self.stencil is None:
            return EMPTY_BLOBS
        return _image_to_bytes(self.stencil, STENCIL_DTYPE), b""

    @classmethod
    def from_wire(cls, h: Header, blobs: Blobs) -> GroundTruthMsg:
        shape = h["stencil_shape"]
        stencil = None
        if shape is not None:
            stencil = _image_from_bytes(blobs[0], STENCIL_DTYPE, tuple(shape), "stencil")
        return cls(
            frame_id=int(h["frame_id"]),
            lesions=tuple(LesionGT.from_wire(w) for w in h["lesions"]),
            stencil=stencil,
        )


class LesionStage(StrEnum):
    LATENT = "latent"  # infected, not visible yet (not stamped)
    ACTIVE = "active"  # stamped, grows with radius_mm and can spread
    CONTROLLED = "controlled"  # sprayed and effective: stamped as dried, no growth, no spread


@dataclass(frozen=True, slots=True)
class LesionState:
    """State of one lesion on a sim day, used by Unreal to stamp it."""

    lesion_id: int
    plant_id: int
    leaf_id: int
    uv: tuple[float, float]  # center in the leaflet's UV space, 0..1
    radius_mm: float
    stage: LesionStage
    sprayed: bool

    def __post_init__(self) -> None:
        if not all(0.0 <= c <= 1.0 for c in self.uv):
            raise ValueError(f"uv must be in [0, 1], got {self.uv}")
        if self.radius_mm < 0:
            raise ValueError("radius_mm must be >= 0")

    def to_wire(self) -> Header:
        return {
            "lesion_id": self.lesion_id,
            "plant_id": self.plant_id,
            "leaf_id": self.leaf_id,
            "uv": list(self.uv),
            "radius_mm": self.radius_mm,
            "stage": self.stage.value,
            "sprayed": self.sprayed,
        }

    @classmethod
    def from_wire(cls, w: Header) -> LesionState:
        return cls(
            lesion_id=int(w["lesion_id"]),
            plant_id=int(w["plant_id"]),
            leaf_id=int(w["leaf_id"]),
            uv=(float(w["uv"][0]), float(w["uv"][1])),
            radius_mm=float(w["radius_mm"]),
            stage=LesionStage(w["stage"]),
            sprayed=bool(w["sprayed"]),
        )


@dataclass(frozen=True, slots=True)
class DayStateMsg:
    """All lesions at the start of a sim day (edge -> sim). Unreal restamps, then captures that day."""

    TYPE: ClassVar[str] = "day_state"

    sim_day: int
    lesions: tuple[LesionState, ...] = field(default_factory=tuple)

    def to_header(self) -> Header:
        return {"sim_day": self.sim_day, "lesions": [lesion.to_wire() for lesion in self.lesions]}

    def to_blobs(self) -> Blobs:
        return EMPTY_BLOBS

    @classmethod
    def from_wire(cls, h: Header, blobs: Blobs) -> DayStateMsg:
        return cls(int(h["sim_day"]), tuple(LesionState.from_wire(w) for w in h["lesions"]))


@dataclass(frozen=True, slots=True)
class CommandResultMsg:
    """Unreal reports that a CommandMsg finished (or failed).

    hit_lesion_ids: lesions inside the spray footprint. Only Unreal has the
    geometry to know this; world_model applies the spray effect to them.
    """

    TYPE: ClassVar[str] = "command_result"

    command_id: int
    ok: bool
    detail: str = ""
    hit_lesion_ids: tuple[int, ...] = ()

    def __post_init__(self) -> None:
        object.__setattr__(self, "hit_lesion_ids", tuple(int(i) for i in self.hit_lesion_ids))

    def to_header(self) -> Header:
        return {
            "command_id": self.command_id,
            "ok": self.ok,
            "detail": self.detail,
            "hit_lesion_ids": list(self.hit_lesion_ids),
        }

    def to_blobs(self) -> Blobs:
        return EMPTY_BLOBS

    @classmethod
    def from_wire(cls, h: Header, blobs: Blobs) -> CommandResultMsg:
        return cls(int(h["command_id"]), bool(h["ok"]), str(h["detail"]), tuple(h["hit_lesion_ids"]))


# --------------------------------------------------------------------------- edge -> sim


@dataclass(frozen=True, slots=True)
class AckMsg:
    """Lockstep: Unreal renders frame N+1 only after AckMsg(frame_id=N)."""

    TYPE: ClassVar[str] = "ack"

    frame_id: int

    def to_header(self) -> Header:
        return {"frame_id": self.frame_id}

    def to_blobs(self) -> Blobs:
        return EMPTY_BLOBS

    @classmethod
    def from_wire(cls, h: Header, blobs: Blobs) -> AckMsg:
        return cls(int(h["frame_id"]))


@dataclass(frozen=True, slots=True)
class Detection:
    box: Box  # pixels of the RGB image
    score: float
    label: str  # e.g. "lesion"

    def to_wire(self) -> Header:
        return {"box": self.box.to_wire(), "score": self.score, "label": self.label}

    @classmethod
    def from_wire(cls, w: Header) -> Detection:
        return cls(Box.from_wire(w["box"]), float(w["score"]), str(w["label"]))


@dataclass(frozen=True, slots=True)
class DetectionsMsg:
    """Detector output for a frame, drawn on the Unreal debug overlay."""

    TYPE: ClassVar[str] = "detections"

    frame_id: int
    detections: tuple[Detection, ...] = field(default_factory=tuple)

    def to_header(self) -> Header:
        return {"frame_id": self.frame_id, "detections": [d.to_wire() for d in self.detections]}

    def to_blobs(self) -> Blobs:
        return EMPTY_BLOBS

    @classmethod
    def from_wire(cls, h: Header, blobs: Blobs) -> DetectionsMsg:
        return cls(int(h["frame_id"]), tuple(Detection.from_wire(w) for w in h["detections"]))


@dataclass(frozen=True, slots=True)
class CommandMsg:
    """Move the arm and/or nozzle, optionally spray. Unreal answers with CommandResultMsg."""

    TYPE: ClassVar[str] = "command"

    command_id: int
    arm_target: Pose | None = None  # end-effector target in world
    nozzle_target: Pose | None = None  # nozzle aim in world
    spray: bool = False
    spray_duration_s: float = 0.0

    def __post_init__(self) -> None:
        if self.spray and self.spray_duration_s <= 0:
            raise ValueError("spray=True needs spray_duration_s > 0")
        if self.spray_duration_s < 0:
            raise ValueError("spray_duration_s must be >= 0")

    def to_header(self) -> Header:
        return {
            "command_id": self.command_id,
            "arm_target": None if self.arm_target is None else self.arm_target.to_wire(),
            "nozzle_target": None if self.nozzle_target is None else self.nozzle_target.to_wire(),
            "spray": self.spray,
            "spray_duration_s": self.spray_duration_s,
        }

    def to_blobs(self) -> Blobs:
        return EMPTY_BLOBS

    @classmethod
    def from_wire(cls, h: Header, blobs: Blobs) -> CommandMsg:
        arm, nozzle = h["arm_target"], h["nozzle_target"]
        return cls(
            command_id=int(h["command_id"]),
            arm_target=None if arm is None else Pose.from_wire(arm),
            nozzle_target=None if nozzle is None else Pose.from_wire(nozzle),
            spray=bool(h["spray"]),
            spray_duration_s=float(h["spray_duration_s"]),
        )


# --------------------------------------------------------------------------- registry

Message = (
    FrameMsg
    | GroundTruthMsg
    | DayStateMsg
    | CommandResultMsg
    | AckMsg
    | DetectionsMsg
    | CommandMsg
)

SIM_TO_EDGE: tuple[type, ...] = (FrameMsg, GroundTruthMsg, CommandResultMsg)
EDGE_TO_SIM: tuple[type, ...] = (DayStateMsg, AckMsg, DetectionsMsg, CommandMsg)
MESSAGE_TYPES: dict[str, type] = {cls.TYPE: cls for cls in SIM_TO_EDGE + EDGE_TO_SIM}
