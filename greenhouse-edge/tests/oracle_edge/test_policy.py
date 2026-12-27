from dataclasses import replace

import numpy as np
import pytest

from oracle_edge.policy import OraclePolicy
from profiles import OracleSettings
from protocol import (
    AckMsg,
    Box,
    CommandMsg,
    CommandResultMsg,
    DayStateMsg,
    DetectionsMsg,
    FrameMsg,
    GroundTruthMsg,
    Intrinsics,
    LesionGT,
    LesionStage,
    LesionState,
    Pose,
)

K = Intrinsics(width=40, height=30, fx=20.0, fy=20.0, cx=20.0, cy=15.0)
SETTINGS = OracleSettings(
    box_jitter_px=0.0,
    dropout=0.0,
    spray_duration_s=0.4,
    spray_standoff_m=0.15,
    frames_per_day=3,
    seed=0,
)


class FakeSource:
    """DayStateSource that records the hits it is given."""

    def __init__(self, lesions: tuple[LesionState, ...]) -> None:
        self.lesions = lesions
        self.day = 0
        self.hits_seen: list[frozenset[int]] = []

    def first_day(self) -> DayStateMsg:
        return DayStateMsg(self.day, self.lesions)

    def next_day(self, hits: frozenset[int]) -> DayStateMsg:
        self.hits_seen.append(hits)
        self.day += 1
        return DayStateMsg(self.day, self.lesions)


def lesion_state(lesion_id: int, stage: LesionStage = LesionStage.ACTIVE) -> LesionState:
    return LesionState(lesion_id, 0, lesion_id, (0.5, 0.5), 2.0, stage, False)


def make_pair(frame_id: int, lesion_ids=(1, 2), depth_mm: int = 500) -> tuple[FrameMsg, GroundTruthMsg]:
    frame = FrameMsg(
        frame_id=frame_id,
        sim_day=0,
        sim_time_s=frame_id / 30,
        rgb=np.zeros((30, 40, 3), dtype=np.uint8),
        depth=np.full((30, 40), depth_mm, dtype=np.uint16),
        rgb_intrinsics=K,
        depth_intrinsics=K,
        rgb_pose=Pose.identity(),
        depth_pose=Pose.identity(),
    )
    lesions = tuple(
        LesionGT(lid, 0, lid, Box(4.0 * lid, 4.0, 4.0 * lid + 3, 7.0), 9) for lid in lesion_ids
    )
    return frame, GroundTruthMsg(frame_id, lesions)


def make_policy(settings: OracleSettings = SETTINGS, lesions=(1, 2), stages=None) -> tuple[OraclePolicy, FakeSource]:
    stages = stages or {}
    source = FakeSource(tuple(lesion_state(i, stages.get(i, LesionStage.ACTIVE)) for i in lesions))
    policy = OraclePolicy(settings, source)
    policy.start()
    return policy, source


def answer_all(policy: OraclePolicy, out: list, hits_for=lambda cmd: ()) -> list:
    """Answer every CommandMsg in out; return the messages the policy sends after that."""
    follow = []
    for msg in out:
        if isinstance(msg, CommandMsg):
            follow += policy.on_command_result(CommandResultMsg(msg.command_id, True, "", hits_for(msg)))
    return follow


def of_type(msgs, cls):
    return [m for m in msgs if isinstance(m, cls)]


def test_start_sends_first_day():
    source = FakeSource((lesion_state(1),))
    assert OraclePolicy(SETTINGS, source).start() == [DayStateMsg(0, source.lesions)]


def test_detections_equal_gt_boxes():
    policy, _ = make_policy()
    frame, gt = make_pair(1)
    det = of_type(policy.on_frame(frame, gt), DetectionsMsg)[0]
    assert det.frame_id == 1
    assert [d.box for d in det.detections] == [l.box for l in gt.lesions]
    assert all(d.label == "lesion" and d.score == 1.0 for d in det.detections)


def test_ack_comes_after_all_command_results():
    policy, _ = make_policy()
    out = policy.on_frame(*make_pair(1))
    assert of_type(out, AckMsg) == []
    commands = of_type(out, CommandMsg)
    assert len(commands) == 2
    first = policy.on_command_result(CommandResultMsg(commands[0].command_id, True))
    assert first == []
    last = policy.on_command_result(CommandResultMsg(commands[1].command_id, True))
    assert last[-1] == AckMsg(1)


def test_frame_without_lesions_is_acked_at_once():
    policy, _ = make_policy()
    out = policy.on_frame(*make_pair(1, lesion_ids=()))
    assert out[-1] == AckMsg(1)


def test_each_lesion_sprayed_once():
    policy, _ = make_policy()
    sprays = []
    for frame_id in (1, 2):
        out = policy.on_frame(*make_pair(frame_id))
        sprays += of_type(out, CommandMsg)
        answer_all(policy, out)
    assert len(sprays) == 2
    assert all(c.spray and c.spray_duration_s == 0.4 for c in sprays)
    assert [c.command_id for c in sprays] == [1, 2]
    assert policy.sprayed == frozenset({1, 2})


def test_spray_aims_at_lesion_with_standoff():
    policy, _ = make_policy(lesions=(5,))
    frame, gt = make_pair(1, lesion_ids=(5,))
    cmd = of_type(policy.on_frame(frame, gt), CommandMsg)[0]
    box = gt.lesions[0].box
    u, v = (box.x_min + box.x_max) / 2, (box.y_min + box.y_max) / 2
    target = np.array([(u - K.cx) / K.fx * 0.5, (v - K.cy) / K.fy * 0.5, 0.5])
    direction = target / np.linalg.norm(target)
    assert np.allclose(cmd.nozzle_target.position, target - 0.15 * direction)


def test_controlled_lesions_are_not_sprayed():
    policy, _ = make_policy(stages={2: LesionStage.CONTROLLED})
    out = policy.on_frame(*make_pair(1))
    assert len(of_type(out, CommandMsg)) == 1
    assert policy.sprayed == frozenset({1})


def test_resent_frame_does_not_spray_twice():
    policy, _ = make_policy()
    out = policy.on_frame(*make_pair(1))
    answer_all(policy, out)
    again = policy.on_frame(*make_pair(1))
    assert of_type(again, CommandMsg) == []
    assert of_type(again, AckMsg) == [AckMsg(1)]
    assert of_type(again, DetectionsMsg) == of_type(out, DetectionsMsg)


def test_resent_frame_with_pending_commands_is_ignored():
    policy, _ = make_policy()
    policy.on_frame(*make_pair(1))
    assert policy.on_frame(*make_pair(1)) == []


def test_lesion_without_depth_is_not_aimed():
    policy, _ = make_policy()
    out = policy.on_frame(*make_pair(1, depth_mm=0))
    assert of_type(out, CommandMsg) == []
    assert out[-1] == AckMsg(1)
    assert policy.skipped_no_depth == 2


def test_day_advances_after_frames_per_day_with_the_days_hits():
    policy, source = make_policy()
    tails = []
    for frame_id in (1, 2, 3):
        out = policy.on_frame(*make_pair(frame_id))
        tails.append(answer_all(policy, out, hits_for=lambda cmd: (cmd.command_id * 10,)) or out)
    assert of_type(tails[0], DayStateMsg) == []
    assert of_type(tails[1], DayStateMsg) == []
    last = tails[2]
    assert isinstance(last[-2], DayStateMsg) and last[-2].sim_day == 1
    assert last[-1] == AckMsg(3)
    assert source.hits_seen == [frozenset({10, 20})]


def test_failed_command_hits_are_ignored():
    policy, source = make_policy(replace(SETTINGS, frames_per_day=1))
    out = policy.on_frame(*make_pair(1))
    follow = []
    for cmd in of_type(out, CommandMsg):
        follow += policy.on_command_result(CommandResultMsg(cmd.command_id, False, "unreachable", (99,)))
    assert source.hits_seen == [frozenset()]


def test_unknown_command_result_is_ignored():
    policy, _ = make_policy()
    assert policy.on_command_result(CommandResultMsg(12345, True, "", (1,))) == []


@pytest.mark.parametrize("seed", [0, 7])
def test_dropout_and_jitter_are_seeded(seed):
    settings = replace(SETTINGS, dropout=0.5, box_jitter_px=2.0, seed=seed)
    results = []
    for _ in range(2):
        policy, _ = make_policy(settings, lesions=tuple(range(1, 9)))
        frame, gt = make_pair(1, lesion_ids=tuple(range(1, 9)))
        results.append(of_type(policy.on_frame(frame, gt), DetectionsMsg)[0])
    assert results[0] == results[1]
    assert len(results[0].detections) < 8  # some dropped
    assert all(d.box.x_max >= d.box.x_min for d in results[0].detections)


def test_spray_record_lookup():
    policy, _ = make_policy(lesions=(5,))
    cmd = of_type(policy.on_frame(*make_pair(1, lesion_ids=(5,))), CommandMsg)[0]
    record = policy.spray_record(cmd.command_id)
    assert (record.lesion_id, record.frame_id, record.sim_day) == (5, 1, 0)
    assert policy.spray_record(999) is None


def test_no_spray_policy_sends_no_commands():
    source = FakeSource((lesion_state(1), lesion_state(2)))
    policy = OraclePolicy(SETTINGS, source, spray_enabled=False)
    policy.start()
    out = policy.on_frame(*make_pair(1))
    assert of_type(out, CommandMsg) == []
    assert out[-1] == AckMsg(1)


def test_lesions_below_min_size_are_not_detected():
    # make_pair's lesions cover 9 px: a 10 px minimum drops them (no detections, no sprays), 9 px keeps them.
    for minimum, expected in ((10, 0), (9, 2)):
        policy, _ = make_policy(replace(SETTINGS, min_size_px=minimum))
        out = policy.on_frame(*make_pair(0))
        detections = next(m for m in out if isinstance(m, DetectionsMsg))
        assert len(detections.detections) == expected
        assert sum(isinstance(m, CommandMsg) for m in out) == expected
