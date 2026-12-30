import msgpack
import numpy as np
import pytest

from protocol import (
    EDGE_TO_SIM,
    MESSAGE_TYPES,
    SCHEMA_VERSION,
    SIM_TO_EDGE,
    AckMsg,
    Box,
    CommandMsg,
    CommandResultMsg,
    DayStateMsg,
    Detection,
    DetectionsMsg,
    FrameMsg,
    GroundTruthMsg,
    Intrinsics,
    LesionGT,
    LesionStage,
    LesionState,
    Pose,
    ProtocolError,
    decode,
    encode,
)

RGB_K = Intrinsics(width=64, height=48, fx=50.0, fy=50.0, cx=32.0, cy=24.0)
DEPTH_K = Intrinsics(width=32, height=24, fx=25.0, fy=25.0, cx=16.0, cy=12.0)
POSE = Pose((1.0, -2.0, 0.5), (0.0, 0.0, 0.70710678, 0.70710678))


def make_frame(frame_id: int = 7) -> FrameMsg:
    rng = np.random.default_rng(frame_id)
    return FrameMsg(
        frame_id=frame_id,
        sim_day=3,
        sim_time_s=12.5,
        rgb=rng.integers(0, 256, (48, 64, 3), dtype=np.uint8),
        depth=rng.integers(0, 65536, (24, 32), dtype=np.uint16),
        rgb_intrinsics=RGB_K,
        depth_intrinsics=DEPTH_K,
        rgb_pose=POSE,
        depth_pose=Pose.identity(),
    )


def round_trip(msg):
    return decode(encode(msg))


# ----------------------------------------------------------------- round trips


def test_frame_round_trip():
    msg = make_frame()
    out = round_trip(msg)
    assert isinstance(out, FrameMsg)
    assert (out.frame_id, out.sim_day, out.sim_time_s) == (7, 3, 12.5)
    assert np.array_equal(out.rgb, msg.rgb)
    assert np.array_equal(out.depth, msg.depth)
    assert out.rgb_intrinsics == RGB_K and out.depth_intrinsics == DEPTH_K
    assert out.rgb_pose == POSE and out.depth_pose == Pose.identity()


def test_ground_truth_round_trip_with_stencil():
    stencil = (np.arange(48 * 64, dtype=np.uint32) * 21 % 65536).astype(np.uint16).reshape(48, 64)  # ids above 255
    lesions = (
        LesionGT(1, 0, 12, Box(10.0, 5.0, 14.5, 9.0), 18),
        LesionGT(2, 0, 13, Box(30.0, 20.0, 31.0, 21.0), 1),
    )
    out = round_trip(GroundTruthMsg(7, lesions, stencil))
    assert isinstance(out, GroundTruthMsg)
    assert out.frame_id == 7 and out.lesions == lesions
    assert np.array_equal(out.stencil, stencil)


def test_stencil_is_uint16_little_endian():
    stencil = np.array([[0, 1, 255], [256, 257, 65535]], dtype=np.uint16)
    _, _, blob, _ = encode(GroundTruthMsg(9, (), stencil))
    assert blob == bytes([0, 0, 1, 0, 255, 0, 0, 1, 1, 1, 255, 255])


def test_uint8_stencil_is_rejected():
    with pytest.raises(ValueError, match="stencil"):
        GroundTruthMsg(9, (), np.zeros((2, 3), np.uint8))


def test_ground_truth_round_trip_without_stencil():
    out = round_trip(GroundTruthMsg(8, ()))
    assert out.lesions == () and out.stencil is None


@pytest.mark.parametrize(
    "msg",
    [
        DayStateMsg(
            4,
            (
                LesionState(1, 0, 12, (0.25, 0.75), 3.5, LesionStage.ACTIVE, False),
                LesionState(2, 1, 40, (0.5, 0.5), 0.0, LesionStage.LATENT, True),
                LesionState(3, 1, 41, (0.1, 0.9), 6.0, LesionStage.CONTROLLED, True),
            ),
        ),
        DayStateMsg(0),
        CommandResultMsg(5, ok=False, detail="target out of reach"),
        CommandResultMsg(6, ok=True, hit_lesion_ids=(3, 7)),
        AckMsg(123456789),
        DetectionsMsg(7, (Detection(Box(1.0, 2.0, 3.0, 4.0), 0.875, "lesion"),)),
        DetectionsMsg(8),
        CommandMsg(5, arm_target=POSE, nozzle_target=Pose.identity(), spray=True, spray_duration_s=0.4),
        CommandMsg(6, arm_target=POSE),
    ],
    ids=lambda m: type(m).__name__,
)
def test_value_message_round_trip(msg):
    assert round_trip(msg) == msg


def test_every_message_type_is_registered_once_with_a_direction():
    assert set(SIM_TO_EDGE).isdisjoint(EDGE_TO_SIM)
    assert set(MESSAGE_TYPES.values()) == set(SIM_TO_EDGE) | set(EDGE_TO_SIM)
    assert len(MESSAGE_TYPES) == len(SIM_TO_EDGE) + len(EDGE_TO_SIM)


# ----------------------------------------------------------------- wire format


def test_wire_has_four_parts_and_versioned_header():
    parts = encode(make_frame())
    assert len(parts) == 4
    assert parts[0] == b"frame"
    header = msgpack.unpackb(parts[1], raw=False)
    assert header["schema_version"] == SCHEMA_VERSION
    assert len(parts[2]) == 48 * 64 * 3
    assert len(parts[3]) == 24 * 32 * 2


def test_depth_is_little_endian_on_the_wire():
    msg = make_frame()
    msg.depth[0, 0] = 0x0102
    assert encode(msg)[3][:2] == b"\x02\x01"


def test_big_endian_depth_input_is_converted():
    msg = make_frame()
    big = msg.depth.astype(">u2")
    msg2 = FrameMsg(
        msg.frame_id, msg.sim_day, msg.sim_time_s, msg.rgb, big,
        msg.rgb_intrinsics, msg.depth_intrinsics, msg.rgb_pose, msg.depth_pose,
    )
    assert np.array_equal(round_trip(msg2).depth, msg.depth)


def test_messages_without_images_have_empty_blobs():
    assert encode(AckMsg(1))[2:] == [b"", b""]


# ----------------------------------------------------------------- errors


def test_schema_version_mismatch_is_rejected():
    parts = encode(AckMsg(1))
    header = msgpack.unpackb(parts[1], raw=False)
    header["schema_version"] = SCHEMA_VERSION + 1
    parts[1] = msgpack.packb(header)
    with pytest.raises(ProtocolError, match="schema_version"):
        decode(parts)


def test_unknown_type_is_rejected():
    parts = encode(AckMsg(1))
    parts[0] = b"teleport"
    with pytest.raises(ProtocolError, match="unknown message type"):
        decode(parts)


def test_wrong_part_count_is_rejected():
    with pytest.raises(ProtocolError, match="4 parts"):
        decode(encode(AckMsg(1))[:3])


def test_truncated_image_is_rejected():
    parts = encode(make_frame())
    parts[2] = parts[2][:-1]
    with pytest.raises(ProtocolError, match="rgb"):
        decode(parts)


def test_missing_header_field_is_rejected():
    parts = encode(AckMsg(1))
    parts[1] = msgpack.packb({"schema_version": SCHEMA_VERSION})
    with pytest.raises(ProtocolError, match="frame_id"):
        decode(parts)


def test_garbage_header_is_rejected():
    parts = encode(AckMsg(1))
    parts[1] = b"\xc1"  # never-used msgpack byte
    with pytest.raises(ProtocolError, match="msgpack"):
        decode(parts)


# ----------------------------------------------------------------- validation


def test_frame_rejects_image_not_matching_intrinsics():
    msg = make_frame()
    with pytest.raises(ValueError, match="rgb must have shape"):
        FrameMsg(1, 0, 0.0, msg.rgb[:10], msg.depth, RGB_K, DEPTH_K, POSE, POSE)


def test_frame_rejects_float_depth():
    msg = make_frame()
    with pytest.raises(ValueError, match="depth must have dtype"):
        FrameMsg(1, 0, 0.0, msg.rgb, msg.depth.astype(np.float32), RGB_K, DEPTH_K, POSE, POSE)


def test_spray_needs_a_duration():
    with pytest.raises(ValueError, match="spray_duration_s"):
        CommandMsg(1, spray=True)


def test_pose_rejects_non_unit_quaternion():
    with pytest.raises(ValueError, match="unit quaternion"):
        Pose((0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 2.0))


def test_box_rejects_inverted_corners():
    with pytest.raises(ValueError):
        Box(5.0, 0.0, 1.0, 1.0)


def test_lesion_uv_must_be_in_unit_square():
    with pytest.raises(ValueError, match="uv"):
        LesionState(1, 0, 1, (1.5, 0.5), 1.0, LesionStage.ACTIVE, False)


def test_lesion_stages_are_latent_active_controlled():
    assert [stage.value for stage in LesionStage] == ["latent", "active", "controlled"]


def test_unknown_lesion_stage_is_rejected():
    parts = encode(DayStateMsg(1, (LesionState(1, 0, 1, (0.5, 0.5), 1.0, LesionStage.ACTIVE, False),)))
    header = msgpack.unpackb(parts[1], raw=False)
    header["lesions"][0]["stage"] = "visible"
    parts[1] = msgpack.packb(header)
    with pytest.raises(ProtocolError, match="stage|visible"):
        decode(parts)


def test_command_result_hits_default_to_empty():
    assert round_trip(CommandResultMsg(1, ok=True)).hit_lesion_ids == ()


def test_schema_version_is_3():
    assert SCHEMA_VERSION == 3  # v3: stencil uint16 (leaf ids above 255)
