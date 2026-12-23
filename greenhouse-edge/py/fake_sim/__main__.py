"""uv run -m fake_sim --profile dev_mac --frames-count 100 [--frames DIR]"""

from __future__ import annotations

import argparse
import logging
import signal
import sys
import threading
from pathlib import Path

from fake_sim.app import run
from profiles import load_profile


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="fake_sim", description="Play Unreal's side of the protocol with synthetic frames.")
    parser.add_argument("--profile", default="dev_mac", help="config/profiles/<name>.yaml (default: dev_mac)")
    parser.add_argument("--frames-count", type=int, default=100, help="number of frames to send (default: 100)")
    parser.add_argument("--frames", type=Path, default=None, help="folder of <name>.png + <name>.json instead of synthetic frames")
    args = parser.parse_args(argv)
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(name)s: %(message)s")

    stop = threading.Event()
    for sig in (signal.SIGINT, signal.SIGTERM):
        signal.signal(sig, lambda *_: stop.set())
    result = run(load_profile(args.profile), args.frames_count, args.frames, stop)
    print(f"acked {len(result.acked)}/{args.frames_count} frames, {result.resends} resends, "
          f"{result.commands} spray commands, days {result.day_states}")
    return 0 if len(result.acked) == args.frames_count else 1


if __name__ == "__main__":
    sys.exit(main())
