"""The oracle edge process: sockets + policy + run store."""

from __future__ import annotations

import logging
import subprocess
import threading
from pathlib import Path

import yaml

from oracle_edge.policy import OraclePolicy
from oracle_edge.schedule import DayStateSource, LesionSchedule
from profiles import EDGE_ROOT, Profile
from protocol import (
    AckMsg,
    CommandMsg,
    CommandResultMsg,
    DetectionsMsg,
    EdgeLink,
    FrameMsg,
    GroundTruthMsg,
    Message,
)
from run_store import RunInfo, RunStore
from world_model import DiseaseSettings, LeafRegistry, WorldModel

log = logging.getLogger(__name__)

RECV_TIMEOUT_S = 0.1


def git_commit() -> str | None:
    try:
        out = subprocess.run(
            ["git", "rev-parse", "--short", "HEAD"], cwd=EDGE_ROOT, capture_output=True, text=True, timeout=5
        )
    except (OSError, subprocess.SubprocessError):
        return None
    return out.stdout.strip() or None


def load_disease_settings(profile: Profile) -> dict:
    if not profile.disease_settings.is_file():
        log.warning("disease settings %s not found; recording none", profile.disease_settings)
        return {}
    return yaml.safe_load(profile.disease_settings.read_text()) or {}


SOURCES = ("world", "replay")


def make_source(profile: Profile, source: str, store: RunStore) -> DayStateSource:
    """world: world_model simulates the disease (default); replay: fixed lesion_schedule.json."""
    if source == "world":
        return WorldModel(
            DiseaseSettings.load(profile.disease_settings),
            LeafRegistry.load(profile.leaf_registry),
            seed=profile.oracle.seed,
            store=store,
        )
    if source == "replay":
        return LesionSchedule.load(profile.lesion_schedule)
    raise ValueError(f"unknown source {source!r}, expected one of {SOURCES}")


def policy_name(source: str, spray: bool) -> str:
    name = "oracle" if spray else "no_spray"
    return name if source == "world" else f"{name}/{source}"


def run(
    profile: Profile,
    max_frames: int | None = None,
    stop: threading.Event | None = None,
    source: str = "world",
    spray: bool = True,
) -> Path:
    """Run until stop is set, max_frames frames are acked, or Ctrl+C. Returns the run.sqlite path."""
    stop = stop or threading.Event()
    info = RunInfo(
        profile=profile.name,
        policy=policy_name(source, spray),
        seed=profile.oracle.seed,
        disease_settings=load_disease_settings(profile),
        git_commit=git_commit(),
    )
    store = RunStore.create(profile.logs_dir, info)
    policy = OraclePolicy(profile.oracle, make_source(profile, source, store), spray_enabled=spray)
    link = EdgeLink(profile.link.sim_to_edge_endpoint, profile.link.edge_to_sim_endpoint)
    log.info("oracle edge: sim->edge %s, edge->sim %s", profile.link.sim_to_edge_endpoint, profile.link.edge_to_sim_endpoint)
    log.info("run database: %s (policy %s)", store.path, info.policy)

    frames: dict[int, FrameMsg] = {}
    acked = 0

    def send_all(messages: list[Message]) -> int:
        """Send in order, retrying while the sim is away; returns the number of acks sent."""
        acks = 0
        for msg in messages:
            while not stop.is_set():
                try:
                    link.send(msg)
                    break
                except TimeoutError:
                    log.warning("sim not reachable, retrying %s", type(msg).__name__)
            acks += isinstance(msg, AckMsg)
        return acks

    try:
        send_all(policy.start())
        while not stop.is_set() and (max_frames is None or acked < max_frames):
            msg = link.recv(RECV_TIMEOUT_S)
            if msg is None:
                continue
            if isinstance(msg, FrameMsg):
                frames[msg.frame_id] = msg
            elif isinstance(msg, GroundTruthMsg):
                frame = frames.pop(msg.frame_id, None)
                if frame is None:
                    log.warning("ground truth for unknown frame %d", msg.frame_id)
                    continue
                out = policy.on_frame(frame, msg)
                _record_frame(store, policy, frame, msg, out)
                acked += send_all(out)
            elif isinstance(msg, CommandResultMsg):
                store.write_spray_result(msg)
                acked += send_all(policy.on_command_result(msg))
    except KeyboardInterrupt:
        log.info("stopped by Ctrl+C")
    finally:
        link.close()
        store.close()
    log.info("acked %d frames, %d sprays; run database %s", acked, len(policy.spray_log), store.path)
    return store.path


def _record_frame(store: RunStore, policy: OraclePolicy, frame: FrameMsg, gt: GroundTruthMsg, out: list[Message]) -> None:
    detections = next((m for m in out if isinstance(m, DetectionsMsg)), None)
    if detections is None:  # resend while commands are pending: nothing new
        return
    store.write_frame(frame, gt, detections)
    for cmd in (m for m in out if isinstance(m, CommandMsg)):
        record = policy.spray_record(cmd.command_id)
        store.write_spray(cmd, record.sim_day, record.frame_id, record.lesion_id, record.target)
