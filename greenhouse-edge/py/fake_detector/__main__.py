"""uv run -m fake_detector [--host 127.0.0.1] [--port 8710] [--latency-ms 0] [--fail-rate 0] [--seed 0]"""

from __future__ import annotations

import argparse
import logging
import sys

from fake_detector.server import ServerOptions, make_server

log = logging.getLogger("fake_detector")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        prog="fake_detector",
        description="Stand-in lesion model server (docs/detector-api.md): finds brown blobs by colour.",
    )
    parser.add_argument("--host", default="127.0.0.1", help="address to listen on (0.0.0.0 for other machines)")
    parser.add_argument("--port", type=int, default=8710)
    parser.add_argument("--latency-ms", type=float, default=0.0, help="extra delay per predict")
    parser.add_argument("--fail-rate", type=float, default=0.0, help="share of predicts answered with HTTP 503")
    parser.add_argument("--seed", type=int, default=0, help="seed of --fail-rate")
    parser.add_argument("-v", "--verbose", action="store_true", help="log every request")
    args = parser.parse_args(argv)
    if not 0.0 <= args.fail_rate <= 1.0:
        parser.error("--fail-rate must be in [0, 1]")

    logging.basicConfig(level=logging.DEBUG if args.verbose else logging.INFO, format="%(asctime)s %(levelname)s %(name)s: %(message)s")
    server = make_server(args.host, args.port, ServerOptions(latency_ms=args.latency_ms, fail_rate=args.fail_rate, seed=args.seed))
    host, port = server.server_address[:2]
    log.info("fake detector on http://%s:%d (GET /v1/info, POST /v1/predict); Ctrl+C stops", host, port)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
