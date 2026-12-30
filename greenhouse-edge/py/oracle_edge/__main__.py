"""uv run -m oracle_edge --profile dev_mac [--max-frames N] [--replay | --schedule PATH] [--disease-settings PATH] [--no-spray]"""

from __future__ import annotations

import argparse
import logging
import signal
import sys
from dataclasses import replace
from pathlib import Path

from oracle_edge.app import run
from profiles import load_profile


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        prog="oracle_edge",
        description="Sample edge app: answers the sim with ground-truth detections and sprays each lesion once.",
    )
    parser.add_argument("--profile", default="dev_mac", help="config/profiles/<name>.yaml (default: dev_mac)")
    parser.add_argument("--max-frames", type=int, default=None, help="stop after this many acked frames")
    parser.add_argument(
        "--replay", action="store_true", help="replay config lesion_schedule.json instead of simulating the disease"
    )
    parser.add_argument(
        "--schedule", type=Path, default=None, help="replay this lesion schedule file (same form as lesion_schedule.json)"
    )
    parser.add_argument(
        "--disease-settings",
        type=Path,
        default=None,
        help="world model settings file instead of the profile's (same form as disease_settings.yaml)",
    )
    parser.add_argument("--no-spray", action="store_true", help="baseline run: detect but never spray")
    parser.add_argument("-v", "--verbose", action="store_true", help="debug logging")
    args = parser.parse_args(argv)

    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.INFO,
        format="%(asctime)s %(levelname)s %(name)s: %(message)s",
    )
    install_stop_signals()
    profile = load_profile(args.profile)
    if args.schedule is not None:
        profile = replace(profile, lesion_schedule=args.schedule.resolve())
    if args.disease_settings is not None:
        profile = replace(profile, disease_settings=args.disease_settings.resolve())
    run(
        profile,
        max_frames=args.max_frames,
        source="replay" if args.replay or args.schedule is not None else "world",
        spray=not args.no_spray,
    )
    return 0


def install_stop_signals() -> None:
    """Ctrl+C and SIGTERM both stop cleanly (run() closes the sockets and the run database)."""

    def stop(signum: int, frame: object) -> None:
        raise KeyboardInterrupt

    signal.signal(signal.SIGINT, signal.default_int_handler)  # may be ignored when started in the background
    signal.signal(signal.SIGTERM, stop)


if __name__ == "__main__":
    sys.exit(main())
