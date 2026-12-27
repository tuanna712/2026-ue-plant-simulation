"""Oracle edge against the fake sim over real ZeroMQ sockets on localhost."""

import socket
import sqlite3
import threading
import time
from dataclasses import replace

import pytest

from fake_sim.app import FakeSimResult
from fake_sim.app import run as run_fake_sim
from oracle_edge.app import run as run_oracle
from profiles import load_profile
from world_model.leaves import LeafRegistry
from protocol import DayStateMsg, EdgeLink

NUM_FRAMES = 100


def free_port() -> int:
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


@pytest.fixture
def profile(tmp_path):
    p = load_profile("dev_mac")
    link = replace(
        p.link,
        sim_to_edge_endpoint=f"tcp://127.0.0.1:{free_port()}",
        edge_to_sim_endpoint=f"tcp://127.0.0.1:{free_port()}",
        ack_timeout_s=0.5,
    )
    # The synthetic lesions start at a few pixels: detect every one (min_size_px is about Unreal's glimpses).
    return replace(p, link=link, oracle=replace(p.oracle, min_size_px=0), logs_dir=tmp_path)


class OracleThread(threading.Thread):
    def __init__(self, profile, max_frames=None, source="replay", spray=True):
        super().__init__(daemon=True)
        self.profile, self.max_frames = profile, max_frames
        self.source, self.spray = source, spray
        self.stop_event = threading.Event()
        self.db_path = None
        self.error: BaseException | None = None

    def run(self):
        try:
            self.db_path = run_oracle(
                self.profile, max_frames=self.max_frames, stop=self.stop_event, source=self.source, spray=self.spray
            )
        except BaseException as e:  # reported by sim_against / finish
            self.error = e

    def finish(self):
        self.stop_event.set()
        self.join(timeout=10)
        assert not self.is_alive()
        if self.error:
            raise self.error


def sim_against(oracles, profile, num_frames, timeout_s=60.0) -> FakeSimResult:
    """Run the fake sim; stop it early if an oracle thread crashed or time runs out."""
    stop = threading.Event()
    result: list[FakeSimResult] = []
    sim = threading.Thread(target=lambda: result.append(run_fake_sim(profile, num_frames, stop=stop)), daemon=True)
    sim.start()
    deadline = time.monotonic() + timeout_s
    while sim.is_alive() and time.monotonic() < deadline:
        crashed = [o for o in oracles() if o.error is not None]
        if crashed:
            stop.set()
            sim.join(5)
            raise crashed[0].error
        sim.join(0.05)
    if sim.is_alive():
        stop.set()
        sim.join(5)
        pytest.fail(f"fake sim did not finish {num_frames} frames in {timeout_s} s")
    return result[0]


@pytest.fixture(scope="module")
def normal_run(tmp_path_factory):
    """One 100-frame run shared by the read-only checks below."""
    p = load_profile("dev_mac")
    link = replace(
        p.link,
        sim_to_edge_endpoint=f"tcp://127.0.0.1:{free_port()}",
        edge_to_sim_endpoint=f"tcp://127.0.0.1:{free_port()}",
        ack_timeout_s=0.5,
    )
    profile = replace(p, link=link, oracle=replace(p.oracle, min_size_px=0), logs_dir=tmp_path_factory.mktemp("runs"))
    oracle = OracleThread(profile)
    oracle.start()
    result = sim_against(lambda: [oracle], profile, NUM_FRAMES)
    oracle.finish()
    return result, sqlite3.connect(oracle.db_path)


def test_hundred_frames_acked_in_order(normal_run):
    result, _ = normal_run
    assert result.acked == list(range(NUM_FRAMES))
    assert result.resends == 0


def test_run_store_written(normal_run):
    _, db = normal_run
    assert db.execute("select count(*) from frame").fetchone()[0] == NUM_FRAMES
    assert db.execute("select count(*) from gt_lesion").fetchone()[0] > 0
    assert db.execute("select policy from run").fetchone()[0] == "oracle/replay"


def test_each_visible_lesion_sprayed_once(normal_run):
    result, db = normal_run
    targets = [r[0] for r in db.execute("select target_lesion_id from spray")]
    assert targets and len(targets) == len(set(targets))
    assert result.commands == len(targets)
    without_hits = db.execute(
        "select count(*) from spray s where not exists (select 1 from spray_hit h where h.command_id = s.command_id)"
    ).fetchone()[0]
    assert without_hits == 0
    assert db.execute("select count(*) from spray where ok is not 1").fetchone()[0] == 0


def test_detections_all_matched(normal_run):
    _, db = normal_run
    unmatched = db.execute("select count(*) from detection where matched_lesion_id is null").fetchone()[0]
    assert unmatched == 0


def test_days_advance(normal_run):
    result, _ = normal_run
    frames_per_day = load_profile("dev_mac").oracle.frames_per_day
    expected_days = NUM_FRAMES // frames_per_day + 1
    assert result.day_states[:expected_days] == list(range(expected_days))


def test_oracle_restart_recovers(profile):
    oracles = []

    def oracle_sequence():
        first = OracleThread(profile, max_frames=30)
        oracles.append(first)
        first.start()
        first.join(timeout=30)
        second = OracleThread(profile)
        oracles.append(second)
        second.start()

    threading.Thread(target=oracle_sequence, daemon=True).start()
    res = sim_against(lambda: list(oracles), profile, NUM_FRAMES)
    for o in oracles:
        o.finish()
    assert res.acked == list(range(NUM_FRAMES))
    assert res.day_states.count(0) == 2  # the second oracle starts the season again


def test_unacked_frame_is_resent_after_edge_crash(profile):
    """An edge that dies holding frame 0 without acking: the sim resends it after ack_timeout_s."""
    result: list[FakeSimResult] = []
    stop = threading.Event()
    sim = threading.Thread(target=lambda: result.append(run_fake_sim(profile, 5, stop=stop)), daemon=True)
    sim.start()
    with EdgeLink(profile.link.sim_to_edge_endpoint, profile.link.edge_to_sim_endpoint) as dying:
        dying.send(DayStateMsg(0))
        got = []
        while len(got) < 2:  # frame 0 and its ground truth, then crash without an ack
            msg = dying.recv(1.0)
            assert msg is not None
            got.append(msg)
    oracle = OracleThread(profile)
    oracle.start()
    sim.join(timeout=30)
    stop.set()
    oracle.finish()
    (res,) = result
    assert res.acked == [0, 1, 2, 3, 4]
    assert res.resends >= 1


def test_world_model_run_records_daily_state(profile):
    oracle = OracleThread(profile, source="world")
    oracle.start()
    frames_per_day = profile.oracle.frames_per_day
    res = sim_against(lambda: [oracle], profile, 3 * frames_per_day)
    oracle.finish()
    assert res.acked == list(range(3 * frames_per_day))
    assert res.day_states == [0, 1, 2, 3]
    db = sqlite3.connect(oracle.db_path)
    assert db.execute("select policy from run").fetchone()[0] == "oracle"
    assert [r[0] for r in db.execute("select distinct sim_day from leaf_day order by sim_day")] == [0, 1, 2, 3]
    assert db.execute("select count(*) from leaf").fetchone()[0] == len(LeafRegistry.load(profile.leaf_registry))
    assert db.execute("select count(*) from spray").fetchone()[0] > 0
    hit_and_controlled = db.execute(
        "select count(*) from spray_hit h join lesion_day d on d.lesion_id = h.lesion_id and d.stage = 'controlled'"
    ).fetchone()[0]
    assert hit_and_controlled > 0


def test_no_spray_world_run(profile):
    oracle = OracleThread(profile, source="world", spray=False)
    oracle.start()
    res = sim_against(lambda: [oracle], profile, 2 * profile.oracle.frames_per_day)
    oracle.finish()
    assert res.commands == 0
    db = sqlite3.connect(oracle.db_path)
    assert db.execute("select policy from run").fetchone()[0] == "no_spray"
    assert db.execute("select count(*) from lesion_day where stage = 'controlled'").fetchone()[0] == 0
