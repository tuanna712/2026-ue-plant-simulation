"""uv run -m evaluator RUN [RUN ...]

RUN is a run.sqlite file, a run folder, or a folder of run folders. Prints one
row per run and a mean per policy, and writes report.csv in the runs' common folder.
"""

from __future__ import annotations

import argparse
import csv
import os
import sys
from pathlib import Path

from evaluator.metrics import compare, find_runs, run_metrics, summarize
from run_store import RunStore

COLUMNS = (
    "policy",
    "seed",
    "days",
    "audpc_area_mm2",
    "audpc_reduction_vs_no_spray",
    "final_severity_mean",
    "leaves_dead",
    "lesions_total",
    "lesions_controlled_pct",
    "time_to_treatment_days_mean",
    "sprays",
    "spray_seconds",
    "wasted_sprays",
    "detection_recall",
    "detection_precision",
)
TABLE_COLUMNS = ("policy", "seed", "audpc_area_mm2", "audpc_reduction_vs_no_spray", "final_severity_mean", "lesions_controlled_pct", "sprays")


def fmt(value: object) -> str:
    if value is None:
        return "-"
    if isinstance(value, float):
        return f"{value:.3f}" if abs(value) < 100 else f"{value:.0f}"
    return str(value)


def print_table(rows: list[dict], columns: tuple[str, ...]) -> None:
    cells = [[fmt(r.get(c)) for c in columns] for r in rows]
    widths = [max(len(c), *(len(row[i]) for row in cells)) for i, c in enumerate(columns)]
    print("  ".join(c.ljust(w) for c, w in zip(columns, widths)))
    for row in cells:
        print("  ".join(v.ljust(w) for v, w in zip(row, widths)))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="evaluator", description="Effectiveness metrics for one or more runs.")
    parser.add_argument("runs", nargs="+", type=Path, help="run.sqlite, run folder, or folder of run folders")
    args = parser.parse_args(argv)

    paths = find_runs(args.runs)
    metrics = []
    for path in paths:
        with RunStore.open(path) as store:
            metrics.append({**run_metrics(store), "run": str(path.parent)})
    rows = compare(metrics)

    print_table(rows, TABLE_COLUMNS)
    print()
    summary = summarize(rows)
    print_table(summary, tuple(summary[0].keys()))

    # runs live in <logs_dir>/<timestamp>/run.sqlite: the report goes in the common <logs_dir>
    report = Path(os.path.commonpath([p.parent.parent for p in paths])) / "report.csv"
    with open(report, "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=[*COLUMNS, "run"])
        writer.writeheader()
        writer.writerows({k: r.get(k) for k in (*COLUMNS, "run")} for r in rows)
    print(f"\nreport: {report}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
