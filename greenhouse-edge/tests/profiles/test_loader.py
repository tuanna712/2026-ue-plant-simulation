from pathlib import Path

import pytest
import yaml

from profiles import EDGE_ROOT, DetectorSettings, FakeDetectorSettings, bind_endpoint, load_detector_settings, load_profile


def test_load_dev_mac():
    p = load_profile("dev_mac")
    assert p.name == "dev_mac"
    assert p.link.sim_to_edge_endpoint == "tcp://localhost:5555"
    assert p.link.edge_to_sim_endpoint == "tcp://localhost:5556"
    assert p.link.ack_timeout_s == 5.0
    assert p.oracle.frames_per_day == 20
    assert p.oracle.spray_standoff_m == 0.15
    assert p.season.days == 30
    assert p.season.seeds == (0, 1, 2, 3, 4)
    assert p.lesion_schedule.is_absolute()
    assert p.lesion_schedule == EDGE_ROOT / "config" / "lesion_schedule.json"
    assert p.data.detector_onnx == EDGE_ROOT / "models" / "dfine_n_640.onnx"
    assert p.data.leaflets_dir == EDGE_ROOT / "data" / "leaflets"
    assert p.logs_dir == EDGE_ROOT / "runs" / "dev_mac"


def test_dev_mac_detector_section():
    d = load_profile("dev_mac").detector
    assert (d.backend, d.url, d.timeout_s, d.score_threshold, d.max_errors, d.min_size_px) == (
        "oracle", "http://localhost:8710", 2.0, 0.25, 10, 20
    )
    assert d.fake == FakeDetectorSettings()  # the profile spells out the defaults


def test_profile_without_detector_section_keeps_old_behaviour(tmp_path: Path):
    profiles = tmp_path / "config" / "profiles"
    profiles.mkdir(parents=True)
    data = yaml.safe_load((EDGE_ROOT / "config/profiles/dev_mac.yaml").read_text())
    del data["detector"]
    (profiles / "old.yaml").write_text(yaml.safe_dump(data))
    d = load_profile("old", root=tmp_path).detector
    assert d == DetectorSettings(min_size_px=20)  # min_size_px from oracle.min_size_px


def test_detector_section_overrides():
    d = load_detector_settings({"backend": "fake", "fake": {"recall_by_size": [[0, 0.5]], "false_positives_per_frame": 0}})
    assert d.backend == "fake" and d.fake.recall_by_size == ((0.0, 0.5),) and d.fake.false_positives_per_frame == 0.0
    assert d.fake.box_jitter_px == FakeDetectorSettings().box_jitter_px
    with pytest.raises(ValueError, match="backend"):
        load_detector_settings({"backend": "onnx_cpu"})


def test_missing_profile_raises(tmp_path: Path):
    with pytest.raises(FileNotFoundError, match="nope.yaml"):
        load_profile("nope", root=tmp_path)


def test_missing_key_raises(tmp_path: Path):
    profiles = tmp_path / "config" / "profiles"
    profiles.mkdir(parents=True)
    data = yaml.safe_load((EDGE_ROOT / "config/profiles/dev_mac.yaml").read_text())
    del data["link"]
    (profiles / "broken.yaml").write_text(yaml.safe_dump(data))
    with pytest.raises((KeyError, ValueError), match="link"):
        load_profile("broken", root=tmp_path)


def test_paths_resolve_against_given_root(tmp_path: Path):
    profiles = tmp_path / "config" / "profiles"
    profiles.mkdir(parents=True)
    (profiles / "dev_mac.yaml").write_text((EDGE_ROOT / "config/profiles/dev_mac.yaml").read_text())
    assert load_profile("dev_mac", root=tmp_path).logs_dir == tmp_path / "runs" / "dev_mac"


@pytest.mark.parametrize(
    ("connect", "bind"),
    [
        ("tcp://localhost:5555", "tcp://*:5555"),
        ("tcp://host.docker.internal:5556", "tcp://*:5556"),
        ("tcp://192.168.1.20:6000", "tcp://*:6000"),
    ],
)
def test_bind_endpoint(connect: str, bind: str):
    assert bind_endpoint(connect) == bind


def test_bind_endpoint_rejects_non_tcp():
    with pytest.raises(ValueError):
        bind_endpoint("ipc:///tmp/x")
