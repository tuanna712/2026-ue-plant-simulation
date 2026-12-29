import io
import json
import threading
import urllib.error
import urllib.request

import numpy as np
import pytest
from PIL import Image

from fake_detector import BlobSettings, find_lesions, lesion_mask, make_server
from fake_detector.__main__ import main


def png(rgb: np.ndarray, fmt: str = "PNG") -> bytes:
    buffer = io.BytesIO()
    Image.fromarray(rgb).save(buffer, format=fmt)
    return buffer.getvalue()


def leaf(h: int = 120, w: int = 160) -> np.ndarray:
    rgb = np.zeros((h, w, 3), dtype=np.uint8)
    rgb[:] = (60, 120, 50)
    return rgb


@pytest.fixture
def url():
    server = make_server(port=0)
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    yield f"http://127.0.0.1:{server.server_address[1]}"
    server.shutdown()
    server.server_close()


def post(url: str, body: bytes, headers: dict) -> tuple[int, dict]:
    request = urllib.request.Request(url + "/v1/predict", data=body, method="POST", headers=headers)
    try:
        with urllib.request.urlopen(request, timeout=5) as response:
            return response.status, json.loads(response.read())
    except urllib.error.HTTPError as exc:
        return exc.code, json.loads(exc.read())


def headers(frame_id=3, w=160, h=120) -> dict:
    return {"Content-Type": "image/png", "X-Frame-Id": str(frame_id), "X-Image-Width": str(w), "X-Image-Height": str(h)}


def test_info_follows_the_contract(url):
    with urllib.request.urlopen(url + "/v1/info", timeout=5) as response:
        assert response.headers["Content-Type"] == "application/json"
        body = json.loads(response.read())
    assert set(body) == {"name", "version", "api_version", "classes"}
    assert body["api_version"] == "1" and body["classes"] == ["lesion"]


def test_predict_follows_the_contract(url):
    rgb = leaf()
    rgb[40:60, 70:100] = (80, 60, 25)
    status, body = post(url, png(rgb), headers())
    assert status == 200
    assert body["frame_id"] == 3 and body["latency_ms"] >= 0
    (d,) = body["detections"]
    assert d["box"] == [70.0, 40.0, 100.0, 60.0] and d["label"] == "lesion" and 0 < d["score"] <= 1


@pytest.mark.parametrize(
    "body, hdrs, status, message",
    [
        (b"not an image", headers(), 400, "not a readable PNG"),
        (png(leaf(), "JPEG"), headers(), 400, "expected PNG"),
        (png(leaf()), headers(w=100), 400, "headers say 100x120"),
        (png(leaf()), {"Content-Type": "image/png"}, 400, "required"),
    ],
)
def test_bad_requests_get_400(url, body, hdrs, status, message):
    code, answer = post(url, body, hdrs)
    assert code == status and message in answer["error"]


def test_unknown_path_is_404(url):
    with pytest.raises(urllib.error.HTTPError) as err:
        urllib.request.urlopen(url + "/v2/info", timeout=5)
    assert err.value.code == 404


def test_blobs_find_brown_not_green_fruit_or_shadow():
    rgb = leaf()
    rgb[10:30, 10:40] = (80, 60, 25)  # lesion
    rgb[50:70, 10:40] = (230, 160, 40)  # lit orange fruit: too bright
    rgb[80:100, 10:40] = (40, 40, 38)  # grey shadow: not saturated
    rgb[10:30, 100:140] = (90, 100, 35)  # olive leaf: hue above 55
    rgb[80:83, 100:103] = (80, 60, 25)  # 9 px speck: below min_area_px
    mask = lesion_mask(rgb)
    assert mask[10:30, 10:40].all() and mask.sum() == 600 + 9
    boxes = [d.box.to_wire() for d in find_lesions(rgb)]
    assert boxes == [[10.0, 10.0, 40.0, 30.0]]
    assert find_lesions(rgb, BlobSettings(min_area_px=5)).__len__() == 2


def test_cli_rejects_a_bad_fail_rate():
    with pytest.raises(SystemExit):
        main(["--fail-rate", "2"])
