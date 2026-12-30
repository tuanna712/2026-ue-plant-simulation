"""Headless seasons: world_model without Unreal, for fast policy comparisons over many seeds.

Policies:
- no_spray: nothing is ever hit (baseline).
- oracle: each lesion is hit on the first day it is active, if "detected" with
  probability detection_rate (a stand-in for the robot; no camera, no frames).
"""

from __future__ import annotations

from pathlib import Path

import numpy as np

from profiles import Profile
from protocol import CommandMsg, CommandResultMsg, LesionStage
from run_store import RunInfo, RunStore, git_commit
from world_model.leaves import LeafRegistry
from world_model.model import WorldModel
from world_model.settings import DiseaseSettings

POLICIES = ("no_spray", "oracle")
DETECTION_RNG_OFFSET = 1_000_003  # keeps detection draws independent of the disease draws


def run_season(profile: Profile, policy: str, seed: int, days: int, detection_rate: float = 1.0) -> Path:
    """Simulate `days` days after the first one; returns the run.sqlite path."""
    if policy not in POLICIES:
        raise ValueError(f"unknown policy {policy!r}, expected one of {POLICIES}")
    if not 0.0 <= detection_rate <= 1.0:
        raise ValueError("detection_rate must be in [0, 1]")
    settings = DiseaseSettings.load(profile.disease_settings)
    info = RunInfo(profile.name, f"{policy}/headless", seed, settings.to_dict(), git_commit())
    detect_rng = np.random.default_rng(seed + DETECTION_RNG_OFFSET)
    seen: set[int] = set()
    command_id = 1

    with RunStore.create(profile.logs_dir, info) as store:
        model = WorldModel(settings, LeafRegistry.load(profile.leaf_registry), seed=seed, store=store)
        model.first_day()
        for _ in range(days):
            hits: set[int] = set()
            if policy == "oracle":
                for lesion_id, lesion in sorted(model.lesions.items()):
                    if lesion.stage != LesionStage.ACTIVE or lesion_id in seen:
                        continue
                    seen.add(lesion_id)
                    if detect_rng.random() < detection_rate:
                        cmd = CommandMsg(command_id, spray=True, spray_duration_s=profile.oracle.spray_duration_s)
                        store.write_spray(cmd, model.day, None, lesion_id, None)
                        store.write_spray_result(CommandResultMsg(command_id, True, "", (lesion_id,)))
                        hits.add(lesion_id)
                        command_id += 1
            model.next_day(frozenset(hits))
        return store.path
