# Dev mode on a MacBook Pro M5: simulation build plan

As of 2026-12-20, updated 2026-12-23. Companion to the [Unreal simulation build plan](https://claude.ai/artifact/FA3uAtG46rnT8TJDqVW2vL).

> **Updated 2026-12-23.** The engine is now **UE 5.9** (desktop app, no web build). The build order in section 7 is replaced by [261223-2328-sim-first-plan.md](261223-2328-sim-first-plan.md): the Unreal sim is built first against an oracle edge stub, and the Docker/ROS 2 edge app comes after. Folder and file names follow `.claude/skills/project-structure/`. The rest of this plan (profiles, detector backends, networking, Mac pitfalls) still applies to phase C of the sim-first plan.

## 1. What dev mode is

Dev mode runs the whole loop of detect, spray, revisit and compare on one MacBook Pro M5, with no Jetson, no RealSense and no NVIDIA GPU. It is for building and debugging the scene, the data flow and the logic. It is **not** for any number that goes into the report.

| Part | Dev mode (Mac) | Target mode (workstation + Jetson) |
| --- | --- | --- |
| Unreal Engine 5.9 | Native on macOS, Metal | Workstation GPU |
| Edge app (ROS 2 Jazzy) | Docker container (linux/arm64 on the Mac) | Native on the Orin NX, JetPack 7.2 |
| Lesion detector | ONNX Runtime (CPU in Docker, or CoreML in a native helper) | TensorRT 11.2 FP16 engine |
| Sim ↔ edge link | ZeroMQ over localhost | ZeroMQ over wired GbE |
| `world_model`, `evaluator` | Native Python on macOS | Same code on the workstation |
| `reid_service` | CPU, small clouds, or stubbed | Workstation GPU |
| Clock mode | Lockstep only | Lockstep for scoring, real time for the demo |

Rule: everything differs only by a config profile (`dev_mac` vs `target`). No `if mac:` branches in the logic.

What dev mode cannot tell you:

- Latency. The 29.5 ms p95 is a TensorRT number on the Orin NX. A Mac number means nothing for the report.
- Exact detector outputs. ONNX Runtime FP32 and TensorRT FP16 boxes will differ slightly. Score the transfer check (build step 4) on the target engine before trusting it.
- GPU training or CUDA-only ops (PointNet++ CUDA kernels).

## 2. Machine setup

### 2.1 Hardware and OS checks

- MacBook Pro M5. Epic recommends 32 GB RAM or more (16 GB minimum). With 16–24 GB, keep the greenhouse to 5 plants in dev mode and close Docker when you are only working in the editor.
- Free disk: about 150 GB (engine ~60 GB, derived data cache, project, Docker images).
- Plug in power when running the editor; set Low Power Mode off.

### 2.2 Unreal Engine 5.9

1. Check the current [macOS development requirements](https://dev.epicgames.com/documentation/en-us/unreal-engine/macos-development-requirements-for-unreal-engine) page first. As of December 2026 it lists macOS 14.5 or later, **Xcode 26.0 minimum, 26.1.1 recommended, and Xcode 26.4 not compatible**; the 5.9 release notes also recommend Xcode 26.1.1.
2. Install Xcode with a version manager so you can pin it:
   ```bash
   brew install xcodesorg/made/xcodes
   xcodes install 26.1.1
   sudo xcode-select -s /Applications/Xcode-26.1.1.app
   xcodebuild -version
   ```
   Turn off automatic Xcode updates in the App Store.
3. Install the Epic Games Launcher, then UE 5.9 with these options: Engine Source (for debugging), Starter Content off, Templates on, target platforms only macOS.
4. If the editor crashes at launch after a macOS update (reported on the [Unreal forums](https://forums.unrealengine.com/t/ue-5-8-preview-on-macos-xcode-26-5-is-crashing/2722969) for 5.8 on some 26.x versions; check whether it still applies to 5.9), the workaround in that thread is to launch with `-BindlessOff` (bindless rendering off for Metal) and clear `DerivedDataCache/`. It may cost some performance. Do not upgrade macOS mid-sprint without checking that thread.
5. Nanite on Apple Silicon is beta and Lumen uses software ray tracing on Mac. Both are fine for dev; set `r.Lumen.HardwareRayTracing 0` in dev to avoid the experimental path.

### 2.3 Command-line tools

```bash
brew install git git-lfs cmake ninja zeromq cppzmq msgpack-cxx uv
git lfs install
```

- `uv` manages the Python environments (Python 3.12, matching Ubuntu 24.04 on the Jetson).
- `zeromq` + `cppzmq` give the headers and library for the Unreal plugin on macOS.

### 2.4 Docker for ROS 2

1. Install Docker Desktop (or OrbStack, which is lighter on a laptop). Give it 6–8 CPU cores and 8 GB RAM.
2. Use the official `ros:jazzy-ros-base` image. It is published for linux/arm64 (the same CPU architecture as the Orin NX, so packages and wheels behave the same on the Mac) and linux/amd64. Do not pin the platform in compose: teammates on Intel/AMD Windows or Linux then get the native amd64 image instead of slow emulation.
3. Docker on macOS runs in a Linux VM with no access to the Apple GPU or Neural Engine. Anything inside the container runs on CPU.

## 3. Repositories and layout

Two repos, as in the build plan.

```
greenhouse-sim/                 # Unreal project, Git + LFS
├── GreenhouseSim.uproject
├── Config/
├── Content/GreenhouseSim/
│   ├── Plants/                 # split leaflet meshes, BP_TomatoPlant
│   ├── Lesions/                # stamp textures from PlantSeg crops, M_Leaf
│   ├── Robot/                  # arm, nozzle, Niagara spray
│   └── Maps/L_GreenhouseRow.umap
├── Plugins/SimBridge/          # C++: ZeroMQ publisher/subscriber, capture, GT export
│   └── Source/ThirdParty/zmq/  # libzmq per platform (Mac/Linux/Win)
└── .gitattributes              # *.uasset *.umap *.png *.fbx filter=lfs

greenhouse-edge/                # Python/ROS 2, plain Git
├── docker/
│   ├── Dockerfile.dev          # FROM ros:jazzy-ros-base (arm64 or amd64)
│   └── compose.dev.yaml
├── config/profiles/
│   ├── dev_mac.yaml
│   └── target.yaml
├── ros_ws/src/
│   ├── sim_camera_bridge/
│   ├── lesion_detector/        # backend interface: tensorrt | onnx_cpu | onnx_remote
│   ├── lesion_tracker/
│   ├── spray_planner/
│   └── arm_executor/
├── py/
│   ├── world_model/            # disease spread, no ROS dependency
│   ├── evaluator/              # Table 5 criteria, detection by lesion size
│   ├── reid_service/
│   └── protocol/               # message schema shared with SimBridge
├── tools/
│   ├── make_lesion_stamps.py   # PlantSeg train masks -> RGBA crops
│   └── export_onnx.py          # D-FINE-N -> ONNX, static 640x640
└── tests/
```

`protocol/` is the single source of truth for message fields. The C++ side mirrors it; a test checks a round trip.

## 4. Configuration profile

`config/profiles/dev_mac.yaml`:

```yaml
profile: dev_mac
link:
  frames_endpoint: tcp://host.docker.internal:5555   # Unreal -> bridge (Unreal binds on macOS)
  commands_endpoint: tcp://host.docker.internal:5556 # arm_executor -> Unreal
  clock: lockstep
camera:
  rgb_hfov_deg: 69
  rgb_vfov_deg: 42
  depth_size: [848, 480]
  fps: 30            # nominal; lockstep ignores wall time
  depth_noise: true
detector:
  backend: onnx_cpu  # onnx_cpu | onnx_remote | tensorrt
  model: models/dfine_n_640.onnx
  tiles: 2
  score_threshold: 0.25
scene:
  plants: 5          # 10 in target
world_model:
  seed: 0
  settings: config/disease_settings.yaml   # r_s, d, L, r_spray, P
reid:
  mode: mesh_sampled_only   # fused depth is heavy on CPU
logs_dir: runs/dev_mac/
```

`target.yaml` changes only the endpoints (Jetson IP), `detector.backend: tensorrt`, `scene.plants: 10`, `clock` and `reid.mode`.

## 5. Detector in dev mode

The `lesion_detector` node calls a backend interface so the node code is the same on Mac and Jetson.

```python
class DetectorBackend(Protocol):
    def infer(self, rgb: np.ndarray) -> list[Box]: ...   # tiling + merge inside
```

- **`onnx_cpu` (start here).** Export D-FINE-N 640 to ONNX with static 640 × 640 input (`tools/export_onnx.py`) and run ONNX Runtime CPU inside Docker. Expect hundreds of ms per frame with two tiles; lockstep makes that harmless.
- **`onnx_remote` (if CPU is too slow).** Run a small native macOS helper (`py/detector_server.py`) with ONNX Runtime and the [CoreML execution provider](https://onnxruntime.ai/docs/execution-providers/CoreML-ExecutionProvider.html) (`ModelFormat=MLProgram`, `MLComputeUnits=ALL`, `RequireStaticInputShapes=1`, `ModelCacheDirectory` set). The node sends each tile over ZeroMQ REQ/REP to it. Some DETR ops may fall back to CPU; that is fine for dev.
- **`tensorrt`** only on the Jetson, with the engines already built.

Check once: on 20 PlantSeg validation images, the ONNX boxes should match the PyTorch boxes (IoU > 0.95 for matched boxes). This catches export bugs before you blame the renderer.

## 6. Networking on one Mac

- Unreal (native macOS) **binds** ZeroMQ sockets on `*:5555` (frames out) and `*:5556` (commands in).
- The container **connects** to `host.docker.internal`. No port publishing needed for this direction. Docker Desktop on macOS and Windows provides that name; on Linux add `extra_hosts: ["host.docker.internal:host-gateway"]` to the service (included below).
- All ROS 2 nodes run inside the same container (or one compose network), so DDS discovery stays inside Docker. Do not try to run ROS 2 natively on macOS.
- `onnx_remote` helper binds `*:5557` on macOS; the detector node connects to `host.docker.internal:5557`.

`docker/compose.dev.yaml`:

```yaml
services:
  edge:
    build: { context: .., dockerfile: docker/Dockerfile.dev }
    extra_hosts:
      - "host.docker.internal:host-gateway"   # needed on Linux, harmless elsewhere
    volumes:
      - ../:/ws
    environment:
      - PROFILE=dev_mac
      - ROS_DOMAIN_ID=42
    command: bash -lc "source /opt/ros/jazzy/setup.bash && colcon build --symlink-install && source install/setup.bash && ros2 launch sim_camera_bridge dev.launch.py"
```

`docker/Dockerfile.dev`:

```dockerfile
FROM ros:jazzy-ros-base
RUN apt-get update && apt-get install -y python3-pip python3-zmq python3-msgpack \
    ros-jazzy-cv-bridge ros-jazzy-tf2-ros && rm -rf /var/lib/apt/lists/*
RUN pip install --break-system-packages onnxruntime numpy opencv-python-headless
WORKDIR /ws/ros_ws
```

## 7. Step-by-step plan on the Mac

Each step maps to the build plan's 10 steps. "Mac" means fully doable in dev mode.

1. **Set up the machine (day 1, Mac).** Sections 2–3. Done when: an empty `GreenhouseSim` C++ project opens and builds in Xcode, and `docker compose -f docker/compose.dev.yaml run edge ros2 topic list` works.
2. **Write the protocol first (day 2, Mac).** Define in `py/protocol/`: `FrameMsg` (frame_id, sim_day, t, rgb bytes, depth uint16 bytes, intrinsics, camera pose), `GroundTruthMsg` (per visible lesion: lesion_id, leaf_id, box, size_px; stencil mask optional), `CommandMsg` (arm pose target, spray on/off, nozzle pose), `AckMsg` (frame_id, for lockstep). Done when: a Python fake sim sends frames from PNG files and the bridge publishes them as ROS topics.
   - The fake sim (`py/fake_sim/`) is worth keeping: it lets the edge app be developed while the Unreal side is unfinished, and it is your regression test.
3. **Plant scene with leaf IDs (week 1, Mac).** Build step 2. Split the Fig. 7 assets into leaflet components, tag `plant_id` and `leaf_id`, set Custom Stencil. Start with 5 plants. Done when: a stencil capture shows one value per leaflet.
4. **Lesion system (week 1–2, Mac).** Build step 3. Run `tools/make_lesion_stamps.py` on PlantSeg **training** masks only, build per-leaflet UV render targets, stamp from JSON, grow by r(t), export GT boxes. Done when: GT boxes overlay correctly on a still.
5. **Transfer check, first pass (week 2, Mac).** Build step 4. Render 20 frames, run the ONNX detector, compare small-lesion recall with the real numbers. This is a quick signal only; repeat it on the Jetson TensorRT engine before calling the gate passed.
6. **Simulated D435if (week 2, Mac).** Build step 5. SceneCapture RGB + depth, noise, async readback (Metal supports it). Done when: back-projected depth of a known leaf lands within a few mm of the mesh with noise off.
7. **SimBridge plugin and lockstep loop (week 3, Mac).** Build step 6 without latency. Package libzmq as a ThirdParty module (macOS dylib from Homebrew for dev; Linux/Windows builds added before moving to the workstation). Unreal waits for `AckMsg` before rendering the next frame. Done when: Unreal → Docker detector → boxes drawn back in Unreal on a debug overlay.
8. **Arm, tracker, spraying (week 3–4, Mac).** Build step 7. All logic is CPU-light, so the Mac is fine. Done when: one plant scanned and each visible lesion sprayed once, with the spray log.
9. **Disease model and day loop (week 4, Mac).** Build step 8. `world_model` is pure Python with unit tests (spread, latent, spray protection, seeding). Done when: tests pass and a 14-day run without spraying shows spread in Unreal.
10. **Revisit and re-ID, stubbed (week 5, Mac + workstation).** Build step 9. On the Mac, export mesh-sampled clouds and check the plumbing with a GT-segmentation stub. Run the real segmenter and matcher on the workstation GPU.
11. **Move to target (week 5).** Copy the Unreal project to the workstation, rebuild SimBridge for that OS, flash the Jetson, switch to `target.yaml`. Re-run the transfer check on TensorRT, then measure latency in real-time mode. Then build step 10: the season runs and the demo video.

## 8. Daily workflow

```bash
# terminal 1: edge app
cd greenhouse-edge && docker compose -f docker/compose.dev.yaml up

# terminal 2 (optional): CoreML detector helper
uv run py/detector_server.py --profile dev_mac

# Unreal: open GreenhouseSim.uproject, Play In Editor on L_GreenhouseRow
# Logs land in runs/dev_mac/<timestamp>/ : frames.jsonl, gt.jsonl, detections.jsonl, sprays.jsonl

# score a run
uv run -m evaluator runs/dev_mac/<timestamp>
```

- Unit tests (`world_model`, `evaluator`, `protocol`) run natively: `uv run pytest`.
- Keep `fake_sim` tests in CI so the edge app never depends on Unreal to be tested.
- Commit `.uasset` changes in small pieces; Unreal binaries do not merge. Lock big maps with `git lfs lock` if two people edit them.

## 9. Mac-specific pitfalls

- **Xcode or macOS auto-update** can break the editor. Pin Xcode with `xcodes`, read the requirements page before updating.
- **Shader compile on first open** takes a long time on a laptop. Let it finish once; keep `DerivedDataCache/` out of Git.
- **Thermals.** Long lockstep runs throttle. Run season sweeps in `world_model` alone (no Unreal) as the build plan suggests.
- **Docker has no GPU** on macOS; never benchmark inside it.
- **ROS 2 natively on macOS** is not a supported platform for Jazzy. Stay in Docker.
- **Path case.** macOS file systems are case-insensitive by default, Linux is not. Keep asset and Python file names lowercase or consistent, or the Jetson build breaks.
- **libzmq per platform.** The Homebrew dylib only covers macOS. Teammates on Windows and Linux need their libraries in `ThirdParty/zmq/lib/<Mac|Win64|Linux>/` as soon as SimBridge exists (sim-first step B5), not only at the move to target.

## 10. Open questions

- RAM of the M5 MacBook Pro (sets how many plants dev mode can render).
- Which arm model to use (build plan guesses a UR5e-sized 6-DoF arm).
- Whether the workstation runs Linux or Windows (changes the libzmq build for step 11).

## Sources

- [macOS development requirements for Unreal Engine](https://dev.epicgames.com/documentation/en-us/unreal-engine/macos-development-requirements-for-unreal-engine), Epic Games
- [UE 5.8 preview on macOS & Xcode 26.5 is crashing](https://forums.unrealengine.com/t/ue-5-8-preview-on-macos-xcode-26-5-is-crashing/2722969), Unreal Engine forums
- [CoreML Execution Provider](https://onnxruntime.ai/docs/execution-providers/CoreML-ExecutionProvider.html), ONNX Runtime
- [ROS Jazzy Docker images](https://discourse.openrobotics.org/t/ros-jazzy-docker-images/37879), Open Robotics
- [Is ROS 2 Jazzy the correct version for JetPack 7.2.1?](https://forums.developer.nvidia.com/t/is-ros2-jazzy-the-correct-version-to-use-with-jetpack-7-2-1-ubuntu-24-04/382439), NVIDIA Developer Forums
