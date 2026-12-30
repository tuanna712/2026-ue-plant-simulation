"""uv run -m world_model --profile dev_mac --policy oracle [--seed N] [--days N] [--detection-rate R]

Without --seed, runs every seed in the profile's season.seeds; --days defaults to season.days.
"""

from __future__ import annotations

import argparse
import sys

from profiles import load_profile
from world_model.season import POLICIES, run_season


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="world_model", description="Run headless disease seasons (no Unreal).")
    parser.add_argument("--profile", default="dev_mac", help="config/profiles/<name>.yaml (default: dev_mac)")
    parser.add_argument("--policy", choices=POLICIES, required=True)
    parser.add_argument("--seed", type=int, default=None, help="one seed (default: all of season.seeds)")
    parser.add_argument("--days", type=int, default=None, help="season length (default: season.days)")
    parser.add_argument("--detection-rate", type=float, default=1.0, help="oracle policy: chance a lesion is found")
    args = parser.parse_args(argv)

    profile = load_profile(args.profile)
    seeds = [args.seed] if args.seed is not None else list(profile.season.seeds)
    days = args.days if args.days is not None else profile.season.days
    for seed in seeds:
        path = run_season(profile, args.policy, seed, days, args.detection_rate)
        print(f"{args.policy} seed {seed}: {days} days -> {path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
