"""The fake sim: plays Unreal's side of the protocol (protocol-spec "Order").

Binds like Unreal, waits for the first day_state, then per frame sends frame +
ground truth and waits for the ack, answering spray commands on the way.
"""

from __future__ import annotations

import logging
import threading
import time
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np
import yaml

from fake_sim.frames import DEFAULT_RGB_K, lesion_point_m, load_pair, synthetic_pair
from profiles import Profile, bind_endpoint
from protocol import (
    AckMsg,
    CommandMsg,
    CommandResultMsg,
    DayStateMsg,
    DetectionsMsg,
    LesionStage,
    Message,
    SimLink,
)

log = logging.getLogger(__name__)

POLL_S = 0.05
DEFAULT_SPRAY_RADIUS_MM = 25.0


@dataclass
class FakeSimResult:
    acked: list[int] = field(default_factory=list)
    resends: int = 0
    send_retries: int = 0
    commands: int = 0
    detections: int = 0
    day_states: list[int] = field(default_factory=list)


def spray_radius_m(profile: Profile) -> float:
    if profile.disease_settings.is_file():
        settings = yaml.safe_load(profile.disease_settings.read_text()) or {}
        if "r_spray_mm" in settings:
            return float(settings["r_spray_mm"]) / 1000
    log.warning("r_spray_mm not set; using %.0f mm", DEFAULT_SPRAY_RADIUS_MM)
    return DEFAULT_SPRAY_RADIUS_MM / 1000


def spray_hits(cmd: CommandMsg, day_state: DayStateMsg, radius_m: float) -> tuple[int, ...]:
    """Visible lesions within radius_m of where the nozzle ray meets the synthetic leaf plane."""
    if not cmd.spray or cmd.nozzle_target is None:
        return ()
    nozzle = np.array(cmd.nozzle_target.position)
    plane_z = lesion_point_m((0.5, 0.5), DEFAULT_RGB_K)[2]
    direction = nozzle / np.linalg.norm(nozzle)  # the oracle aims along the camera ray
    hit = direction * (plane_z / direction[2])
    return tuple(
        s.lesion_id
        for s in day_state.lesions
        if s.stage != LesionStage.LATENT and np.linalg.norm(lesion_point_m(s.uv, DEFAULT_RGB_K) - hit) <= radius_m
    )


def run(
    profile: Profile,
    num_frames: int,
    frames_dir: Path | None = None,
    stop: threading.Event | None = None,
) -> FakeSimResult:
    stop = stop or threading.Event()
    result = FakeSimResult()
    radius_m = spray_radius_m(profile)
    pngs = sorted(Path(frames_dir).glob("*.png")) if frames_dir else []
    timeout_s = profile.link.ack_timeout_s

    with SimLink(
        bind_endpoint(profile.link.sim_to_edge_endpoint), bind_endpoint(profile.link.edge_to_sim_endpoint)
    ) as link:
        log.info("fake sim bound on %s and %s, waiting for the first day_state", *link.endpoints)

        def send(msg: Message) -> None:
            while not stop.is_set():
                try:
                    link.send(msg)
                    return
                except TimeoutError:
                    result.send_retries += 1

        day_state: DayStateMsg | None = None
        while day_state is None and not stop.is_set():
            msg = link.recv(POLL_S)
            if isinstance(msg, DayStateMsg):
                day_state = msg
                result.day_states.append(msg.sim_day)

        frame_id = 0
        while frame_id < num_frames and not stop.is_set():
            if pngs:
                frame, gt = load_pair(pngs[frame_id % len(pngs)], frame_id, day_state.sim_day)
            else:
                frame, gt = synthetic_pair(frame_id, day_state.sim_day, day_state)
            send(frame)
            send(gt)
            last_heard = time.monotonic()
            while not stop.is_set():
                msg = link.recv(POLL_S)
                if msg is None:
                    if time.monotonic() - last_heard > timeout_s:
                        log.warning("no answer for frame %d in %.1f s, resending", frame_id, timeout_s)
                        result.resends += 1
                        send(frame)
                        send(gt)
                        last_heard = time.monotonic()
                    continue
                last_heard = time.monotonic()
                if isinstance(msg, CommandMsg):
                    result.commands += 1
                    send(CommandResultMsg(msg.command_id, True, "", spray_hits(msg, day_state, radius_m)))
                elif isinstance(msg, DayStateMsg):
                    day_state = msg
                    result.day_states.append(msg.sim_day)
                elif isinstance(msg, DetectionsMsg):
                    result.detections += 1
                elif isinstance(msg, AckMsg) and msg.frame_id == frame_id:
                    result.acked.append(frame_id)
                    break
            frame_id += 1
    log.info("fake sim: %d frames acked, %d resends, %d commands", len(result.acked), result.resends, result.commands)
    return result
