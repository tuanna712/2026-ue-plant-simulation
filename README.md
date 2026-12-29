# Greenhouse spraying robot: simulation and edge app

Simulation, edge app, disease model and evaluation for the COMP5030 greenhouse spraying robot. The robot detects tomato leaf lesions from a wrist RGB-D camera, sprays them, and re-finds the same leaves days later to check the result. The edge app runs against a UE5 simulation or a real RealSense D435if on a Jetson Orin NX.

Team: Thong Vu Minh, Quynh-Hoa N. Dam, Nguyen Anh Tuan (VinUniversity, COMP5030 Computer Vision).

## Repository layout

| Path | What it is |
| --- | --- |
| `greenhouse-sim/` | Unreal Engine 5.9 project (desktop app): greenhouse scene, plants, lesions, simulated D435if, robot arm, `SimBridge` plugin |
| `greenhouse-edge/` | Python 3.12 (uv), later ROS 2 Jazzy: protocol, edge app, disease model, evaluator |
| `.claude/plan/` | Build plans (`yymmdd-hhmm-<topic>.md`) |
| `.claude/skills/project-structure/` | Folder layout and naming rules; read before adding files |

## Status

The simulator is built first ([sim-first plan](.claude/plan/261223-2328-sim-first-plan.md)). Until the real edge app exists, `greenhouse-edge/` holds only:

- `py/protocol`: the message schema shared with `SimBridge` (the contract between sim and edge).
- `py/oracle_edge`: a sample edge app that answers each frame with ground-truth boxes and sprays each lesion once. Numbers from oracle runs test the plumbing only.
- `py/fake_sim`: plays Unreal's side of the protocol with synthetic frames (or saved PNG frames), to test the edge side without Unreal.

## Components (planned)

| Path | What it does |
| --- | --- |
| `greenhouse-sim/Plugins/SimBridge` | ZeroMQ link to the edge app, camera capture, ground-truth export, arm and spray commands |
| `greenhouse-edge/ros_ws/src/sim_camera_bridge` | Receives frames from Unreal over ZeroMQ and publishes them on realsense-ros topics |
| `greenhouse-edge/ros_ws/src/lesion_detector` | D-FINE-N 640 + 2 tiles; backends `tensorrt`, `onnx_cpu`, `onnx_remote` |
| `greenhouse-edge/ros_ws/src/lesion_tracker` | Links detections across frames into 3D lesion tracks |
| `greenhouse-edge/ros_ws/src/spray_planner` | One spray per lesion track, skips lesions already sprayed |
| `greenhouse-edge/ros_ws/src/arm_executor` | Scan poses and nozzle aim, sent back to the sim |
| `greenhouse-edge/py/world_model` | Disease simulation: seeding, growth, spread, spray effect, day by day; runs with Unreal or headless |
| `greenhouse-edge/py/run_store` | SQLite run database (one `run.sqlite` per run) |
| `greenhouse-edge/py/reid_service` | Leaf segmentation and cross-day matching on point clouds |
| `greenhouse-edge/py/evaluator` | Detection recall by lesion size and the season criteria per policy |
| `greenhouse-edge/config/profiles` | `dev_mac.yaml` (laptop) and `target.yaml` (workstation + Jetson) |

## Requirements

- Unreal Engine **5.9** (same 5.9.x hotfix for everyone) from the Epic Games Launcher.
- C++ toolchain for your OS:
  - macOS: Xcode 26.1.1 (Xcode 26.4 is not compatible).
  - Windows: Visual Studio 2022 with the "Game development with C++" workload.
  - Linux: Epic's clang cross-toolchain for 5.9.
- [Git LFS](https://git-lfs.com/) (`git lfs install` once) and [uv](https://docs.astral.sh/uv/).
- Docker, only for the ROS 2 edge app later.

## Quick start (oracle phase)

```bash
git clone <repo> && cd <repo> && git lfs pull

# terminal 1: sample edge app
cd greenhouse-edge && uv run -m oracle_edge --profile dev_mac

# Unreal: open greenhouse-sim/GreenhouseSim.uproject (it compiles SimBridge on first open),
# then press Play on the L_GreenhouseRow map
```

Without Unreal, test the edge side with the fake sim (terminal 2, while the oracle runs in terminal 1):

```bash
cd greenhouse-edge && uv run -m fake_sim --profile dev_mac --frames-count 100
# or saved frames: --frames samples/sim_frames/   (frame_000001.png + frame_000001.json)
sqlite3 runs/dev_mac/<timestamp>/run.sqlite 'select * from day_summary'
```

Stop either process with Ctrl+C; the run database is closed cleanly.

The oracle simulates the disease with `world_model` by default. `--replay` plays the fixed `config/lesion_schedule.json` instead, and `--no-spray` records a baseline run. `--disease-settings config/disease_settings_scan.yaml` starts the season on four plant-2 leaflets the robot's one-plant scan route sees (with the random seeds of `disease_settings.yaml`, most lesions start where the scan never looks).

Detectors (profile section `detector`): `oracle` gives the ground-truth boxes, `fake` degrades them like a real model (recall by lesion size, false positives, box jitter, scores), and `http` asks a model server that implements [docs/detector-api.md](docs/detector-api.md), the contract for the team's model. A stand-in server finds lesions by colour, for testing the connection (its accuracy means nothing):

```bash
cd greenhouse-edge && uv run -m fake_detector --port 8710    # --latency-ms / --fail-rate make it slow or flaky
curl localhost:8710/v1/info
```

Headless seasons (no Unreal, about 0.1 s each) and the comparison:

```bash
cd greenhouse-edge
uv run -m world_model --policy no_spray          # every seed in season.seeds, season.days days
uv run -m world_model --policy oracle --detection-rate 0.8
uv run -m evaluator runs/dev_mac                 # table + runs/dev_mac/report.csv
```

Ground-truth point clouds for re-ID: start the sim (standalone `-game`, or Play with the same arguments) with `-PointCloudDir=<dir>` (relative to `greenhouse-sim/`) and, optionally, `-PointCloudPoints=N` (default 50000 per plant). At each day state it writes `<dir>/day_<NN>_plant_<N>.ply` for the 5 plants with leaf ids: binary little-endian PLY, ROS world frame in metres, with `x y z nx ny nz u v` floats and `plant_id leaf_id lesion_id` ints (`lesion_id` 0 = healthy). A folder under `greenhouse-edge/runs/` stays out of Git.

Disease parameters live in `config/disease_settings.yaml` (placeholder values until replaced from the build plan).

Later, the ROS 2 edge app replaces the oracle with the same protocol:

```bash
cd greenhouse-edge && docker compose -f docker/compose.dev.yaml up
```

## Working on Windows or Linux

The project is developed on macOS but opens on any OS that UE 5.9 supports.

- Unreal assets are platform-independent. C++ is compiled on each machine: right-click `GreenhouseSim.uproject` → "Generate Project Files" (or open the `.uproject` directly). Never commit `Binaries/`, `Intermediate/`, `Saved/` or generated `.sln`/`.xcworkspace` files.
- `SimBridge` links libzmq from `Plugins/SimBridge/Source/ThirdParty/zmq/lib/<Mac|Win64|Linux>/`. These libraries are committed on purpose.
- Packaged builds are made on the OS they are for.
- First open compiles shaders for your machine and takes a while.
- Renders differ slightly between machines (hardware ray tracing on NVIDIA, software Lumen on Mac). Score report numbers on one agreed machine.

## Target mode (Jetson Orin NX)

JetPack 7.2, ROS 2 Jazzy, TensorRT FP16 engines in `greenhouse-edge/models/`.

```bash
PROFILE=target ros2 launch sim_camera_bridge target.launch.py
```

For the real camera, launch `realsense2_camera` instead of `sim_camera_bridge`; the other nodes do not change.

## Tests and scoring

```bash
cd greenhouse-edge
uv run pytest                          # protocol, profiles, oracle_edge, run_store, fake_sim (+ world_model, evaluator)
uv run -m evaluator runs/<profile>/<timestamp>
```

Each run writes one SQLite database, `greenhouse-edge/runs/<profile>/<timestamp>/run.sqlite`: frames, ground truth, detections, sprays and the daily disease state of every lesion and leaf. The evaluator compares runs (AUDPC, severity, lesions controlled, spray use).

## Notes

- Latency numbers only count from the Jetson with TensorRT. Dev mode is for logic, not timing.
- Lesion stamp textures come from the PlantSeg **training** split only (`tools/make_lesion_stamps.py`).
- The robot arm is a UR5e built from Universal Robots' ROS 2 description (BSD-3-Clause): see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- Disease settings (r_s, d, L, r_spray, P) live in `greenhouse-edge/config/disease_settings.yaml` and are fixed before scored runs.
- Folder and file names follow [.claude/skills/project-structure/SKILL.md](.claude/skills/project-structure/SKILL.md).
