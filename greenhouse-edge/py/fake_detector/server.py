"""A model server that speaks docs/detector-api.md, finding lesions by colour (fake_detector.blobs).

For testing the edge app's http backend, and for the model owner as a reference of the API. --latency-ms and
--fail-rate make it slow or flaky on purpose.
"""

from __future__ import annotations

import io
import json
import logging
import random
import threading
import time
from dataclasses import dataclass
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from typing import Any

import numpy as np
from PIL import Image, UnidentifiedImageError

from detector.base import API_VERSION, LESION_LABEL, detection_to_json
from fake_detector.blobs import BlobSettings, find_lesions

log = logging.getLogger(__name__)

MAX_BODY_BYTES = 32 * 1024 * 1024


@dataclass(frozen=True)
class ServerOptions:
    name: str = "fake-detector-colour"
    version: str = "1"
    latency_ms: float = 0.0  # added to every predict
    fail_rate: float = 0.0  # share of predicts answered with 503
    seed: int = 0
    blobs: BlobSettings = BlobSettings()


def make_server(host: str = "127.0.0.1", port: int = 8710, options: ServerOptions = ServerOptions()) -> ThreadingHTTPServer:
    """A server bound to host:port (port 0 = any free port: read server.server_address). Call serve_forever()."""
    rng = random.Random(options.seed)
    lock = threading.Lock()

    class Handler(BaseHTTPRequestHandler):
        server_version = "fake_detector/1"

        def log_message(self, fmt: str, *args: Any) -> None:  # through logging, not stderr
            log.debug("%s %s", self.address_string(), fmt % args)

        def do_GET(self) -> None:
            if self.path.rstrip("/") != "/v1/info":
                self._json(404, {"error": f"no such path {self.path}"})
                return
            self._json(200, {"name": options.name, "version": options.version, "api_version": API_VERSION, "classes": [LESION_LABEL]})

        def do_POST(self) -> None:
            if self.path.rstrip("/") != "/v1/predict":
                self._json(404, {"error": f"no such path {self.path}"})
                return
            start = time.perf_counter()
            try:
                length = int(self.headers.get("Content-Length", "0"))
                frame_id = int(self.headers["X-Frame-Id"])
                width, height = int(self.headers["X-Image-Width"]), int(self.headers["X-Image-Height"])
            except (KeyError, TypeError, ValueError):
                self._json(400, {"error": "Content-Length, X-Frame-Id, X-Image-Width and X-Image-Height are required integers"})
                return
            if not 0 < length <= MAX_BODY_BYTES:
                self._json(400, {"error": f"body must be 1..{MAX_BODY_BYTES} bytes"})
                return
            body = self.rfile.read(length)
            try:
                image = Image.open(io.BytesIO(body))
                if image.format != "PNG":
                    raise ValueError(f"expected PNG, got {image.format}")
                rgb = np.asarray(image.convert("RGB"))
            except (UnidentifiedImageError, ValueError, OSError) as exc:
                self._json(400, {"error": f"body is not a readable PNG: {exc}"})
                return
            if rgb.shape[:2] != (height, width):
                self._json(400, {"error": f"image is {rgb.shape[1]}x{rgb.shape[0]}, headers say {width}x{height}"})
                return
            with lock:
                fail = rng.random() < options.fail_rate
            if options.latency_ms > 0:
                time.sleep(options.latency_ms / 1000.0)
            if fail:
                self._json(503, {"error": "simulated failure (--fail-rate)"})
                return
            detections = [detection_to_json(d) for d in find_lesions(rgb, options.blobs)]
            self._json(200, {"frame_id": frame_id, "detections": detections, "latency_ms": (time.perf_counter() - start) * 1000.0})

        def _json(self, status: int, payload: dict[str, Any]) -> None:
            data = json.dumps(payload).encode()
            self.send_response(status)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

    return ThreadingHTTPServer((host, port), Handler)
