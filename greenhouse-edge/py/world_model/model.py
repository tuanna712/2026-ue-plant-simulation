"""Daily disease simulation: the true state of every lesion (sim-first plan, section 6.3).

Daily step, in this order, with one seeded random generator:
1. spray effect on the hit lesions, and protection of the sprayed area
2. latent -> active after latent_days
3. growth of active lesions (not the ones that became active today)
4. spread: new latent lesions near active ones, unless the spot is protected
5. leaf death
6. snapshot to the run store
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from protocol import DayStateMsg, LesionStage, LesionState
from run_store import LeafDayRow, LesionDayRow, LesionRow, RunStore
from world_model.leaves import LeafRegistry
from world_model.settings import DiseaseSettings

SEED_EDGE_MARGIN_MM = 5.0  # seed lesions sit at least this far inside the leaflet outline (less on tiny leaflets)
SPREAD_TRIES = 20  # a spore that lands off the leaflet is drawn again, up to this many times; then the spread is lost


@dataclass
class Lesion:
    lesion_id: int
    leaf_id: int
    plant_id: int
    u: float
    v: float
    infected_day: int
    parent_lesion_id: int | None
    stage: LesionStage
    radius_mm: float
    sprayed: bool = False

    @property
    def area_mm2(self) -> float:
        return math.pi * self.radius_mm**2

    def to_state(self) -> LesionState:
        return LesionState(
            self.lesion_id, self.plant_id, self.leaf_id, (self.u, self.v), self.radius_mm, self.stage, self.sprayed
        )


@dataclass(frozen=True)
class Protection:
    leaf_id: int
    u: float
    v: float
    until_day: int  # protected through this day


@dataclass(frozen=True)
class LeafState:
    diseased_area_mm2: float
    active_area_mm2: float
    severity: float
    dead: bool


class WorldModel:
    """Implements the DayStateSource protocol of oracle_edge."""

    def __init__(self, settings: DiseaseSettings, leaves: LeafRegistry, seed: int, store: RunStore | None = None) -> None:
        self.settings = settings
        self.leaves = leaves
        self.store = store
        self._rng = np.random.default_rng(seed)
        self.lesions: dict[int, Lesion] = {}
        self._protections: list[Protection] = []
        self._dead: set[int] = set()
        self._next_id = 1
        self.day: int | None = None

    # ------------------------------------------------------------------ DayStateSource

    def first_day(self) -> DayStateMsg:
        s = self.settings
        self.day = s.seeds.day
        if self.store:
            self.store.add_leaves(self.leaves.rows())
        new = []
        for leaf_id in self._seed_leaves():
            u, v = self.leaves[leaf_id].random_point(self._rng, SEED_EDGE_MARGIN_MM)
            new.append(self._add(leaf_id, u, v, self.day - s.latent_days, None, LesionStage.ACTIVE, s.initial_radius_mm))
        self._snapshot(new)
        return self.day_state()

    def _seed_leaves(self) -> list[int]:
        """seeds.leaves if the settings name them, else seeds.per_plant random leaves of each plant."""
        seeds = self.settings.seeds
        if seeds.leaves:
            known = {leaf.leaf_id for leaf in self.leaves}
            unknown = [i for i in seeds.leaves if i not in known]
            if unknown:
                raise KeyError(f"seed leaves {unknown} are not in the leaf registry")
            return list(seeds.leaves)
        picks: list[int] = []
        for _, plant_leaves in sorted(self.leaves.plants().items()):
            ids = [leaf.leaf_id for leaf in plant_leaves]
            picks += [int(i) for i in self._rng.choice(ids, size=seeds.per_plant, replace=seeds.per_plant > len(ids))]
        return picks

    def next_day(self, hits: frozenset[int]) -> DayStateMsg:
        if self.day is None:
            raise RuntimeError("call first_day() before next_day()")
        s = self.settings
        sprayed_on = self.day

        # 1. spray effect and protection
        for lesion_id in sorted(hits):
            lesion = self.lesions.get(lesion_id)
            if lesion is None:
                continue
            lesion.sprayed = True
            self._protections.append(Protection(lesion.leaf_id, lesion.u, lesion.v, sprayed_on + s.protection_days))
            if lesion.stage != LesionStage.CONTROLLED and self._rng.random() < s.spray_efficacy:
                lesion.stage = LesionStage.CONTROLLED

        self.day += 1
        self._protections = [p for p in self._protections if p.until_day >= self.day]

        # 2. latent -> active
        activated = set()
        for lesion in self._sorted():
            if lesion.stage == LesionStage.LATENT and self.day - lesion.infected_day >= s.latent_days:
                lesion.stage = LesionStage.ACTIVE
                lesion.radius_mm = s.initial_radius_mm
                activated.add(lesion.lesion_id)

        # 3. growth
        for lesion in self._sorted():
            if lesion.stage == LesionStage.ACTIVE and lesion.lesion_id not in activated and lesion.leaf_id not in self._dead:
                lesion.radius_mm = min(lesion.radius_mm + s.r_s_mm_per_day, s.max_radius_mm)

        # 4. spread
        new = []
        for lesion in self._sorted():
            if lesion.stage != LesionStage.ACTIVE or lesion.leaf_id in self._dead:
                continue
            if self._rng.random() >= s.infection_prob_per_day:
                continue
            target = self._spread_target(lesion)
            if target is None:
                continue
            leaf_id, u, v = target
            if leaf_id in self._dead or self._protected(leaf_id, u, v):
                continue
            new.append(self._add(leaf_id, u, v, self.day, lesion.lesion_id, LesionStage.LATENT, 0.0))

        # 5. leaf death
        for leaf in self.leaves:
            if self.leaf_state(leaf.leaf_id).severity >= s.leaf_death_severity:
                self._dead.add(leaf.leaf_id)

        # 6. snapshot
        self._snapshot(new)
        return self.day_state()

    # ------------------------------------------------------------------ state

    def day_state(self) -> DayStateMsg:
        return DayStateMsg(self.day, tuple(lesion.to_state() for lesion in self._sorted()))

    def leaf_state(self, leaf_id: int) -> LeafState:
        leaf = self.leaves[leaf_id]
        on_leaf = [l for l in self.lesions.values() if l.leaf_id == leaf_id]
        diseased = min(sum(l.area_mm2 for l in on_leaf), leaf.area_mm2)
        active = min(sum(l.area_mm2 for l in on_leaf if l.stage == LesionStage.ACTIVE), diseased)
        severity = diseased / leaf.area_mm2
        dead = leaf_id in self._dead or severity >= self.settings.leaf_death_severity
        return LeafState(diseased, active, severity, dead)

    # ------------------------------------------------------------------ helpers

    def _sorted(self) -> list[Lesion]:
        return [self.lesions[i] for i in sorted(self.lesions)]

    def _add(self, leaf_id: int, u: float, v: float, infected_day: int, parent: int | None, stage: LesionStage, radius: float) -> Lesion:
        leaf = self.leaves[leaf_id]
        lesion = Lesion(self._next_id, leaf_id, leaf.plant_id, u, v, infected_day, parent, stage, radius)
        self.lesions[lesion.lesion_id] = lesion
        self._next_id += 1
        return lesion

    def _spread_target(self, parent: Lesion) -> tuple[int, float, float] | None:
        s = self.settings
        leaf = self.leaves[parent.leaf_id]
        if leaf.neighbours and self._rng.random() < s.neighbour_spread_share:
            leaf_id = int(self._rng.choice(leaf.neighbours))
            u, v = self.leaves[leaf_id].random_point(self._rng)
            return leaf_id, u, v
        # Same leaflet: a random direction and distance (in mm on the leaflet), only onto leaf tissue.
        for _ in range(SPREAD_TRIES):
            angle = self._rng.uniform(0.0, 2 * math.pi)
            uv = leaf.offset_uv((parent.u, parent.v), self._rng.uniform(0.0, s.spread_distance_mm), angle)
            if leaf.contains(uv):
                return parent.leaf_id, uv[0], uv[1]
        return None

    def _protected(self, leaf_id: int, u: float, v: float) -> bool:
        leaf = self.leaves[leaf_id]
        return any(
            p.leaf_id == leaf_id and leaf.distance_mm((p.u, p.v), (u, v)) <= self.settings.r_spray_mm
            for p in self._protections
        )

    def _snapshot(self, new: list[Lesion]) -> None:
        if self.store is None:
            return
        self.store.add_lesions(
            LesionRow(l.lesion_id, l.leaf_id, l.u, l.v, l.infected_day, l.parent_lesion_id) for l in new
        )
        lesion_rows = [
            LesionDayRow(l.lesion_id, l.stage.value, l.radius_mm, l.area_mm2, self._protected(l.leaf_id, l.u, l.v))
            for l in self._sorted()
        ]
        leaf_rows = []
        for leaf in self.leaves:
            st = self.leaf_state(leaf.leaf_id)
            leaf_rows.append(LeafDayRow(leaf.leaf_id, st.diseased_area_mm2, st.active_area_mm2, st.severity, st.dead))
        self.store.write_day(self.day, lesion_rows, leaf_rows)
