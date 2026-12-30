"""Sources of the per-day disease state sent to the sim (DayStateMsg).

DayStateSource is what the oracle needs: the first day, then the next day
given the lesions the sprays hit. WorldModel (world_model package) is the
real source; LesionSchedule replays a fixed JSON file for debugging Unreal.
"""

from __future__ import annotations

import json
from bisect import bisect_right
from dataclasses import replace
from pathlib import Path
from typing import Protocol

from protocol import DayStateMsg, LesionState


class DayStateSource(Protocol):
    def first_day(self) -> DayStateMsg: ...

    def next_day(self, hits: frozenset[int]) -> DayStateMsg: ...


class LesionSchedule:
    """Fixed per-day lesions from config/lesion_schedule.json.

    A day not listed reuses the last listed day before it. Sprays do not
    change the replayed lesions; they only set the `sprayed` flag.
    """

    def __init__(self, days: dict[int, tuple[LesionState, ...]]) -> None:
        if not days:
            raise ValueError("lesion schedule has no days")
        self._days = days
        self._listed = sorted(days)
        self._day: int | None = None
        self._sprayed: frozenset[int] = frozenset()

    @classmethod
    def load(cls, path: Path) -> LesionSchedule:
        doc = json.loads(Path(path).read_text())
        raw_days = [int(d["sim_day"]) for d in doc["days"]]
        if raw_days != sorted(set(raw_days)):
            raise ValueError(f"{path}: sim_day values must be sorted and unique, got {raw_days}")
        days = {
            int(d["sim_day"]): tuple(LesionState.from_wire(w) for w in d["lesions"])
            for d in doc["days"]
        }
        return cls(days)

    def day_state(self, sim_day: int, sprayed: frozenset[int] = frozenset()) -> DayStateMsg:
        i = bisect_right(self._listed, sim_day)
        if i == 0:
            raise ValueError(f"sim_day {sim_day} is before the first listed day {self._listed[0]}")
        lesions = tuple(
            replace(lesion, sprayed=lesion.sprayed or lesion.lesion_id in sprayed)
            for lesion in self._days[self._listed[i - 1]]
        )
        return DayStateMsg(sim_day, lesions)

    def first_day(self) -> DayStateMsg:
        self._day = self._listed[0]
        self._sprayed = frozenset()
        return self.day_state(self._day)

    def next_day(self, hits: frozenset[int]) -> DayStateMsg:
        if self._day is None:
            raise RuntimeError("call first_day() before next_day()")
        self._sprayed |= hits
        self._day += 1
        return self.day_state(self._day, self._sprayed)
