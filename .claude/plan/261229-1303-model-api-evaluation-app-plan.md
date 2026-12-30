# Model API, full evaluation cycle and standalone app: implementation plan

**Goal:** Measure a lesion detector (the team's fine-tuned YOLO, reached through an API) over a whole simulated season: how well it detects lesions, and how much its spraying slows the disease compared with no spraying and with a perfect detector. Run it all from a packaged app, without the Unreal editor.

**Architecture:** The edge app gets a `Detector` interface with three backends: `oracle` (ground-truth boxes), `fake` (ground truth degraded like a real model) and `http` (the real model's API). Spraying is planned from detections and depth only, never from ground-truth lesion ids, so misses and false positives have their real cost. The robot scans the whole row. An experiment runner runs policies × seeds and writes an HTML report. The Unreal project is packaged as a Mac app with a start screen that launches the edge app.

**Tech stack:** UE 5.9 (C++, UMG), Python 3.12 via uv (numpy, pyzmq, msgpack, matplotlib for the report), stdlib `http.server` / `urllib` for the fake model server and its client.

**Builds on:** `261223-2328-sim-first-plan.md` (design), `261224-0019-implementation-checklist.md` (phases A and B, done except B4 and B5.8). This plan is **Phase E**. Phase C (model fine-tuning) belongs to a teammate. The ROS 2 nodes of the old Phase C outline wait until the evaluation cycle works.

**How to use:** same rules as the main checklist. Tick a step only after it is implemented and tested, add a row to the progress log, keep "Current step" up to date.

**Current step:** E2 (spray from detections). E1.1 waits for the model owner's review of `docs/detector-api.md`.

## Progress log

| Date | Task | Note |
| --- | --- | --- |
| 2026-12-29 | E1 | Detector interface with `oracle`, `fake` and `http` backends, `detector` profile section, API contract `docs/detector-api.md`, stand-in server `uv run -m fake_detector` (colour blobs: recall 0.64, about 10 false positives a frame on real frames, 17 ms a request). Fixed on the way: tiny jittered boxes were lost; a missing header crashed the server. 246 Python tests. Contract review by the model owner pending (E1.1) |
| 2026-12-29 | Planning | Plan written: model API placeholder, detection-driven spraying, whole-row scan, experiments and report, packaged Mac app with a start screen |

## Decisions (defaults until changed)

These are set so work can start. Each one can be changed later through a setting, not code.

| # | Question | Default | Where it can change |
| --- | --- | --- | --- |
| D1 | API shape | HTTP + JSON, image as PNG in the request body (`docs/detector-api.md`, written by us, reviewed by the model owner) | `detector.url`; contract version in `GET /v1/info` |
| D2 | First platform for the packaged app | macOS (Apple silicon); Windows when a teammate packages it (E7) | — |
| D3 | Who starts the edge app | The packaged app starts it as a child process (`uv run -m edge_app ...`); needs uv on the machine | `-EdgeDir=`, `-NoEdgeLaunch` (start it yourself) |
| D4 | Scan coverage | Near aisle only, all 5 plants. Lesions seen only from the far side are reported as "not covered", not as misses | `DA_RobotConfig` (a second aisle is a later task) |
| D5 | Re-spray rule (no lesion ids from a real detector) | Skip a target within `respray_radius_mm` (25, = `r_spray`) of a point sprayed in the last `respray_days` (7, = `protection_days`) | `edge.respray_*` in the profile |
| D6 | Disease values | Placeholders from `disease_settings.yaml`. The report header says so until real values replace them | `config/disease_settings*.yaml` |
| D7 | Rename `oracle_edge` | Renamed to `edge_app` in E2: it no longer only runs the oracle | — |

## Global constraints

- Everything in the main checklist's Global Constraints still holds: UE 5.9.x, Xcode 26.1.1, Python 3.12 via uv, names and folders per `.claude/skills/project-structure/SKILL.md`.
- The sim–edge protocol (`docs/protocol-spec.md`) stays backward compatible: the fake sim and old runs keep working. A new field is optional, with a default.
- The detector API is the only thing the model owner must implement. Nothing in the edge app may depend on YOLO, its classes or its framework.
- Same profile + seed + detector = same run (the `fake` backend is seeded; `http` is as deterministic as the model is).
- No OS-specific paths in code or config. The packaged app finds its files without the repo next to it (E5).

## Review focus

The cases most likely to bite a user that no step's main tests cover. Each one has a test in the task named.

1. **Model API down, slow or returning errors mid-season:** the frame gets no detections, the error is counted in `run.sqlite`, and the run goes on. After `detector.max_errors` consecutive errors (10) the run stops with a clear message. (E1)
2. **Bad boxes from the model** (outside the image, `x_min > x_max`, NaN, score outside 0..1): clipped or dropped and counted, never sprayed. (E1)
3. **The same lesion detected twice in one frame** (overlapping boxes): sprayed once (the D5 radius applies inside a frame too). (E2)
4. **No depth at the box centre** (a hole in the depth image, sky): use the median depth inside the box, else skip and count it. (E2)
5. **Packaged app on a machine without uv, or with the edge folder moved:** the start screen says what is missing and how to fix it. It does not hang waiting for an edge that never starts. (E6)

---

## Task E1: detector API, fake model and client

**Files:**
- Create: `docs/detector-api.md` (the contract), `greenhouse-edge/py/detector/{__init__,base,oracle,fake,http_client}.py`, `greenhouse-edge/py/fake_detector/{__init__,__main__,server,blobs}.py`
- Modify: `greenhouse-edge/py/profiles/loader.py` (a `DetectorSettings` section), `config/profiles/dev_mac.yaml`, `pyproject.toml` (new packages)
- Test: `tests/detector/test_{oracle,fake,http_client}.py`, `tests/fake_detector/test_server.py`

**Interfaces:**
- Produces:
  - `Detector` (Protocol): `info() -> DetectorInfo` and `detect(frame: FrameMsg, gt: GroundTruthMsg | None) -> DetectResult`.
  - `DetectResult(detections: tuple[Detection, ...], error: str | None, latency_ms: float)`.
  - `DetectorInfo(name: str, version: str, api_version: str)`.
  - `make_detector(settings: DetectorSettings, seed: int) -> Detector`.
  - Only `oracle` and `fake` read `gt`; `http` ignores it.

- [ ] **E1.1 Contract.** Write `docs/detector-api.md`:
  - `GET /v1/info` returns `{name, version, api_version: "1", classes: ["lesion"]}`.
  - `POST /v1/predict`: body is the PNG of the RGB frame; headers `X-Frame-Id`, `X-Image-Width`, `X-Image-Height`. It returns `{frame_id, detections: [{box: [x_min, y_min, x_max, y_max] (pixels), score (0..1), label}], latency_ms}`.
  - Errors are HTTP 4xx/5xx with `{error}`.
  - Image size 848 × 480 for now; the model may resize internally.
  - Send it to the model owner for review; record the answer in the log.
  - Written (`docs/detector-api.md`): conventions, both endpoints with field tables, errors and what the edge app does with them (clip / drop / count, `max_errors`), versioning. **Waiting for the model owner's review**; tick when their answer is logged.
- [x] **E1.2 Settings.**
  - `DetectorSettings`: `backend` (`oracle | fake | http`), `url`, `timeout_s` (2.0), `score_threshold` (0.25), `max_errors` (10) and `fake` (a `FakeDetectorSettings`).
  - `FakeDetectorSettings`:
    - `recall_by_size`: a list of `[size_px, recall]` points, linearly interpolated. Default `[[20, 0.3], [100, 0.8], [400, 0.95]]`.
    - `false_positives_per_frame` (0.2), `box_jitter_px` (3.0), `score_mean_tp` (0.75), `score_mean_fp` (0.4), `score_sd` (0.12).
  - Move `oracle.box_jitter_px` / `dropout` / `min_size_px` into `detector.fake`. `oracle` becomes "every GT lesion of at least `min_size_px`, score 1".
  - Old profile keys still load and give the same behaviour; a test checks this.
  - Done, with one change: `oracle.*` keys stay where they are until E2, because `OraclePolicy` still reads them. The new `detector` section is optional; without it `min_size_px` comes from `oracle.min_size_px` (test). `dev_mac.yaml` spells out the defaults, and the old unused `detector.model` / `detector.tiles` keys are gone (`data.detector_onnx` remains for B4). `recall_by_size` starts at `[0, 0.0]`.
- [x] **E1.3 Oracle and fake backends.**
  - Tests:
    - `oracle` returns every GT lesion of at least `min_size_px`, with score 1.
    - `fake` over 2000 synthetic frames: recall per size bin within ±0.05 of `recall_by_size`; mean false positives per frame within ±0.05; same seed gives the same detections.
    - False-positive boxes lie inside the image and avoid GT boxes (IoU < 0.1).
  - Tests pass as listed (recall 0.15 / 0.55 / 0.875 for 10 / 60 / 250 px within ±0.05 over 2000 frames, without jitter, so they measure recall and not localisation; false positives 0.5 per frame ±0.05, inside the image, IoU < 0.1 with GT, on the stencil when there is one). Randomness is seeded per (seed, frame_id), so frame order and resends don't change the result. Found and fixed: jitter could shrink a tiny box below 1 px and silently lose a detection; boxes now keep at least 1 px around their centre (test on a 4 px box; mean edge shift matches N(0, 3)).
- [x] **E1.4 Fake model server.**
  - `uv run -m fake_detector --port 8710 --profile dev_mac`. The sim's ground truth is not available to a standalone server, so it serves the `fake` backend on what it can see from the image: it finds lesion-coloured blobs with a colour threshold on the PNG. This is a stand-in for a model, not a good one.
  - `--latency-ms` and `--fail-rate` simulate a slow or flaky model.
  - Test: start it on a free port in a thread, call both endpoints, check the JSON against the contract.
  - `uv run -m fake_detector [--host] [--port 8710] [--latency-ms] [--fail-rate] [--seed]` (no `--profile`: it needs nothing from one). The colour finder is `fake_detector/blobs.py`: brown pixels (hue 15–55 deg, saturation >= 0.4, value 0.06–0.42) in 4-connected blobs of 20–20000 px. Tuned on 140 frames of a scan-seed season (185 GT lesions of 20+ px): recall 0.64, about 10 false positives a frame (shaded fruit, yellowed leaves), 10 ms a frame. A stand-in for testing the path, as planned. Found and fixed: a missing header crashed the handler instead of answering 400.
- [x] **E1.5 HTTP client.**
  - `HttpDetector` posts the frame with `urllib` and validates the response.
  - Review focus 1: a timeout, a 5xx or invalid JSON gives `DetectResult(error=...)`.
  - Review focus 2: boxes are clipped to the image; a box with `x_min > x_max`, a NaN or a score outside 0..1 is dropped and counted in the result.
  - Tests against the E1.4 server, including `--fail-rate 1`, a 3 s latency with a 2 s timeout, and malformed JSON from a stub handler.
  - `HttpDetector` (stdlib `urllib`, PNG at compress level 1). Tests: real answer from the fake server; refused connection, wrong `api_version` (`DetectorUnavailable` from `info()`); 503, a 0.2 s timeout against an 800 ms server, non-JSON, missing fields, wrong `frame_id` (errors in `DetectResult`, never exceptions); 9 bad boxes (clipped, dropped and counted, below-threshold not counted, other labels kept). The `max_errors` stop is the policy's job (E2).
- [x] **E1.6 Check and commit.** `uv run pytest -q` passes; the fake server answers `curl` with the documented JSON. Commit.
  - 246 Python tests pass (34 new), the new ones 3 times in a row. `curl` against `uv run -m fake_detector` gives the documented JSON and a 400 for a non-PNG body. The client over 56 real frames: no errors, 10.4 detections a frame, latency p50 17 ms, p95 18 ms.

## Task E2: spray from detections

**Files:**
- Rename: `py/oracle_edge/` → `py/edge_app/` (D7). Update every reference: tests, README, `docs/`, plans, scratch scripts.
- Modify: `py/edge_app/policy.py` (planner), `py/edge_app/app.py`, `py/run_store/store.py` (schema), `py/evaluator/metrics.py`
- Create: `py/edge_app/spray_memory.py`
- Test: `tests/edge_app/test_policy.py`, `tests/edge_app/test_spray_memory.py`, `tests/run_store/test_store.py`

**Interfaces:**
- Consumes: `Detector`, `make_detector` (E1).
- Produces:
  - `EdgePolicy(settings, detector, source, spray_enabled)` replaces `OraclePolicy`; same `on_frame` / `on_command_result` methods.
  - `SprayMemory.should_spray(point_world_m, sim_day) -> bool` and `SprayMemory.remember(point_world_m, sim_day)`.
  - Run database:
    - `run.detector_name`, `run.detector_version`;
    - `frame.detect_error`, `frame.detect_latency_ms`;
    - `spray.target_lesion_id` may be NULL;
    - `spray.planned_from` (detection index).

- [ ] **E2.1 Rename** `oracle_edge` → `edge_app` with `git mv`. Every test passes unchanged except the import paths. Commit on its own.
- [ ] **E2.2 Planner without lesion ids.**
  - For each detection: aim point = box centre back-projected with depth. If the centre has no depth, use the median of the valid depth inside the box, else skip and count it (Review focus 4).
  - Spray if `SprayMemory` allows it (D5), and remember the point at once, so a duplicate box in the same frame is skipped (Review focus 3).
  - Ground truth is used only to record matches in the run store, never to decide.
  - Tests: two overlapping boxes on one lesion give one spray; a point sprayed on day 2 is skipped on day 5 and sprayed again on day 10; a frame with no depth anywhere in the box gives no spray and `skipped_no_depth == 1`.
- [ ] **E2.3 Run store and evaluator.**
  - New columns (migration for old databases: missing columns read as NULL).
  - New metric `sprays_wasted`: sprays with no `spray_hit` row.
  - Old runs still evaluate; a test uses a database from B7.
- [ ] **E2.4 Check.** Run 280 frames each for `oracle`, `fake` and `http` (through the fake server) with the scan seeds.
  - The `oracle` result stays close to B7: AUDPC reduction 0.65; it may change a little, because the planner no longer uses lesion ids. Log the new value.
  - `fake` gives fewer hits and some wasted sprays.
  - `http` runs end to end with 0 resends.
  - Commit.

## Task E3: whole-row scan route

**Files:**
- Modify: `greenhouse-sim/Source/GreenhouseSim/{Public,Private}/RobotConfig.*` (route from plant positions), `SprayRobot.*`, `Content/Python/make_robot_assets.py` (`DA_RobotConfig`), `make_greenhouse_row.py` if the robot's start changes
- Modify: `greenhouse-edge/config/profiles/dev_mac.yaml` (`frames_per_day` = route length)
- Test: `Private/Tests/SprayRobotTest.cpp` (`Robot.ScanRoute`, `Robot.NozzleReach`), new `Robot.RowCoverage`

**Interfaces:**
- Produces:
  - `URobotConfig::BuildRoute(const TArray<FVector>& PlantLocations) -> TArray<FRobotScanPose>`: for each plant, cart stops at the plant's X (and ±`StopSpacingCm` if needed), 4 lift heights, `FramesPerStop` (default 6).
  - `ASprayRobot::RouteFrames() -> int32`.
  - The sim logs the route length at the first `day_state`. The edge checks it against `frames_per_day` and warns if they differ.
- [ ] **E3.1 Route.**
  - Tests:
    - `Robot.ScanRoute`: the route visits every plant in X order; each stop's camera is 30 ± 5 cm from its plant's stem axis.
    - `Robot.NozzleReach`: the nozzle reaches across every plant's near half.
  - Default route: 5 plants × 4 lifts × 6 frames = 120 frames a day; 14 days = 1680 frames, about 3 min at 9 fps.
- [ ] **E3.2 Coverage test.** `Robot.RowCoverage` (Metal): over one route, count the near-side leaflets seen in the stencil per plant; at least 60 % of each plant's leaflets. Log the numbers.
- [ ] **E3.3 Check.** A 14-day world-model season with random seeds (`disease_settings.yaml`, not the scan seeds) sprays lesions on most plants. Log sprays per plant, and the share of lesions that were ever in the ground truth ("coverage"). Commit.

## Task E4: detection metrics, experiments and report

**Files:**
- Modify: `py/evaluator/metrics.py`, `py/evaluator/__main__.py`
- Create:
  - `py/experiment/{__init__,__main__,runner,report}.py`;
  - `config/experiments/baseline.yaml`;
  - `docs/evaluation.md` (what each metric means, written for the team).
- Modify: `pyproject.toml` (`matplotlib`, the `experiment` package)
- Test: `tests/evaluator/test_metrics.py`, `tests/experiment/test_{runner,report}.py`

**Interfaces:**
- Consumes: run databases from E2/E3.
- Produces:
  - `uv run -m experiment config/experiments/<name>.yaml [--dry-run]` → `runs/<profile>/experiments/<name>-<yyyymmdd-hhmmss>/` holding one run folder per (policy, seed), `summary.csv`, `summary.json` and `report.html`.
  - The experiment file lists:
    - `sim` (path of the packaged app or of the editor, and its arguments);
    - `days`, `seeds`, `disease_settings`;
    - `policies` (a list of `{name, detector, spray}`, e.g. `no_spray`, `oracle`, `fake_typical`, `model_v1` with `backend: http`).
- [ ] **E4.1 Detection metrics.** Each tested on hand-made databases with known answers:
  - precision, recall and AP@0.5 over all frames;
  - recall by lesion size (`<50`, `50–200`, `>200` px), by stage and by day;
  - **days to first detection** per lesion (first day in the GT → first day matched; never = censored, reported apart);
  - detector error rate and latency (p50 / p95).
- [ ] **E4.2 Effectiveness metrics.**
  - Existing: AUDPC, final severity, % controlled, sprays.
  - New:
    - `sprays_wasted`;
    - `coverage` (lesions ever in the GT ÷ all lesions);
    - **share of oracle benefit** = (AUDPC_no_spray − AUDPC_policy) ÷ (AUDPC_no_spray − AUDPC_oracle), per seed, then mean ± sd.
  - A test checks that the oracle scores 1 and `no_spray` scores 0.
- [ ] **E4.3 Runner.**
  - For each (policy, seed): start the sim (`-SimBridgeQuitAfter`, `-RenderOffscreen` unless `--watch`), start the edge, wait, collect the run.
  - Stop both on Ctrl+C; one failed run doesn't stop the others and is listed in the summary.
  - `--dry-run` prints the commands.
  - Tests with the fake sim instead of Unreal.
- [ ] **E4.4 Report.** `report.html` is one self-contained file (charts as inline PNG):
  - a header with the model name and version, the disease values (with a "placeholder values" banner while D6 holds) and the git commit;
  - a detection table and a recall-by-size chart;
  - daily diseased area per policy (mean and band over seeds), AUDPC bars, share of oracle benefit, and a sprays (used / wasted) table.
  - Test: built from the E4.1 fixture databases, it has every section and no external links.
- [ ] **E4.5 Check.** Run `config/experiments/baseline.yaml`: `no_spray`, `oracle`, `fake_typical`, `fake_weak` × seeds 0–2 × 14 days. Open the report and log its main numbers. Commit.

## Task E5: packaged Mac app

**Files:**
- Create: `greenhouse-sim/Source/GreenhouseSim/{Public,Private}/SimPaths.{h,cpp}`. Also `greenhouse-sim/tools/package_mac.sh`: a new folder, so add `greenhouse-sim/tools/` to the project-structure skill in the same change.
- Modify:
  - `LeafRegistryLibrary.cpp`, `LesionManager.cpp` (paths through `SimPaths`);
  - `Config/DefaultGame.ini` (staging; maps to cook: `L_GreenhouseRow`);
  - `.gitignore` (`greenhouse-sim/Packaged/`);
  - `README.md` (how to build and open the app).
- Test: `Private/Tests/SimPathsTest.cpp`; a manual launch check (E5.4)

**Interfaces:**
- Produces:
  - `SimPaths::ConfigDir()` returns the folder named by `-ConfigDir=` if given; else `<ProjectDir>/Config/Edge/` in a packaged build, staged from `greenhouse-edge/config/`; else the dev path `../greenhouse-edge/config/`.
  - `SimPaths::RunsDir()`: the default for `-PointCloudDir` and screenshots, `~/Documents/GreenhouseSim/runs/` when packaged.
  - Same command-line arguments as today: `-SceneSeed`, `-SimBridgeQuitAfter`, `-PointCloudDir`, `-NoRgbNoise`, `-RenderOffscreen`.
- [ ] **E5.1 Paths.**
  - Tests: `SimPaths` resolves each of the three cases.
  - A grep check in the test finds no `ProjectDir() / ".." / "greenhouse-edge"` left outside `SimPaths.cpp`.
- [ ] **E5.2 Staging.** `DirectoriesToAlwaysStageAsNonUFS` holds the config files the sim reads (`leaf_ids.json`, `lesion_schedule*.json`). Editor-only code (Python asset scripts, `CallInEditor` buttons, automation tests) is left out of the game target without errors.
- [ ] **E5.3 Package script.**
  - `package_mac.sh [Development|Shipping]` runs `RunUAT BuildCookRun -project=... -platform=Mac -clientconfig=<cfg> -build -cook -stage -pak -archive -archivedirectory=greenhouse-sim/Packaged/`.
  - Start with Development: logs and console stay on. Shipping comes once it works.
  - libzmq is static (`libzmq.a`), so there is no library to bundle.
  - Log the app's size and the build time.
- [ ] **E5.4 Check.**
  - Copy `GreenhouseSim.app` to a folder outside the repo; open it by double-click. The row, the robot and the camera view appear.
  - With the edge started by hand, a 60-frame run gives 0 resends and the same ground truth for frame 0 as the editor build (same seed).
  - Headless: `GreenhouseSim.app/Contents/MacOS/GreenhouseSim -RenderOffscreen -SimBridgeQuitAfter=60` runs from the E4 runner.
  - Commit.

## Task E6: start screen and edge launch

**Files:**
- Create:
  - `Source/GreenhouseSim/{Public,Private}/EdgeProcess.{h,cpp}` (starts and stops the edge as a child process);
  - `SimSession.{h,cpp}` (the run settings chosen on the start screen);
  - `Content/GreenhouseSim/UI/WBP_StartMenu`, `WBP_RunResults` (made by `Content/Python/make_ui_assets.py`).
- Modify: `GreenhouseGameMode.*` (show the start menu when not run headless), `SimLockstepSubsystem.*` (wait for Run before binding)
- Modify: `py/edge_app/app.py`: write `summary.json` (the evaluator's numbers for this run) at the end
- Test: `Private/Tests/EdgeProcessTest.cpp`, `tests/edge_app/test_summary.py`

**Interfaces:**
- Produces:
  - `FEdgeProcess::Start(const FSimSession&, FString& OutError) -> bool`, `Stop()` and `IsRunning()`.
  - Command line: `uv run -m edge_app --profile <p> --max-frames <days*route> [--no-spray] [--disease-settings ...] --detector <oracle|fake|http> [--detector-url ...]`. `--detector*` is new in E1.
  - `FSimSession`: `Seed`, `Days`, `DetectorBackend`, `DetectorUrl`, `bSpray`, `DiseaseSettings`, `EdgeDir`.
- [ ] **E6.1 Edge process.**
  - Finds `uv` on `PATH` or in `~/.local/bin` / `/opt/homebrew/bin`, and the edge folder from `-EdgeDir=`, else `../greenhouse-edge` next to the app's folder, else the dev path.
  - Edge output goes to `<RunsDir>/edge.log`.
  - Review focus 5: a missing uv or edge folder gives an error message with the fix. An edge that exits before connecting is reported within 10 s, not waited for.
  - Tests with a stub command (`/bin/sh -c "exit 3"`, and `sleep 30` then `Stop()`).
- [ ] **E6.2 Start menu.**
  - Seed, days, detector (`oracle` / `fake` / `http` + URL, with a "Test connection" button that calls `GET /v1/info`), spray on/off, disease settings (dropdown of `config/disease_settings*.yaml`) → **Run**.
  - `-NoStartMenu` and every headless run skip it, so the E4 runner is unchanged.
  - Test: `GreenhouseSim.UI.StartMenu` builds the widget, sets the fields and checks the `FSimSession` it produces.
- [ ] **E6.3 During and after the run.**
  - The existing HUD shows the day, frame, sprays and detector latency.
  - At the end, `WBP_RunResults` reads `summary.json`: AUDPC, % controlled, sprays (used / wasted), recall. It has buttons "Open run folder" and "Run again".
- [ ] **E6.4 Check.** From the packaged app (not the editor), on a fresh account or a machine with only uv installed:
  - Run → a 3-day season with the `fake` detector → the results screen shows the numbers of the run's `summary.json`.
  - Run again with `http` against `fake_detector`.
  - Remove uv from `PATH` and check the error message.
  - Commit.

## Task E7: Windows package (with a teammate)

- [ ] **E7.1** After B5.8 (Windows libzmq), a teammate runs the Windows equivalent of `package_mac.sh` (`RunUAT.bat ... -platform=Win64`) and repeats the E5.4 and E6.4 checks. Log the result and any path fixes.

## When the real model arrives

1. The model owner serves `docs/detector-api.md`.
2. Add a policy `model_vN` with `backend: http` and `url` to an experiment file, check it with "Test connection" or `curl /v1/info`, and run the experiment.
3. The report puts the model next to `oracle`, `fake_*` and `no_spray`. The headline number is **share of oracle benefit** ± sd over seeds, with detection recall by lesion size and days to first detection to explain it.
