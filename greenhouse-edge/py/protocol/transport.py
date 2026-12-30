"""ZeroMQ links between sim and edge.

Unreal (or fake_sim) owns a SimLink: it binds PUSH on the sim->edge endpoint
and PULL on the edge->sim endpoint. The edge app owns an EdgeLink and
connects. Each link only sends the message types of its own direction.
"""

from __future__ import annotations

from types import TracebackType

import zmq

from protocol.codec import decode, encode
from protocol.messages import EDGE_TO_SIM, SIM_TO_EDGE, Message

SEND_HWM = 100
SEND_TIMEOUT_MS = 1000


class _Link:
    _send_types: tuple[type, ...] = ()

    def __init__(self) -> None:
        self._ctx = zmq.Context.instance()
        self._push = self._ctx.socket(zmq.PUSH)
        self._pull = self._ctx.socket(zmq.PULL)
        for sock in (self._push, self._pull):
            sock.setsockopt(zmq.LINGER, 0)
        self._push.setsockopt(zmq.SNDHWM, SEND_HWM)
        self._push.setsockopt(zmq.SNDTIMEO, SEND_TIMEOUT_MS)
        self._poller = zmq.Poller()
        self._poller.register(self._pull, zmq.POLLIN)
        self._closed = False

    def send(self, msg: Message) -> None:
        """Send one message. Raises TimeoutError if no peer takes it within 1 s."""
        if not isinstance(msg, self._send_types):
            raise ValueError(f"{type(msg).__name__} cannot be sent in this direction")
        try:
            self._push.send_multipart(encode(msg), copy=False)
        except zmq.Again as e:
            raise TimeoutError(f"no peer took {type(msg).__name__} within {SEND_TIMEOUT_MS} ms") from e

    def recv(self, timeout_s: float) -> Message | None:
        """Receive one message, or None after timeout_s. Raises ProtocolError on bad bytes."""
        events = dict(self._poller.poll(int(timeout_s * 1000)))
        if self._pull not in events:
            return None
        return decode(self._pull.recv_multipart())

    def close(self) -> None:
        if not self._closed:
            self._push.close()
            self._pull.close()
            self._closed = True

    def __enter__(self):
        return self

    def __exit__(
        self,
        exc_type: type[BaseException] | None,
        exc: BaseException | None,
        tb: TracebackType | None,
    ) -> None:
        self.close()


class SimLink(_Link):
    """Sim side: binds both sockets. Bind strings like tcp://*:5555 or tcp://127.0.0.1:*."""

    _send_types = SIM_TO_EDGE

    def __init__(self, sim_to_edge: str, edge_to_sim: str) -> None:
        super().__init__()
        self._push.bind(sim_to_edge)
        self._pull.bind(edge_to_sim)

    @property
    def endpoints(self) -> tuple[str, str]:
        """(sim_to_edge, edge_to_sim) as connect strings, with real ports."""

        def connectable(sock: zmq.Socket) -> str:
            endpoint = sock.getsockopt_string(zmq.LAST_ENDPOINT)
            return endpoint.replace("tcp://0.0.0.0:", "tcp://127.0.0.1:")

        return connectable(self._push), connectable(self._pull)


class EdgeLink(_Link):
    """Edge side: connects both sockets."""

    _send_types = EDGE_TO_SIM

    def __init__(self, sim_to_edge: str, edge_to_sim: str) -> None:
        super().__init__()
        self._pull.connect(sim_to_edge)
        self._push.connect(edge_to_sim)
