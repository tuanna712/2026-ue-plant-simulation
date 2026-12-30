# Sim-first implementation plan and checklist

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking. Follow the `project-structure` skill for every new file.

**Goal:** Build the Unreal greenhouse simulator (`greenhouse-sim/`) end to end against a sample "oracle" edge app, with a disease simulation and a per-run database for measuring spraying effectiveness, then replace the oracle with the real ROS 2 edge app.

**Architecture:** Unreal 5.9 (desktop, macOS first) renders plants, lesions and a simulated D435if, and talks to the edge app over ZeroMQ using the protocol in `greenhouse-edge/py/protocol/`. Until phase C the edge app is `oracle_edge`, which uses ground truth instead of a detector. `fake_sim` stands in for Unreal so the edge side is tested without the editor. `world_model` owns the true disease state and steps it daily; every run is recorded in one SQLite file (`run_store`) that `evaluator` reads (sim-first plan section 6).

**Tech Stack:** Unreal Engine 5.9.0 (C++, Xcode 26.1.1), libzmq 4.3.5 + cppzmq, msgpack-cxx 9.0; Python 3.12 with uv, pyzmq, msgpack, numpy, PyYAML, Pillow, pytest; SQLite via the standard-library `sqlite3`.

**Spec:** [261223-2328-sim-first-plan.md](261223-2328-sim-first-plan.md) (order and phases), [greenhouse-edge/docs/protocol-spec.md](../../greenhouse-edge/docs/protocol-spec.md) (wire contract), [261220-1739-mac-dev-mode-plan.md](261220-1739-mac-dev-mode-plan.md) (phase C details).

## How to use this checklist

- Tick a step (`- [x]`) as soon as it is done; tick the task header when all its steps are.
- Keep **Current step** below pointing at the next unticked step.
- Add one line to the **Progress log** per working session or finished task: date, task, what happened, anything surprising.
- If a step changes (a decision turns out wrong), edit the step and say why in the log. Do not delete history.

**Current step:** Phase E, task E2 (E1 done except the model owner's review of the API contract; see `261229-1303-model-api-evaluation-app-plan.md`). Phase B is done except B4 and B5.8. B5.8 waits for a teammate on Windows/Linux. B4 waits for the D-FINE-N weights and PlantSeg (B4.1).

## Progress log

| Date | Task | Note |
| --- | --- | --- |
| 2026-12-20 | Planning | Mac dev-mode plan written |
| 2026-12-23 | Planning | Sim-first plan; UE 5.9 + desktop fixed; `project-structure` skill; `.gitignore`, README updated |
| 2026-12-23 | A2, A3 | `greenhouse-edge/` scaffold, `.gitattributes`, protocol package (7 messages), 28 tests passing, `protocol-spec.md`. `DayStateMsg` moved to edge → sim, `CommandResultMsg` added |
| 2026-12-24 | A1 | UE 5.9.0 installed with Engine Source at `/Users/Shared/Epic Games/UE_5.9` |
| 2026-12-24 | Task 0 | `git lfs install`; 28 tests pass; groundwork committed on branch `sim-first` |
| 2026-12-24 | A1.2, A2b | Xcode 26.1.1 pinned. Project created and renamed to `greenhouse-sim/` (no Starter Content option in the 5.9 dialog; none added). Render settings set in `DefaultEngine.ini`. Command-line build of `GreenhouseSimEditor` succeeds. `.gitignore`: keep `greenhouse-sim/Build/`, ignore `Content/Developers/` |
| 2026-12-24 | A3b | Protocol v2: `hit_lesion_ids`, stages latent/active/controlled, `SCHEMA_VERSION = 2`; 33 tests pass |
| 2026-12-24 | A4.1 | Profile loader (`profiles` package) with link, oracle, season, data settings; 41 tests pass |
| 2026-12-24 | A4.2 | `SimLink`/`EdgeLink` over PUSH/PULL; send times out after 1 s instead of blocking; 47 tests pass (3 runs) |
| 2026-12-24 | A4.3 | `DayStateSource` protocol and `LesionSchedule` replay; 55 tests pass |
| 2026-12-24 | A4.4 | Aiming (back-projection, depth patch, standoff) and oracle policy; ack now after all command results (spec Order updated); depth-aligned-to-RGB convention in spec; 79 tests pass |
| 2026-12-24 | A4.5 | SQLite run store: 11 tables + day_summary/plant_day views, greedy IoU matching, read-only open; schema.sql ships in the wheel; 90 tests pass |
| 2026-12-24 | A4.6 | Oracle app + CLI; Ctrl+C and SIGTERM stop cleanly (exit 0, database closed); results for unknown commands ignored by the store; 92 tests pass |
| 2026-12-24 | A4.7 | Fake sim (synthetic + PNG frames) and 12 end-to-end tests over real sockets, stable over 6 runs; CLI check on ports 5555/5556: 100/100 acked, 2 sprays with hits; 104 tests pass |
| 2026-12-24 | A5.1 | World model (spray effect, latent, growth, spread, protection, leaf death, daily snapshot); default disease settings + placeholder leaf registry; oracle uses it by default (`--replay`, `--no-spray`); end-to-end tests get a watchdog so a crashed oracle fails fast; 122 tests pass (3 runs) |
| 2026-12-24 | A5.2 | Headless seasons (`uv run -m world_model`), ~0.1 s per 30-day season; seed 0: no_spray 156 lesions / 8758 mm² active on day 30, oracle 10 controlled / 0 active; run store schema 2; 132 tests pass |
| 2026-12-24 | A5.3 | Evaluator: AUDPC, severity, leaves dead, % controlled, time to treatment, sprays/wasted, detection recall/precision, comparison vs no_spray, per-policy means, report.csv. Seed 0 headless (placeholder settings): AUDPC 99397 → 942 mm²·day, reduction 0.991; 141 tests pass |
| 2026-12-24 | B1 | A2b editor assets (`L_Sandbox`, `RT_SmokeTest`, content folders) not found on disk, A2b left open. B1 built in C++ + a headless Python script: `ATomatoPlant` (compound-leaf placeholder), `UPlantIdentityComponent`, leaf registry export; `DA_PlantConfig`, `L_GreenhouseRow` (default map); 4 automation tests pass (run with `-game`); real `leaf_ids.json` (100 leaflets, 2–4 neighbours each); 142 Python tests pass; headless season on the real registry works. Spiral layout replaced (no neighbours within 30 mm). Editor `-unattended -nullrhi` crashes in init on 5.9.0 |
| 2026-12-24 | A1.3 | Engine debug symbols skipped (about 160 GB); own C++ still debuggable; can be installed later |
| 2026-12-24 | A2b, B1.7 | A2b redone and saved: content folders, `L_Sandbox`, Nanite `SM_SmokeTestCube`, `RT_SmokeTest` (shows the scene); PIE about 2 min, no crash (one on-screen memory warning, none in the log); auto save off. Stencil view shows one value per leaflet. Phase A and B1 done |
| 2026-12-24 | B2.1 | Lesion stamp tool (PlantSeg train split only, synthetic stand-ins), fixed 0.72 opaque-size rule shared with Unreal; 30 synthetic stamps; 148 tests pass |
| 2026-12-24 | B2 | Stamps imported, `M_Leaf`, `ALesionManager` (Canvas stamping, schedule loader, editor buttons), geometric ground truth with occlusion traces. Found: editor builds compile static meshes async, so a just-loaded mesh has no collision until compilation finishes (tests wait for it); complex traces miss engine meshes at runtime, so GT traces simple collision. 9 automation tests (render check with Metal: GT box IoU > 0.6 with the drawn lesion), 148 Python tests pass |
| 2026-12-24 | B3 | Simulated D435if: `SimFrame` (Unreal → REP 103, optical frame), D435 depth noise, `ASimCameraRig` (RGB, depth, stencil on one transform, sync readback ~15 ms), `M_PP_StencilView`, `D435Rig` in `L_GreenhouseRow`, `AGreenhouseGameMode`. Back-projection worst 0.48 mm (limit 3 mm); stencil 100% match with `leaf_ids.json` (B1.7 done). Surprises: captures need a persisted view state for post-process materials, shaders compile on first use, default pawn sphere in frames. 21 automation tests (Metal and headless), 148 Python tests pass. Async readback deferred (B5 lockstep blocks anyway). |
| 2026-12-24 | B3 lighting | Dark leaflet undersides fixed: `FloorBounce` light (2 lux, no shadows) and Two Sided Foliage `M_Leaf`; `LevelView` checks leaflet brightness and repeatability. Runtime `r.DynamicGlobalIlluminationMethod` switch hangs the game at frame 1 (do not use). |
| 2026-12-24 | B5.1–B5.3 | Protocol golden files (9, every type) shared by Python and C++; static libzmq 4.3.5 built from source (Homebrew's needs libsodium and macOS 26); own msgpack subset and zmq C API because cppzmq/msgpack-cxx need exceptions; `ProtocolCodec` re-encodes every golden file byte for byte. 25 automation tests (Metal and headless), 170 Python tests pass. |
| 2026-12-24 | B5.4–B5.7 | Link (`FSimBridgeLink`, receive thread), `USimBridgeSettings` in Project Settings, `FSimLockstep` + `USimLockstepSubsystem` (fixed 30 Hz step from the first day_state, resend on timeout), `ASimDebugHUD` overlay (C++ HUD, not a widget blueprint). Headless end-to-end with `oracle_edge`: 300 frames, ~23 frames/s, recovers from an edge `kill -9`. Surprises: unquoted `//` in an ini value is a comment; ground truth at the B3 camera pose sees no seeded lesion until day 9 (tiny or hidden, confirmed by traces matching depth); `FloorBounce` light needed a lower `ForwardShadingPriority`. Unity-build clashes in tests fixed (`FinishCompiling` shared in `SimTestWorld.h`). 32 automation tests (Metal and headless), 170 Python tests pass. B5.8 left for a teammate. |
| 2026-12-31 | Sharing, B5.8 | Repo made shareable for teammates on any OS. `L_GreenhouseRow.umap` was 2.6 GB because the level saved every generated plant component (stem, leaflets, canopy, fruit, with collision); GitHub refuses Git LFS files over 2 GB, so the push failed. The components are now transient and `ATomatoPlant` rebuilds them on load or duplicate (`PostLoad` / `PostDuplicate` → `PostRegisterAllComponents`); the stem is no longer a default subobject. Regenerated level: 291 KB, `leaf_ids.json` unchanged; `make_greenhouse_row.py` fails if the level passes 100 MB. New test `GreenhouseSim.Plants.GeometryNotSaved`; 61/61 Unreal tests headless; 280-frame season identical to B7 (AUDPC 1760 mm²·day, 5 sprays, 90 % controlled, 0 resends). History rewritten so no commit holds a map over 2 GB (older commits lose the map; the original history is kept locally as `sim-first-backup`). B5.8: `build_windows.ps1` and `build_linux.sh` (engine clang + libc++) added, `zmq.Build.cs` links Win64/Linux with a clear error when the library is missing; not run yet, the first teammate on each OS builds and commits the library. README rewritten as a setup guide for macOS, Windows and Linux |
| 2026-12-29 | Planning | Phase E plan written (`261229-1303-model-api-evaluation-app-plan.md`): the teammate fine-tunes YOLO behind an API; we add a detector interface with oracle / fake / http backends and a fake model server, spraying from detections only, a whole-row scan, detection and effectiveness metrics with an experiment runner and HTML report, and a packaged Mac app with a start screen |
| 2026-12-27 | B8 | Ground-truth point clouds for re-ID: `FPointCloudExporter` samples the leaflets' front surfaces (counts split by area, then by triangle), labels each point with plant, leaf and lesion, and writes binary PLY in the ROS world frame; the sim writes one file per plant at each day state with `-PointCloudDir=<dir>` (changed from the plan's run folder, which the sim does not know). 60/60 Unreal tests headless; 3-day season: 20 files, per-leaf counts within 5.0 % of the registry areas |
| 2026-12-27 | B7 | Day loop with the world model, 14 days (280 frames, seed 0, 0 resends). Random seeds put almost every lesion outside the one-plant scan (1 seen, out of reach), so `seeds.leaves` and `--disease-settings` were added and `config/disease_settings_scan.yaml` seeds the 4 scanned plant-2 leaflets: 5 sprays, 10 hits, 9 lesions controlled by day 13 and no longer growing. Against `--no-spray`: AUDPC 1760 vs 5034 mm²·day, reduction 0.65 (plumbing check). 212 Python |
| 2026-12-27 | B6 | Spray robot: UR5e (meshes from Universal Robots' BSD-3 description, converted by `tools/make_robot_meshes.py`) on a lift on a pipe-rail cart, closed-form IK (`FUrArm`), D435 and nozzle on the flange, 4-stop scan route of one plant, `ExecuteCommand` with hits within `r_spray` of the spray's landing point. Changed from the plan: no skeletal mesh, Control Rig or Niagara (exact IK is deterministic and testable headless; a fitted cone draws the spray). Edge: nozzle aimed along the camera-to-lesion ray (was along the camera axis), `oracle.min_size_px` 20, `--schedule`. 57/57 Unreal tests headless and twice with Metal, 208 Python; scan schedule: 3 visible lesions, 3 sprays, 3 hits, 0 resends; about 9.4 fps |
| 2026-12-27 | B1b.10 | Final checks pass: 50/50 Unreal tests headless and twice with Metal, 198 Python; probe 82 of 93 (88 %); capture about 79 ms; 300 frames on seed 4, 0 resends, about 9 fps; replay 2 sprays. Fixed an extra frame and 5 s wait after `-SimBridgeQuitAfter`. Task B1b done |
| 2026-12-27 | B1b.9 | Realism pass against the reference photo (accepted): denser, longer leaves; diffusing glass and a wall fill light; glossy four-stop fruit; white gutter with coir slabs and drip lines; lobed, serrated leaflets. New `Camera.ReferenceView` comparison view and `make_side_by_side.py`. Repeat-capture limits now relative (6 % of luma); leaflet stretch limit 6 % → 7 %. 50/50 Unreal tests headless and twice with Metal, 198 Python; probe 82 of 93 (88 %); capture about 80 ms; 300 frames, 0 resends |
| 2026-12-27 | B1b.8 | Greenhouse around the id row: 65 background plants without ids (one coarse canopy mesh each), gutters with stone wool slabs, pipe rail, white ground film, crop wires, posts, trusses, glass roof (`make_greenhouse_assets.py`, `make_greenhouse_row.py`). `AGreenhouseScene` varies sun, cloudiness, plant colour, age, placement and background droop per run (`-SceneSeed=N`). RGB sensor noise and lens softness (`-NoRgbNoise` turns it off). 49/49 Unreal tests headless and twice with Metal, 194 Python; end to end 100 frames on seed 4, 0 resends; about 8.7 fps (was 14) |
| 2026-12-27 | B1b.7 | Plant materials: 12 textured leaflet instances of a one-sided `M_Leaf` (front/back by vertex colour, normal map, per-leaflet shade and youth from custom primitive data), `M_Stem`, `M_Fruit`; `LevelView` underside limit 35 → 25 for the darker textured green; 43/43 Unreal tests headless and twice with Metal, 194 Python; end to end 100 frames, 0 resends |
| 2026-12-26 | B1b.6 | Edge reads `mm_per_u`, `mm_per_v` and outlines; lesions are seeded (5 mm from the edge) and spread only on leaf tissue, distances in mm per axis; old registries fail with a re-export hint; 194 Python tests; end to end 200 frames, 0 resends: 33 lesions, all inside their outline, 6 seen and sprayed |
| 2026-12-26 | B1b.5 | Realistic plant structure: zigzag stem, 16 spiral compound leaves with drooping rachises, lateral, intercalary and terminal leaflets from the generated outlines, fruit trusses, string; leaf id stride 400 (972 leaflets in the level); stencil material switched to a hard depth step (stalks touching leaflets gave fractional ids); 42/42 Unreal tests headless and twice with Metal, 184 Python; end to end 100 + 60 frames with 0 resends, about 14 frames/s at 1280 × 720 (was 27 with the box plant) |
| 2026-12-26 | B1b.4 | Protocol v3: `uint16` stencil, golden files rewritten; 16-bit leaf ids from two Custom Stencil passes (second only above 255); stencil targets half float → 32-bit float (ids above about 200 did not decode); 41/41 Unreal tests (headless and Metal), 184 Python; end to end 100 + 90 frames, one start-up resend once |
| 2026-12-26 | B1b.3 | `FLeafletMesh`: row triangulation that keeps the outline exactly, fold/arch/droop/wave/twist bend, `PointAtUv`, `leaflets.json` parser; default edge wave softened (it stretched the surface 8 %); 7 tests; 39/39 Unreal tests (headless and Metal) |
| 2026-12-26 | B1b.2 | Leaflet generator `make_leaflet_textures.py`: outline, front/back colour, normal map, `leaflets.json`; healthy-leaf check (dark or not-green patches above 0.05 % of the leaflet) also catches lesions lighter than the leaf; `data.leaflets_dir` profile setting; 181 tests pass |
| 2026-12-26 | Planning | Realistic plant: generated leaflets become the default, so B1b no longer waits for photos. A 2D prototype (outline, veins, blotches, normal map; compound-leaf preview) looks believable; its first version drew dark noise that read as disease, so a healthy-leaf check is added to B1b.2. New B1b.8: greenhouse surroundings, per-run variation, RGB camera noise |
| 2026-12-24 | Planning | Realistic plant plan (`261224-2109-realistic-tomato-plant-plan.md`): procedural greenhouse tomato with leaflet outlines and textures from photos (bought models and image-to-3D do not give separate leaflets, clean UVs or a team licence); Task B1b added before B6; brings in B1.6 (more than 255 leaflets) as protocol v3 with `uint16` stencil |
| 2026-12-24 | Planning | Open questions turned into defaults stored in settings ("Defaults" section): placeholder plant, UR5e, disease parameters, 30-day seasons with seeds 0–4, Linux workstation |
| 2026-12-24 | Planning | Added disease simulation (`world_model`), SQLite run database (`run_store`) and evaluator to phase A (A5.x); protocol v2 (A3b); jsonl logs replaced by `run.sqlite` |

## Status overview

- [x] **Task 0** Commit the groundwork
- [x] **Phase A** Setup and contract
  - [x] Task A1 Machine and UE smoke test (install done)
  - [x] Task A2 Edge repo scaffold
  - [x] Task A3 Protocol package
  - [x] Task A2b Create the Unreal project
  - [x] Task A3b Protocol v2 (spray hits, lesion stages)
  - [x] Task A4.1 Profile loader
  - [x] Task A4.2 ZeroMQ transport
  - [x] Task A4.3 Lesion schedule (replay source)
  - [x] Task A4.4 Oracle policy
  - [x] Task A4.5 Run store (SQLite)
  - [x] Task A4.6 Oracle edge process
  - [x] Task A4.7 Fake sim and end-to-end test
  - [x] Task A5.1 World model
  - [x] Task A5.2 Headless season runner
  - [x] Task A5.3 Evaluator
- [ ] **Phase B** Simulator, each step tested against the oracle
  - [x] Task B1 Plant scene with leaf IDs
  - [x] Task B2 Lesion system
  - [x] Task B3 Simulated D435if
  - [ ] Task B4 Offline transfer check
  - [ ] Task B5 SimBridge plugin and lockstep
  - [x] Task B1b Realistic tomato plant (before B6)
  - [x] Task B6 Arm and spray
  - [x] Task B7 Day loop
  - [x] Task B8 Point-cloud export
- [ ] **Phase C** Real edge app replaces the oracle (model fine-tuning: a teammate; the ROS nodes wait for Phase E)
- [ ] **Phase D** Move to target
- [ ] **Phase E** Model API, full evaluation cycle, standalone app: `261229-1303-model-api-evaluation-app-plan.md`

## Global Constraints

- Engine **UE 5.9.x**, same hotfix for the whole team; Xcode **26.1.1** (26.4 is not compatible). Desktop app only, no web build.
- Python **3.12** via uv; run everything from `greenhouse-edge/` with `uv run`.
- Names and folders follow `.claude/skills/project-structure/SKILL.md`. All Unreal assets live under `Content/GreenhouseSim/`.
- The protocol is the only coupling between sim and edge. Any field change bumps `SCHEMA_VERSION` and updates Python, C++ and `protocol-spec.md` together.
- Sockets: Unreal **binds** `tcp://*:5555` (PUSH, sim → edge) and `tcp://*:5556` (PULL, edge → sim); the edge **connects**. Endpoints come from `config/profiles/<profile>.yaml`, never hard-coded.
- World frame ROS REP 103 (meters, z up); camera poses are optical frames; depth `uint16` mm little-endian.
- **Depth is aligned to the RGB camera** (decided in this plan, like realsense `aligned_depth_to_color`): `depth_pose == rgb_pose` and same field of view; only the resolution may differ. Task A4.4 adds this to `protocol-spec.md`.
- Lesion stamp textures come from the PlantSeg **training** split only.
- `world_model` is the only thing that changes the true disease state; the robot affects it only through `hit_lesion_ids` reported by the sim. Same seed + same `disease_settings.yaml` → identical `lesion_day` rows.
- One run = one `run.sqlite` in `runs/<profile>/<yyyymmdd-hhmmss>/`; no `*.jsonl` logs.
- Dev mode: 5 plants, lockstep clock. Numbers from oracle runs test plumbing only and never go in the report.
- No OS-specific paths in code or config.
- **No hard-coded tunables.** Every value in the "Defaults" section at the end lives in a settings file (profile YAML, `disease_settings.yaml`, Unreal data asset or `DefaultGame.ini`) and is read at run time, so it can be changed later without code changes. Code may only hold the same value as a fallback when the setting is missing, and logs a warning when it uses it.

## Review Focus

1. **Edge restarts mid-run.** Killing and restarting `oracle_edge` must not hang the sim: the sim resends the unacked frame after `ack_timeout_s` and the new oracle continues. Tested in A4.7 (`test_oracle_restart_recovers`, `test_unacked_frame_is_resent_after_edge_crash`) and checked by hand in B5.
2. **Duplicate or out-of-order frames.** A resent frame must not cause a second spray of the same lesion. Tested in A4.4 (`test_resent_frame_does_not_spray_twice`).
3. **Lesion on a pixel with no depth (0 mm).** The oracle must skip aiming for it (log, no command) instead of aiming at the camera origin. Tested in A4.4 (`test_lesion_without_depth_is_not_aimed`).
4. **More than 255 leaflets.** Custom Stencil is 8-bit, so `leaf_id` 1..255 only. B1 checks the count; with more leaflets, switch the leaf-ID capture to an ID-color render target (B1 step 1.6). Done in B1b.4: two Custom Stencil passes (low byte, high byte) give 16-bit ids, protocol v3.
5. **Schedule days outside the file.** A sim day after the last listed day reuses the last day; a day before the first listed day is an error. Tested in A4.3.
6. **Lesion growing past its leaf.** Diseased area on a leaf never exceeds the leaf area; the leaf is marked dead at `leaf_death_severity`. Tested in A5.1 (`test_area_capped_by_leaf`).
7. **Crash mid-run.** Everything written before the crash stays readable in `run.sqlite` (commit per frame and per day). Tested in A4.5 (`test_data_survives_without_close`).

---

## Task 0: Commit the groundwork

**Files:** everything currently untracked or modified (plans, skill, `.gitignore`, `.gitattributes`, README, CLAUDE.md, `greenhouse-edge/`).

- [x] **Step 0.1:** Run `git lfs install` once on this machine (changes `~/.gitconfig`).
- [x] **Step 0.2:** Run `cd greenhouse-edge && uv run pytest -q`. Expected: `28 passed`.
- [x] **Step 0.3:** Commit on a branch `sim-first`:
  ```bash
  git checkout -b sim-first
  git add .gitignore .gitattributes CLAUDE.md README.md .claude/plan .claude/skills greenhouse-edge
  git commit -m "Add sim-first plans, project-structure skill and protocol package"
  ```

## Phase A: setup and contract

### Task A1: Machine and UE smoke test

- [x] **Step A1.1:** Install UE 5.9 with Engine Source (done 2026-12-24; 5.9.0, changelist 61469031).
- [x] **Step A1.2:** Turn off automatic macOS and App Store updates (System Settings → General → Software Update → Automatic Updates). Pin Xcode: `brew install xcodesorg/made/xcodes && xcodes select 26.1.1`; `xcodebuild -version` prints `Xcode 26.1.1`.
- [x] **Step A1.3:** Skipped by decision (2026-12-24): "Editor symbols for debugging" (launcher → Develop → Tools → UE 5.9.0 "•••" → Manage modules and plugins) needs about 160 GB. Our own C++ is still debuggable in Xcode without it; install it later from the same place only if a crash inside the engine needs source-level stepping.
- [x] **Step A1.4:** The smoke test is the project created in Task A2b (steps A2b.4–A2b.6). Tick this task when those pass.

### Task A2: Edge repo scaffold (done)

- [x] `greenhouse-edge/pyproject.toml`, `.python-version`, `uv.lock`
- [x] `config/profiles/dev_mac.yaml`, `config/lesion_schedule.json`
- [x] Root `.gitattributes` (LFS for Unreal assets, art, libraries; line endings)

### Task A3: Protocol package (done)

- [x] `py/protocol/geometry.py`: `Pose`, `Intrinsics`, `Box`
- [x] `py/protocol/messages.py`: `FrameMsg`, `GroundTruthMsg`, `CommandResultMsg` (sim → edge); `DayStateMsg`, `AckMsg`, `DetectionsMsg`, `CommandMsg` (edge → sim); `ProtocolError`
- [x] `py/protocol/codec.py`: `encode(msg) -> list[bytes]`, `decode(parts) -> Message`, `SCHEMA_VERSION = 1`
- [x] `tests/protocol/test_codec.py`: 28 tests passing
- [x] `docs/protocol-spec.md`

### Task A3b: Protocol v2 (spray hits, lesion stages)

**Files:**
- Modify: `greenhouse-edge/py/protocol/messages.py`, `greenhouse-edge/py/protocol/codec.py` (`SCHEMA_VERSION = 2`), `greenhouse-edge/docs/protocol-spec.md`, `greenhouse-edge/config/lesion_schedule.json` (`visible` → `active`)
- Test: `greenhouse-edge/tests/protocol/test_codec.py`

**Interfaces:**
- Produces: `CommandResultMsg(command_id: int, ok: bool, detail: str = "", hit_lesion_ids: tuple[int, ...] = ())`; `LesionStage` = `LATENT "latent"`, `ACTIVE "active"`, `CONTROLLED "controlled"` (`VISIBLE` removed).

- [x] **Step 1:** Update tests: `CommandResultMsg` round trip with `hit_lesion_ids=(3, 7)`; `LesionState` with each of the three stages; unknown stage `"visible"` → `ProtocolError`.
- [x] **Step 2:** Run, expect failures.
- [x] **Step 3:** Implement; bump `SCHEMA_VERSION` to 2; update the spec (stages, `hit_lesion_ids`, "Unreal fills `hit_lesion_ids` with lesions inside the spray footprint").
- [x] **Step 4:** `uv run pytest -q`. Expected: all pass. Commit `feat(protocol): v2 spray hits and lesion stages`.

### Task A2b: Create the Unreal project

**Files:**
- Create: `greenhouse-sim/GreenhouseSim.uproject`, `greenhouse-sim/Source/GreenhouseSim/*`, `greenhouse-sim/Config/*.ini` (generated by the editor)
- Create: `greenhouse-sim/Content/GreenhouseSim/{Core,Plants,Lesions,Robot,Camera,UI,Maps}/`
- Create: `greenhouse-sim/Content/GreenhouseSim/Maps/L_Sandbox.umap`

- [x] **Step A2b.1:** In the launcher, Launch UE 5.9 → Games → **Blank**, **C++**, Desktop, Maximum quality, Starter Content **off** (the 5.9 dialog may not show this option; check that `Content/` has no `StarterContent/`), Raytracing off. Location: the repo root; name: `GreenhouseSim`. Create.
- [x] **Step A2b.2:** Close the editor and Xcode. Rename the folder `GreenhouseSim/` to `greenhouse-sim/` (`git mv` is not needed, it is untracked). Delete the generated `GreenhouseSim.xcworkspace` (ignored anyway). Reopen by double-clicking `greenhouse-sim/GreenhouseSim.uproject`; accept the rebuild prompt.
- [x] **Step A2b.3:** Project Settings:
  - [x] Rendering → Postprocessing → **Custom Depth-Stencil Pass = Enabled with Stencil** (`r.CustomDepth=3` in `DefaultEngine.ini`).
  - [x] Rendering → Lumen: Global Illumination and Reflections = Lumen; **Use Hardware Ray Tracing when available = off** (`r.Lumen.HardwareRayTracing=False`, and `r.RayTracing=False`).
  - [x] Maps & Modes → Editor Startup Map and Game Default Map: set to `L_GreenhouseRow` in `DefaultEngine.ini` by step B1.4 (was `L_Sandbox`; the sandbox is only for the smoke test).
  - [x] Editor Preferences → Loading & Saving → Auto Save off (avoids surprise binary commits).
- [x] **Step A2b.4:** In the Content Browser create the folders `Content/GreenhouseSim/{Core,Plants,Lesions,Robot,Camera,UI,Maps}`.
- [x] **Step A2b.5:** Create level `L_Sandbox` (Basic template) in `Maps/`. Add a Nanite-enabled mesh (any engine cube with Nanite on) and a SceneCapture2D writing to a new render target `RT_SmokeTest` in `Camera/`. Done (redone 2026-12-24 after the first try was not saved): Nanite copy of the engine cube `Core/SM_SmokeTestCube`.
- [x] **Step A2b.6:** Smoke test. Expected: C++ project builds in the editor (Tools → Refresh/Compile, or Live Coding Ctrl+Alt+F11); Play In Editor runs 10 minutes without a crash; `RT_SmokeTest` shows the scene. If the editor crashes: launch with `-BindlessOff`, delete `greenhouse-sim/DerivedDataCache/`, and log it. Result (2026-12-24): `RT_SmokeTest` shows the cube and sky; Play In Editor ran about 2 minutes (shortened from 10) without a crash. A memory warning appeared on screen but nothing in the editor log; macOS had about 24 % memory free with other apps open. Live Coding is Windows-only, so the C++ check is the command-line build.
- [x] **Step A2b.7:** Confirm git sees only source files: `git status --short greenhouse-sim` lists `.uproject`, `Config/`, `Source/`, `Content/` and no `Binaries/`, `Intermediate/`, `Saved/`, `DerivedDataCache/`. `git check-attr filter greenhouse-sim/Content/GreenhouseSim/Maps/L_Sandbox.umap` prints `lfs`.
- [x] **Step A2b.8:** Commit: `git add greenhouse-sim && git commit -m "Create GreenhouseSim UE 5.9 project"`. Tick Task A1. Done in commits `437dde7` (skeleton) and the sandbox commit.

### Task A4.1: Profile loader

**Files:**
- Create: `greenhouse-edge/py/profiles/__init__.py`, `greenhouse-edge/py/profiles/loader.py`
- Modify: `greenhouse-edge/pyproject.toml` (add `pyyaml>=6`, `py/profiles` to wheel packages), `greenhouse-edge/config/profiles/dev_mac.yaml` (add `oracle.spray_standoff_m: 0.15`, `oracle.frames_per_day: 20`, `oracle.seed: 0`, `disease_settings: config/disease_settings.yaml`, `leaf_registry: config/leaf_ids.json`, and the `season:` and `data:` sections with the values from "Defaults"); `.gitignore` (add `greenhouse-edge/data/`)
- Test: `greenhouse-edge/tests/profiles/test_loader.py`

**Interfaces:**
- Produces:
  - `EDGE_ROOT: Path` (the `greenhouse-edge/` folder)
  - `@dataclass(frozen=True) LinkSettings(sim_to_edge_endpoint: str, edge_to_sim_endpoint: str, ack_timeout_s: float)`
  - `@dataclass(frozen=True) OracleSettings(box_jitter_px: float, dropout: float, spray_duration_s: float, spray_standoff_m: float, frames_per_day: int, seed: int)`
  - `@dataclass(frozen=True) Profile(name: str, link: LinkSettings, oracle: OracleSettings, season: SeasonSettings, data: DataSettings, lesion_schedule: Path, disease_settings: Path, leaf_registry: Path, logs_dir: Path)`; paths are absolute, resolved against `EDGE_ROOT`
  - `@dataclass(frozen=True) SeasonSettings(days: int, seeds: tuple[int, ...])`
  - `@dataclass(frozen=True) DataSettings(plantseg_dir: Path, detector_onnx: Path, lesion_stamps_dir: Path)`
  - `load_profile(name: str, root: Path = EDGE_ROOT) -> Profile` reads `root/config/profiles/<name>.yaml`
  - `bind_endpoint(connect_endpoint: str) -> str`: `"tcp://localhost:5555"` → `"tcp://*:5555"`

- [x] **Step 1:** Write tests: `test_load_dev_mac` (name `dev_mac`, `link.sim_to_edge_endpoint == "tcp://localhost:5555"`, `oracle.frames_per_day == 20`, `season.days == 30`, `season.seeds == (0, 1, 2, 3, 4)`, `lesion_schedule.is_absolute()`), `test_missing_profile_raises` (`FileNotFoundError` naming the path), `test_missing_key_raises` (profile without `link` → `KeyError` or `ValueError` mentioning `link`), `test_bind_endpoint` (`tcp://localhost:5555` → `tcp://*:5555`, `tcp://host.docker.internal:5556` → `tcp://*:5556`).
- [x] **Step 2:** `uv run pytest tests/profiles -q`. Expected: fails with `ModuleNotFoundError: profiles`.
- [x] **Step 3:** Implement `loader.py` with `yaml.safe_load`; keys not in the dataclasses (camera, detector, scene) are ignored for now.
- [x] **Step 4:** `uv run pytest -q`. Expected: all pass.
- [x] **Step 5:** Commit `feat(edge): profile loader`.

### Task A4.2: ZeroMQ transport

**Files:**
- Create: `greenhouse-edge/py/protocol/transport.py`
- Modify: `greenhouse-edge/pyproject.toml` (add `pyzmq>=26`), `greenhouse-edge/py/protocol/__init__.py` (export `EdgeLink`, `SimLink`)
- Test: `greenhouse-edge/tests/protocol/test_transport.py`

**Interfaces:**
- Consumes: `encode`, `decode`, `SIM_TO_EDGE`, `EDGE_TO_SIM` (A3); `bind_endpoint` (A4.1).
- Produces:
  - `EdgeLink(sim_to_edge: str, edge_to_sim: str)`: connects PULL to `sim_to_edge`, PUSH to `edge_to_sim`.
  - `SimLink(sim_to_edge: str, edge_to_sim: str)`: binds PUSH on `sim_to_edge`, PULL on `edge_to_sim` (bind strings like `tcp://*:5555` or `tcp://127.0.0.1:*`); `.endpoints -> tuple[str, str]` gives the actual bound connect strings (for random ports in tests).
  - Both: `send(msg: Message) -> None` (raises `ValueError` if the message type belongs to the other direction), `recv(timeout_s: float) -> Message | None` (`None` on timeout), `close() -> None`, context-manager support.
  - Socket options: `LINGER=0`; PUSH `SNDHWM=100`, `SNDTIMEO=1000` ms: `send` raises `TimeoutError` when no peer takes the message within 1 s (added during implementation, so the sim never blocks forever on a missing edge).

- [x] **Step 1:** Write tests using `SimLink("tcp://127.0.0.1:*", "tcp://127.0.0.1:*")` and an `EdgeLink` on its `.endpoints`: `test_sim_to_edge_round_trip` (FrameMsg arrives equal), `test_edge_to_sim_round_trip` (AckMsg), `test_recv_timeout_returns_none` (`recv(0.05) is None`), `test_wrong_direction_rejected` (`SimLink.send(AckMsg(1))` raises `ValueError`), `test_edge_reconnects_after_restart` (close EdgeLink, open a new one, next message still arrives).
- [x] **Step 2:** Run, expect `ImportError: EdgeLink`.
- [x] **Step 3:** Implement with `zmq.Context.instance()`, `send_multipart`/`recv_multipart`, `zmq.Poller` for the timeout.
- [x] **Step 4:** `uv run pytest -q`. Expected: all pass.
- [x] **Step 5:** Commit `feat(protocol): ZeroMQ transport`.

### Task A4.3: Lesion schedule

**Files:**
- Create: `greenhouse-edge/py/oracle_edge/__init__.py`, `greenhouse-edge/py/oracle_edge/schedule.py`
- Modify: `greenhouse-edge/pyproject.toml` (add `py/oracle_edge` to wheel packages)
- Test: `greenhouse-edge/tests/oracle_edge/test_schedule.py`

**Interfaces:**
- Produces: `DayStateSource` (`typing.Protocol` in `oracle_edge/schedule.py`) with `first_day() -> DayStateMsg` and `next_day(hits: frozenset[int]) -> DayStateMsg`; both `LesionSchedule` (replay, here) and `WorldModel` (A5.1) implement it.
- Produces: `LesionSchedule.load(path: Path) -> LesionSchedule`; `.day_state(sim_day: int, sprayed: frozenset[int] = frozenset()) -> DayStateMsg` (lesions whose id is in `sprayed` get `sprayed=True`); `first_day()`/`next_day(hits)` keep a running sprayed set.

- [x] **Step 1:** Write tests against `config/lesion_schedule.json`: `test_listed_day` (day 2 has lesion ids `{1, 2, 3}`, lesion 1 `radius_mm == 2.5`), `test_unlisted_day_reuses_last` (day 9 equals day 2's lesions), `test_day_before_first_raises` (`ValueError`), `test_sprayed_ids_marked` (`day_state(1, frozenset({1}))`: lesion 1 sprayed, lesion 2 not), `test_days_must_be_sorted_and_unique` (a temp file with days `[1, 1]` → `ValueError`).
- [x] **Step 2:** Run, expect `ModuleNotFoundError: oracle_edge`.
- [x] **Step 3:** Implement; parse lesions with `LesionState.from_wire`.
- [x] **Step 4:** `uv run pytest -q`. Expected: all pass.
- [x] **Step 5:** Commit `feat(oracle): lesion schedule`.

### Task A4.4: Oracle policy

Pure logic, no sockets.

**Files:**
- Create: `greenhouse-edge/py/oracle_edge/aiming.py`, `greenhouse-edge/py/oracle_edge/policy.py`
- Modify: `greenhouse-edge/docs/protocol-spec.md` (add "depth is aligned to RGB" under Conventions)
- Test: `greenhouse-edge/tests/oracle_edge/test_aiming.py`, `greenhouse-edge/tests/oracle_edge/test_policy.py`

**Interfaces:**
- Consumes: `OracleSettings` (A4.1), `LesionSchedule` (A4.3), protocol messages (A3).
- Produces:
  - `aiming.backproject(u: float, v: float, depth_m: float, k: Intrinsics, pose: Pose) -> np.ndarray` (world point, shape `(3,)`)
  - `aiming.depth_at(frame: FrameMsg, u: float, v: float) -> float | None` (meters, median of the 5×5 depth patch at the RGB pixel scaled to depth resolution, ignoring zeros; `None` if all zero)
  - `aiming.nozzle_pose(target: np.ndarray, camera_pose: Pose, standoff_m: float) -> Pose` (position `standoff_m` before the target on the camera→target ray; orientation = camera orientation)
  - `OraclePolicy(settings: OracleSettings, source: DayStateSource)`:
    - `start() -> list[Message]` → `[source.first_day()]`
    - `on_frame(frame: FrameMsg, gt: GroundTruthMsg) -> list[Message]` → `[DetectionsMsg, *CommandMsg]`; when there are no commands, also `[(DayStateMsg if the day ends), AckMsg]` at once. **Changed during implementation:** the ack comes only after every command of the frame has its `CommandResultMsg`, so the day's hits are complete before `next_day` (protocol-spec "Order"). A resent, already-acked frame gets the same detections + ack again; a resent frame with pending commands gets nothing.
    - `on_command_result(msg: CommandResultMsg) -> list[Message]` (collects `hit_lesion_ids` of successful commands; after the frame's last result returns `[(DayStateMsg via source.next_day(hits) if the day ends), AckMsg]`)
    - `sprayed: frozenset[int]` (lesion ids with a spray command sent), `spray_log: list[dict]` (one record per CommandMsg: `command_id`, `lesion_id`, `frame_id`, `sim_day`, `target`)

- [x] **Step 1:** Write `test_aiming.py`: `test_backproject_center_pixel` (pixel at `(cx, cy)`, depth 1 m, identity pose → `[0, 0, 1]`), `test_backproject_uses_pose` (pose translated by `(1, 0, 0)` → x shifted by 1), `test_depth_at_scales_rgb_to_depth_pixel` (depth image half the RGB size, value read from the scaled pixel), `test_depth_at_all_zero_is_none`, `test_nozzle_pose_standoff` (target `[0,0,1]`, camera at origin, standoff 0.15 → position `[0,0,0.85]`).
- [x] **Step 2:** Write `test_policy.py` with settings `jitter=0, dropout=0, frames_per_day=3`: `test_detections_equal_gt_boxes`, `test_ack_comes_after_all_command_results`, `test_frame_without_lesions_is_acked_at_once`, `test_spray_aims_at_lesion_with_standoff`, `test_controlled_lesions_are_not_sprayed`, `test_resent_frame_with_pending_commands_is_ignored`, `test_failed_command_hits_are_ignored`, `test_unknown_command_result_is_ignored`, `test_each_lesion_sprayed_once` (same lesion in 3 frames → 1 CommandMsg with `spray=True`, `spray_duration_s` from settings), `test_resent_frame_does_not_spray_twice`, `test_lesion_without_depth_is_not_aimed` (depth all 0 → no CommandMsg, still acked), `test_day_advances_after_frames_per_day` (third frame's output contains the next `DayStateMsg` before the AckMsg; a fake `DayStateSource` records that `next_day` got the hits from the `CommandResultMsg`s), `test_dropout_and_jitter_are_seeded` (dropout 0.5, seed 0: two policies give identical detections).
- [x] **Step 3:** Run, expect import errors.
- [x] **Step 4:** Implement `aiming.py`, then `policy.py` (use `numpy.random.default_rng(settings.seed)`; command ids start at 1).
- [x] **Step 5:** Add the depth-alignment convention to `protocol-spec.md`.
- [x] **Step 6:** `uv run pytest -q`. Expected: all pass.
- [x] **Step 7:** Commit `feat(oracle): policy and aiming`.

### Task A4.5: Run store (SQLite)

**Files:**
- Create: `greenhouse-edge/py/run_store/__init__.py`, `greenhouse-edge/py/run_store/schema.sql`, `greenhouse-edge/py/run_store/store.py`
- Modify: `greenhouse-edge/pyproject.toml` (add `py/run_store` to wheel packages; include `schema.sql` as package data)
- Test: `greenhouse-edge/tests/run_store/test_store.py`

**Interfaces:**
- Produces: tables and views exactly as in sim-first plan section 6.4 (`run`, `plant`, `leaf`, `lesion`, `lesion_day`, `leaf_day`, `frame`, `gt_lesion`, `detection`, `spray`, `spray_hit`; views `day_summary`, `plant_day`); `meta(key, value)` with `schema_version` (now 2: `spray.frame_id` and `spray.target` nullable for headless runs, changed in A5.2). Also `git_commit()` for run provenance.
- Produces: `RunStore.create(logs_dir: Path, run: RunInfo) -> RunStore` makes `logs_dir/<yyyymmdd-hhmmss>/run.sqlite` (adds `-1`, `-2` if taken), WAL mode; `RunStore.open(path: Path) -> RunStore` read-only, rejects another schema version; `.path -> Path`. `write_frame` skips a frame already stored (resend).
- Produces: `@dataclass RunInfo(profile: str, policy: str, seed: int, disease_settings: dict, git_commit: str | None)`.
- Produces writers (each commits): `add_leaves(rows: Iterable[LeafRow])`, `add_lesions(rows: Iterable[LesionRow])`, `write_day(sim_day: int, lesions: Iterable[LesionDayRow], leaves: Iterable[LeafDayRow])`, `write_frame(frame: FrameMsg, gt: GroundTruthMsg, detections: DetectionsMsg)` (matches detections to GT at IoU ≥ 0.5), `write_spray(cmd: CommandMsg, sim_day: int, frame_id: int, target_lesion_id: int | None, target: Sequence[float])`, `write_spray_result(result: CommandResultMsg)` (fills `ok`, `detail`, `spray_hit`). Row types are frozen dataclasses in `store.py` with the table's columns.
- Produces readers: `day_summary() -> list[dict]`, `query(sql: str, params=()) -> list[sqlite3.Row]`.

- [x] **Step 1:** Write tests: `test_create_makes_timestamped_db_with_schema_version`, `test_two_runs_same_second_get_distinct_dirs`, `test_write_frame_matches_detections_to_gt` (one matching, one false positive → `matched_lesion_id` set / null), `test_spray_result_fills_hits`, `test_day_summary_counts` (2 days of rows → per-day active/controlled counts and areas), `test_data_survives_without_close` (write, drop the object without `close()`, reopen → rows present).
- [x] **Step 2:** Run, expect `ModuleNotFoundError: run_store`.
- [x] **Step 3:** Write `schema.sql` (foreign keys on, indexes on `sim_day`, `frame_id`, `lesion_id`), then `store.py`.
- [x] **Step 4:** `uv run pytest -q`. Expected: all pass.
- [x] **Step 5:** Commit `feat(run_store): SQLite run database`.

### Task A4.6: Oracle edge process

**Files:**
- Create: `greenhouse-edge/py/oracle_edge/__main__.py`, `greenhouse-edge/py/oracle_edge/app.py`
- Test: covered by A4.7 end-to-end tests

**Interfaces:**
- Consumes: `load_profile`, `EdgeLink`, `LesionSchedule`, `OraclePolicy`, `RunStore`.
- Produces:
  - `app.run(profile: Profile, max_frames: int | None = None, stop: threading.Event | None = None) -> Path` (returns the run dir). Loop: send `policy.start()`; then receive; buffer `FrameMsg` by `frame_id` until its `GroundTruthMsg` arrives; on the pair call `on_frame`, write to the run store, send outputs in order; pass `CommandResultMsg` to `on_command_result` and `write_spray_result`. Exits on `stop`, `max_frames` or Ctrl+C. Uses `LesionSchedule` until A5.1, then `WorldModel` by default (`--replay` keeps the schedule; `--no-spray` sends no spray commands, for baseline runs).
  - CLI: `uv run -m oracle_edge --profile dev_mac [--max-frames N]`; prints the endpoints and run dir at start.

- [x] **Step 1:** Implement `app.py` and `__main__.py` (`argparse`, `main(argv: list[str] | None = None) -> int`).
- [x] **Step 2:** `uv run -m oracle_edge --help` prints usage; `uv run -m oracle_edge --profile dev_mac` starts and waits (no sim yet), Ctrl+C exits cleanly with code 0.
- [x] **Step 3:** Commit `feat(oracle): edge process`.

### Task A4.7: Fake sim and end-to-end test

**Files:**
- Create: `greenhouse-edge/py/fake_sim/__init__.py`, `greenhouse-edge/py/fake_sim/frames.py`, `greenhouse-edge/py/fake_sim/app.py`, `greenhouse-edge/py/fake_sim/__main__.py`
- Modify: `greenhouse-edge/pyproject.toml` (add `pillow>=11`, `py/fake_sim` to wheel packages)
- Test: `greenhouse-edge/tests/fake_sim/test_frames.py`, `greenhouse-edge/tests/fake_sim/test_end_to_end.py`

**Interfaces:**
- Consumes: `SimLink`, protocol messages, `Profile`, `bind_endpoint`, `oracle_edge.app.run`.
- Produces:
  - `frames.synthetic_pair(frame_id: int, sim_day: int, day_state: DayStateMsg, rgb_k: Intrinsics, depth_k: Intrinsics) -> tuple[FrameMsg, GroundTruthMsg]`: green background, one brown square per visible lesion (position from `uv`, size from `radius_mm`), flat depth 500 mm, GT boxes = the squares, `depth_pose == rgb_pose`.
  - `frames.load_pair(png_path: Path, ...)`: optional real PNG frames from `--frames DIR` (GT from a sidecar `<name>.json` with `lesions`); synthetic is the default.
  - `@dataclass FakeSimResult(acked: list[int], resends: int, commands: int, day_states: list[int])`
  - `app.run(profile: Profile, num_frames: int, frames_dir: Path | None = None, stop: threading.Event | None = None) -> FakeSimResult`: binds via `bind_endpoint`; waits for the first `DayStateMsg`; per frame sends Frame + GT, waits for `AckMsg(frame_id)` up to `ack_timeout_s`, resends on timeout; answers each `CommandMsg` with `CommandResultMsg(ok=True, hit_lesion_ids=...)`, hitting the visible lesions within `r_spray` of the aimed point (same flat-depth geometry as `synthetic_pair`); applies `DayStateMsg` to the next frames.
  - CLI: `uv run -m fake_sim --profile dev_mac --frames-count 100 [--frames DIR]`

- [x] **Step 1:** Write `test_frames.py`: `test_synthetic_pair_shapes_match_intrinsics`, `test_gt_box_covers_brown_pixels`, `test_latent_lesions_not_drawn`.
- [x] **Step 2:** Write `test_end_to_end.py` (profile from `load_profile("dev_mac")` with endpoints replaced by free localhost ports, `ack_timeout_s=0.5`, `logs_dir=tmp_path`, oracle in a thread): `test_hundred_frames_acked_in_order` (`acked == list(range(100))`, `resends == 0`), `test_run_store_written` (`run.sqlite` has 100 `frame` rows), `test_each_visible_lesion_sprayed_once` (`spray.target_lesion_id` unique, every spray has ≥ 1 `spray_hit`), `test_days_advance` (`day_states` starts `[0, 1, 2, ...]`), `test_oracle_restart_recovers` (stop the oracle after frame 30, start a new one; all 100 frames acked, the day resets to 0), `test_unacked_frame_is_resent_after_edge_crash` (an edge that dies holding frame 0: the sim resends after `ack_timeout_s`, `resends >= 1`). **Changed during implementation:** a clean stop between frames needs no resend, so the resend check moved to its own crash test.
- [x] **Step 3:** Run, expect import errors.
- [x] **Step 4:** Implement `frames.py`, `app.py`, `__main__.py`.
- [x] **Step 5:** `uv run pytest -q`. Expected: all pass, end-to-end under 30 s.
- [x] **Step 6:** By hand, two terminals: `uv run -m oracle_edge --profile dev_mac` and `uv run -m fake_sim --profile dev_mac --frames-count 100`. Expected: fake sim prints 100 acks; `sqlite3 runs/dev_mac/<ts>/run.sqlite 'select count(*) from frame'` prints 100.
- [x] **Step 7:** Update README quick start if commands changed. Commit `feat(edge): fake sim and end-to-end test`.

### Task A5.1: World model

**Files:**
- Create: `greenhouse-edge/py/world_model/__init__.py`, `greenhouse-edge/py/world_model/settings.py`, `greenhouse-edge/py/world_model/leaves.py`, `greenhouse-edge/py/world_model/model.py`
- Create: `greenhouse-edge/config/disease_settings.yaml`, placeholder `greenhouse-edge/config/leaf_ids.json` (5 plants × 20 leaflets, area 1500 mm², `mm_per_uv` 45; replaced in B1.5)
- Modify: `greenhouse-edge/pyproject.toml` (add `py/world_model`)
- Test: `greenhouse-edge/tests/world_model/test_model.py`

**Interfaces:**
- Consumes: `LesionState`, `LesionStage`, `DayStateMsg` (A3b); `DayStateSource` (A4.3); `RunStore.write_day`, `add_lesions`, `add_leaves` (A4.5).
- Produces: `DiseaseSettings.load(path: Path) -> DiseaseSettings` (fields `r_s_mm_per_day`, `spread_distance_mm` (d), `latent_days` (L), `r_spray_mm`, `infection_prob_per_day` (P), `spray_efficacy`, `protection_days`, `max_radius_mm`, `initial_radius_mm`, `neighbour_spread_share`, `leaf_death_severity`, `seeds: SeedSpec(per_plant, day)`; **added during implementation:** `initial_radius_mm` and `neighbour_spread_share`, both in the YAML); `LeafRegistry.load(path: Path)` (`leaf_id → plant_id, area_mm2, mm_per_uv, neighbours`).
- Produces: `WorldModel(settings: DiseaseSettings, leaves: LeafRegistry, seed: int, store: RunStore | None = None)` implementing `DayStateSource`: `first_day()` seeds and returns day 0; `next_day(hits: frozenset[int]) -> DayStateMsg` runs the daily step of sim-first plan 6.3 in its order (spray effect, latent → active, growth, spread, leaf death, write snapshot); `.day -> int`; `.lesions -> dict[int, LesionState]`.

- [x] **Step 1:** Write tests (small registry, `P=0` unless the test needs spread): `test_same_seed_same_history` (two models, 10 days, identical states), `test_latent_becomes_active_after_L_days`, `test_active_grows_by_r_s`, `test_controlled_does_not_grow_or_spread`, `test_spray_efficacy_one_controls_all_hits`, `test_spray_efficacy_zero_controls_none`, `test_protected_area_blocks_new_infection` (`P=1`, hit at day 0 → no new lesion within `r_spray` for `protection_days`), `test_spread_stays_within_d` (`P=1`: new lesions within `d` of the parent on the same or a neighbouring leaf), `test_area_capped_by_leaf` (leaf diseased area ≤ leaf area; leaf marked dead at `leaf_death_severity`), `test_snapshot_written_each_day` (with a store: `lesion_day` and `leaf_day` rows for every day).
- [x] **Step 2:** Run, expect `ModuleNotFoundError: world_model`.
- [x] **Step 3:** Write `disease_settings.yaml` with the defaults below and the placeholder `leaf_ids.json`. The header comment says the values are placeholders to be replaced from the build plan / literature before scored runs.
  ```yaml
  r_s_mm_per_day: 0.5          # r_s: radial growth of an active lesion
  spread_distance_mm: 30       # d: max distance of a new infection from its parent
  latent_days: 4               # L: latent -> active
  r_spray_mm: 25               # r_spray: spray footprint radius on the leaf
  infection_prob_per_day: 0.15 # P: chance an active lesion starts a new one per day
  spray_efficacy: 0.9          # chance a hit lesion becomes controlled
  protection_days: 7           # sprayed area protected from new infections
  max_radius_mm: 8
  leaf_death_severity: 0.5
  initial_radius_mm: 1.0       # radius when a lesion becomes active
  neighbour_spread_share: 0.3  # share of new infections on a neighbouring leaf
  seeds: {per_plant: 2, day: 0}
  ```
- [x] **Step 4:** Implement `settings.py`, `leaves.py`, `model.py` (one `numpy.random.default_rng(seed)`; lesion area = π r², capped by leaf area).
- [x] **Step 5:** `uv run pytest -q`. Expected: all pass. Switch `oracle_edge` default source to `WorldModel` (A4.6 note): `run(..., source="world"|"replay", spray=True)`, CLI `--replay`, `--no-spray`; policy names `oracle`, `no_spray` (`.../replay` for replays). End-to-end tests `test_world_model_run_records_daily_state`, `test_no_spray_world_run`. Commit `feat(world_model): daily disease simulation`.

### Task A5.2: Headless season runner

**Files:**
- Create: `greenhouse-edge/py/world_model/__main__.py`, `greenhouse-edge/py/world_model/season.py`
- Test: `greenhouse-edge/tests/world_model/test_season.py`

**Interfaces:**
- Consumes: `WorldModel`, `RunStore`, `load_profile`.
- Produces: `season.run_season(profile: Profile, policy: str, seed: int, days: int, detection_rate: float = 1.0) -> Path` (returns the `run.sqlite` path). Policies: `no_spray` (hits always empty) and `oracle` (each `active` lesion is hit on the first day it is active, with probability `detection_rate`). CLI: `uv run -m world_model --profile dev_mac --policy oracle [--seed N] [--days N] [--detection-rate 0.8]`; `--days` defaults to `profile.season.days`; without `--seed` it runs every seed in `profile.season.seeds`, one `run.sqlite` each.

- [x] **Step 1:** Write tests: `test_no_spray_never_controls` (no `controlled` rows), `test_oracle_reduces_active_area` (same seed, 30 days: final active area for `oracle` < `no_spray`), `test_run_row_records_policy_and_settings`, `test_oracle_sprays_are_recorded_with_hits`, `test_detection_rate_zero_sprays_nothing`, `test_same_seed_same_season`. Headless runs are recorded as policy `oracle/headless` and `no_spray/headless`.
- [x] **Step 2:** Run, expect import errors. Implement. Run, expect pass.
- [x] **Step 3:** By hand: both CLI runs finish in under 10 s each. Commit `feat(world_model): headless season runner`.

### Task A5.3: Evaluator

**Files:**
- Create: `greenhouse-edge/py/evaluator/__init__.py`, `greenhouse-edge/py/evaluator/metrics.py`, `greenhouse-edge/py/evaluator/__main__.py`
- Modify: `greenhouse-edge/pyproject.toml` (add `py/evaluator`)
- Test: `greenhouse-edge/tests/evaluator/test_metrics.py`

**Interfaces:**
- Consumes: `RunStore.open`, `day_summary`, `query`.
- Produces: `metrics.audpc(days: Sequence[int], values: Sequence[float]) -> float` (trapezoid rule); `metrics.run_metrics(store: RunStore) -> dict` with keys `policy`, `seed`, `days`, `audpc_area_mm2`, `audpc_severity`, `final_severity_mean`, `leaves_dead`, `lesions_total`, `lesions_controlled_pct`, `time_to_treatment_days_mean`, `sprays`, `spray_seconds`, `wasted_sprays`, `detection_recall`, `detection_precision` (detection keys `None` for headless runs); `metrics.compare(runs: list[dict]) -> list[dict]` adds `audpc_reduction_vs_no_spray` when a `no_spray` run with the same seed is present.
- CLI: `uv run -m evaluator RUN_DIR [RUN_DIR ...]` prints a table and writes `report.csv` in the common parent folder.

- [x] **Step 1:** Write tests: `test_audpc_known_curve` (days `[0, 1, 2]`, values `[0, 2, 4]` → 4.0), `test_run_metrics_on_tiny_store` (hand-built 2-day store), `test_compare_adds_reduction` (no_spray AUDPC 100, oracle 40 → 0.6).
- [x] **Step 2:** Run, expect import errors. Implement. Run, expect pass.
- [x] **Step 3:** By hand: run A5.2 for both policies with seed 0, then the evaluator on both; `oracle` shows a positive `audpc_reduction_vs_no_spray`. Log the numbers. Commit `feat(evaluator): effectiveness metrics`. Tick Phase A.

## Phase B: the simulator

Unreal tasks are editor work: each step ends with a visible check instead of a unit test. C++ follows the Unreal coding standard and the skill. Commit after each step that changes assets (small commits; binaries do not merge).

### Task B1: Plant scene with leaf IDs

**Files (assets):** `Core/DA_PlantConfig`, `Maps/L_GreenhouseRow` (both made by the script below); later `Plants/SM_Stem_##`, `Plants/SM_Leaflet_##`, `Plants/M_Leaf`, `Plants/MI_Leaf_Healthy` when the real assets arrive
**Files (C++):** `Source/GreenhouseSim/Public/{PlantConfig,PlantIdentityComponent,TomatoPlant,LeafRegistryLibrary}.h`, `Private/{PlantIdentityComponent,TomatoPlant,LeafRegistryLibrary}.cpp`, automation test `Private/Tests/TomatoPlantTest.cpp`
**Files (script):** `greenhouse-sim/Content/Python/make_greenhouse_row.py`

**Interfaces:**
- Produces: `ATomatoPlant` (C++; a `BP_TomatoPlant` child can be added later for looks) with `UPlantIdentityComponent Identity` (`int32 PlantId`, `TArray<FLeafletInfo> Leaflets` with `LeafId`, `Name`, `Component`), `SetPlantId(int32)`, `RebuildPlant()`, `DescribeLeaflets()`. `LeafId = PlantId * LeafletsPerPlant + index + 1` (1..255, 0 = not a leaflet), written into the leaflet's Custom Stencil value. Leaflets are `UProceduralMeshComponent`s, UV 0..1 each, complex collision on.
- Produces: `ULeafRegistryLibrary::BuildLeafRegistry(World, Records, Error)` (rejects duplicate `PlantId`, duplicate `LeafId`, ids outside 1..255, an empty level), `ExportLeafRegistry(WorldContext, Path, Error, Count)` → `config/leaf_ids.json` with per leaflet `leaf_id`, `plant_id`, `name`, `area_mm2` (one side, measured on the mesh), `mm_per_uv` (= sqrt(area), one UV square per leaflet) and `neighbours` (leaf ids of the same plant whose meshes come within `NeighbourDistanceMm` = 30 mm); format as read by `LeafRegistry.load` (A5.1).

- [x] **Step B1.1:** Plant source. **Default: a placeholder plant**, built in C++ so B1 needs no hand-made assets: `ATomatoPlant` makes a stem (engine cylinder) and compound leaves (a rachis with 2 leaflet pairs and a terminal leaflet, 4 leaves × 5 = 20 leaflets, 137.5° apart from 25 % to 85 % of the height). Leaflets are curved, two-sided procedural meshes, 60 × 35 mm, UV 0..1. Shape values live in `UPlantConfig` (asset `Core/DA_PlantConfig`; class defaults `LeafletsPerPlant = 20`, `LeafletsPerLeaf = 5`, `PlantHeightCm = 80`, `RachisLengthCm = 14`, `NeighbourDistanceMm = 30`, `RandomSeed = 0`, optional stem mesh and materials). When the real tomato assets (the "Fig. 7" assets of the build plan) arrive, import them as FBX into `Plants/` and switch the references in `DA_PlantConfig`; log source and license. (Changed from a Blueprint construction script with static placeholder meshes: the mesh and level are now made without the editor. A first spiral layout gave no leaflet any neighbour within 30 mm, so spread could not jump leaflets; compound leaves give 2–4 neighbours each.)
- [ ] **Step B1.2 (real assets only; replaced by Task B1b, which keeps the procedural plant and adds real leaf outlines and textures, see [261224-2109-realistic-tomato-plant-plan.md](261224-2109-realistic-tomato-plant-plan.md)):** Split leaflets into separate static meshes (in Blender if needed: one object per leaflet, pivot at the petiole, UVs 0..1 per leaflet with no overlap; needed for B2 stamping). Names `SM_Leaflet_01..` and `SM_Stem_01..`. `ATomatoPlant` then places static mesh leaflets instead of procedural ones.
- [x] **Step B1.3:** `UPlantIdentityComponent` assigns leaf ids from the plant id (stable across reloads, instead of a level-wide counter) and sets `bRenderCustomDepth=true` and `CustomDepthStencilValue=LeafId` on each leaflet (an id above 255 gets stencil 0 and an error). Automation tests `GreenhouseSim.Plants.*` (4 tests: ids and stencils, deterministic rebuild, registry, bad ids rejected) pass.
- [x] **Step B1.4:** `make_greenhouse_row.py` creates `L_GreenhouseRow`: 5 plants 50 cm apart (`PlantId` 0..4), a 10 × 4 m floor, directional light + sky atmosphere + sky light (real-time capture) + height fog, Lumen from the project settings. Set as Editor Startup Map and Game Default Map in `DefaultEngine.ini`.
- [x] **Step B1.5:** Export: `ATomatoPlant` "Export Leaf Registry" button (Details panel, editor only) and the same call at the end of the script write `greenhouse-edge/config/leaf_ids.json`. 100 leaflets, so step B1.6 is not needed.
- [x] **Step B1.6 (only if > 255 leaflets):** Not needed (100 leaflets). If it is: replace the stencil-based ID with an ID-color capture (unlit material outputting `LeafId` as 16-bit color in a dedicated SceneCapture) and log the decision. Reopened by B1b (realistic plants have 120–200 leaflets each) and done in B1b.4 with two stencil passes instead of an ID-color capture.
- [x] **Step B1.7:** Check in the editor: a SceneCapture of Custom Stencil (post-process material in `Camera/M_PP_StencilView`) shows one distinct value per leaflet; sampled values match `leaf_ids.json`. Needs rendering, so it is done in the editor (or with the B3 camera rig readback). The stencil values themselves are already checked by the automation tests and the script. Result (2026-12-24): viewport Buffer Visualization → Custom Stencil on `L_GreenhouseRow` shows a distinct value on every leaflet and 0 on stems, rachises and floor. Pixel sampling against `leaf_ids.json` moves to B3 (capture readback); `M_PP_StencilView` is made there. Done in B3.5: the rig's stencil image matches `leaf_ids.json` on every sampled pixel.
- [x] **Step B1.8:** The export replaces the placeholder `leaf_ids.json`; `config/lesion_schedule.json` uses real `plant_id`/`leaf_id` values (lesion 2 moved to leaf 27 on plant 1; `test_schedule_matches_leaf_registry` checks it). `uv run pytest -q` (142 pass) and one headless season on the real registry (seed 0: no_spray AUDPC 106817, oracle 942, reduction 0.991). Commit.

**How to rebuild and test from the command line** (repo root, editor closed):
- Build: `"/Users/Shared/Epic Games/UE_5.9/Engine/Build/BatchFiles/Mac/Build.sh" GreenhouseSimEditor Mac Development -project="$PWD/greenhouse-sim/GreenhouseSim.uproject" -waitmutex`
- Level + registry: `"/Users/Shared/Epic Games/UE_5.9/Engine/Binaries/Mac/UnrealEditor-Cmd" "$PWD/greenhouse-sim/GreenhouseSim.uproject" -run=pythonscript -script="$PWD/greenhouse-sim/Content/Python/make_greenhouse_row.py" -unattended -nullrhi -nosplash -nosound` (script messages go to `~/Library/Logs/Unreal Engine/GreenhouseSimEditor/GreenhouseSim.log`)
- Automation tests: same binary with `-game -ExecCmds="Automation RunTests GreenhouseSim; Quit" -unattended -nullrhi -nosplash -nosound -stdout`, then look for `Test Completed. Result={Success}`. Running them in the full editor from the command line does not work on 5.9.0: `-unattended -nullrhi` crashes in editor init (`Null assigned to TNotNull`), and without those flags the editor waits after init. Inside the editor use Tools → Session Frontend → Automation.

### Task B2: Lesion system

**Files:** `greenhouse-edge/tools/make_lesion_stamps.py`, `greenhouse-edge/tests/tools/test_make_lesion_stamps.py`; assets `Lesions/T_LesionStamp_##_A`, `Plants/M_Leaf` (made by `Content/Python/make_lesion_assets.py`); C++ `Source/GreenhouseSim/Public/{LesionTypes,LesionManager}.h`, `Private/LesionManager.cpp`; tests `Private/Tests/{LesionManagerTest,LesionRenderTest}.cpp`, shared `Private/Tests/SimTestWorld.h`

**Interfaces:**
- Consumes: `LeafId` per leaflet and `ATomatoPlant::LeafletWorldPoint(LeafId, Uv, Point, Normal)`, `LeafletSizeMm()` (B1); `DayStateMsg` JSON shape (A3).
- Produces: `ALesionManager::ApplyDayState(const FDayStateMsg&)` (redraws every leaflet; `latent` skipped; `controlled` drawn with `ControlledTint`); `ComputeGroundTruth(const FGroundTruthView&, Ignore)` and `ComputeGroundTruth(const USceneCaptureComponent2D*, Ignore) -> TArray<FLesionGT>` (`Box` x_min, y_min, x_max, y_max in pixels, `SizePx`); `FGroundTruthView::Project` (Unreal camera X forward, Y right, Z up; pixel (0, 0) top-left; horizontal FOV); `LoadScheduleDay(Path, SimDay, Out, Error)`. C++ `FLesionState`/`FDayStateMsg`/`FLesionGT`/`ELesionStage` live in `LesionTypes.h` for now and move to SimBridge in B5.

- [x] **Step B2.1:** `tools/make_lesion_stamps.py` (CLI: `--plantseg DIR --split train --out DIR --count N --size 128`, defaults from `profile.data`: `plantseg_dir = data/plantseg`, `lesion_stamps_dir = data/lesion_stamps`) cuts one RGBA stamp per 4-connected lesion region of the **training** masks only (PlantSeg layout `images/<split>/`, `annotations/<split>/`, mask > 0 = lesion), writes `lesion_stamp_###.png` + `stamps.json`. `--synthetic N` writes procedural stamps (lobed brown blotch, darker ring, faint yellow halo, soft alpha); 30 written to `data/lesion_stamps/`; replace them with PlantSeg stamps before B4. **Size rule:** the opaque blotch spans `OPAQUE_FRACTION = 0.72` of the stamp width along its longest side, centred, so Unreal draws a lesion of radius r as a stamp 2r/0.72 wide. Tests: `test_refuses_non_train_split`, `test_crop_alpha_matches_mask`, `test_stamps_resized_to_square`, `test_synthetic_stamps_have_alpha`, `test_cli_synthetic_uses_profile_default`, `test_missing_dataset_is_a_clear_error`; `tools/` added to the pytest path.
- [x] **Step B2.2:** `make_lesion_assets.py` imports `data/lesion_stamps/lesion_stamp_###.png` as `Lesions/T_LesionStamp_##_A` (sRGB, no mips, clamp); 30 synthetic stamps imported. `make_greenhouse_row.py` gives the level's `LesionManager` all `T_LesionStamp_*` and `ScheduleDay = 2`.
- [x] **Step B2.3:** `Plants/M_Leaf` (two-sided): base color = lerp(`LeafColor`, `LesionRT`.rgb, `LesionRT`.a × `LesionAmount`), set as `DA_PlantConfig.LeafletMaterial`. Stamping uses Canvas `DrawTexture` into each leaflet's render target instead of an `M_LesionStamp` material (simpler; per-axis size keeps lesions round on the leaf). Under `-nullrhi` the script saves `M_Leaf` uncompiled; the editor compiles it on first open.
- [x] **Step B2.4:** `ALesionManager` creates one 512 × 512 render target per leaflet with visible lesions, draws stamp `LesionId % N` (flipped by id), width 2r / 0.72 in mm per leaflet axis. `LoadScheduleDay` reads `lesion_schedule.json` (a day not listed reuses the last listed one). Editor buttons **Show Schedule Day** / **Clear Lesions**; `bApplyScheduleOnBeginPlay` shows `ScheduleDay` on Play.
- [x] **Step B2.5:** Ground truth is geometric instead of a lesion-ID capture: 25 sample points on each visible lesion's disc (centre, half radius, edge) are projected into the camera; a line trace (simple collision, `ECC_Visibility`; leaflets use their triangles as simple collision) drops occluded points; box = visible points (clipped to the image), `size_px` = projected outline area × visible fraction. Works headless, so occlusion is unit-tested. Known limits: the disc ignores the stamp's lobes (box can be slightly loose); a body moved this frame may join scene queries one physics step late (watch in B6); real (static mesh) leaflets need a UV lookup instead of the placeholder formula (B1.2).
- [x] **Step B2.6:** Check: automation test `GreenhouseSim.Lesions.RenderCheck` (needs a renderer: run with `-RenderOffscreen` instead of `-nullrhi`) draws an active and a controlled lesion on leaflet 20 with the real stamps and `M_Leaf`, checks the render target, captures base color 20 cm away, and compares the GT box with the lesion pixels (IoU > 0.6, `size_px` within 0.6–1.6×). Passed; images in `greenhouse-sim/Saved/LesionRenderCheck/` (capture, leaflet render target, gt.txt): both lesions boxed tightly. Headless tests `GreenhouseSim.Lesions.*` cover schedule loading, stamping bookkeeping, projection, ground truth (visible, latent skipped, out of view, occluded, ignored occluder, controlled).
- [x] **Step B2.7:** Commit.

**Rebuild the lesion assets** (repo root, editor closed): `uv run python tools/make_lesion_stamps.py --synthetic 30` (in `greenhouse-edge/`), then the `-run=pythonscript` command from B1 with `make_lesion_assets.py`, then (since B1b.7) `make_plant_assets.py` after `uv run python tools/make_leaflet_textures.py --generate 12`, then `make_greenhouse_row.py`. Render check: `UnrealEditor-Cmd greenhouse-sim/GreenhouseSim.uproject -game -ExecCmds="Automation RunTests GreenhouseSim.Lesions.RenderCheck; Quit" -unattended -RenderOffscreen -windowed -ResX=640 -ResY=360 -nosound -stdout`.

### Task B3: Simulated D435if

**Files:** C++ `Source/GreenhouseSim/{Public,Private}/SimFrame.{h,cpp}` (`FSimIntrinsics`, `SimFrame::` conversions), `DepthNoise.{h,cpp}`, `SimCameraRig.{h,cpp}`, `GreenhouseGameMode.{h,cpp}`; automation tests `Private/Tests/{SimFrameTest,DepthNoiseTest,SimCameraRigTest}.cpp`; editor script `Content/Python/make_camera_assets.py` → `Camera/M_PP_StencilView`. No `Camera/BP_D435Rig`: the C++ actor is placed directly (`D435Rig` in `L_GreenhouseRow`, added by `make_greenhouse_row.py`).

**Interfaces:**
- Produces: `ASimCameraRig` with RGB (`SCS_FinalColorLDR`, fixed exposure `ExposureEv100` = 1.0), depth (`SCS_SceneDepth` → `uint16` mm) and stencil (`SCS_FinalColorHDR` + `M_PP_StencilView` → leaf id) `USceneCaptureComponent2D`s on one transform, so depth and stencil are aligned to RGB. `CaptureFrame(int32 FrameId) -> FSimCapture` (`TArray<uint8> Rgb` H·W·3 RGB order, `TArray<uint16> DepthMm`, `TArray<uint8> Stencil` (empty if not valid), `FSimIntrinsics RgbK, DepthK`, `FTransform OpticalPose` in the ROS world, `FTransform UnrealPose` for ground truth, `CaptureMs`). Readback is synchronous (`FlushRenderingCommands` + `ReadPixels`): about 15 ms for 848×480 on the M5 Pro, and B5's lockstep blocks per frame anyway; switch to `FRHIGPUTextureReadback` only if B5 needs the time. Defaults match `dev_mac.yaml` (HFOV 69°, 848×480 → VFOV 42.5°, depth noise on); SimBridge passes profile values in B5.
- Produces: `SimFrame::UnrealToRosPosition`, `UnrealToRosDirection`, `UnrealToRos(const FTransform&)` (body frame), `UnrealCameraToRosOptical(const FTransform&)` (cm → m, left-handed → REP 103, camera → optical frame z forward, x right, y down). `FSimIntrinsics::FromHorizontalFov`, `BackProject(u, v, depth_m)` (pixel-corner origin, as in `FGroundTruthView::Project`).
- Produces: `FDepthNoiseSettings` / `FDepthNoise::Apply` (D435 at 848×480: σ = z²·0.08 / (focal·50 mm) with an 87° stereo HFOV, 0 below 195 mm, holes from 70° grazing growing linearly to all at 90°, seeded per frame).

- [x] **Step B3.1:** Write the `UnrealToRos` conversion and an automation test with known poses (Unreal +X forward 100 cm → ROS x = 1.0 m; Unreal +Y 100 cm (right) → ROS y = −1.0 m; camera looking along Unreal +X → optical z along ROS +x). Tests `GreenhouseSim.Camera.{UnrealToRosKnownPoses, UnrealToRosRoundTrip, Intrinsics}`: known poses, yaw 90° → optical z along ROS −y, 200 random poses round-trip within 1e-14 m, right-handed unit quaternions, back-projection inverts the ground-truth projection.
- [x] **Step B3.2:** Build `ASimCameraRig`: RGB capture (`SCS_FinalColorLDR`), depth capture (`SCS_SceneDepth`, converted to mm, `uint16`, 0 beyond 10 m). Temporal AA, motion blur and screen percentage off on all captures (one-shot captures, no upscale blur). Tests `DepthCmToMm`, `RigDefaults` (headless) and `LevelView` (with `-game`, on the `D435Rig` in `L_GreenhouseRow`: mean luma 66, 0% saturated).
- [x] **Step B3.3:** Depth noise model (D435-like: σ grows with z², random holes at grazing angles), switchable. Tests `DepthNoiseSigma` (σ 0.94 / 3.59 / 14.3 mm at 0.5 / 1 / 2 m, within 1% of the model, no bias), `DepthNoiseHoles` (0% holes at 0° and 30°, 51.8% at 80°; below min range → 0), `DepthNoiseSwitchAndSeed`.
- [x] **Step B3.4:** Check: noise off, back-project the center pixel of a known leaflet → within 3 mm of the mesh point (log the number). Test `BackProjection` (camera 30 cm from leaflet 20, mesh point from a line trace through the same pixel): centre 0.09 mm, 81 pixels median 0.17 mm, worst 0.48 mm; 0 of 5607 empty-ray pixels have depth.
- [x] **Step B3.5 (B1.7 pixel check):** Stencil image: `M_PP_StencilView` (post process, replaces the tonemapper) writes CustomStencil / 255 where the leaflet is the nearest surface (custom depth ≤ scene depth + 0.5 cm; the custom depth pass draws leaflets alone, so stems would otherwise not hide them). Test `StencilMatchesLeafRegistry` (two plants, every 4th pixel traced, ids looked up in `leaf_ids.json` by plant and name): 25440/25440 samples match, 1050/1050 on leaflets, 39 leaf ids seen; `StencilToIds` (headless) checks the decoder rejects anything that is not k/255 on equal channels.
- [x] **Step B3.6:** Commit.

**Run the B3 tests** (repo root, editor closed): after building, `UnrealEditor-Cmd greenhouse-sim/GreenhouseSim.uproject -game -ExecCmds="Automation RunTests GreenhouseSim.Camera; Quit" -unattended -RenderOffscreen -windowed -ResX=640 -ResY=360 -nosound -stdout`. With `-nullrhi` the render tests skip themselves. Images for a look: `greenhouse-sim/Saved/CameraRigCheck/{rgb,depth,stencil}.png`, `Level/`, `StencilScene/`. Rebuild the stencil material with the B1 `-run=pythonscript` command and `make_camera_assets.py`.

**Found on the way (engine behaviour to keep in mind):**
- A scene capture applies post-process materials only with `bAlwaysPersistRenderingState` (no view state otherwise; `UMaterialInterface::OverrideBlendableSettings` returns early).
- Uncooked runs compile a material's shaders on first use and draw the default post-process material (scene colour) until then. The rig renders the stencil once and waits for the shader compiler before its first stencil frame, and drops (with a warning) any stencil frame that is not an id image.
- In `-game` the engine's default game mode spawns `DefaultPawn` (a 35 cm sphere) at the origin, which showed up in frames; `AGreenhouseGameMode` (spectator pawn, no mesh) is now `GlobalDefaultGameMode`.
- Lighting fix (after B3): leaflet undersides rendered nearly black (median leaflet luma 15, darkest tenth 0). Not Lumen and not the sky light settings (GI method, sky intensity and lower-hemisphere color changed nothing in captures). Fixed with a shadowless 2 lux `FloorBounce` light from below (floor reflection) in `make_greenhouse_row.py` and Two Sided Foliage shading on `M_Leaf` (`LeafTransmission`, none through lesions) in `make_lesion_assets.py`: darkest tenth 48, median 87, brightest tenth 132, nothing saturated. `LevelView` now checks these.
- Repeat captures of the same view differ by about 1.3 grey levels on average (engine per-frame noise, up to ~50 on a few edge pixels); the tonemapper grain setting is not the cause. Ground truth, depth and stencil are deterministic; `LevelView` checks the RGB difference stays below 2.

### Task B4: Offline transfer check

**Files:** `greenhouse-edge/tools/export_onnx.py`, `greenhouse-edge/tools/run_offline_detector.py`; frames come from an `ASimCameraRig` "save to disk" button writing `greenhouse-edge/samples/sim_frames/frame_000001.png` + `frame_000001.json` (GT).

- [ ] **Step B4.1:** Put the D-FINE-N 640 weights in `greenhouse-edge/models/` (git-ignored; path set by `profile.data.detector_onnx`, default `models/dfine_n_640.onnx`). `export_onnx.py` → that path, static 640×640. B4 is the only task that needs the weights and the real PlantSeg data; skip it and continue with B5 if they are not there yet.
- [ ] **Step B4.2:** Check the export: on 20 PlantSeg validation images, ONNX boxes match PyTorch boxes (IoU > 0.95 for matched boxes).
- [ ] **Step B4.3:** Add the save-to-disk button to `ASimCameraRig`; save 20 frames with GT from `L_GreenhouseRow`.
- [ ] **Step B4.4:** `run_offline_detector.py --frames samples/sim_frames --model models/dfine_n_640.onnx` (ONNX Runtime, CoreML provider, 2 tiles) prints small-lesion recall next to the real-data number. Log both. This is a first signal only; repeat on TensorRT in phase D.

### Task B5: SimBridge plugin and lockstep

**Files:**
- Create: `Plugins/SimBridge/SimBridge.uplugin`; `Source/SimBridge/SimBridge.Build.cs`; `Source/SimBridge/Public/ProtocolMessages.h` (USTRUCTs mirroring `messages.py`, grouped in one header on purpose), `Public/ProtocolCodec.h`, `Private/ProtocolCodec.cpp`, `Public/SimBridgeLink.h`, `Public/SimLockstep.h`, `Public/SimBridgeSettings.h`, `Private/SimBridgeLink.cpp`, `Private/SimLockstep.cpp`, `Private/MsgPack.{h,cpp}`, `Private/SimBridgeModule.cpp`, `Private/Tests/ProtocolCodecTest.cpp`, `Private/Tests/SimLockstepTest.cpp`
- Create (game module): `SimLockstepSubsystem.{h,cpp}`, `SimMessageBuilder.{h,cpp}`, `SimDebugHUD.{h,cpp}`, `Private/Tests/SimMessageBuilderTest.cpp`, `Private/Tests/SimDebugHUDTest.cpp`
- Create: `Source/ThirdParty/zmq/{include,lib/Mac}/`, `Source/ThirdParty/zmq/zmq.Build.cs`, `Source/ThirdParty/zmq/build_mac.sh`; `Source/SimBridge/Private/MsgPack.{h,cpp}` (own msgpack subset, replaces msgpack-cxx), `Private/SimBridgeModule.cpp`
- Create: `greenhouse-edge/tools/write_protocol_golden.py`, `greenhouse-edge/tests/protocol/golden/*.bin`, `greenhouse-edge/tests/protocol/test_golden.py`
- Modify: move `FDayStateMsg`/`FLesionGT` from B2 into `ProtocolMessages.h` (done: `LesionTypes.h` deleted, game module depends on `SimBridge`)

**Interfaces:**
- Consumes: `ASimCameraRig::CaptureFrame` (B3), `ALesionManager` (B2), profile endpoints.
- Produces: `FProtocolCodec::Encode(const FFrameMsg&) -> TArray<TArray<uint8>>` (one overload per message) and `FProtocolCodec::Decode(const TArray<TArray<uint8>>&, FProtocolMessage& Out) -> bool` (`FProtocolMessage` = variant over the 7 structs; `false` + log on any check the Python decoder rejects). `FSimBridgeLink::Bind(SimToEdge, EdgeToSim, Error) -> TUniquePtr`, `Send(const FProtocolMessage&) -> bool`, `Receive(FProtocolMessage&, TimeoutS) -> bool` (receive thread queues decoded messages). `FSimLockstep(Link, FCallbacks{MakeFrame, OnCommand, OnDayState, OnDetections}, AckTimeoutS)::Step() -> EStep {WaitingForEdge, Acked, TimedOut, NoFrame}` (resend on timeout; getters for frame id, day, acks, resends, last detections and ground truth). Game module: `USimLockstepSubsystem` (`UTickableWorldSubsystem`; `GetLockstep()`, `GetRig()`, `GetStatus()`, `OnDetections`), `FSimMessageBuilder::MakeFrame(const FSimCapture&, SimDay, SimTimeS)` / `MakeGroundTruth(const FSimCapture&, TArray<FLesionGT>)`.

- [x] **Step B5.1:** Golden files: `write_protocol_golden.py` writes one encoded sample per message type to `tests/protocol/golden/<type>.bin` (parts length-prefixed); `test_golden.py` checks the files decode and equal a fresh encode (fails if the schema changes without regenerating). Also checks the headers use only the msgpack forms the C++ writer emits, and that truncated files are rejected. `*.bin` marked binary in `.gitattributes`.
- [x] **Step B5.2:** Package libzmq. *Changed from the original plan:* Homebrew's dylib links libsodium and targets macOS 26 (UE 5.9 targets 14.0), so `build_mac.sh` builds zeromq 4.3.5 from the sha256-checked release tarball as a static universal `lib/Mac/libzmq.a` (arm64 + x86_64, macOS 14.0, no libsodium/CURVE), plus `include/zmq.h` and `LICENSE` (MPL-2.0). No `RuntimeDependencies` needed. cppzmq and msgpack-cxx need C++ exceptions (off in Unreal), so SimBridge uses the zmq C API and its own msgpack subset (`MsgPack.{h,cpp}`). Check: `git check-attr filter` on `libzmq.a` prints `lfs`; `SimBridge.Zmq.Version` reports 4.3.5 and sends a message over inproc PUSH/PULL.
- [x] **Step B5.3:** Write `ProtocolMessages.h` and `ProtocolCodec`; automation test `SimBridge.Protocol.Golden` decodes every golden file and re-encodes it byte-identical. Run: Tools → Session Frontend → Automation → `SimBridge`. Expected: pass. Also `SimBridge.Protocol.GoldenValues` (decoded values) and `SimBridge.Protocol.Reject` (wrong version, missing or mistyped field, unknown type, 3 parts, truncated or trailing header bytes, wrong blob sizes, non-unit quaternion, spray without duration, inverted box).
- [x] **Step B5.4:** Link and settings. *Built as:* `FSimBridgeLink` (plugin; `Public/SimBridgeLink.h`) binds PUSH/PULL with LINGER 0, SNDHWM 100, SNDTIMEO 1000 (same as `transport.py`); a receive thread (`FRunnable`) owns the PULL socket and queues decoded messages, bad ones are logged and counted. Endpoints and timeout are `USimBridgeSettings` (`UDeveloperSettings`, Project Settings → Plugins → SimBridge), stored in `Config/DefaultGame.ini` `[/Script/SimBridge.SimBridgeSettings]` (`SimToEdgeBind="tcp://*:5555"`, `EdgeToSimBind="tcp://*:5556"`, `AckTimeoutS=5.0`, `FixedFrameRate=30.0`; values quoted because an unquoted `//` starts an ini comment). `-NoSimBridge` turns it off. Tests: `SimBridge.Link.Loopback` (real ports, decode errors dropped and counted, bind conflict reported), `SimBridge.Link.SendWithoutEdge` (send fails after 1 s).
- [x] **Step B5.5:** Lockstep: each tick in Play, capture → send Frame + GT → wait for ack (game thread blocks up to the timeout, then resends and logs). Fixed time step 1/30 s. *Built as:* `FSimLockstep` (plugin, transport only, callbacks for frame/commands/day states) driven by `USimLockstepSubsystem` (game module, `UTickableWorldSubsystem`) in levels with an `ASimCameraRig` and an `ALesionManager`; `FSimMessageBuilder` turns an `FSimCapture` into `FFrameMsg`/`FGroundTruthMsg`. It does not block before the first day_state; the fixed step starts with it. Commands are answered `ok=false`, "spraying is not simulated yet" until B6. `-SimBridgeQuitAfter=N` quits after N acked frames, `-SimBridgeShot` also saves `Saved/Screenshots/SimBridge_frame_<id>.png`. Tests: `SimBridge.Lockstep.FakeEdge` (edge thread: dropped frame resent once, command result, day change reaches the next frame), `GreenhouseSim.Bridge.{MessageBuilder, LevelLink, LevelFrame}` (LevelFrame: line traces agree with the depth image on all sampled leaf pixels; probe lesions on visible leaflets come out in the ground truth).
- [x] **Step B5.6:** Debug overlay draws `DetectionsMsg` boxes on the camera view. *Built as* C++ `ASimDebugHUD` (the game mode's HUD) instead of `UI/WBP_DebugOverlay`: the rig's RGB view in a corner, detections green with score, ground truth yellow, status line (frame, day, acks, resends); `sim.DebugOverlay 0` hides it. Test `GreenhouseSim.Bridge.DebugOverlay`; checked on a screenshot at frame 259 (one lesion, detection on its ground truth).
- [x] **Step B5.7:** Check with `uv run -m oracle_edge --profile dev_mac`: boxes appear in the editor in lockstep; the `frame` table in `runs/dev_mac/<ts>/run.sqlite` grows; kill and restart the oracle → the editor logs a timeout, resends, continues, does not hang. *Checked headless* (`-game -RenderOffscreen` on `L_GreenhouseRow` with `oracle_edge`): 300 frames acked, 0 resends, about 23 frames/s; `run.sqlite` has 300 frames over days 0–14, 160 ground-truth lesions and 160 detections from frame 180 (the seeded lesions are 1–2.5 mm and mostly hidden or off view before that), 2 sprays answered `ok=false`. Edge killed with `kill -9` after frame 3 and restarted 8 s later: the sim logged two timeouts, resent frame 4, and the new oracle acked the remaining 146 frames. Opening it in the editor (Play) is the same code path.
- [ ] **Step B5.8:** A teammate on Windows/Linux runs `build_windows.ps1` / `build_linux.sh` (in `ThirdParty/zmq/`, added 2026-12-31, untested), commits `lib/Win64/libzmq.lib` / `lib/Linux/libzmq.a`, and opens the project following the README. Log the result.
- [x] **Step B5.9:** Commit. (B5.1–B5.7 committed; B5.8 needs a teammate and is logged when it happens.)

### Task B1b: Realistic tomato plant

Plan and reasons: [261224-2109-realistic-tomato-plant-plan.md](261224-2109-realistic-tomato-plant-plan.md). Keeps the procedural `ATomatoPlant` (ids, UVs, lesions and ground truth keep working). Real looks come from generated leaflets (photos optional later) and botanical shape rules.

**Files:** tool `greenhouse-edge/tools/make_leaflet_textures.py` + `tests/tools/test_make_leaflet_textures.py`, data `greenhouse-edge/data/leaflet_scans/` (git-ignored inputs) → `greenhouse-edge/data/leaflets/` (`leaflet_##.png` front/back, `leaflets.json` outlines in UV + size in mm); assets `Plants/T_Leaflet_##_D`, `Plants/T_Leaflet_##_N`, `Plants/M_Leaf` (updated), `Plants/M_Stem`, `Plants/M_Fruit` (made by `Content/Python/make_plant_assets.py`); C++ `Source/GreenhouseSim/{Public,Private}/LeafletMesh.{h,cpp}` (`FLeafletMesh`), `TomatoPlant.{h,cpp}` and `PlantConfig.h` (updated); tests `Private/Tests/LeafletMeshTest.cpp`, `TomatoPlantTest.cpp` (updated); protocol v3 in `greenhouse-edge/py/protocol/` + `docs/protocol-spec.md` + golden files; `py/world_model/leaves.py`, `model.py` (outline-aware UVs).

**Interfaces:**
- Produces: `FLeafletMesh::Build(const FLeafletShape& Outline, const FLeafletBend& Bend, int32 Seed) -> FLeafletMeshData` (vertices, triangles, normals, UVs = flat outline coordinates in 0..1, `SizeMm` per axis, `AreaMm2`); `FLeafletMeshData::PointAtUv(FVector2D Uv, FVector& Point, FVector& Normal) -> bool` (false outside the outline).
- Produces: `ATomatoPlant` with stem, petioles, rachises, leaflets, trusses (fruit/flowers id 0) from `UPlantConfig` botanical values (plan 3.3); `LeafId = PlantId * MaxLeafletsPerPlant + index + 1`, `MaxLeafletsPerPlant = 400`; `LeafletWorldPoint` via `PointAtUv`; `LeafletSizeMm(LeafId)` per leaflet.
- Produces: `leaf_ids.json` per leaflet `mm_per_u`, `mm_per_v`, `outline` (UV polygon), `area_mm2` = outline area; protocol v3 stencil `uint16` (`SCHEMA_VERSION = 3`).

- [ ] **Step B1b.1 (optional, does not block):** Inputs. From the user, when available: 20–30 healthy leaflets scanned or photographed flat (front and back, ruler in view) and 4–6 reference photos of a real row from the robot camera's height (about 45 cm up, 50 cm away). Optional: generate a Helios/PyHelios tomato (indeterminate), compare its leaf count, leaflet sizes and silhouette with plan 3.3, and log the numbers kept. Without them the generated leaflets of B1b.2 are used.
- [x] **Step B1b.2:** `tools/make_leaflet_textures.py --generate N [--seed S] [--size 1024] [--out DIR]` (default folder: new profile setting `data.leaflets_dir` = `data/leaflets`, git-ignored). Writes `leaflet_##_front.png` / `_back.png` (RGBA, alpha = leaflet, 2× supersampled edge, colour outside the leaflet = leaflet mean so mips have no dark fringe), `leaflet_##_normal.png` (DirectX/Unreal convention, vein relief and puckering between veins) and `leaflets.json` (per leaflet: `outline` 160 points in Unreal UV, tip at the top `v = margin`, base at the bottom; `tip_uv`, `base_uv`, `margin` = 1/64, `width_to_length`, `area_uv`, `translucency_rgb`). Textures are size × size/2 (v × u); a leaflet L mm long uses `mm_per_v = L / (1 − 2·margin)`, `mm_per_u = L · width_to_length / (1 − 2·margin)`. Each leaflet is seeded by (seed, index), so it does not change with the count. **Healthy-leaf check** `lesion_like_regions` (rule changed from the plan's "darker than 0.7 × local median", which misses brown and yellow spots that are lighter than the leaf): a connected patch darker than 0.75 × the local mean (24 px window) or not green (red ≥ 0.9 × green), larger than 0.05 % of the leaflet (about 160 px, a 0.8 mm spot on a 60 mm leaflet), is rejected; the generator refuses to write a leaflet that fails. 12 generated leaflets: not one odd pixel. 11 tests: same seed gives the same bytes, a leaflet does not depend on the count, simple polygon inside 0..1 touching the margins, alpha area = outline area (within 2 %), front darker than back and green, index lists every file, 12 leaflets pass the check, the check catches a 1 mm synthetic lesion stamp and a dark squiggle, CLI uses the profile folder, CLI needs `--generate` and a power-of-two size. 181 Python tests pass. Photo mode moves to B1b.1 (built when photos exist).
- [x] **Step B1b.3:** `FLeafletMesh::Build(FLeafletShape, FLeafletBend, Seed) -> FLeafletMeshData` in `LeafletMesh.{h,cpp}` (plain C++, no UObject). Triangulation in rows instead of outline + interior points: one row at the height of every outline vertex, each with a vertex on the midrib and, every other row, extra vertices every 8 mm towards the edge; neighbouring rows are zipped per half. The outline is kept exactly, and the midrib is a mesh edge, so the fold is clean. Needs an outline that is monotone in v on each side, as generated outlines are; a notch that folds back gets filled. Local frame (cm): base at the origin, +X to the tip, +Y towards larger u, +Z the upper side, same winding as the placeholder leaflets. `FLeafletBend` defaults: fold 12°, arch 3 mm, tip droop 5 mm, edge wave 0.8 mm × 3, twist 6°. The plan's first wave (1.2 mm × 4) stretched the surface 8 %; lesion sizes assume a leaflet bends without stretching, so the defaults were softened and a test keeps the stretch ≤ 6 %. Seed sets the edge-wave phases. `PointAtUv` (barycentric in UV) and `SurfaceAreaMm2`. `FLeafletShape::ParseJson` reads `leaflets.json`; `MmPerU`, `MmPerV`, `AreaMm2`. Triangle budget raised from 150–400 to 150–700, because the rows give about 400. Tests `GreenhouseSim.Plants.LeafletMesh.{Flat, Winding, Bend, Seed, PointAtUv, Json, GeneratedFile}`:
  - flat: 400 triangles, area = outline area (1281.2 mm²), every outline point is a vertex; base at the origin, tip at +X;
  - no flipped or degenerate triangles, all faces up;
  - fold, arch and droop heights exact; same seed gives the same mesh;
  - vertex round trip through `PointAtUv` 0.000 mm; corner of the UV square is not leaf;
  - JSON fields and errors;
  - on the 12 generated leaflets (skipped if not generated): 388–412 triangles, area error 0 %, stretch at most 1.051; OBJs in `Saved/LeafletMeshCheck/`.

  Found on the way: Unreal's `PI` is a float, a little above π, so `sin(PI)` < 0 (use `UE_DOUBLE_PI`). Once `SimLockstepTest.cpp` was committed, the unity build merged it with `ProtocolCodecTest.cpp` and both defined `TestFlags` (renamed `LockstepTestFlags`). 39/39 Unreal tests pass, headless and with Metal.
- [x] **Step B1b.4:** Protocol v3 (B1.6): `GroundTruthMsg.stencil` is `uint16` little-endian (`STENCIL_DTYPE = "<u2"`, C++ `TArray<uint16>`), `SCHEMA_VERSION = 3` (Python and SimBridge), `protocol-spec.md` (version history), 9 golden files rewritten (golden stencil values up to 62813), `LeafRegistry` accepts 1..65535. Unreal: `UPlantIdentityComponent::MaxLeafId = 65535`. A leaflet's Custom Stencil holds its id's low byte. `ASimCameraRig::CaptureFrame` makes a second stencil pass, into `StencilHighTarget`, only when some leaf id in the world is above 255: `SetStencilByteInWorld(World, 1)`, capture, back to 0. This is cheap because `SetCustomDepthStencilValue` in 5.9 updates the proxy by a render command, in order with captures, with no proxy rebuild. `CombineStencilBytes` merges the two passes; `PlantConfig.LeafletsPerPlant` clamp raised to 400. **Bug found:** the stencil targets were half float, whose steps near 1.0 are 0.125 of an id, so ids 201–255 failed the decoder's 0.1 tolerance (id 251 read 250.89). Earlier scenes never had ids above 100. Both targets are now RGBA32f. Tests:
  - Python: uint16 little-endian bytes, uint8 stencil rejected, ids above 255 round trip, version 3, registry range; 184 pass.
  - C++ codec: golden stencil values, 2 bytes per pixel little-endian, odd and uint8-sized blobs rejected.
  - `GreenhouseSim.Plants.StencilBytes`: bytes of 256 and 65535, switching and restoring on two plants.
  - Registry: ids above 255 accepted, above 65535 rejected.
  - `StencilToIds`: combining the two passes.
  - New render test `GreenhouseSim.Camera.StencilIdsAbove255`: plants 12 and 13 (ids 241–280) give 25440/25440 samples and 1069/1069 leaflet pixels, 40 ids. Two passes take 30.5 ms, against about 16 ms for one; leaflets are back on their low byte afterwards.

  41/41 Unreal tests pass, headless and with Metal. End to end with the oracle: 100 + 3 × 30 frames acked, about 27 frames/s. Once, frame 0 needed one resend: the edge was already waiting while the engine was still starting (tick 0). The resend recovered it; it was not seen in 3 more runs, so it is logged rather than fixed.
- [x] **Step B1b.5:** Plant structure in `ATomatoPlant` (plan 3.3): tapered zigzag stem, 15–18 leaves on a spiral, compound leaves with petiole, drooping rachis, 3–4 leaflet pairs + terminal + intercalary leaflets, age-dependent size, colour and droop, a truss every 3 leaves, string support; seeded per `PlantId`. `make_greenhouse_row.py` rebuilds the level; `leaf_ids.json` exported with the new fields. Tests: ids unique and stable over a rebuild, every leaflet has a section and a stencil, leaflet count per plant ≤ `MaxLeafletsPerPlant`, neighbours found for most leaflets.
  - Built as: `ATomatoPlant` rewritten. `UPlantConfig` holds the plan 3.3 values (16 leaves, 8 cm internode, 42 cm leaves, 3–4 pairs, intercalary chance 0.6, terminal leaflet 100 mm, rise 55°→25° and droop 25°→60° from young to old, truss every 3 leaves with 4–7 fruits) and `LeafletOutlines`, which `make_greenhouse_row.py` copies from `leaflets.json` (8 built-in `FLeafletShape::Generated` outlines when that file is missing).
  - Stem, rachises, leaflet stalks and fruit stalks are 6-sided tubes in one procedural mesh (`Stem`, collision on). Fruits are engine spheres tinted green→red from the bottom up. A support string is added per plant. Fruits and string block traces, have no custom depth and get id 0.
  - Each leaflet is an `FLeafletMesh` (two sections, front and back). `Placements` (saved) holds outline, length, bend and seed, so game worlds rebuild the mesh data lazily without re-running the layout.
  - `LeafId = PlantId * 400 + index + 1` (`UPlantIdentityComponent::MaxLeafletsPerPlant`; more leaflets are cut with an error). About 195 leaflets per plant, 972 in the level.
  - `LeafletWorldPoint` uses the bent mesh and returns false off the outline. `LeafletMmPerUv(LeafId)` replaces `LeafletSizeMm()`, and `LesionManager` uses it per leaflet. The registry adds `mm_per_u`, `mm_per_v`, `outline` and a top-level `outlines` list.
  - Level: camera moved into the aisle at (0, −85, 70) cm, since leaves now reach about 42 cm. Floor bounce 2.0 → 2.5 lux (the darkest 10 % of leaflet pixels were at the 35 luma limit). `lesion_schedule.json` moved to visible leaflets 865, 474 and 855 (the B1b.6 schedule item is done here).
  - Fixes found on the way:
    - `M_PP_StencilView` now uses a hard depth step (ceil). Where a stalk meets a leaflet the depths nearly match, and the soft step gave fractional ids, which dropped the whole stencil frame.
    - Rebuilt components no longer replace same-named objects still being released.
    - LesionManager no longer parents a MID on a MID.
  - Left for later: young-leaf colour (B1b.7 materials) and flowers at the head (B1b.8).
  - Tests: new `GreenhouseSim.Plants.Structure` (kinds and counts, reach, young leaflets smaller, centre UV on and corner UV off the leaflet, meshes rebuild from placements, mm per UV). Ids, registry, stencil-byte, camera and lesion tests updated for the 400 stride.
- [x] **Step B1b.6:** Edge side: `LeafRegistry` reads `mm_per_u`, `mm_per_v`, `outline`; `world_model` seeds and spreads lesions only inside the outline (no clamp to the unit square); `lesion_schedule.json` regenerated for the new ids. Tests: seeded and spread lesions all inside the outline; spread distance in mm uses the per-axis scale; old-format registry is a clear error.
  - Built as: `Leaf` now has `mm_per_u`, `mm_per_v` and `outline`, with the outline shared from the registry's `outlines` list. `mm_per_uv` is kept as their geometric mean for the run store's `leaf` table.
    - New helpers: `contains(uv)` (point in polygon), `distance_mm`, `offset_uv`, `edge_distance_mm`, and `random_point(rng, edge_margin_mm)`. `random_point` halves the margin on leaflets too small for it.
    - An old-format registry raises a `ValueError` that says to re-export it from Unreal.
  - `world_model` changes:
    - Seeds are placed inside the outline, at least 5 mm from the edge (`SEED_EDGE_MARGIN_MM`).
    - Spread to a neighbour lands on a random point of that leaflet's tissue.
    - Same-leaf spread takes a distance in mm with the per-axis scale and is drawn again, up to 20 times, until it lands on tissue; otherwise that day's spread is lost. Nothing is clamped to the unit square.
    - Spray protection distance uses the per-axis scale too.
  - `lesion_schedule.json` was already moved to the new ids in B1b.5.
  - Tests: new `tests/world_model/test_leaves.py` (9 tests).
    - Inside/outside, including the transparent UV corners.
    - Per-axis distance and offset round trip, edge distance.
    - Random points with margin, and a tiny leaflet still gets a point.
    - Old format is a clear error; an unknown outline index is rejected.
    - The exported registry matches its outlines (area within 2 %, middle of each outline is leaf, corner is not).
  - `test_model.py` uses an elliptic, non-square leaflet (30 × 60 mm per UV unit). Spread stays within d in mm and on tissue. New test: seeds and 4 days of spread on the real registry all lie inside the outline.
- [x] **Step B1b.7:** Materials (`make_plant_assets.py`): `M_Leaf` with the leaflet textures (front/back by `TwoSidedSign`), normal map, translucency colour, roughness about 0.55, per-leaflet colour and age shift via custom primitive data; lesion blend and controlled tint unchanged. `M_Stem` (hairy), `M_Fruit`. `LevelView` brightness limits re-checked and updated if needed.
  - Built as: `make_plant_assets.py` imports the 12 generated leaflets as `Plants/Textures/T_Leaflet_##_{Front_D,Back_D,N}` (normal maps: sRGB off, `TC_NORMALMAP`). It builds `Plants/Materials/M_Leaf`, 12 `MI_Leaf_##` (each with its own textures and its `translucency_rgb` as linear `LeafTransmission`), `M_Stem` and `M_Fruit`. It writes the outlines with their material into `DA_PlantConfig`; `make_greenhouse_row.py` no longer copies outlines. `make_lesion_assets.py` now only imports stamps; the old `Plants/M_Leaf` is deleted.
  - Front/back: not `TwoSidedSign`. Leaflets already have a separate back section, so `M_Leaf` is one-sided and picks the texture by vertex colour (front section white, back black). This also stops drawing every leaflet twice, and keeps one MID per leaflet for `LesionManager`. Tangents come from `CalculateTangentsForMesh`; the back keeps them with the binormal flipped.
  - Per-leaflet shade in custom primitive data (`ATomatoPlant::LeafletBrightnessData` / `LeafletYouthData`): brightness ±0.08, darker on the oldest leaves; youth 1 on the top quarter of leaves, which tints them lighter and yellower. It is drawn from each leaflet's seed, so the layout and leaf ids are unchanged (`leaf_ids.json` identical).
  - Lesion blend and controlled tint unchanged; roughness 0.55.
  - `M_Stem`: green with a pale Fresnel rim for the hairs, roughness 0.8. `M_Fruit`: `Color` parameter (ripeness tint per fruit), roughness 0.3.
  - `LevelView`: leaflet luma p10 33, median 64, p90 85 (flat colour before: 40 / 75 / 116). The underside limit was lowered from 35 to 25; unlit undersides gave p10 0, median 15.
  - Tests: new `GreenhouseSim.Plants.Materials` (outline material on both sections, side colours, tangents along +u with flipped back, young head / old bottom, brightness range, `DA_PlantConfig` wired to all materials).
- [x] **Step B1b.8:** Greenhouse surroundings and variation (plan 3.4): background rows of instanced plants (no ids), gutter with stone wool slabs, heating pipes, white ground film, strings, glass roof with daylight; seeded per run: sun angle and cloudiness, leaf colour, age and droop, plant placement; switchable RGB sensor noise and lens softness. Tests: same seed gives the same frame; ground truth and stencil still ignore background plants; `LevelView` limits hold over 5 seeds.
  - Built as: `make_greenhouse_assets.py` builds `Core/M_Surface` with `MI_GroundFilm`, `MI_StoneWool`, `MI_Gutter`, `MI_HeatingPipe`, `MI_Steel`, and a translucent `Core/M_Glass`. `make_greenhouse_row.py` adds:
    - a 20 × 12 m floor with the ground film; it casts no shadow, because a shadow caster that large overflowed the virtual shadow map queue;
    - a gutter and 1 m slabs under each of the 4 rows (y = 0, 60, 220, 280 cm), and a crop wire at 3.5 m;
    - two heating pipes (5.1 cm) in each aisle (y = −85 and 140), 55 cm apart;
    - posts, trusses, eaves and two shadowless glass roof panes (eaves 4.5 m, ridge 5.2 m).
  - Background plants: `ATomatoPlant::bBackground`, with plant ids from 1000. The id row continues past the 5 id plants, and 3 more rows stand behind. Each plant is one `Canopy` mesh with a section per leaflet material and coarse leaflets (16 outline points, 30 mm spacing): about 23,500 triangles a plant, against about 60,000 at first. They have no identity leaflets, no custom depth and no registry entry. They block visibility traces only, so they hide id leaflets from the ground truth as they do on screen.
  - `AGreenhouseScene` (placed by the row script): seed 0 is the level as built; any other seed is hashed, then draws:
    - sun elevation 25–65° at any yaw, and cloudiness 0–1 (sun × (1 − 0.6c), sky × (1 + 3c), bounce × (1 − 0.3c), softer shadows);
    - per plant: shade ±0.06, youth ±0.1, ±3 cm placement and ±20° yaw;
    - droop ×(1 ± 0.15) on background plants only.
    Plants with ids only move as a whole and change colour (`ApplyShade`, no rebuild), so `leaf_ids.json` stays exact. The sky gain stands in for the D435's auto exposure: overcast frames are flatter, not much darker. The sun is now movable.
  - RGB noise (`FRgbNoise`, `ASimCameraRig::RgbNoise`): lens blur σ 0.6 px, then read noise 1.5 plus shot noise (variance 0.04 per value), from a fixed normal table with one stream per row. It costs about 8–11 ms a frame at 848 × 480.
  - Tests:
    - `Camera.RgbNoiseSigma`, `RgbNoiseSwitchAndSeed` and `RgbNoiseLensBlur`;
    - `Scene.SameSeedSameScene` and `ShadeKeepsGeometry` (registry unchanged);
    - `Plants.Background` (no ids, canopy, visibility-only collision, not in the registry);
    - `LevelView` now checks seeds 1–5. Each must pass the brightness limits (overcast seed 3: luma 46, p10 31), and every stencil id must be a registry leaf id. Seed 3 again gives the same stencil and depth, and RGB within 4.
  - Changed limit: the repeat-capture RGB limit went from 2 to 4, now with stencil and depth required to match exactly. Lumen noise grew with the white floor from 1.6 to about 2.9 mean |diff|, about the size of the sensor noise.
  - Open: about 8.7 fps end to end at 1280 × 720 (14 before; capture about 80–90 ms). The virtual shadow map warns once at start-up. Sky still shows past the last row; more rows would cost frame time.
- [x] **Step B1b.9:** Realism pass against the reference photo `greenhouse-edge/data/reference/row_01.png` (the first side-by-side, 2026-12-27, was not accepted). In order:
  1. Dense canopy: more, longer and larger compound leaves, closer plant spacing, so the row reads as a wall of leaves with little sky through it.
  2. Light: a diffuse, white, overcast-looking roof (whitewashed or diffusing glass) with soft shadows, and a grey-beige floor instead of the glaring white film.
  3. Fruit: find and fix the dark band across the fruits; glossy red and green trusses with highlights.
  4. Stems: thinner and paler green, hanging on visible white strings.
  5. Gutter: raised white gutter with dark slabs and black drip lines.
  6. A comparison view from the photo's viewpoint (about 1.2–1.5 m from the row); the robot camera pose stays at 85 cm.
  Tests: existing limits still hold (`LevelView` over 5 seeds, probe, capture under about 100 ms); frame rate measured after each change; `make_side_by_side.py` image shown to the user after each of items 1–3 and at the end.
  - Side-by-side accepted by the user on 2026-12-27, after the leaflet-shape pass.
  - First pass, 2026-12-27:
    - Comparison view: new Metal test `Camera.ReferenceView` saves `Saved/CameraRigCheck/Reference` (and a truss close-up in `Closeup`). The photo's own scale sets the pose: the gutter wall is about 1.6 fruit diameters (about 11 cm), so the camera sits about 1.8 m from the gutter, 50 cm up, at (0, −195, 50). The aisle-side posts moved to y = −300 to make room.
    - Canopy: 19 leaves instead of 16, 50 cm instead of 42; terminal leaflet 16 cm instead of 10; laterals at 70–100 % of it; 4–5 pairs; intercalary chance 0.7, scale 0.3. Leaflets hang more (tilt 10–25° + 25° × age) and face two thirds along the rachis' up. About 300 leaflets a plant (cap 400). Leaflet pixels in the robot view: 43 %, up from 11 %.
    - Light: `M_Glass` is now diffusing glass: unlit translucent white, glow 1.25, opacity 0.85. It covers the roof plus a far wall and two end walls. Sun 4 lux with a 3° disc; sky light 2.5. A shadowless `WallFill` light (1.5 lux, across the aisle) stands in for light scattered by the walls, which the sky light does not bring into a dense canopy. Exposure EV100 1 → 0. `LeafTint` (1.3, 1.0, 0.8) on `M_Leaf`. Floor grey-beige.
    - Shadows: `r.Shadow.Virtual.SMRT.RayCountDirectional=16` (from 7). Soft-shadow dither had speckled fruit and leaves with dark bands; the repeat-capture difference fell from 2.9 to 1.9.
    - Fruit: 6.5 cm instead of 5; four-stop ripening colour (green, breaker, orange-red, red); roughness 0.2.
    - Stems: lighter green; the hair rim is halved.
    - Gutter: a white trough (base and two 11 cm walls) holding dark coir slabs (`MI_Substrate` replaces `MI_StoneWool`) and two black drip lines.
    - Leaf ids moved, so `lesion_schedule.json` now uses leaves 929, 501 and 901: the largest probed leaflets in view on plants 2 and 1. `test_schedule_matches_leaf_registry` now also checks that every lesion lies on its leaflet's outline.
    - Test changes: the repeat-capture and same-seed limits are now relative (6 % of the mean luma), because engine noise scales with exposure. The one-pass stencil check uses an 8-leaf plant, since a default plant now has over 255 leaflets.
    - Results: 50/50 Unreal tests headless and with Metal, 197 Python. Probe: 85 of 99 lesions in the ground truth (86 %). Capture about 80 ms. 300 frames on seed 4: 0 resends, about 9.2 fps.
    - Leaflet shapes (second pass, on the user's request): `make_leaflet_textures.py` now draws 2–4 rounded lobes with pointed sinuses on the lower part (35–60 % deep, gone before the tip) and sharp serrations leaning towards the tip (12–18 a side). Each side is still one width per height, as `FLeafletMesh` needs. 120 outline points a side, so leaflet meshes have 576–628 triangles. New test `test_outline_is_lobed_and_serrated`: at least 16 turns along an edge, and a sinus below 0.7 of the nearby width; the old smooth outlines give 7–9 turns and 0.8. `LeafletMesh.GeneratedFile` stretch limit 6 % → 7 % (1.064 measured: about 3 % in length). Results: 50/50 Unreal tests headless and twice with Metal, 198 Python; probe 82 of 93 (88 %); capture about 80 ms. 300 frames with the world model: 0 resends but 0 sprays, because this season's random infections (4 of 47 on visible leaves, all on leaf 488 toward its hidden edge) are never in view. Replaying the fixed schedule: lesions 1 and 2 seen in 300 and 260 frames, 2 sprays, 0 resends.
    - Still different from the photo: the top of the canopy is a little airier; the pipe rail shows in the sim's foreground (the photo's aisle is bare). Brightness now varies little between seeds (luma 92–94), because diffuse light dominates.
- [x] **Step B1b.10:** Checks: all Unreal and Python tests pass (headless and Metal); `LevelFrame` probe lesions found (≥ 70 %); capture under about 100 ms; 300-frame run with the oracle, 0 resends; side-by-side image (sim frame next to a reference photo from the same viewpoint) accepted by the user. Commit.
  - Measured 2026-12-27, on the B1b.8 commit:
    - tests: 49/49 Unreal (headless, twice with Metal, and after the post-commit rebuild), 197 Python;
    - `LevelFrame` probe: 34 of 34 lesions in the ground truth (100 %);
    - capture: 80–90 ms (`LevelView`);
    - 300 frames with the oracle on `-SceneSeed=4`: 0 resends, 10 sprays, about 8.6 fps.
  - Side-by-side: `tools/make_side_by_side.py` (default photo `data/reference/row_01.png`, sim frame from `LevelView`). The first image was not accepted: see B1b.9.
  - Final checks, 2026-12-27, after B1b.9 (side-by-side accepted):
    - tests: 50/50 Unreal headless and twice with Metal (no bad stencil frames), 198 Python;
    - `LevelFrame` probe: 82 of 93 lesions in the ground truth (88 %);
    - capture: about 79 ms (`LevelView`); the `LevelFrame` figure (about 146 ms) times the whole frame build after warm-up and was 170–460 ms before;
    - 300 frames with the world model on `-SceneSeed=4`: 0 resends, about 9.0 fps, 0 sprays (no lesion of this season is in view); 300 frames replaying `lesion_schedule.json`: 0 resends, lesions 1 and 2 in the ground truth in 300 and 260 frames, 2 sprays (no `spray_hit` rows until B6);
    - fix: after `-SimBridgeQuitAfter` the sim sent one more frame and waited 5 s for an ack the stopped edge never sent; `USimLockstepSubsystem::Tick` no longer steps while quitting (the `-SimBridgeShot` screenshot still saves).
    - Open for B7: the default world-model season puts no lesion in the robot's view, so a season run checks plumbing only until the scan route (B6.4) sees more of the plant.

### Task B6: Arm and spray

**Files:** `Robot/Meshes/SM_UR5e_*`, `Robot/Materials/MI_Robot_*`, `Robot/Materials/M_Spray`, `Core/DA_RobotConfig` (`Content/Python/make_robot_assets.py`, from `greenhouse-edge/tools/make_robot_meshes.py`); C++ `Source/GreenhouseSim/{Public,Private}/{Rigid,UrArm,RobotConfig,SprayRobot}.{h,cpp}`. (Planned as `SK_RobotArm` + `ABP_RobotArm` with Control Rig IK, `BP_SprayRobot` and `NS_Spray`; changed 2026-12-27, see the log.)

**Interfaces:**
- Consumes: the command callback in `USimLockstepSubsystem` (B5), `ALesionManager` (B2).
- Produces: `ASprayRobot::ExecuteCommand(const FCommandMsg&, const ALesionManager*, double FrameRate)`: moves the nozzle to `nozzle_target` (closed-form IK; the nozzle sprays along the pose's z, roll free, the lift may move), sprays, and returns the `CommandResultMsg` with `hit_lesion_ids` = lesions (any stage) whose centre lies within `r_spray` of the spray's hit point (first surface along the nozzle axis, 40 cm reach) and that the spray reaches (`ok=false`, `detail="unreachable: ..."` when no arm pose reaches it; `arm_target` alone is not supported). Commands run between frames, in order; the next frame is captured after the queue is empty, from the scan pose again.

- [x] **Step B6.1:** Arm. **UR5e** on a lift on a pipe-rail cart in the aisle (actor at y = -85 cm), D435 and nozzle on the flange. `tools/make_robot_meshes.py` downloads the visual meshes of Universal Robots' `Universal_Robots_ROS2_Description` (BSD-3, pinned commit; `THIRD_PARTY_NOTICES.md`), reads the Collada files itself and writes one OBJ per link in its DH frame (checked against the URDF chain); `make_robot_assets.py` imports them (`SM_UR5e_*`, about 122k triangles in all), makes `MI_Robot_*` from `M_Surface` and `Core/DA_RobotConfig` (meshes, DH parameters, joint limits, parked pose, cart and lift, nozzle and camera offsets, spray settings, scan route). Another UR arm is new meshes and DH values, no code change. `FUrArm`: DH forward kinematics and the closed-form inverse (up to 8 solutions), the solution within limits closest to the current joints. `make_greenhouse_row.py` places `SprayRobot`, parked at x = -300 cm until the edge connects.
- [x] **Step B6.2:** Spray cone: the engine cone fitted to the nozzle (12 degrees half angle, 40 cm) with `M_Spray` (unlit translucent), shown for `spray_duration_s` worth of frames where the spray happened and hidden from scene captures (the robot camera and the ground truth do not see it). Hit radius `SprayRadiusMm` 25 = `r_spray_mm` of `config/disease_settings.yaml` (kept in step by hand).
- [x] **Step B6.3:** `ASprayRobot::ExecuteCommand` and the `CommandResultMsg` reply; `ALesionManager::LesionsInSpray`. Edge side: `nozzle_pose` now turns the nozzle along the camera-to-lesion ray (it was aimed along the camera axis, which misses lesions away from the image centre by up to about 8 cm at 15 cm standoff); protocol spec says how `nozzle_target` is read.
- [x] **Step B6.4:** Scan route for one plant: the robot takes the D435 rig onto its flange when the edge connects (first `day_state`), then 4 stops of 30 frames each (cart at x = -15 cm, lift 0, 35, 70, 105 cm; camera 55 cm from the row centre at 60, 95, 130, 165 cm high, facing the row), repeated. After a spray the arm goes back to the stop with the same joint angles.
- [x] **Step B6.5:** Check with the oracle: one plant scanned, every visible lesion sprayed once, `spray` has one row per lesion and each has `spray_hit` rows, no `ok=false`. Commit.
  - Tests (7 new Unreal tests, 57 in all): `Robot.KinematicsForward`, `KinematicsInverse` (500 random poses, FK(IK) within 6e-13 m, the original angles always among the solutions), `KinematicsSolve`, `ScanRoute` (every stop reached exactly, nozzle 52 degrees off the camera axis, out of view; same joints back after a spray), `NozzleReach` (756 of 756 nozzle targets across the front of the row reached, within 1e-11), `SprayHitsLesion` (lands on the lesion and hits it, 6 cm off misses, unreachable and `arm_target` give `ok=false`, the cone hides after its frames), `Camera.RobotScanView` (Metal: each stop sees 35-40 % leaflet pixels; images in `Saved/CameraRigCheck/RobotStop<N>` and `RobotOverview`). `UnrealToRosRoundTrip` also checks the new ROS-to-Unreal conversions. Python: `tests/tools/test_make_robot_meshes.py` (5), `test_nozzle_pose_aims_at_an_off_axis_target`, `test_lesions_below_min_size_are_not_detected`, `tests/oracle_edge/test_main.py` (2); 208 in all.
  - Oracle: new profile setting `oracle.min_size_px` (20): ground-truth lesions with fewer visible pixels are not detected. In a 600-frame season every lesion the scan saw was a 1-pixel glimpse through the canopy from the far side of the row; aiming at those hit the leaf in front (2 of 4 missed, 1 out of reach). The fake-sim end-to-end tests set it to 0. New `--schedule PATH` replays another schedule file; `config/lesion_schedule_scan.json` puts one lesion on the best-seen plant-2 leaflet of each scan stop.
  - Check, 300 frames with `--schedule config/lesion_schedule_scan.json`: lesions 4, 6 and 7 in the ground truth (up to 116-212 px); 3 sprays, one per lesion, all `ok`, each landing 15.0 cm out (the standoff) and hitting its lesion (`spray_hit` 1-4, 2-6, 3-7); 0 resends. Lesion 5's leaflet centre is covered at every stop, so it is never in the ground truth and not sprayed.
  - Also: 300 frames with the world model on `-SceneSeed=4`: 0 resends, about 9.4 fps, no lesion big enough to spray. The B1b views are unchanged (the robot is parked away from them): probe 82 of 93, `LevelView` 45 % leaflet pixels.
  - Not done: Niagara spray (a fitted cone is enough for the camera-hidden visual), arm motion over time and collision checks against plants (the arm teleports between poses; only joints below the floor are refused).

### Task B7: Day loop

- [x] **Step B7.1:** `USimLockstepSubsystem` day-state callback → `ALesionManager::ApplyDayState` before the next capture; frames carry the new `sim_day`. (Wired and tested in B5: `SimBridge.Lockstep.FakeEdge`, end-to-end days 0–14; check again with the season run here.)
  - Season run: `frame` rows carry `sim_day` 0–13, 20 frames each; the day-15 state is applied too (`lesion_day` days 0–14).
- [x] **Step B7.2:** Run the oracle with `WorldModel` (real leaf registry, seed 0) for 14 days.
  - With `config/disease_settings.yaml` (280 frames, 0 resends): 10 seed lesions over the 5 plants, 29 active on day 14, but the one-plant scan saw only 1 of them, from the far side of the row, and its spray was refused as out of reach (Y +24 cm, beyond the arm from the near aisle). Correct behaviour, but it does not exercise spray → controlled.
  - Added `seeds.leaves` to the disease settings (one seed lesion on each listed leaf instead of `per_plant` random picks; unknown leaves raise) and `--disease-settings PATH` to `oracle_edge`. `config/disease_settings_scan.yaml` equals `disease_settings.yaml` except for the seeds: leaves 893, 926, 999 and 1050 (plant 2, the leaflets of `lesion_schedule_scan.json`). 4 new tests; 212 Python pass.
- [x] **Step B7.3:** Check: lesions appear, grow and spread in Unreal; sprayed lesions turn `controlled` (dried look) and stop growing; `run.sqlite` has 14 days of `lesion_day` and `leaf_day` rows.
  - Scan-seed season (280 frames, 0 resends): 5 sprays, all `ok`, 10 lesions hit (1 → 1, 2 → 2, 3 → 4, 4 → 3, 6, 8, 5 → 5, 7, 9, 10). Lesions spread from 4 to 10; on day 13: 9 controlled, 1 latent, 0 active. Controlled lesions keep their radius (lesion 3: 0.5 mm a day up to 5.5 mm, then 5.5 mm from day 10 on) and stay in the ground truth. `lesion_day` and `leaf_day` have days 0–14. The controlled look is the one `GreenhouseSim.Lesions.RenderCheck` checks with Metal (B2).
- [x] **Step B7.4:** Run the same seed with `--no-spray` and compare with `uv run -m evaluator`. Log the AUDPC reduction (plumbing check, not a report number). Commit.
  - Same settings and seed, `--no-spray`: 0 sprays, 12 active and 7 latent on day 14. Evaluator: AUDPC 1760 vs 5034 mm²·day, **reduction 0.65**, 90 % of lesions controlled. Plumbing check only: placeholder disease values, one plant, hand-picked seeds.

### Task B8: Point-cloud export for re-ID

**Files:** C++ `Source/GreenhouseSim/{Public,Private}/PointCloudExporter.{h,cpp}`, `Private/Tests/PointCloudExporterTest.cpp`, hook in `SimLockstepSubsystem.cpp`; output `<-PointCloudDir>/day_<NN>_plant_<N>.ply` (was `runs/<profile>/<ts>/clouds/`: the sim does not know the edge's run folder, so the folder is a sim argument; one under `greenhouse-edge/runs/` is git-ignored)

- [x] **Step B8.1:** Sample points on leaflet meshes (area-weighted, N per plant), each with `plant_id`, `leaf_id` labels; write binary PLY.
  - `FPointCloudExporter::SamplePlant`: each leaflet's front surface gets its share of N by bent surface area (largest remainder, so counts do not scatter on small leaflets), then points spread over its triangles by area (barycentric). Per point: position and front normal in the ROS world frame (m), leaflet UV, `plant_id`, `leaf_id`, `lesion_id` (the day's visible lesion whose disc holds the point, 0 = healthy). Stems, fruit and background plants (no leaf ids) are not sampled.
  - `WritePly`: binary little-endian, `float x y z nx ny nz u v`, `int plant_id leaf_id lesion_id` (44 bytes a point), comments with frame, `sim_day` and `plant_id`. `ExportDay` writes every plant with leaf ids; seed `plant_id * 1000 + sim_day` (new points each day, same on a rerun).
  - Sim arguments `-PointCloudDir=<dir>` (relative to `greenhouse-sim/`) and `-PointCloudPoints=N` (default 50000, 2.2 MB a file): `USimLockstepSubsystem` exports after each `ApplyDayState`.
  - Tests `GreenhouseSim.PointCloud.{SamplePlant,LesionLabels,ExportDay}`: count, per-leaflet counts vs flat areas (worst 3.6 % over the leaflets with 20+ points; every leaflet within max(2 points, 10 %)), points on their leaflet at their UV within 0.2 mm, front normals, same seed same points; lesion labels only inside their disc, latent ones none, counts 39 / 37.2 and 13 / 16.5 expected at 400k points; PLY header, 44 bytes a point, no file for a plant without leaf ids. 60/60 Unreal tests headless.
- [x] **Step B8.2:** Check: load one PLY in Python (`uv run python -c ...` with numpy), per-leaf point counts match leaflet areas within 10 %. Commit. Tick Phase B.
  - 60-frame season (4 day states, scan seeds, 0 resends) with `-PointCloudDir`: 20 files (days 0–3 × plants 0–4). Read with numpy (`np.frombuffer` on the header's dtype): every leaflet of each plant has points, every `leaf_id` is in `config/leaf_ids.json`, worst per-leaf count error 5.0 % against `area_mm2` (leaves with 20+ expected points), unit normals, labelled lesion ids are visible lesions of that day in `run.sqlite` (1-2 points each at 50k: early lesions are 1-2 mm; the UV and the lesion states give exact discs).
  - Phase B not ticked: B4 (D-FINE-N weights, PlantSeg) and B5.8 (teammate on Windows/Linux) are still open.

## Phase C: real edge app (outline; detail it in a new plan when Phase B is done)

- [ ] Docker `ros:jazzy-ros-base` dev image without a platform pin; compose with `host-gateway`; profile `dev_mac_docker.yaml` with `host.docker.internal` endpoints.
- [ ] `sim_camera_bridge` (protocol → realsense-ros topics), using `protocol.EdgeLink`.
- [ ] `lesion_detector` with `onnx_cpu` / `onnx_remote` backends; replaces oracle detections.
- [ ] `lesion_tracker`, `spray_planner`, `arm_executor`; replace oracle spraying.
- [ ] Reuse `world_model`, `run_store` and `evaluator` unchanged; the ROS nodes write to the run store through one `run_recorder` node.
- [ ] `reid_service` on workstation GPU; its cross-day matches stored in a new `leaf_match` table (run store schema v2).
- [ ] Done when the full loop runs with the real detector and `world_model`, and Unreal is unchanged.

## Phase D: move to target (outline)

- [ ] Workstation: Linux/Windows libzmq, build the project there, `target.yaml`.
- [ ] Jetson: JetPack 7.2, TensorRT engines; transfer check repeated on TensorRT.
- [ ] Latency in real-time mode; season runs; demo video (Pixel Streaming optional).

## Defaults (change later in settings)

These were open questions. Each has a default so work is not blocked; change the setting, not the code. Review all of them before scored runs.

| Question | Default | Where to change it |
| --- | --- | --- |
| Tomato plant assets | Placeholder plant: generated leaflets, 20 per plant, 80 cm tall (B1.1); replaced in B1b by a procedural greenhouse tomato with photo leaflets, plant shape fixed through a season | `Content/GreenhouseSim/Core/DA_PlantConfig` (mesh references, counts) |
| Number of plants | 5 in dev, 10 in target | `scene.plants` in the profile; Unreal reads it through `DA_PlantConfig.PlantCount` |
| PlantSeg dataset | `greenhouse-edge/data/plantseg/` (git-ignored); synthetic stamps until it is there | `data.plantseg_dir`, `data.lesion_stamps_dir` in the profile |
| D-FINE-N weights | `greenhouse-edge/models/dfine_n_640.onnx` (git-ignored) | `data.detector_onnx` in the profile |
| Arm model | UR5e, ROS 2 description meshes (BSD-3) | `Content/GreenhouseSim/Core/DA_RobotConfig` |
| Disease parameters | `r_s` 0.5 mm/day, `d` 30 mm, `L` 4 days, `r_spray` 25 mm, `P` 0.15/day, efficacy 0.9, protection 7 days, max radius 8 mm, leaf death at 0.5 severity, 2 seed lesions per plant on day 0 (placeholders) | `greenhouse-edge/config/disease_settings.yaml` |
| Season length and seeds | 30 days, seeds 0–4 (5 runs per policy) | `season.days`, `season.seeds` in the profile |
| Oracle realism | No jitter, no dropout, 20 frames per day | `oracle.*` in the profile |
| Spray standoff and duration | 0.15 m, 0.4 s | `oracle.spray_standoff_m`, `oracle.spray_duration_s` in the profile |
| Lockstep timeout | 5 s | `link.ack_timeout_s` in the profile; `AckTimeoutS` in `Config/DefaultGame.ini` `[/Script/SimBridge.SimBridgeSettings]` (Project Settings → Plugins → SimBridge) |
| Workstation OS | Linux (Ubuntu 24.04, same as the Jetson and ROS 2 Jazzy) | `target.yaml` (phase D); libzmq built for `lib/Linux` |
| Leaf-ID method | Custom Stencil, one pass per id byte (ids up to 65535; second pass only when an id is above 255; B1b.4) | `UPlantIdentityComponent::MaxLeafId`, `ASimCameraRig::CaptureFrame` |
