"""Effectiveness metrics from run databases (sim-first plan, section 6.5).

Compare runs with the same seed and disease settings; the no_spray run with
the same seed and the same policy suffix (e.g. "/headless") is the baseline.
"""

from __future__ import annotations

from collections.abc import Iterable, Sequence
from pathlib import Path
from statistics import mean
from typing import Any

from run_store import DB_NAME, RunStore

BASELINE = "no_spray"


def audpc(days: Sequence[float], values: Sequence[float]) -> float:
    """Area under the disease progress curve, trapezoid rule."""
    if len(days) != len(values):
        raise ValueError("days and values must have the same length")
    return float(
        sum((days[i + 1] - days[i]) * (values[i] + values[i + 1]) / 2 for i in range(len(days) - 1))
    )


def _scalar(store: RunStore, sql: str, params: Sequence[Any] = ()) -> Any:
    return store.query(sql, params)[0][0]


def run_metrics(store: RunStore) -> dict[str, Any]:
    run = store.query("SELECT policy, seed FROM run")[0]
    days = store.day_summary()
    day_ids = [d["sim_day"] for d in days]
    severity = store.query("SELECT sim_day, AVG(severity) FROM plant_day GROUP BY sim_day ORDER BY sim_day")
    last_day = day_ids[-1] if day_ids else None

    lesions_total = _scalar(store, "SELECT COUNT(*) FROM lesion")
    controlled = _scalar(
        store,
        "SELECT COUNT(*) FROM lesion_day WHERE stage = 'controlled' AND sim_day = (SELECT MAX(sim_day) FROM lesion_day)",
    )
    treatment = store.query(
        """
        SELECT MAX(0, MIN(s.sim_day) - (SELECT MIN(d.sim_day) FROM lesion_day d
                                       WHERE d.lesion_id = h.lesion_id AND d.stage = 'active'))
        FROM spray_hit h JOIN spray s ON s.command_id = h.command_id
        GROUP BY h.lesion_id
        """
    )
    delays = [r[0] for r in treatment if r[0] is not None]
    gt_total = _scalar(store, "SELECT COUNT(*) FROM gt_lesion")
    det_total = _scalar(store, "SELECT COUNT(*) FROM detection")
    det_matched = _scalar(store, "SELECT COUNT(*) FROM detection WHERE matched_lesion_id IS NOT NULL")

    return {
        "policy": run["policy"],
        "seed": run["seed"],
        "days": (day_ids[-1] - day_ids[0]) if day_ids else 0,
        "audpc_area_mm2": audpc(day_ids, [d["total_area_mm2"] for d in days]),
        "audpc_severity": audpc([r[0] for r in severity], [r[1] for r in severity]),
        "final_severity_mean": severity[-1][1] if severity else None,
        "leaves_dead": _scalar(store, "SELECT COALESCE(SUM(dead), 0) FROM leaf_day WHERE sim_day = ?", (last_day,))
        if last_day is not None
        else 0,
        "lesions_total": lesions_total,
        "lesions_controlled_pct": 100.0 * controlled / lesions_total if lesions_total else None,
        "time_to_treatment_days_mean": mean(delays) if delays else None,
        "sprays": _scalar(store, "SELECT COUNT(*) FROM spray"),
        "spray_seconds": _scalar(store, "SELECT COALESCE(SUM(duration_s), 0.0) FROM spray"),
        "wasted_sprays": _scalar(
            store,
            "SELECT COUNT(*) FROM spray s WHERE NOT EXISTS (SELECT 1 FROM spray_hit h WHERE h.command_id = s.command_id)",
        ),
        # matching is one-to-one per frame, so matched detections = GT lesions found
        "detection_recall": det_matched / gt_total if gt_total else None,
        "detection_precision": det_matched / det_total if det_total else None,
    }


def _suffix(policy: str) -> str:
    return policy.split("/", 1)[1] if "/" in policy else ""


def _base(policy: str) -> str:
    return policy.split("/", 1)[0]


def compare(runs: list[dict[str, Any]]) -> list[dict[str, Any]]:
    """Add audpc_reduction_vs_no_spray = 1 - AUDPC / AUDPC of the matching no_spray run (None if none)."""
    baselines = {
        (r["seed"], _suffix(r["policy"])): r["audpc_area_mm2"] for r in runs if _base(r["policy"]) == BASELINE
    }
    out = []
    for r in runs:
        base = baselines.get((r["seed"], _suffix(r["policy"])))
        reduction = None if not base else 1.0 - r["audpc_area_mm2"] / base
        out.append({**r, "audpc_reduction_vs_no_spray": reduction})
    return out


def summarize(rows: list[dict[str, Any]]) -> list[dict[str, Any]]:
    """Mean of the main metrics per policy, over its seeds."""
    by_policy: dict[str, list[dict[str, Any]]] = {}
    for r in rows:
        by_policy.setdefault(r["policy"], []).append(r)
    summary = []
    for policy, group in sorted(by_policy.items()):
        entry: dict[str, Any] = {"policy": policy, "runs": len(group)}
        for key in ("audpc_area_mm2", "audpc_reduction_vs_no_spray", "final_severity_mean", "lesions_controlled_pct", "sprays"):
            values = [r[key] for r in group if r.get(key) is not None]
            entry[f"{key}_mean"] = mean(values) if values else None
        summary.append(entry)
    return summary


def find_runs(paths: Iterable[Path]) -> list[Path]:
    """Run databases from run.sqlite files, run folders, or folders of run folders (in that order)."""
    found: list[Path] = []
    for path in map(Path, paths):
        if path.is_file():
            found.append(path)
        elif (path / DB_NAME).is_file():
            found.append(path / DB_NAME)
        elif path.is_dir() and (inner := sorted(path.glob(f"*/{DB_NAME}"))):
            found.extend(inner)
        else:
            raise FileNotFoundError(f"no {DB_NAME} at or under {path}")
    return found
