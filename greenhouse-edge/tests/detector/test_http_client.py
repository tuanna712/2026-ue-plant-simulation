import json
import math
import threading
from contextlib import contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import numpy as np
import pytest

from detector import DetectorUnavailable, HttpDetector, clean_detections
from fake_detector import ServerOptions, make_server
from protocol import FrameMsg, Intrinsics, Pose

W, H = 160, 120
K = Intrinsics(width=W, height=H, fx=100.0, fy=100.0, cx=80.0, cy=60.0)


def leaf_with_lesion() -> np.ndarray:
    rgb = np.zeros((H, W, 3), dtype=np.uint8)
    rgb[:] = (60, 120, 50)  # leaf green
    rgb[40:60, 70:100] = (80, 60, 25)  # a brown lesion, 30 x 20 px
    return rgb


def frame(frame_id: int = 7, rgb: np.ndarray | None = None) -> FrameMsg:
    rgb = leaf_with_lesion() if rgb is None else rgb
    return FrameMsg(frame_id, 0, 0.0, rgb, np.full((H, W), 500, np.uint16), K, K, Pose.identity(), Pose.identity())


@contextmanager
def serving(server: ThreadingHTTPServer):
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    try:
        host, port = server.server_address[:2]
        yield f"http://{host}:{port}"
    finally:
        server.shutdown()
        server.server_close()


def stub(info=None, predict=None, status: int = 200) -> ThreadingHTTPServer:
    """A server answering GET /v1/info with info and POST /v1/predict with predict (raw bytes or a JSON-able value)."""

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def _send(self, value):
            data = value if isinstance(value, bytes) else json.dumps(value).encode()
            self.send_response(status)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def do_GET(self):
            self._send(info)

        def do_POST(self):
            self.rfile.read(int(self.headers["Content-Length"]))
            self._send(predict)

    return ThreadingHTTPServer(("127.0.0.1", 0), Handler)


def test_info_and_detect_against_fake_server():
    with serving(make_server(port=0)) as url:
        det = HttpDetector(url, timeout_s=2.0)
        info = det.info()
        assert (info.name, info.api_version, info.classes) == ("fake-detector-colour", "1", ("lesion",))
        result = det.detect(frame())
    assert result.error is None and result.latency_ms > 0
    (d,) = result.detections
    assert (d.box.x_min, d.box.y_min, d.box.x_max, d.box.y_max) == (70, 40, 100, 60)
    assert 0 < d.score <= 1 and d.label == "lesion"


def test_unreachable_server_is_unavailable_and_detect_returns_an_error():
    server = stub()
    url = f"http://127.0.0.1:{server.server_address[1]}"
    server.server_close()  # nothing listens there now
    det = HttpDetector(url, timeout_s=0.5)
    with pytest.raises(DetectorUnavailable, match="/v1/info"):
        det.info()
    result = det.detect(frame())
    assert result.error and result.detections == ()


def test_wrong_api_version_is_unavailable():
    with serving(stub(info={"name": "m", "version": "1", "api_version": "2"})) as url:
        with pytest.raises(DetectorUnavailable, match="API version 2"):
            HttpDetector(url).info()


def test_server_failure_is_an_error_not_an_exception():
    with serving(make_server(port=0, options=ServerOptions(fail_rate=1.0))) as url:
        result = HttpDetector(url).detect(frame())
    assert result.error.startswith("HTTP 503") and "simulated failure" in result.error
    assert result.detections == ()


def test_slow_server_times_out():
    with serving(make_server(port=0, options=ServerOptions(latency_ms=800))) as url:
        result = HttpDetector(url, timeout_s=0.2).detect(frame())
    assert result.error and "timed out" in result.error.lower()
    assert result.latency_ms == pytest.approx(200, abs=150)


@pytest.mark.parametrize(
    "body, message",
    [
        (b"not json", "invalid answer"),
        ({"frame_id": 7}, "invalid answer"),
        ({"frame_id": 8, "detections": []}, "not 7"),
        ({"frame_id": 7, "detections": {"box": [1, 2, 3, 4]}}, "invalid answer"),
    ],
)
def test_malformed_answers_are_errors(body, message):
    if body == b"not json":
        message = "JSONDecodeError"
    with serving(stub(predict=body)) as url:
        result = HttpDetector(url).detect(frame())
    assert result.error and message in result.error


def test_bad_boxes_are_clipped_or_dropped():
    boxes = [
        {"box": [-10, -5, 30, 20], "score": 0.9, "label": "lesion"},  # clipped to [0, 0, 30, 20]
        {"box": [50, 50, 40, 60], "score": 0.9},  # x_min > x_max: dropped
        {"box": [200, 10, 300, 20], "score": 0.9},  # outside the image: empty after clipping, dropped
        {"box": [1, 2, 3, float("nan")], "score": 0.9},  # NaN: dropped
        {"box": [1, 2, 3, 4], "score": 1.5},  # score outside 0..1: dropped
        {"box": [1, 2, 3], "score": 0.5},  # three values: dropped
        {"score": 0.5},  # no box: dropped
        {"box": [10, 10, 20, 20], "score": 0.1},  # below the threshold: not kept, not counted
        {"box": [10, 10, 20, 20], "score": 0.6, "label": "leaf_mould"},  # other labels pass through
    ]
    with serving(stub(predict={"frame_id": 7, "detections": boxes})) as url:
        result = HttpDetector(url, score_threshold=0.25).detect(frame())
    assert result.error is None
    assert [(d.box.to_wire(), d.label) for d in result.detections] == [
        ([0.0, 0.0, 30.0, 20.0], "lesion"),
        ([10.0, 10.0, 20.0, 20.0], "leaf_mould"),
    ]
    assert result.dropped == 6


def test_clean_detections_rejects_a_non_list():
    with pytest.raises(ValueError):
        clean_detections({"box": [0, 0, 1, 1]}, 10, 10)
    assert clean_detections([], 10, 10).detections == []
    assert math.isclose(clean_detections([{"box": [0, 0, 5, 5], "score": 0}], 10, 10).detections[0].score, 0.0)
