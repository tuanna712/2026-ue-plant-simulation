import json
from pathlib import Path

import pytest

from oracle_edge.schedule import DayStateSource, LesionSchedule
from profiles import EDGE_ROOT
from protocol import DayStateMsg

SCHEDULE = EDGE_ROOT / "config" / "lesion_schedule.json"


@pytest.fixture
def schedule() -> LesionSchedule:
    return LesionSchedule.load(SCHEDULE)


def ids(msg: DayStateMsg) -> set[int]:
    return {lesion.lesion_id for lesion in msg.lesions}


def test_listed_day(schedule):
    day2 = schedule.day_state(2)
    assert day2.sim_day == 2
    assert ids(day2) == {1, 2, 3}
    lesion1 = next(l for l in day2.lesions if l.lesion_id == 1)
    assert lesion1.radius_mm == 2.5


def test_unlisted_day_reuses_last(schedule):
    day9 = schedule.day_state(9)
    assert day9.sim_day == 9
    assert day9.lesions == schedule.day_state(2).lesions


def test_day_before_first_raises(schedule):
    with pytest.raises(ValueError, match="before"):
        schedule.day_state(-1)


def test_sprayed_ids_marked(schedule):
    day1 = schedule.day_state(1, frozenset({1}))
    sprayed = {l.lesion_id: l.sprayed for l in day1.lesions}
    assert sprayed == {1: True, 2: False}


def write_schedule(tmp_path: Path, days: list[int]) -> Path:
    doc = {"days": [{"sim_day": d, "lesions": []} for d in days]}
    path = tmp_path / "schedule.json"
    path.write_text(json.dumps(doc))
    return path


@pytest.mark.parametrize("days", [[1, 1], [2, 1], []])
def test_days_must_be_sorted_unique_and_present(tmp_path, days):
    with pytest.raises(ValueError):
        LesionSchedule.load(write_schedule(tmp_path, days))


def test_is_a_day_state_source_that_keeps_sprayed_lesions(schedule):
    source: DayStateSource = schedule
    day0 = source.first_day()
    assert day0.sim_day == 0
    day1 = source.next_day(frozenset({1}))
    assert day1.sim_day == 1
    day2 = source.next_day(frozenset())
    sprayed = {l.lesion_id for l in day2.lesions if l.sprayed}
    assert sprayed == {1}


@pytest.mark.parametrize("name", ["lesion_schedule.json", "lesion_schedule_scan.json"])
def test_schedule_matches_leaf_registry(name):
    from world_model import LeafRegistry

    registry = LeafRegistry.load(EDGE_ROOT / "config" / "leaf_ids.json")
    schedule = LesionSchedule.load(EDGE_ROOT / "config" / name)
    for day in range(3):
        for lesion in schedule.day_state(day).lesions:
            assert registry[lesion.leaf_id].plant_id == lesion.plant_id
            assert registry[lesion.leaf_id].contains(lesion.uv), f"lesion {lesion.lesion_id} is off its leaflet's outline"
