"""Backend "http": a model server that implements docs/detector-api.md (the team's YOLO, or fake_detector)."""

from __future__ import annotations

import io
import json
import time
import urllib.error
import urllib.request
from dataclasses import dataclass, field
from typing import Any

from PIL import Image

from detector.base import API_VERSION, DetectorInfo, DetectorUnavailable, DetectResult, clean_detections
from protocol import FrameMsg, GroundTruthMsg

PNG_COMPRESS_LEVEL = 1  # fast: the image stays on this machine or the local network


def encode_png(rgb) -> bytes:
    buffer = io.BytesIO()
    Image.fromarray(rgb).save(buffer, format="PNG", compress_level=PNG_COMPRESS_LEVEL)
    return buffer.getvalue()


@dataclass
class HttpDetector:
    url: str
    timeout_s: float = 2.0
    score_threshold: float = 0.0
    _info: DetectorInfo | None = field(default=None, init=False, repr=False)

    def _endpoint(self, path: str) -> str:
        return self.url.rstrip("/") + path

    def info(self) -> DetectorInfo:
        if self._info is None:
            try:
                with urllib.request.urlopen(self._endpoint("/v1/info"), timeout=self.timeout_s) as response:
                    body = json.loads(response.read())
                info = DetectorInfo(
                    name=str(body["name"]),
                    version=str(body["version"]),
                    api_version=str(body["api_version"]),
                    classes=tuple(str(c) for c in body.get("classes", ())),
                )
            except (OSError, ValueError, KeyError, TypeError) as exc:
                raise DetectorUnavailable(f"detector at {self.url} did not answer GET /v1/info: {exc}") from exc
            if info.api_version != API_VERSION:
                raise DetectorUnavailable(
                    f"detector at {self.url} speaks API version {info.api_version}, this edge app speaks {API_VERSION}"
                )
            self._info = info
        return self._info

    def detect(self, frame: FrameMsg, gt: GroundTruthMsg | None = None) -> DetectResult:
        height, width = frame.rgb.shape[:2]
        request = urllib.request.Request(
            self._endpoint("/v1/predict"),
            data=encode_png(frame.rgb),
            method="POST",
            headers={
                "Content-Type": "image/png",
                "X-Frame-Id": str(frame.frame_id),
                "X-Image-Width": str(width),
                "X-Image-Height": str(height),
            },
        )
        start = time.perf_counter()
        try:
            with urllib.request.urlopen(request, timeout=self.timeout_s) as response:
                body: Any = json.loads(response.read())
        except urllib.error.HTTPError as exc:
            return DetectResult(error=f"HTTP {exc.code}: {_error_text(exc)}", latency_ms=_ms(start))
        except (OSError, ValueError) as exc:  # URLError, timeouts and refused connections are OSErrors
            return DetectResult(error=f"{type(exc).__name__}: {exc}", latency_ms=_ms(start))
        latency = _ms(start)
        try:
            if int(body["frame_id"]) != frame.frame_id:
                return DetectResult(error=f"answer is for frame {body['frame_id']}, not {frame.frame_id}", latency_ms=latency)
            cleaned = clean_detections(body["detections"], width, height, self.score_threshold)
        except (KeyError, TypeError, ValueError) as exc:
            return DetectResult(error=f"invalid answer: {exc}", latency_ms=latency)
        return DetectResult(tuple(cleaned.detections), latency_ms=latency, dropped=cleaned.dropped)


def _ms(start: float) -> float:
    return (time.perf_counter() - start) * 1000.0


def _error_text(exc: urllib.error.HTTPError) -> str:
    try:
        return str(json.loads(exc.read()).get("error", exc.reason))
    except (OSError, ValueError, AttributeError):
        return str(exc.reason)
