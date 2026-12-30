# Sim-first plan: build `greenhouse-sim/` against a sample edge

As of 2026-12-23. Revises the order of [261220-1739-mac-dev-mode-plan.md](261220-1739-mac-dev-mode-plan.md). Anything not changed here (config profiles, Mac pitfalls, detector backends, move to target) still holds from that plan.

**Detailed tasks and progress tracking:** [261224-0019-implementation-checklist.md](261224-0019-implementation-checklist.md).

## 1. Decisions

- **Engine: Unreal Engine 5.9, desktop app.** No web build.
- **Build `greenhouse-sim/` (Unreal) first.** The real `greenhouse-edge/` (Docker, ROS 2, detector, tracker) comes later.
- **The disease simulation (`world_model`) and the run database (`run_store`, SQLite) come early**, in phase A, because every run from B7 on must record daily disease state for the effectiveness analysis (section 6).
- **`greenhouse-edge/` starts as a sample:** the protocol package plus an "oracle edge" stub. The stub is one native Python process with no Docker and no ROS. It uses ground truth where the real app would use a detector.
- **The protocol is the contract and is built properly now.** When the real edge replaces the stub, nothing in Unreal changes.
- Folder structure and file names follow the `project-structure` skill (`.claude/skills/project-structure/`).

Limit of the oracle phase: detections come straight from ground truth, so spray coverage and disease-control numbers from it only prove the plumbing.

## 2. Engine setup

Machine: MacBook Pro M5 Pro, 24 GB RAM, macOS 26.6.2, Xcode 26.1.1.

- Launcher install options: Engine Source and debug symbols on (needed to debug SimBridge), target platform macOS only, Starter Content off.
- Stay on 5.9 hotfix releases for the whole project; move to 5.9.1 when it ships. Everyone on the team uses the same 5.9.x.
- Turn off automatic Xcode and macOS updates; pin Xcode 26.1.1 with `xcodes` (Xcode 26.4 is not compatible).
- With 24 GB RAM, keep dev mode to 5 plants.

**Smoke test** (done when all pass):

1. Create a blank **C++** project `GreenhouseSim`. It compiles in Xcode and opens in the editor.
2. Play In Editor with Lumen on (`r.Lumen.HardwareRayTracing 0`) and a Nanite mesh for 10 minutes with no crash.
3. A SceneCapture2D writes to a render target and is read back to CPU once.

If the editor crashes, try `-BindlessOff` and clear `DerivedDataCache/`.

## 3. Repositories

```
greenhouse-sim/                 # Unreal project, Git + LFS
├── GreenhouseSim.uproject
├── Config/
├── Content/GreenhouseSim/
│   ├── Plants/                 # leaflet meshes, BP_TomatoPlant
│   ├── Lesions/                # stamp textures, M_Leaf
│   ├── Robot/                  # arm, nozzle, Niagara spray
│   └── Maps/                   # L_GreenhouseRow
├── Plugins/SimBridge/          # C++: ZeroMQ, capture, GT export, command handling
│   └── Source/ThirdParty/zmq/
├── .gitattributes
└── .gitignore

greenhouse-edge/                # sample only for now
├── pyproject.toml              # uv, Python 3.12
├── py/
│   ├── protocol/               # message schema: the contract
│   ├── world_model/            # disease simulation: growth, spread, spray effect (no ROS, no Unreal)
│   ├── run_store/              # SQLite run database: schema, writer, queries
│   ├── evaluator/              # effectiveness metrics from one or more run databases
│   ├── oracle_edge/            # sample edge app, replaced later
│   └── fake_sim/               # sends PNG frames, tests the stub without Unreal
├── config/
│   ├── profiles/dev_mac.yaml   # endpoints = tcp://localhost:...
│   ├── disease_settings.yaml   # world_model parameters, fixed before scored runs
│   ├── leaf_ids.json           # leaf registry exported from Unreal (B1)
│   └── lesion_schedule.json    # fixed replay for debugging Unreal (no simulation)
├── tests/                      # protocol round trip, world_model, run_store, oracle against fake_sim
└── runs/                       # git-ignored: runs/<profile>/<timestamp>/run.sqlite
```

## 4. Protocol

Lives in `greenhouse-edge/py/protocol/`; SimBridge mirrors it in C++. Every message has `schema_version`, so a mismatch fails loudly.

**Transport.** ZeroMQ, msgpack headers, raw bytes for images.

| Socket | Unreal | Edge | Carries |
| --- | --- | --- | --- |
| `tcp://*:5555` | binds, PUSH | connects, PULL | `FrameMsg`, `GroundTruthMsg`, `CommandResultMsg` |
| `tcp://*:5556` | binds, PULL | connects, PUSH | `DayStateMsg`, `AckMsg`, `DetectionsMsg`, `CommandMsg` |

- PUSH/PULL both ways, not REQ/REP (REQ/REP locks up when one side restarts mid-exchange).
- Lockstep: Unreal sends frame N and waits for `AckMsg(frame_id=N)` before rendering N+1, with a timeout that logs and retries, so a crashed edge does not freeze the editor.
- Multipart: `[type, header(msgpack), rgb bytes, depth bytes]`; image parts are empty for messages without images.
- Unreal binds, the edge connects. Later the Docker edge connects to `host.docker.internal` instead of `localhost`, set by the profile.

**Messages** (full wire spec: `greenhouse-edge/docs/protocol-spec.md`):

- `FrameMsg`: frame_id, sim_day, t, rgb (uint8 HxWx3), depth (uint16 mm), intrinsics, camera pose.
- `GroundTruthMsg`: frame_id, per visible lesion: lesion_id, plant_id, leaf_id, box, size_px; stencil mask optional.
- `AckMsg`: frame_id.
- `DetectionsMsg`: frame_id, boxes with score and class, drawn on the Unreal debug overlay.
- `CommandMsg`: command_id, arm pose target, spray on/off, nozzle pose.
- `CommandResultMsg`: command_id, ok, detail, hit_lesion_ids; Unreal's answer to each `CommandMsg`. `hit_lesion_ids` are the lesions inside the spray footprint, which only Unreal can know (it has the geometry); `world_model` applies the spray effect to them.
- `DayStateMsg` (edge → sim): sim_day, lesions (lesion_id, leaf_id, UV center, radius, stage, sprayed). Sent at the start of each day so Unreal stamps the lesions. Produced by `world_model` (or replayed from `lesion_schedule.json` when debugging Unreal). Stages: `latent` (not drawn), `active` (drawn, grows, spreads), `controlled` (sprayed and effective: drawn as dried, no growth, no spread).
- Adding `hit_lesion_ids` and the `active`/`controlled` stages changes the schema: `SCHEMA_VERSION` goes to 2 (task A5.1 of the checklist).

Done when a Python round-trip test passes for every message and the same bytes decode in a C++ test in SimBridge (step B5).

## 5. Oracle edge

`uv run -m oracle_edge --profile dev_mac`. One process, a few hundred lines.

1. Connects to 5555 and 5556.
2. At the start of each sim day, sends `DayStateMsg` from `world_model` (or the fixed `lesion_schedule.json` with `--replay`).
3. For each `FrameMsg` + `GroundTruthMsg`: returns GT boxes as `DetectionsMsg` (optional dropout and jitter), then `AckMsg`.
4. Sprays each GT lesion not yet sprayed once, via `CommandMsg`; collects `hit_lesion_ids` from each `CommandResultMsg`.
5. At the end of the day, steps `world_model` with that day's hits and sends the next `DayStateMsg`.
6. Writes everything to `runs/dev_mac/<timestamp>/run.sqlite` (section 6).

The oracle stays after phase C as the "perfect detection" reference.

## 6. Disease simulation and run database

### 6.1 Who owns what

| Part | Owns | Does not do |
| --- | --- | --- |
| `world_model` (edge, Python) | The **true** disease state: every lesion, its stage and size, day by day. Seeding, growth, spread, spray effect. Deterministic for a given seed and settings. | Rendering, detection |
| Unreal | Rendering the state it receives (`DayStateMsg`), geometry: which lesions are visible in a frame (GT) and which a spray hit (`hit_lesion_ids`) | Deciding how disease grows |
| Edge app (oracle now, ROS 2 later) | What the robot *believes* and *does*: detections, spray decisions | Changing the true state directly |
| `run_store` (SQLite) | Recording all of the above per run | Logic |
| `evaluator` | Effectiveness metrics, comparing runs | Writing to runs |

The robot only changes the disease through sprays, and only through what Unreal reports as hit. That keeps the "truth" (world_model) separate from the robot's view, which is what makes the effectiveness numbers honest.

### 6.2 Leaves

- Each leaflet has a `leaf_id` (its Custom Stencil value, 1..255) and a `plant_id`, assigned in Unreal (B1) and exported to `config/leaf_ids.json` with its **area in mm²** and its **mm-per-UV scale** (to turn a radius in mm into a stamp size in UV).
- `world_model` loads this registry; a lesion lives on one leaf at a UV position, so it never needs the 3D mesh.
- Leaf severity = diseased area / leaf area. A leaf above `leaf_death_severity` (e.g. 0.5) is marked dead: its lesions stop growing and spreading, and it counts as lost in the metrics.

### 6.3 Daily step of `world_model`

Parameters in `config/disease_settings.yaml` (`r_s`, `d`, `L`, `r_spray`, `P` from the build plan, plus `spray_efficacy`, `protection_days`, `max_radius_mm`, `leaf_death_severity`, `seeds`), with placeholder defaults (section 9) that can be changed at any time. Interpretation below to confirm against the build plan's definitions.

For each day `t → t+1`, in this order, all random draws from one seeded generator:

1. **Spray effect** (from that day's `hit_lesion_ids`): each hit `active` or `latent` lesion becomes `controlled` with probability `spray_efficacy`. The UV area within `r_spray` of each hit is **protected** for `protection_days` (no new infections land there).
2. **Latent → active:** a `latent` lesion becomes `active` after `L` days.
3. **Growth:** an `active` lesion's radius grows by `r_s` mm/day up to `max_radius_mm` and up to the leaf area. `controlled` lesions do not grow. This is the "reduction": treated lesions stop adding diseased area, and the active (infectious) area drops.
4. **Spread:** each `active` lesion infects with probability `P` per day; the new `latent` lesion is placed at distance ≤ `d` (same leaf, or a neighbouring leaf of the same plant), unless the spot is protected.
5. **Leaf death** check (6.2).
6. Write the day's snapshot to `run_store`, then build the next `DayStateMsg`.

Seeding: `seeds` in the settings list the initial lesions (leaf, UV, day), or a count per plant drawn from the seed.

`world_model` runs **with or without Unreal**: with Unreal, sprays come from `hit_lesion_ids`; headless (season sweeps), sprays come from a simple stand-in that hits each visible lesion with a set detection rate. Sweeps of many seeds and settings run in minutes without the editor.

### 6.4 Run database

One **SQLite** file per run: `greenhouse-edge/runs/<profile>/<yyyymmdd-hhmmss>/run.sqlite`. Python's built-in `sqlite3`, no server, one file to copy or share, readable on every OS and from pandas. WAL mode, one writer (the edge process). It replaces the planned `*.jsonl` logs. Schema in `py/run_store/schema.sql`, with a `schema_version` row.

| Table | One row per | Key columns |
| --- | --- | --- |
| `run` | run | run_id, started_at, profile, policy (`no_spray`, `oracle`, `detector`, ...), seed, disease_settings (JSON), git_commit |
| `plant` | plant | plant_id |
| `leaf` | leaflet | leaf_id, plant_id, area_mm2, mm_per_uv |
| `lesion` | lesion ever created | lesion_id, leaf_id, u, v, infected_day, parent_lesion_id (null for seeds) |
| `lesion_day` | lesion × day | sim_day, lesion_id, stage, radius_mm, area_mm2, protected |
| `leaf_day` | leaflet × day | sim_day, leaf_id, diseased_area_mm2, active_area_mm2, severity, dead |
| `frame` | captured frame | frame_id, sim_day, sim_time_s, pose (JSON) |
| `gt_lesion` | visible lesion × frame | frame_id, lesion_id, box, size_px |
| `detection` | detection | frame_id, box, score, label, matched_lesion_id (IoU ≥ 0.5 with GT, else null) |
| `spray` | spray command | command_id, sim_day, frame_id, target_lesion_id, target (JSON), duration_s, ok, detail |
| `spray_hit` | lesion × spray | command_id, lesion_id |

Daily views for analysis: `day_summary` (per day: lesions latent/active/controlled, total and active diseased area, new infections, sprays, spray seconds) and `plant_day`.

### 6.5 Effectiveness (evaluator)

Compare runs with the **same seed and disease settings** and different policies; `no_spray` is the baseline.

- **AUDPC** (area under the disease progress curve) of total diseased area and of severity over the season; relative reduction vs `no_spray`.
- **Final severity** per plant and leaves lost (dead).
- **Lesions controlled** (% of lesions that became `controlled`) and **time to treatment** (days from `active` to first hit).
- **Spray use:** number of sprays, total spray seconds, **wasted sprays** (no `spray_hit`), lesions hit more than once.
- **Detection:** recall by lesion size, precision (from `detection.matched_lesion_id`).

`uv run -m evaluator runs/dev_mac/<a> runs/dev_mac/<b> ...` prints a comparison table and writes `report.csv` next to the runs.

## 7. Steps

### Phase A: setup and contract

- **A1. Machine.** Section 2 smoke test; install `git-lfs cmake ninja zeromq cppzmq msgpack-cxx uv`. Docker is not needed yet.
- **A2. Repos.** Create both repos as in section 3, following the `project-structure` skill.
- **A3. Protocol.** Section 4. Done when the round-trip tests pass.
- **A4. Oracle edge + fake sim.** Section 5. Done when `fake_sim` sends 100 PNG frames with fake GT, the oracle acks each in order, and the logs are written.
- **A5. Disease simulation and run database.** Section 6: protocol v2, `run_store`, `world_model`, oracle wired to both, first `evaluator`. Done when a headless 30-day season (no Unreal) runs for `no_spray` and `oracle` with the same seed, both stored in `run.sqlite`, and the evaluator shows a lower AUDPC for `oracle`.

### Phase B: the simulator, each step tested against the oracle

- **B1. Plant scene with leaf IDs.** Split leaflet meshes, tag `plant_id`/`leaf_id`, Custom Stencil, 5 plants. Done when a stencil capture shows one value per leaflet.
- **B2. Lesion system.** Stamps from PlantSeg **training** masks only, per-leaflet UV render targets, stamped from `DayStateMsg`-shaped JSON on disk, grown by r(t). Done when GT boxes overlay correctly on a still.
- **B3. Simulated D435if.** SceneCapture RGB + depth, noise, async readback. Done when back-projected depth of a known leaf lands within a few mm of the mesh with noise off.
- **B4. Transfer check, offline.** Save 20 frames + GT, run the ONNX detector as a plain Python script (ONNX Runtime, CoreML provider), compare small-lesion recall with the real numbers. Repeat on TensorRT before trusting it.
- **B5. SimBridge + lockstep.** libzmq as ThirdParty module, with libraries for Mac, Win64 and Linux in `ThirdParty/zmq/lib/<platform>/` so teammates on other systems can build. Unreal sends `FrameMsg`/`GroundTruthMsg`, waits for `AckMsg`, draws `DetectionsMsg`. Done when the oracle's boxes appear in the editor at lockstep and restarting the oracle does not hang the editor.
- **B6. Arm and spray.** Arm, nozzle, Niagara spray, executing `CommandMsg`. Unreal computes `hit_lesion_ids` from the spray footprint. Done when one plant is scanned and each visible lesion is sprayed once, with matching `spray` and `spray_hit` rows.
- **B7. Day loop.** Unreal restamps lesions from each `DayStateMsg` from `world_model` (controlled lesions drawn as dried). Done when a 14-day run plays out visibly and `run.sqlite` has 14 days of `lesion_day` and `leaf_day` rows.
- **B8. Point-cloud export for re-ID.** Mesh-sampled clouds with GT segmentation written to disk.

### Phase C: the real edge app, replaces the oracle

Sections 2.4, 4–6 and 8 of the earlier plan: Docker `ros:jazzy-ros-base`, `sim_camera_bridge`, `lesion_detector`, `lesion_tracker`, `spray_planner`, `arm_executor`, `reid_service`. Each node replaces one part of the oracle over the same protocol; `world_model`, `run_store` and `evaluator` are reused as they are. Done when the full loop runs with the real detector and Unreal is unchanged.

### Phase D: move to target

Step 11 of the earlier plan: workstation + Jetson, `target.yaml`, transfer check on TensorRT, latency in real-time mode, season runs, demo video.

## 8. Daily workflow

```bash
# terminal 1: sample edge
cd greenhouse-edge && uv run -m oracle_edge --profile dev_mac

# Unreal: open GreenhouseSim.uproject, Play In Editor on L_GreenhouseRow
# run database: greenhouse-edge/runs/dev_mac/<timestamp>/run.sqlite

# headless season (no Unreal), then compare
cd greenhouse-edge && uv run -m world_model --policy no_spray --seed 0 --days 30
cd greenhouse-edge && uv run -m world_model --policy oracle --seed 0 --days 30
cd greenhouse-edge && uv run -m evaluator runs/dev_mac/<a> runs/dev_mac/<b>

# tests
cd greenhouse-edge && uv run pytest
```

## 9. Defaults for the open questions

Each former open question has a default stored in a settings file, so it can be changed later without code changes. Full table with where each value lives: "Defaults" in [261224-0019-implementation-checklist.md](261224-0019-implementation-checklist.md).

- Plants: placeholder plant (20 generated leaflets) until Task B1b replaces it with a procedural greenhouse tomato with leaflet outlines and textures from photos ([261224-2109-realistic-tomato-plant-plan.md](261224-2109-realistic-tomato-plant-plan.md)); 5 plants in dev.
- Arm: UR5e.
- Disease parameters: placeholder values in `config/disease_settings.yaml` (`r_s` 0.5 mm/day, `d` 30 mm, `L` 4 days, `r_spray` 25 mm, `P` 0.15/day, efficacy 0.9, protection 7 days); replace from the build plan before scored runs.
- Season: 30 days, seeds 0–4 per policy.
- Oracle: no jitter or dropout.
- Data: PlantSeg in `greenhouse-edge/data/plantseg/`, detector weights in `greenhouse-edge/models/`; synthetic lesion stamps until PlantSeg is there.
- Workstation: Linux (Ubuntu 24.04).

## Sources

- [Unreal Engine 5.9 release notes](https://dev.epicgames.com/documentation/unreal-engine/unreal-engine-5-9-release-notes?application_version=5.9), Epic Games
- [macOS development requirements for Unreal Engine](https://dev.epicgames.com/documentation/en-us/unreal-engine/macos-development-requirements-for-unreal-engine), Epic Games
