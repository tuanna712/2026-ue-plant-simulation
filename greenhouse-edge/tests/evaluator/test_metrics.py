import csv
from dataclasses import replace

import numpy as np
import pytest

from evaluator.__main__ import main as evaluator_main
from evaluator.metrics import audpc, compare, find_runs, run_metrics, summarize
from profiles import load_profile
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
from run_store import LeafDayRow, LeafRow, LesionDayRow, LesionRow, RunInfo, RunStore
from world_model.season import run_season

K = Intrinsics(width=8, height=6, fx=5.0, fy=5.0, cx=4.0, cy=3.0)


def test_audpc_known_curve():
    assert audpc([0, 1, 2], [0, 2, 4]) == pytest.approx(4.0)


def test_audpc_uneven_days():
    assert audpc([0, 2, 3], [1, 1, 3]) == pytest.approx(2.0 + 2.0)


def test_audpc_single_day_is_zero():
    assert audpc([5], [10]) == 0.0


@pytest.fixture
def tiny(tmp_path):
    """3 days, 1 leaf, 2 lesions, 2 sprays (one wasted), one frame with 1 GT and 2 detections."""
    store = RunStore.create(tmp_path, RunInfo("dev_mac", "oracle", 7, {}, None))
    store.add_leaves([LeafRow(1, 0, 1000.0, 45.0)])
    store.add_lesions([LesionRow(10, 1, 0.5, 0.5, 0, None), LesionRow(11, 1, 0.6, 0.5, 1, 10)])
    store.write_day(0, [LesionDayRow(10, "active", 1.8, 10.0, False)], [LeafDayRow(1, 10.0, 10.0, 0.01, False)])
    store.write_day(
        1,
        [LesionDayRow(10, "controlled", 1.8, 10.0, True), LesionDayRow(11, "latent", 0.0, 0.0, True)],
        [LeafDayRow(1, 10.0, 0.0, 0.01, False)],
    )
    store.write_day(
        2,
        [LesionDayRow(10, "controlled", 1.8, 10.0, True), LesionDayRow(11, "active", 1.3, 5.0, False)],
        [LeafDayRow(1, 15.0, 5.0, 0.015, False)],
    )
    frame = FrameMsg(1, 0, 0.0, np.zeros((6, 8, 3), np.uint8), np.zeros((6, 8), np.uint16), K, K, Pose.identity(), Pose.identity())
    gt = GroundTruthMsg(1, (LesionGT(10, 0, 1, Box(0, 0, 4, 4), 12),))
    dets = DetectionsMsg(1, (Detection(Box(0, 0, 4, 4), 0.9, "lesion"), Detection(Box(5, 5, 7, 6), 0.4, "lesion")))
    store.write_frame(frame, gt, dets)
    store.write_spray(CommandMsg(1, spray=True, spray_duration_s=0.4), 0, 1, 10, (0, 0, 0.5))
    store.write_spray_result(CommandResultMsg(1, True, "", (10,)))
    store.write_spray(CommandMsg(2, spray=True, spray_duration_s=0.4), 1, None, 11, None)
    store.write_spray_result(CommandResultMsg(2, True, "", ()))
    store.close()
    return RunStore.open(store.path)


def test_run_metrics_on_tiny_store(tiny):
    m = run_metrics(tiny)
    assert (m["policy"], m["seed"], m["days"]) == ("oracle", 7, 2)
    assert m["audpc_area_mm2"] == pytest.approx(10 + 12.5)
    assert m["audpc_severity"] == pytest.approx(0.01 + 0.0125)
    assert m["final_severity_mean"] == pytest.approx(0.015)
    assert m["leaves_dead"] == 0
    assert m["lesions_total"] == 2
    assert m["lesions_controlled_pct"] == pytest.approx(50.0)
    assert m["time_to_treatment_days_mean"] == pytest.approx(0.0)
    assert (m["sprays"], m["spray_seconds"], m["wasted_sprays"]) == (2, pytest.approx(0.8), 1)
    assert m["detection_recall"] == pytest.approx(1.0)
    assert m["detection_precision"] == pytest.approx(0.5)


def test_headless_run_has_no_detection_metrics(tmp_path):
    profile = replace(load_profile("dev_mac"), logs_dir=tmp_path)
    with RunStore.open(run_season(profile, "oracle", 0, 5)) as store:
        m = run_metrics(store)
    assert m["detection_recall"] is None and m["detection_precision"] is None
    assert m["sprays"] > 0 and m["wasted_sprays"] == 0


def test_compare_adds_reduction():
    rows = compare(
        [
            {"policy": "oracle/headless", "seed": 0, "audpc_area_mm2": 40.0},
            {"policy": "no_spray/headless", "seed": 0, "audpc_area_mm2": 100.0},
            {"policy": "oracle", "seed": 0, "audpc_area_mm2": 30.0},  # no matching baseline (different suffix)
            {"policy": "oracle/headless", "seed": 1, "audpc_area_mm2": 10.0},  # no baseline for seed 1
        ]
    )
    assert rows[0]["audpc_reduction_vs_no_spray"] == pytest.approx(0.6)
    assert rows[1]["audpc_reduction_vs_no_spray"] == pytest.approx(0.0)
    assert rows[2]["audpc_reduction_vs_no_spray"] is None
    assert rows[3]["audpc_reduction_vs_no_spray"] is None


def test_summarize_groups_by_policy():
    rows = [
        {"policy": "oracle/headless", "seed": 0, "audpc_area_mm2": 40.0, "audpc_reduction_vs_no_spray": 0.6},
        {"policy": "oracle/headless", "seed": 1, "audpc_area_mm2": 60.0, "audpc_reduction_vs_no_spray": 0.4},
    ]
    (summary,) = summarize(rows)
    assert summary["policy"] == "oracle/headless" and summary["runs"] == 2
    assert summary["audpc_area_mm2_mean"] == pytest.approx(50.0)
    assert summary["audpc_reduction_vs_no_spray_mean"] == pytest.approx(0.5)


def test_find_runs_accepts_run_dirs_files_and_parents(tmp_path):
    profile = replace(load_profile("dev_mac"), logs_dir=tmp_path / "runs")
    a = run_season(profile, "no_spray", 0, 2)
    b = run_season(profile, "oracle", 0, 2)
    assert find_runs([a.parent, b]) == [a, b]
    assert find_runs([tmp_path / "runs"]) == sorted([a, b])
    with pytest.raises(FileNotFoundError):
        find_runs([tmp_path / "nothing"])


def test_cli_prints_table_and_writes_report(tmp_path, capsys):
    profile = replace(load_profile("dev_mac"), logs_dir=tmp_path / "runs")
    a = run_season(profile, "no_spray", 0, 10)
    b = run_season(profile, "oracle", 0, 10)
    assert evaluator_main([str(a.parent), str(b.parent)]) == 0
    out = capsys.readouterr().out
    assert "no_spray/headless" in out and "oracle/headless" in out
    with open(tmp_path / "runs" / "report.csv") as f:
        rows = list(csv.DictReader(f))
    assert {r["policy"] for r in rows} == {"no_spray/headless", "oracle/headless"}
    oracle = next(r for r in rows if r["policy"] == "oracle/headless")
    assert float(oracle["audpc_reduction_vs_no_spray"]) > 0
