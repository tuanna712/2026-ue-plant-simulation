import time

import numpy as np
import pytest

from protocol import AckMsg, EdgeLink, FrameMsg, Intrinsics, Pose, SimLink

K = Intrinsics(width=8, height=6, fx=5.0, fy=5.0, cx=4.0, cy=3.0)


def make_frame(frame_id: int) -> FrameMsg:
    return FrameMsg(
        frame_id=frame_id,
        sim_day=0,
        sim_time_s=0.0,
        rgb=np.full((6, 8, 3), frame_id, dtype=np.uint8),
        depth=np.full((6, 8), 500, dtype=np.uint16),
        rgb_intrinsics=K,
        depth_intrinsics=K,
        rgb_pose=Pose.identity(),
        depth_pose=Pose.identity(),
    )


@pytest.fixture
def sim():
    with SimLink("tcp://127.0.0.1:*", "tcp://127.0.0.1:*") as link:
        yield link


@pytest.fixture
def edge(sim):
    with EdgeLink(*sim.endpoints) as link:
        yield link


def recv_until(link, timeout_s: float = 2.0):
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        msg = link.recv(0.05)
        if msg is not None:
            return msg
    return None


def test_sim_endpoints_are_concrete(sim):
    for endpoint in sim.endpoints:
        assert endpoint.startswith("tcp://127.0.0.1:")
        assert not endpoint.endswith(":*")


def test_sim_to_edge_round_trip(sim, edge):
    sim.send(make_frame(3))
    msg = recv_until(edge)
    assert isinstance(msg, FrameMsg)
    assert msg.frame_id == 3
    assert np.array_equal(msg.rgb, make_frame(3).rgb)


def test_edge_to_sim_round_trip(sim, edge):
    edge.send(AckMsg(9))
    assert recv_until(sim) == AckMsg(9)


def test_recv_timeout_returns_none(sim, edge):
    assert edge.recv(0.05) is None


def test_wrong_direction_rejected(sim, edge):
    with pytest.raises(ValueError, match="direction"):
        sim.send(AckMsg(1))
    with pytest.raises(ValueError, match="direction"):
        edge.send(make_frame(1))


def test_edge_reconnects_after_restart(sim):
    first = EdgeLink(*sim.endpoints)
    first.send(AckMsg(1))
    assert recv_until(sim) == AckMsg(1)
    first.close()

    with EdgeLink(*sim.endpoints) as second:
        second.send(AckMsg(2))
        assert recv_until(sim) == AckMsg(2)
        sim.send(make_frame(5))
        assert recv_until(second).frame_id == 5
