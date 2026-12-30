import importlib

from profiles import EDGE_ROOT

cli = importlib.import_module("oracle_edge.__main__")


def run_main(monkeypatch, argv):
    calls = []
    monkeypatch.setattr(cli, "run", lambda profile, **kw: calls.append((profile, kw)))
    monkeypatch.setattr(cli, "install_stop_signals", lambda: None)
    assert cli.main(argv) == 0
    return calls[0]


def test_default_is_the_world_model(monkeypatch):
    profile, kw = run_main(monkeypatch, [])
    assert kw["source"] == "world"
    assert profile.lesion_schedule == EDGE_ROOT / "config" / "lesion_schedule.json"


def test_schedule_replays_that_file(monkeypatch):
    path = EDGE_ROOT / "config" / "lesion_schedule_scan.json"
    profile, kw = run_main(monkeypatch, ["--schedule", str(path), "--max-frames", "5"])
    assert kw["source"] == "replay"
    assert kw["max_frames"] == 5
    assert profile.lesion_schedule == path


def test_disease_settings_override(monkeypatch):
    path = EDGE_ROOT / "config" / "disease_settings_scan.yaml"
    profile, kw = run_main(monkeypatch, ["--disease-settings", str(path)])
    assert kw["source"] == "world"
    assert profile.disease_settings == path
