"""Write protocol golden files: one encoded sample per message type (and variants for optional fields).

SimBridge's C++ codec decodes every file and must re-encode it byte for byte, so these files pin the wire
format on both sides. tests/protocol/test_golden.py fails if the Python encoder no longer produces them;
after a deliberate schema change (bump SCHEMA_VERSION), run this script and rebuild SimBridge's tests.

    uv run python tools/write_protocol_golden.py [--out tests/protocol/golden]

File format: the 4 multipart parts in order, each as a little-endian uint32 length followed by its bytes.
The samples cover the msgpack forms the C++ side must handle: nil, bool, positive ints of every width,
float64, str up to str8, arrays and maps up to the 16-bit forms, and binary blobs.
"""

from __future__ import annotations

import argparse
from collections.abc import Sequence
from pathlib import Path

import numpy as np

from protocol.codec import decode, encode
from protocol.geometry import Box, Intrinsics, Pose
from protocol.messages import (
    AckMsg,
    CommandMsg,
    CommandResultMsg,
    DayStateMsg,
    Detection,
    DetectionsMsg,
    FrameMsg,
    GroundTruthMsg,
    LesionGT,
    LesionStage,
    LesionState,
    Message,
)

DEFAULT_OUT = Path(__file__).resolve().parents[1] / "tests" / "protocol" / "golden"


def _image(shape: tuple[int, ...], dtype: str, scale: int) -> np.ndarray:
    count = int(np.prod(shape))
    return (np.arange(count, dtype=np.int64) * scale % (np.iinfo(dtype).max + 1)).astype(dtype).reshape(shape)


def samples() -> dict[str, Message]:
    """Golden samples by file stem. Values are canonical (floats where the wire has floats)."""
    k = Intrinsics(6, 4, 4.5, 4.5, 3.0, 2.0)
    pose = Pose((1.25, -0.5, 0.75), (0.0, 0.0, 0.7071067811865476, 0.7071067811865476))
    lesions_gt = (
        LesionGT(1, 0, 3, Box(10.5, 20.25, 30.0, 41.0), 120),
        LesionGT(300, 4, 255, Box(0.0, 0.0, 847.0, 479.0), 70000),
    )
    day_lesions = tuple(
        LesionState(
            lesion_id=i + 1,
            plant_id=i % 5,
            leaf_id=(i * 7) % 100 + 1,
            uv=(round(0.05 * (i % 20), 2), 0.5),
            radius_mm=0.5 * i,
            stage=(LesionStage.LATENT, LesionStage.ACTIVE, LesionStage.CONTROLLED)[i % 3],
            sprayed=i % 3 == 2,
        )
        for i in range(17)  # more than 15 entries: msgpack array16
    )
    return {
        "frame": FrameMsg(
            frame_id=70000,  # uint32
            sim_day=3,
            sim_time_s=12.5,
            rgb=_image((4, 6, 3), "uint8", 7),
            depth=_image((4, 6), "uint16", 1031),
            rgb_intrinsics=k,
            depth_intrinsics=k,
            rgb_pose=pose,
            depth_pose=Pose.identity(),
        ),
        "ground_truth": GroundTruthMsg(frame_id=200, lesions=lesions_gt, stencil=_image((4, 6), "uint16", 2731)),
        "ground_truth_no_stencil": GroundTruthMsg(frame_id=201, lesions=()),
        "day_state": DayStateMsg(sim_day=29, lesions=day_lesions),
        "command_result": CommandResultMsg(
            command_id=65535,  # uint16
            ok=False,
            detail="arm target out of reach: 1.42 m from the base",  # longer than 31 bytes: str8
            hit_lesion_ids=(4, 128, 256),
        ),
        "ack": AckMsg(frame_id=127),  # largest positive fixint
        "detections": DetectionsMsg(
            frame_id=128,  # uint8
            detections=(Detection(Box(1.0, 2.0, 3.5, 4.5), 0.875, "lesion"), Detection(Box(0.0, 0.0, 1.0, 1.0), 0.25, "lesion")),
        ),
        "command": CommandMsg(command_id=7, arm_target=pose, nozzle_target=Pose.identity(), spray=True, spray_duration_s=0.4),
        "command_no_targets": CommandMsg(command_id=8),
    }


def pack_parts(parts: Sequence[bytes]) -> bytes:
    return b"".join(len(p).to_bytes(4, "little") + bytes(p) for p in parts)


def unpack_parts(data: bytes) -> list[bytes]:
    parts, offset = [], 0
    while offset < len(data):
        if offset + 4 > len(data):
            raise ValueError("truncated length prefix")
        size = int.from_bytes(data[offset : offset + 4], "little")
        offset += 4
        if offset + size > len(data):
            raise ValueError("truncated part")
        parts.append(data[offset : offset + size])
        offset += size
    return parts


def golden_bytes(msg: Message) -> bytes:
    """Encoded sample, after one decode round trip so the bytes are what a decoder would re-encode."""
    return pack_parts(encode(decode(encode(msg))))


def write_golden(out: Path) -> list[Path]:
    out.mkdir(parents=True, exist_ok=True)
    written = []
    for name, msg in samples().items():
        path = out / f"{name}.bin"
        path.write_bytes(golden_bytes(msg))
        written.append(path)
    return written


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    args = parser.parse_args(argv)
    for path in write_golden(args.out):
        print(f"wrote {path} ({path.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
