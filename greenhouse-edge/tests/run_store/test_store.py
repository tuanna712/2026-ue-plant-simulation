import gc
import json
import sqlite3

import numpy as np
import pytest

from protocol import (
    Box,
    CommandMsg,
    CommandResultMsg,
    Detection,
    DetectionsMsg,
    FrameMsg,
    GroundTruthMsg,
    Intrinsics,
    LesionGT,
    Pose,
)
from run_store import (
    SCHEMA_VERSION,
    LeafDayRow,
    LeafRow,
    LesionDayRow,
    LesionRow,
    RunInfo,
    RunStore,
)

K = Intrinsics(width=8, height=6, fx=5.0, fy=5.0, cx=4.0, cy=3.0)
INFO = RunInfo(profile="dev_mac", policy="oracle", seed=3, disease_settings={"latent_days": 4}, git_commit="abc123")


def make_frame(frame_id: int, sim_day: int = 0) -> FrameMsg:
    return FrameMsg(
        frame_id=frame_id,
        sim_day=sim_day,
        sim_time_s=frame_id / 30,
        rgb=np.zeros((6, 8, 3), dtype=np.uint8),
        depth=np.zeros((6, 8), dtype=np.uint16),
        rgb_intrinsics=K,
        depth_intrinsics=K,
        rgb_pose=Pose((1.0, 2.0, 3.0), (0.0, 0.0, 0.0, 1.0)),
        depth_pose=Pose.identity(),
    )


@pytest.fixture
def store(tmp_path):
    s = RunStore.create(tmp_path, INFO)
    yield s
    s.close()


def seed_leaves_and_lesions(store: RunStore) -> None:
    store.add_leaves([LeafRow(1, 0, 1000.0, 40.0), LeafRow(2, 0, 1000.0, 40.0), LeafRow(3, 1, 500.0, 40.0)])
    store.add_lesions([LesionRow(10, 1, 0.5, 0.5, 0, None), LesionRow(11, 2, 0.2, 0.3, 1, 10)])


def test_create_makes_timestamped_db_with_schema_version(store, tmp_path):
    assert store.path.name == "run.sqlite"
    assert store.path.parent.parent == tmp_path
    assert len(store.path.parent.name) == len("20261224-120000")
    assert store.query("select value from meta where key = 'schema_version'")[0][0] == str(SCHEMA_VERSION)
    run = store.query("select profile, policy, seed, disease_settings, git_commit from run")[0]
    assert tuple(run[:3]) == ("dev_mac", "oracle", 3)
    assert json.loads(run[3]) == {"latent_days": 4}
    assert run[4] == "abc123"


def test_two_runs_same_second_get_distinct_dirs(tmp_path):
    a = RunStore.create(tmp_path, INFO)
    b = RunStore.create(tmp_path, INFO)
    assert a.path != b.path
    a.close()
    b.close()


def test_add_leaves_creates_plants(store):
    seed_leaves_and_lesions(store)
    assert [r[0] for r in store.query("select plant_id from plant order by plant_id")] == [0, 1]


def test_write_frame_matches_detections_to_gt(store):
    gt = GroundTruthMsg(1, (LesionGT(10, 0, 1, Box(0, 0, 10, 10), 80),))
    dets = DetectionsMsg(
        1,
        (
            Detection(Box(1, 1, 10, 10), 0.9, "lesion"),  # IoU 0.81 with lesion 10
            Detection(Box(50, 50, 60, 60), 0.8, "lesion"),  # false positive
        ),
    )
    store.write_frame(make_frame(1), gt, dets)
    rows = store.query("select score, matched_lesion_id from detection order by score desc")
    assert [tuple(r) for r in rows] == [(0.9, 10), (0.8, None)]
    assert store.query("select count(*) from gt_lesion")[0][0] == 1
    pose = json.loads(store.query("select pose from frame")[0][0])
    assert pose["position"] == [1.0, 2.0, 3.0]


def test_each_gt_matches_at_most_one_detection(store):
    gt = GroundTruthMsg(1, (LesionGT(10, 0, 1, Box(0, 0, 10, 10), 80),))
    dets = DetectionsMsg(1, (Detection(Box(0, 0, 10, 10), 0.7, "lesion"), Detection(Box(0, 0, 10, 9), 0.9, "lesion")))
    store.write_frame(make_frame(1), gt, dets)
    rows = store.query("select score, matched_lesion_id from detection order by score desc")
    assert [tuple(r) for r in rows] == [(0.9, 10), (0.7, None)]


def test_resent_frame_is_written_once(store):
    gt = GroundTruthMsg(1, ())
    store.write_frame(make_frame(1), gt, DetectionsMsg(1))
    store.write_frame(make_frame(1), gt, DetectionsMsg(1))
    assert store.query("select count(*) from frame")[0][0] == 1


def test_spray_result_fills_hits(store):
    store.write_frame(make_frame(4), GroundTruthMsg(4, ()), DetectionsMsg(4))
    cmd = CommandMsg(7, nozzle_target=Pose.identity(), spray=True, spray_duration_s=0.4)
    store.write_spray(cmd, sim_day=0, frame_id=4, target_lesion_id=10, target=(0.1, 0.2, 0.3))
    store.write_spray_result(CommandResultMsg(7, True, "", (10, 11)))
    row = store.query("select ok, detail, duration_s, target_lesion_id, target from spray")[0]
    assert tuple(row[:4]) == (1, "", 0.4, 10)
    assert json.loads(row[4]) == [0.1, 0.2, 0.3]
    assert sorted(r[0] for r in store.query("select lesion_id from spray_hit")) == [10, 11]


def test_day_summary_counts(store):
    seed_leaves_and_lesions(store)
    store.write_day(
        0,
        [LesionDayRow(10, "active", 2.0, 12.57, False)],
        [LeafDayRow(1, 12.57, 12.57, 0.0126, False)],
    )
    store.write_day(
        1,
        [LesionDayRow(10, "controlled", 2.0, 12.57, True), LesionDayRow(11, "latent", 0.0, 0.0, False)],
        [LeafDayRow(1, 12.57, 0.0, 0.0126, False), LeafDayRow(2, 0.0, 0.0, 0.0, False)],
    )
    store.write_frame(make_frame(1, sim_day=1), GroundTruthMsg(1, ()), DetectionsMsg(1))
    store.write_spray(CommandMsg(1, spray=True, spray_duration_s=0.5), 1, 1, 10, (0, 0, 0))
    days = store.day_summary()
    assert [d["sim_day"] for d in days] == [0, 1]
    assert (days[0]["n_active"], days[0]["n_controlled"], days[0]["n_latent"]) == (1, 0, 0)
    assert (days[1]["n_active"], days[1]["n_controlled"], days[1]["n_latent"]) == (0, 1, 1)
    assert days[1]["total_area_mm2"] == pytest.approx(12.57)
    assert days[1]["active_area_mm2"] == 0.0
    assert days[1]["new_infections"] == 1
    assert (days[1]["sprays"], days[1]["spray_seconds"]) == (1, 0.5)
    plant = store.query("select severity from plant_day where sim_day = 1 and plant_id = 0")[0][0]
    assert plant == pytest.approx(12.57 / 2000.0)


def test_stage_is_checked(store):
    seed_leaves_and_lesions(store)
    with pytest.raises(sqlite3.IntegrityError):
        store.write_day(0, [LesionDayRow(10, "visible", 1.0, 3.0, False)], [])


def test_data_survives_without_close(tmp_path):
    s = RunStore.create(tmp_path, INFO)
    s.write_frame(make_frame(1), GroundTruthMsg(1, ()), DetectionsMsg(1))
    path = s.path
    del s
    gc.collect()
    reopened = RunStore.open(path)
    assert reopened.query("select count(*) from frame")[0][0] == 1
    reopened.close()


def test_open_is_read_only(store):
    path = store.path
    ro = RunStore.open(path)
    with pytest.raises(sqlite3.OperationalError):
        ro.query("insert into plant values (5)")
    ro.close()


def test_result_for_unknown_command_is_ignored(store):
    store.write_spray_result(CommandResultMsg(99, True, "", (1, 2)))
    assert store.query("select count(*) from spray_hit")[0][0] == 0


def test_spray_without_frame_for_headless_runs(store):
    store.write_spray(CommandMsg(3, spray=True, spray_duration_s=0.4), sim_day=2, frame_id=None, target_lesion_id=10, target=None)
    store.write_spray_result(CommandResultMsg(3, True, "", (10,)))
    row = store.query("select frame_id, target, ok from spray")[0]
    assert tuple(row) == (None, None, 1)


def test_schema_version_is_2():
    assert SCHEMA_VERSION == 2
