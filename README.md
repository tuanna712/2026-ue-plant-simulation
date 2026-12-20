# Greenhouse-edge

Edge app, disease model and evaluation for the COMP5030 greenhouse spraying robot. The robot detects tomato leaf lesions from a wrist RGB-D camera, sprays them, and re-finds the same leaves days later to check the result. It runs against a UE5 simulation or a real RealSense D435if on a Jetson Orin NX.

Team: Thong Vu Minh, Quynh-Hoa N. Dam, Nguyen Anh Tuan (VinUniversity, COMP5030 Computer Vision).

## Components

| Path | What it does |
| --- | --- |
| `ros_ws/src/sim_camera_bridge` | Receives frames from Unreal over ZeroMQ and publishes them on realsense-ros topics |
| `ros_ws/src/lesion_detector` | D-FINE-N 640 + 2 tiles; backends `tensorrt`, `onnx_cpu`, `onnx_remote` |
| `ros_ws/src/lesion_tracker` | Links detections across frames into 3D lesion tracks |
| `ros_ws/src/spray_planner` | One spray per lesion track, skips lesions already sprayed |
| `ros_ws/src/arm_executor` | Scan poses and nozzle aim, sent back to the sim |
| `py/world_model` | Disease spread rules (spread, latent period, spray protection), no ROS |
| `py/reid_service` | Leaf segmentation and cross-day matching on point clouds |
| `py/evaluator` | Detection recall by lesion size and the season criteria per policy |
| `py/protocol` | Message schema shared with the Unreal `SimBridge` plugin |
| `config/profiles` | `dev_mac.yaml` (laptop) and `target.yaml` (workstation + Jetson) |

## Quick start (dev mode, macOS on Apple Silicon)

Needs Docker, [uv](https://docs.astral.sh/uv/) and the Unreal project open in UE 5.8.

```bash
# edge app (ROS 2 Jazzy, linux/arm64 container)
docker compose -f docker/compose.dev.yaml up

# optional: CoreML detector helper on the host
uv run py/detector_server.py --profile dev_mac

# then press Play in Unreal on the GreenhouseRow map
```

Without Unreal, replay saved frames with the fake sim:

```bash
uv run py/fake_sim.py --frames samples/frames/ --profile dev_mac
```

## Target mode (Jetson Orin NX)

JetPack 7.2, ROS 2 Jazzy, TensorRT FP16 engines in `models/`.

```bash
PROFILE=target ros2 launch sim_camera_bridge target.launch.py
```

For the real camera, launch `realsense2_camera` instead of `sim_camera_bridge`; the other nodes do not change.

## Tests and scoring

```bash
uv run pytest                          # world_model, evaluator, protocol
uv run -m evaluator runs/<run_id>      # score a run
```

Runs write `frames.jsonl`, `gt.jsonl`, `detections.jsonl` and `sprays.jsonl` to `runs/<profile>/<timestamp>/`.

## Notes

- Latency numbers only count from the Jetson with TensorRT. Dev mode is for logic, not timing.
- Lesion stamp textures come from the PlantSeg **training** split only (`tools/make_lesion_stamps.py`).
- Disease settings (r_s, d, L, r_spray, P) live in `config/disease_settings.yaml` and are fixed before scored runs.
