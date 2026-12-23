"""One SQLite database per run: settings, leaves, daily disease state, frames, detections, sprays.

Every write commits, so a crash loses at most the write in progress.
Schema: schema.sql next to this file.
"""

from __future__ import annotations

import json
import sqlite3
import subprocess
from collections.abc import Iterable, Sequence
from dataclasses import dataclass
from datetime import datetime
from importlib import resources
from pathlib import Path
from typing import Any

from protocol import Box, CommandMsg, CommandResultMsg, DetectionsMsg, FrameMsg, GroundTruthMsg

SCHEMA_VERSION = 2
DB_NAME = "run.sqlite"
MATCH_IOU = 0.5


@dataclass(frozen=True)
class RunInfo:
    profile: str
    policy: str
    seed: int
    disease_settings: dict[str, Any]
    git_commit: str | None


@dataclass(frozen=True)
class LeafRow:
    leaf_id: int
    plant_id: int
    area_mm2: float
    mm_per_uv: float


@dataclass(frozen=True)
class LesionRow:
    lesion_id: int
    leaf_id: int
    u: float
    v: float
    infected_day: int
    parent_lesion_id: int | None


@dataclass(frozen=True)
class LesionDayRow:
    lesion_id: int
    stage: str
    radius_mm: float
    area_mm2: float
    protected: bool


@dataclass(frozen=True)
class LeafDayRow:
    leaf_id: int
    diseased_area_mm2: float
    active_area_mm2: float
    severity: float
    dead: bool


def git_commit() -> str | None:
    """Short commit hash of the code that made a run, or None outside a git checkout."""
    try:
        out = subprocess.run(
            ["git", "rev-parse", "--short", "HEAD"],
            cwd=Path(__file__).parent,
            capture_output=True,
            text=True,
            timeout=5,
        )
    except (OSError, subprocess.SubprocessError):
        return None
    return out.stdout.strip() or None


def iou(a: Box, b: Box) -> float:
    w = min(a.x_max, b.x_max) - max(a.x_min, b.x_min)
    h = min(a.y_max, b.y_max) - max(a.y_min, b.y_min)
    if w <= 0 or h <= 0:
        return 0.0
    inter = w * h
    union = (a.x_max - a.x_min) * (a.y_max - a.y_min) + (b.x_max - b.x_min) * (b.y_max - b.y_min) - inter
    return inter / union if union > 0 else 0.0


def _new_run_dir(logs_dir: Path) -> Path:
    base = datetime.now().strftime("%Y%m%d-%H%M%S")
    for i in range(1000):
        candidate = logs_dir / (base if i == 0 else f"{base}-{i}")
        try:
            candidate.mkdir(parents=True)
            return candidate
        except FileExistsError:
            continue
    raise RuntimeError(f"could not create a run folder in {logs_dir}")


class RunStore:
    def __init__(self, conn: sqlite3.Connection, path: Path) -> None:
        self._conn = conn
        self.path = path

    # ------------------------------------------------------------------ open / close

    @classmethod
    def create(cls, logs_dir: Path, run: RunInfo) -> RunStore:
        path = _new_run_dir(Path(logs_dir)) / DB_NAME
        conn = sqlite3.connect(path)
        conn.execute("PRAGMA journal_mode = WAL")
        conn.execute("PRAGMA foreign_keys = ON")
        conn.executescript(resources.files("run_store").joinpath("schema.sql").read_text())
        with conn:
            conn.execute("INSERT INTO meta VALUES ('schema_version', ?)", (str(SCHEMA_VERSION),))
            conn.execute(
                "INSERT INTO run VALUES (1, ?, ?, ?, ?, ?, ?)",
                (
                    datetime.now().astimezone().isoformat(timespec="seconds"),
                    run.profile,
                    run.policy,
                    run.seed,
                    json.dumps(run.disease_settings, sort_keys=True),
                    run.git_commit,
                ),
            )
        return cls(conn, path)

    @classmethod
    def open(cls, path: Path) -> RunStore:
        """Open an existing run read-only (for the evaluator)."""
        path = Path(path)
        if not path.is_file():
            raise FileNotFoundError(path)
        conn = sqlite3.connect(f"{path.resolve().as_uri()}?mode=ro", uri=True)
        conn.row_factory = sqlite3.Row
        version = conn.execute("SELECT value FROM meta WHERE key = 'schema_version'").fetchone()[0]
        if int(version) != SCHEMA_VERSION:
            raise ValueError(f"{path}: run store schema {version}, expected {SCHEMA_VERSION}")
        return cls(conn, path)

    def close(self) -> None:
        self._conn.close()

    def __enter__(self) -> RunStore:
        return self

    def __exit__(self, *exc: object) -> None:
        self.close()

    # ------------------------------------------------------------------ static and daily state

    def add_leaves(self, rows: Iterable[LeafRow]) -> None:
        rows = list(rows)
        with self._conn:
            self._conn.executemany(
                "INSERT OR IGNORE INTO plant VALUES (?)", sorted({(r.plant_id,) for r in rows})
            )
            self._conn.executemany(
                "INSERT INTO leaf VALUES (?, ?, ?, ?)",
                [(r.leaf_id, r.plant_id, r.area_mm2, r.mm_per_uv) for r in rows],
            )

    def add_lesions(self, rows: Iterable[LesionRow]) -> None:
        with self._conn:
            self._conn.executemany(
                "INSERT INTO lesion VALUES (?, ?, ?, ?, ?, ?)",
                [(r.lesion_id, r.leaf_id, r.u, r.v, r.infected_day, r.parent_lesion_id) for r in rows],
            )

    def write_day(self, sim_day: int, lesions: Iterable[LesionDayRow], leaves: Iterable[LeafDayRow]) -> None:
        with self._conn:
            self._conn.executemany(
                "INSERT INTO lesion_day VALUES (?, ?, ?, ?, ?, ?)",
                [(sim_day, r.lesion_id, r.stage, r.radius_mm, r.area_mm2, int(r.protected)) for r in lesions],
            )
            self._conn.executemany(
                "INSERT INTO leaf_day VALUES (?, ?, ?, ?, ?, ?)",
                [
                    (sim_day, r.leaf_id, r.diseased_area_mm2, r.active_area_mm2, r.severity, int(r.dead))
                    for r in leaves
                ],
            )

    # ------------------------------------------------------------------ frames and sprays

    def write_frame(self, frame: FrameMsg, gt: GroundTruthMsg, detections: DetectionsMsg) -> None:
        """Write a frame with its GT and detections. A frame already stored (resend) is skipped."""
        with self._conn:
            cur = self._conn.execute(
                "INSERT OR IGNORE INTO frame VALUES (?, ?, ?, ?)",
                (frame.frame_id, frame.sim_day, frame.sim_time_s, json.dumps(frame.rgb_pose.to_wire())),
            )
            if cur.rowcount == 0:
                return
            self._conn.executemany(
                "INSERT INTO gt_lesion VALUES (?, ?, ?, ?, ?, ?, ?)",
                [(gt.frame_id, l.lesion_id, *l.box.to_wire(), l.size_px) for l in gt.lesions],
            )
            matches = _match(gt, detections)
            self._conn.executemany(
                "INSERT INTO detection (frame_id, x_min, y_min, x_max, y_max, score, label, matched_lesion_id)"
                " VALUES (?, ?, ?, ?, ?, ?, ?, ?)",
                [
                    (detections.frame_id, *d.box.to_wire(), d.score, d.label, matches.get(i))
                    for i, d in enumerate(detections.detections)
                ],
            )

    def write_spray(
        self,
        cmd: CommandMsg,
        sim_day: int,
        frame_id: int | None,
        target_lesion_id: int | None,
        target: Sequence[float] | None,
    ) -> None:
        """Record a spray command. frame_id and target are None in headless season runs."""
        with self._conn:
            self._conn.execute(
                "INSERT INTO spray (command_id, sim_day, frame_id, target_lesion_id, target, duration_s)"
                " VALUES (?, ?, ?, ?, ?, ?)",
                (
                    cmd.command_id,
                    sim_day,
                    frame_id,
                    target_lesion_id,
                    None if target is None else json.dumps([float(c) for c in target]),
                    cmd.spray_duration_s,
                ),
            )

    def write_spray_result(self, result: CommandResultMsg) -> None:
        """Fill ok/detail and the hits of a stored spray; a result for an unknown command is ignored."""
        with self._conn:
            cur = self._conn.execute(
                "UPDATE spray SET ok = ?, detail = ? WHERE command_id = ?",
                (int(result.ok), result.detail, result.command_id),
            )
            if cur.rowcount == 0:
                return
            self._conn.executemany(
                "INSERT OR IGNORE INTO spray_hit VALUES (?, ?)",
                [(result.command_id, lesion_id) for lesion_id in result.hit_lesion_ids],
            )

    # ------------------------------------------------------------------ reading

    def query(self, sql: str, params: Sequence[Any] = ()) -> list[sqlite3.Row]:
        return self._conn.execute(sql, params).fetchall()

    def day_summary(self) -> list[dict[str, Any]]:
        cur = self._conn.execute("SELECT * FROM day_summary ORDER BY sim_day")
        names = [c[0] for c in cur.description]
        return [dict(zip(names, row)) for row in cur.fetchall()]


def _match(gt: GroundTruthMsg, detections: DetectionsMsg) -> dict[int, int]:
    """Greedy one-to-one matching, highest score first: detection index -> lesion_id."""
    order = sorted(range(len(detections.detections)), key=lambda i: -detections.detections[i].score)
    free = {l.lesion_id: l.box for l in gt.lesions}
    matches: dict[int, int] = {}
    for i in order:
        box = detections.detections[i].box
        best = max(free.items(), key=lambda kv: iou(box, kv[1]), default=None)
        if best is not None and iou(box, best[1]) >= MATCH_IOU:
            matches[i] = best[0]
            del free[best[0]]
    return matches
