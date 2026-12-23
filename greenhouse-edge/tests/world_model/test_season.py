import json
from dataclasses import replace

import pytest

from profiles import load_profile
from run_store import RunStore
from world_model.season import POLICIES, run_season

DAYS = 30


@pytest.fixture
def profile(tmp_path):
    return replace(load_profile("dev_mac"), logs_dir=tmp_path)


def final_active_area(path) -> float:
    with RunStore.open(path) as store:
        return store.day_summary()[-1]["active_area_mm2"]


def test_policies():
    assert POLICIES == ("no_spray", "oracle")


def test_no_spray_never_controls(profile):
    path = run_season(profile, "no_spray", seed=0, days=DAYS)
    with RunStore.open(path) as store:
        assert store.query("select count(*) from lesion_day where stage = 'controlled'")[0][0] == 0
        assert store.query("select count(*) from spray")[0][0] == 0
        assert [d["sim_day"] for d in store.day_summary()] == list(range(DAYS + 1))


def test_oracle_reduces_active_area(profile):
    baseline = run_season(profile, "no_spray", seed=0, days=DAYS)
    sprayed = run_season(profile, "oracle", seed=0, days=DAYS)
    assert final_active_area(sprayed) < final_active_area(baseline)


def test_oracle_sprays_are_recorded_with_hits(profile):
    path = run_season(profile, "oracle", seed=0, days=10)
    with RunStore.open(path) as store:
        sprays = store.query("select command_id, frame_id, ok from spray")
        assert sprays and all(r["frame_id"] is None and r["ok"] == 1 for r in sprays)
        hits = store.query("select count(*) from spray_hit")[0][0]
        assert hits == len(sprays)


def test_detection_rate_zero_sprays_nothing(profile):
    path = run_season(profile, "oracle", seed=0, days=10, detection_rate=0.0)
    with RunStore.open(path) as store:
        assert store.query("select count(*) from spray")[0][0] == 0


def test_run_row_records_policy_and_settings(profile):
    path = run_season(profile, "oracle", seed=4, days=3)
    with RunStore.open(path) as store:
        run = store.query("select policy, seed, disease_settings from run")[0]
    assert run["policy"] == "oracle/headless"
    assert run["seed"] == 4
    assert json.loads(run["disease_settings"])["latent_days"] == 4


def test_same_seed_same_season(profile):
    a = run_season(profile, "oracle", seed=2, days=15)
    b = run_season(profile, "oracle", seed=2, days=15)
    with RunStore.open(a) as sa, RunStore.open(b) as sb:
        assert sa.day_summary() == sb.day_summary()


def test_unknown_policy_rejected(profile):
    with pytest.raises(ValueError, match="policy"):
        run_season(profile, "magic", seed=0, days=1)
