# Greenhouse spraying robot: simulation and edge app

Simulation, edge app, disease model and evaluation for the COMP5030 greenhouse spraying robot. The robot detects tomato leaf lesions from a wrist RGB-D camera, sprays them, and re-finds the same leaves days later to check the result. The edge app runs against an Unreal Engine 5.9 simulation now, and later against a real RealSense D435if on a Jetson Orin NX.

Team: Thong Vu Minh, Quynh-Hoa N. Dam, Nguyen Anh Tuan (VinUniversity, COMP5030 Computer Vision).

## What works today

- **The simulator** (`greenhouse-sim/`, Unreal 5.9): a greenhouse row of five procedural tomato plants with leaf ids, 65 background plants, lesions that grow day by day, a simulated D435if camera (RGB, depth, leaf-id stencil) and a UR5e arm that scans and sprays.
- **A sample edge app** (`greenhouse-edge/`, Python 3.12): it talks to the simulator over ZeroMQ, runs the disease model day by day, sprays the lesions it detects and records everything in one SQLite database per run.
- **Detectors:** ground truth (`oracle`), a ground truth degraded like a real model (`fake`), or a model server over HTTP (`http`, contract in [docs/detector-api.md](docs/detector-api.md)), for the team's YOLO model.
- **Evaluation:** an evaluator compares runs (AUDPC, severity, lesions controlled, sprays).

Next: spraying from detections, a whole-row scan, detection and effectiveness metrics, and a packaged app that opens without the editor ([Phase E plan](.claude/plan/261229-1303-model-api-evaluation-app-plan.md)).

## Set up on your machine

Works on macOS, Windows and Linux. Expect about an hour the first time, most of it installing Unreal and compiling shaders.

### 1. Install the tools

| Tool | macOS | Windows | Linux |
| --- | --- | --- | --- |
| Unreal Engine **5.9.0** | Epic Games Launcher | Epic Games Launcher | Linux build from [unrealengine.com/linux](https://www.unrealengine.com/linux) (unzip it, e.g. to `~/UE_5.9`) |
| C++ compiler | **Xcode 26.1.1** (Xcode 26.4 does not work with 5.9) | **Visual Studio 2022 17.14** or **2026 18.0**, workload "Game development with C++", Windows SDK 10.0.22621 or newer | the clang toolchain in the engine download (`v26_clang-20.1.8-rockylinux8`) |
| Git + [Git LFS](https://git-lfs.com/) | `brew install git-lfs` | [git-scm.com](https://git-scm.com/) (includes LFS) | `sudo apt install git git-lfs` |
| [uv](https://docs.astral.sh/uv/) (Python 3.12 is installed by uv) | `brew install uv` | `winget install astral-sh.uv` | `curl -LsSf https://astral.sh/uv/install.sh \| sh` |
| CMake (only to build the ZeroMQ library, step 3) | not needed | `winget install Kitware.CMake` | `sudo apt install cmake` |

Everyone uses the same engine version, 5.9.0. Turn off engine auto-updates in the launcher so it stays there.

### 2. Get the code

```bash
git lfs install                      # once per machine
git clone -b sim-first https://github.com/tuanna712/2026-ue-plant-simulation.git
cd 2026-ue-plant-simulation
git lfs pull                         # Unreal assets, textures and libraries (the whole clone is about 50 MB)
```

The repository is private: ask Tuan for access. Work happens on the `sim-first` branch for now.

On Windows, clone to a short path such as `C:\dev\`: Unreal's build paths get long. Also run `git config --global core.longpaths true` once.

### 3. ZeroMQ library (Windows and Linux, only if it is not in the repo yet)

The `SimBridge` plugin links a static libzmq from `greenhouse-sim/Plugins/SimBridge/Source/ThirdParty/zmq/lib/<Mac|Win64|Linux>/`. Only the Mac library is committed so far. The first person on Windows or Linux builds it once and commits it, so nobody else has to:

```powershell
# Windows (PowerShell, in greenhouse-sim\Plugins\SimBridge\Source\ThirdParty\zmq)
powershell -ExecutionPolicy Bypass -File build_windows.ps1
git add lib/Win64/libzmq.lib; git commit -m "build(sim): libzmq for Win64"; git push
```

```bash
# Linux (in greenhouse-sim/Plugins/SimBridge/Source/ThirdParty/zmq)
./build_linux.sh ~/UE_5.9            # uses the engine's clang and libc++, so the library links with Unreal
git add lib/Linux/libzmq.a && git commit -m "build(sim): libzmq for Linux" && git push
```

The two scripts have not been tried yet. If one fails, send the log it names (`cmake.log` or `build.log`).

### 4. Build and open the simulator

The C++ code is compiled on each machine. Opening the project does it:

- **macOS:** double-click `greenhouse-sim/GreenhouseSim.uproject`. When it asks to rebuild the missing modules, click **Yes**.
- **Windows:** right-click `GreenhouseSim.uproject` → **Generate Visual Studio project files**, then double-click it and click **Yes** to rebuild. Or open the generated `GreenhouseSim.sln` and build `GreenhouseSimEditor` / `Development Editor`.
- **Linux:** build from a terminal, then open:

  ```bash
  ~/UE_5.9/Engine/Build/BatchFiles/Linux/Build.sh GreenhouseSimEditor Linux Development -project="$PWD/greenhouse-sim/GreenhouseSim.uproject"
  ~/UE_5.9/Engine/Binaries/Linux/UnrealEditor "$PWD/greenhouse-sim/GreenhouseSim.uproject"
  ```

The editor opens `L_GreenhouseRow`. The first open compiles shaders for your machine and takes a while. The plants are generated when the level loads, so it takes a few seconds before they appear.

If the rebuild fails, build from a terminal to see the error:

```bash
# macOS (Windows: Engine\Build\BatchFiles\Build.bat with "Win64" instead of "Mac")
"/Users/Shared/Epic Games/UE_5.9/Engine/Build/BatchFiles/Mac/Build.sh" GreenhouseSimEditor Mac Development -project="$PWD/greenhouse-sim/GreenhouseSim.uproject"
```

### 5. Set up the edge app

```bash
cd greenhouse-edge
uv sync                              # creates .venv with Python 3.12 and the dependencies
uv run pytest -q                     # all tests should pass
```

### 6. First run

1. Terminal: `cd greenhouse-edge`, then `uv run -m oracle_edge --profile dev_mac --disease-settings config/disease_settings_scan.yaml`. It waits for the simulator.
2. In the editor, press **Play** (the green triangle in the toolbar).

The robot scans plant 2 and sprays the lesions it sees. The status line on the camera view in the corner counts the frames and acks. Stop Play, then stop the edge app with Ctrl+C. The run is in `greenhouse-edge/runs/dev_mac/<timestamp>/run.sqlite`.

The `dev_mac` profile works on every OS: sim and edge on one machine, talking over `localhost:5555` and `5556`.

### Troubleshooting

| Symptom | Fix |
| --- | --- |
| Assets fail to load, or `.uasset` files are about 130 bytes | Git LFS files were not downloaded: `git lfs install`, then `git lfs pull` |
| Build error `zmq: ... libzmq ... is missing` | Step 3 (or `git lfs pull` if a teammate already committed the library) |
| macOS: the build complains about the SDK or Xcode | Use Xcode 26.1.1: `sudo xcode-select -s /Applications/Xcode_26.1.1.app` (your app name may differ) |
| Windows: "path too long" errors | Clone to a short path (step 2) |
| "The following modules are missing or built with a different engine version" | Click **Yes**; that is the normal first build |
| The edge app waits and nothing happens | Press Play in the editor; check that nothing else uses ports 5555/5556 |
| Plants look plain green, without leaf textures | Shaders are still compiling (see the bottom-right counter of the editor) |

## Everyday use

All commands below run in `greenhouse-edge/`.

**Without Unreal:** the fake sim plays Unreal's side of the protocol with synthetic frames:

```bash
uv run -m oracle_edge --profile dev_mac          # terminal 1
uv run -m fake_sim --profile dev_mac --frames-count 100   # terminal 2
```

**Edge app options:** `world_model` simulates the disease by default. The options are:
- `--replay` plays the fixed `config/lesion_schedule.json`.
- `--no-spray` records a baseline run.
- `--disease-settings config/disease_settings_scan.yaml` seeds lesions on the four plant-2 leaflets that the one-plant scan route sees. With the random seeds in `disease_settings.yaml`, most lesions start where the scan never looks.

**Detectors** (profile section `detector`):
- `oracle` gives the ground-truth boxes.
- `fake` degrades them like a real model: recall by lesion size, false positives, box jitter and scores.
- `http` asks a model server that implements [docs/detector-api.md](docs/detector-api.md).

A stand-in server finds lesions by colour. It is for testing the connection; its accuracy means nothing:

```bash
uv run -m fake_detector --port 8710    # --latency-ms / --fail-rate make it slow or flaky
curl localhost:8710/v1/info
```

**Headless seasons** (no Unreal, about 0.1 s each) and the comparison:

```bash
uv run -m world_model --policy no_spray          # every seed in season.seeds, season.days days
uv run -m world_model --policy oracle --detection-rate 0.8
uv run -m evaluator runs/dev_mac                 # table + runs/dev_mac/report.csv
```

**Ground-truth point clouds** (for re-ID): start the sim with `-PointCloudDir=<dir>`. The folder is relative to `greenhouse-sim/`; a folder under `greenhouse-edge/runs/` stays out of Git. `-PointCloudPoints=N` sets the points per plant (default 50000).

At each day state the sim writes `<dir>/day_<NN>_plant_<N>.ply` for the 5 plants with leaf ids. The files are binary little-endian PLY in the ROS world frame, in metres. Each point has `x y z nx ny nz u v` floats and `plant_id leaf_id lesion_id` ints (`lesion_id` 0 = healthy).

**The run database:** each run writes `runs/<profile>/<timestamp>/run.sqlite`, which holds the frames, ground truth, detections, sprays and the daily state of every lesion and leaf. `sqlite3 runs/dev_mac/<timestamp>/run.sqlite 'select * from day_summary'` gives a quick look.

## Tests

```bash
cd greenhouse-edge && uv run pytest -q
```

Unreal automation tests run headless with the editor closed, after a build. Replace `UnrealEditor-Cmd` with your OS's binary:
- macOS: `/Users/Shared/Epic Games/UE_5.9/Engine/Binaries/Mac/UnrealEditor-Cmd`
- Windows: `...\Engine\Binaries\Win64\UnrealEditor-Cmd.exe`
- Linux: `~/UE_5.9/Engine/Binaries/Linux/UnrealEditor-Cmd`

```bash
UnrealEditor-Cmd "$PWD/greenhouse-sim/GreenhouseSim.uproject" -game \
  -ExecCmds="Automation RunTests SimBridge+GreenhouseSim; Quit" -unattended -nullrhi -nosplash -nosound -stdout
```

Count `Result={Success}` in the output. In the editor: Tools → Session Frontend → Automation.

## Repository layout

| Path | What it is |
| --- | --- |
| `greenhouse-sim/` | Unreal Engine 5.9 project: greenhouse scene, plants, lesions, simulated D435if, UR5e arm |
| `greenhouse-sim/Plugins/SimBridge` | ZeroMQ link to the edge app, lockstep, camera frames, ground truth, arm and spray commands |
| `greenhouse-sim/Content/Python/` | Editor scripts that build the assets and the level (`make_greenhouse_row.py` rebuilds `L_GreenhouseRow`) |
| `greenhouse-edge/py/protocol` | Message schema shared with `SimBridge` ([spec](greenhouse-edge/docs/protocol-spec.md)) |
| `greenhouse-edge/py/oracle_edge` | Sample edge app (renamed `edge_app` in Phase E) |
| `greenhouse-edge/py/detector`, `py/fake_detector` | Detector backends and the stand-in model server |
| `greenhouse-edge/py/world_model` | Disease simulation: seeding, growth, spread, spray effect, day by day |
| `greenhouse-edge/py/run_store`, `py/evaluator` | SQLite run database and the run comparison |
| `greenhouse-edge/py/fake_sim` | Unreal's side of the protocol, for tests without Unreal |
| `greenhouse-edge/config/` | Profiles (`profiles/dev_mac.yaml`), disease settings, leaf registry |
| `docs/` | Contracts for the team (the detector API) |
| `.claude/plan/` | Build plans and the implementation checklist |
| `.claude/skills/project-structure/` | Folder layout and naming rules; read before adding files |

## Working across operating systems

- Unreal assets are the same on every OS; the C++ is compiled on each machine. Never commit `Binaries/`, `Intermediate/`, `Saved/`, `DerivedDataCache/` or the generated `.sln`/`.xcworkspace` files (`.gitignore` already skips them).
- Platform libraries live in `ThirdParty/<lib>/lib/<Mac|Win64|Linux>/` and are committed on purpose (Git LFS).
- File names: ASCII, no spaces, and the exact case (Linux is case-sensitive). See [the naming rules](.claude/skills/project-structure/SKILL.md).
- Renders differ slightly between machines (hardware ray tracing on NVIDIA, software Lumen on Mac). Report numbers from one agreed machine.
- The level saves only the plants' settings; their geometry is generated on load. Keep it that way: `make_greenhouse_row.py` fails if the level grows past 100 MB, and GitHub refuses Git LFS files over 2 GB.

## Later: ROS 2 and the Jetson

The ROS 2 Jazzy edge app (Docker on the dev machine, JetPack 7.2 with TensorRT FP16 on the Jetson Orin NX) replaces the sample edge app with the same protocol. For the real camera, `realsense2_camera` replaces the sim camera bridge. Latency numbers only count from the Jetson with TensorRT; dev mode is for logic, not timing.

## Notes

- Lesion stamp textures come from the PlantSeg **training** split only (`greenhouse-edge/tools/make_lesion_stamps.py`).
- The robot arm is a UR5e built from Universal Robots' ROS 2 description (BSD-3-Clause); libzmq is MPL-2.0. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- Disease settings (r_s, d, L, r_spray, P) live in `greenhouse-edge/config/disease_settings.yaml`; the values are placeholders until they are fixed before scored runs.
