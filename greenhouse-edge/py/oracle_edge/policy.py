"""Oracle edge logic, without sockets: what to send for each message from the sim.

Message order per frame (docs/protocol-spec.md, "Order"):
frame + ground truth -> detections, spray commands -> (all command results)
-> day_state if the day ends -> ack.
"""

from __future__ import annotations

import logging
from dataclasses import dataclass, field

import numpy as np

from oracle_edge.aiming import backproject, depth_at, nozzle_pose
from oracle_edge.schedule import DayStateSource
from profiles import OracleSettings
from protocol import (
    AckMsg,
    Box,
    CommandMsg,
    CommandResultMsg,
    DayStateMsg,
    Detection,
    DetectionsMsg,
    FrameMsg,
    GroundTruthMsg,
    LesionStage,
    Message,
)

log = logging.getLogger(__name__)


@dataclass
class _PendingFrame:
    frame_id: int
    command_ids: set[int]
    detections: DetectionsMsg


@dataclass
class SprayRecord:
    command_id: int
    lesion_id: int
    frame_id: int
    sim_day: int
    target: tuple[float, float, float]
    hit_lesion_ids: tuple[int, ...] = ()
    ok: bool | None = None


@dataclass
class OraclePolicy:
    settings: OracleSettings
    source: DayStateSource
    spray_enabled: bool = True  # False: baseline run, detect but never spray
    spray_log: list[SprayRecord] = field(default_factory=list)
    skipped_no_depth: int = 0

    def __post_init__(self) -> None:
        self._rng = np.random.default_rng(self.settings.seed)
        self._next_command_id = 1
        self._sprayed: set[int] = set()
        self._day_state: DayStateMsg | None = None
        self._frames_today = 0
        self._hits_today: set[int] = set()
        self._pending: _PendingFrame | None = None
        self._done: dict[int, DetectionsMsg] = {}
        self._records: dict[int, SprayRecord] = {}

    @property
    def sprayed(self) -> frozenset[int]:
        return frozenset(self._sprayed)

    @property
    def day_state(self) -> DayStateMsg | None:
        return self._day_state

    def spray_record(self, command_id: int) -> SprayRecord | None:
        return self._records.get(command_id)

    def start(self) -> list[Message]:
        self._day_state = self.source.first_day()
        return [self._day_state]

    # ------------------------------------------------------------------ frames

    def on_frame(self, frame: FrameMsg, gt: GroundTruthMsg) -> list[Message]:
        if frame.frame_id in self._done:  # resent after its ack was lost
            return [self._done[frame.frame_id], AckMsg(frame.frame_id)]
        if self._pending is not None and self._pending.frame_id == frame.frame_id:
            return []  # resent while its commands are still running

        found = self._detect(gt)
        detections = DetectionsMsg(frame.frame_id, tuple(det for _, det in found))
        commands = self._spray_commands(frame, found) if self.spray_enabled else []
        self._pending = _PendingFrame(frame.frame_id, {c.command_id for c in commands}, detections)
        out: list[Message] = [detections, *commands]
        if not commands:
            out += self._finish_frame()
        return out

    def _detect(self, gt: GroundTruthMsg) -> list[tuple[int, Detection]]:
        """GT lesions of at least min_size_px as detections (lesion_id, detection), with seeded dropout and jitter."""
        found = []
        for lesion in gt.lesions:
            if lesion.size_px < self.settings.min_size_px:
                continue  # a glimpse (a few pixels between leaves): too small to detect or to aim at
            if self._rng.random() < self.settings.dropout:
                continue
            box = lesion.box
            if self.settings.box_jitter_px > 0:
                xs = sorted(c + self._rng.normal(0, self.settings.box_jitter_px) for c in (box.x_min, box.x_max))
                ys = sorted(c + self._rng.normal(0, self.settings.box_jitter_px) for c in (box.y_min, box.y_max))
                box = Box(xs[0], ys[0], xs[1], ys[1])
            found.append((lesion.lesion_id, Detection(box, 1.0, "lesion")))
        return found

    def _spray_commands(self, frame: FrameMsg, found: list[tuple[int, Detection]]) -> list[CommandMsg]:
        stages = {l.lesion_id: l for l in (self._day_state.lesions if self._day_state else ())}
        commands = []
        for lesion_id, det in found:
            state = stages.get(lesion_id)
            if lesion_id in self._sprayed or (state is not None and (state.sprayed or state.stage == LesionStage.CONTROLLED)):
                continue
            u = (det.box.x_min + det.box.x_max) / 2
            v = (det.box.y_min + det.box.y_max) / 2
            depth_m = depth_at(frame, u, v)
            if depth_m is None:
                self.skipped_no_depth += 1
                log.warning("frame %d: no depth at lesion %d, not aimed", frame.frame_id, lesion_id)
                continue
            target = backproject(u, v, depth_m, frame.rgb_intrinsics, frame.rgb_pose)
            cmd = CommandMsg(
                command_id=self._next_command_id,
                nozzle_target=nozzle_pose(target, frame.rgb_pose, self.settings.spray_standoff_m),
                spray=True,
                spray_duration_s=self.settings.spray_duration_s,
            )
            self._next_command_id += 1
            self._sprayed.add(lesion_id)
            record = SprayRecord(cmd.command_id, lesion_id, frame.frame_id, frame.sim_day, tuple(float(c) for c in target))
            self._records[cmd.command_id] = record
            self.spray_log.append(record)
            commands.append(cmd)
        return commands

    # ------------------------------------------------------------------ results

    def on_command_result(self, msg: CommandResultMsg) -> list[Message]:
        record = self._records.get(msg.command_id)
        if record is None or self._pending is None or msg.command_id not in self._pending.command_ids:
            log.warning("ignoring result for unknown command %d", msg.command_id)
            return []
        record.ok = msg.ok
        record.hit_lesion_ids = msg.hit_lesion_ids
        if msg.ok:
            self._hits_today.update(msg.hit_lesion_ids)
        self._pending.command_ids.discard(msg.command_id)
        if self._pending.command_ids:
            return []
        return self._finish_frame()

    def _finish_frame(self) -> list[Message]:
        assert self._pending is not None
        frame_id = self._pending.frame_id
        self._done[frame_id] = self._pending.detections
        self._pending = None
        out: list[Message] = []
        self._frames_today += 1
        if self._frames_today >= self.settings.frames_per_day:
            self._day_state = self.source.next_day(frozenset(self._hits_today))
            self._hits_today.clear()
            self._frames_today = 0
            out.append(self._day_state)
        out.append(AckMsg(frame_id))
        return out
