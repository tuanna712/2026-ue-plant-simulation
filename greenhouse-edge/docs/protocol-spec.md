# Sim ↔ edge protocol, schema version 3

The contract between the Unreal `SimBridge` plugin and the edge app. The reference implementation is `py/protocol/`; SimBridge mirrors it in C++ with the same message names (`FFrameMsg` ↔ `FrameMsg`). Any change to a field name, type or meaning bumps `SCHEMA_VERSION` in `py/protocol/codec.py` and is made on both sides in the same change.

## Sockets

ZeroMQ. Unreal binds, the edge connects. Endpoints come from `config/profiles/<profile>.yaml`.

| Port | Unreal | Edge | Messages |
| --- | --- | --- | --- |
| 5555 | PUSH (bind) | PULL (connect) | `frame`, `ground_truth`, `command_result` |
| 5556 | PULL (bind) | PUSH (connect) | `day_state`, `ack`, `detections`, `command` |

## Wire format

Every message is a 4-part ZeroMQ multipart message:

| Part | Content |
| --- | --- |
| 0 | Message type, ASCII (`frame`, `ground_truth`, ...) |
| 1 | Header: msgpack map with string keys; always has `schema_version` (int) |
| 2 | Blob 0: raw bytes, empty if unused |
| 3 | Blob 1: raw bytes, empty if unused |

- Images are row-major, no padding, top row first. RGB is `uint8`, 3 channels in R, G, B order. Depth is `uint16` little-endian, millimeters, 0 = no depth. Stencil is `uint16` little-endian: the leaf id, 0 = not a leaflet.
- Integers are msgpack ints, real numbers msgpack floats (float64), optional fields are `nil`.
- The receiver rejects a message with a different `schema_version`, an unknown type, a part count other than 4, a missing field or a blob of the wrong size.

## Conventions

- World frame: ROS REP 103, right-handed, meters, x forward, y left, z up. SimBridge converts from Unreal (left-handed, centimeters) before sending and back on receive.
- Pose: `{"position": [x, y, z], "orientation": [qx, qy, qz, qw]}`, unit quaternion.
- Camera poses are the pose of the camera **optical** frame in the world: z forward, x right, y down.
- **Depth is aligned to RGB** (like realsense `aligned_depth_to_color`): `depth_pose == rgb_pose` and both cameras have the same field of view; only the resolution may differ. RGB pixel `(u, v)` maps to depth pixel `(u · depth.width / rgb.width, v · depth.height / rgb.height)`.
- Intrinsics: `{"width", "height", "fx", "fy", "cx", "cy"}`, pinhole, no distortion.
- Box: `[x_min, y_min, x_max, y_max]` in pixels of the RGB image, origin at the top-left corner of the top-left pixel.
- IDs (`frame_id`, `lesion_id`, `plant_id`, `leaf_id`, `command_id`) are non-negative ints. `leaf_id` (1..65535) equals the leaflet's value in the stencil image. Unreal builds that image from two Custom Stencil passes (low byte, high byte), since Custom Stencil is 8 bit.

## Messages

### Sim → edge

**`frame`**: one RGB-D capture.
Header: `frame_id`, `sim_day`, `sim_time_s`, `rgb_intrinsics`, `depth_intrinsics`, `rgb_pose`, `depth_pose`.
Blob 0: RGB, `rgb_intrinsics.height × width × 3` bytes. Blob 1: depth, `depth_intrinsics.height × width × 2` bytes.

**`ground_truth`**: sent right after the `frame` with the same `frame_id`.
Header: `frame_id`, `lesions` (list of `{lesion_id, plant_id, leaf_id, box, size_px}`, `size_px` = visible lesion area in RGB pixels), `stencil_shape` (`[h, w]` or `nil`).
Blob 0: stencil if `stencil_shape` is set. Blob 1: empty.

**`command_result`**: a `command` finished.
Header: `command_id`, `ok` (bool), `detail` (string, empty on success), `hit_lesion_ids` (list of int). Unreal fills `hit_lesion_ids` with the lesions inside the spray footprint (stamp center within `r_spray` of the spray's hit point on the leaf); empty if nothing was sprayed or nothing was hit. `world_model` applies the spray effect only to these lesions.

### Edge → sim

**`day_state`**: all lesions at the start of a sim day. The edge owns the disease state (`config/lesion_schedule.json` in the oracle phase, `world_model` later). Unreal restamps the lesions, then captures frames with that `sim_day`. Stages: `latent` is not stamped; `active` is stamped and grows; `controlled` (sprayed and effective) is stamped with a dried look and does not grow.
Header: `sim_day`, `lesions` (list of `{lesion_id, plant_id, leaf_id, uv: [u, v] in 0..1, radius_mm, stage: "latent" | "active" | "controlled", sprayed}`).

**`ack`**: lockstep. Unreal renders frame N+1 only after `ack` with `frame_id = N`. If none arrives within `link.ack_timeout_s`, Unreal logs it and resends frame N.
Header: `frame_id`.

**`detections`**: detector output, drawn on the debug overlay.
Header: `frame_id`, `detections` (list of `{box, score, label}`).

**`command`**: move the arm and/or nozzle, optionally spray. Unreal executes commands in order and answers each with `command_result`.
Header: `command_id`, `arm_target` (pose or `nil`), `nozzle_target` (pose or `nil`), `spray` (bool), `spray_duration_s` (> 0 when `spray` is true).
`nozzle_target` is the nozzle's pose in the world, written like an optical frame: the nozzle sprays along its z axis; the roll about z is free (Unreal picks one the arm reaches). The spray lands on the first surface along z (within 40 cm). Unreal answers `ok` false with `detail` starting `unreachable` when the arm cannot get there (`DA_RobotConfig`: UR5e on a lift on the aisle's pipe rail). `arm_target` alone is not supported yet (`ok` false).

## Order

Start of each sim day: edge → `day_state`; Unreal restamps and starts capturing that day.

Within one frame:

1. Sim → `frame` N, then `ground_truth` N.
2. Edge → `detections` N, then any `command`s.
3. While waiting for `ack` N, the sim executes each `command` as it arrives (this may take sim time; no new frame is captured meanwhile) and answers each with a `command_result`.
4. When every command of frame N has its result, edge → `day_state` (only if the day ends with this frame), then `ack` N.
5. Sim applies the `day_state` if one came, then renders frame N+1.

The ack comes last so that the edge has all spray hits of the day before it computes the next day.

**Resends.** If the sim gets no message from the edge for `ack_timeout_s`, it resends `frame` N and `ground_truth` N. The edge answers a resent frame it already acked with the same `detections` and `ack` again (no new commands), and ignores a resent frame whose commands are still pending. A restarted edge treats it as a new frame.

## Version history

- **3**: `ground_truth` stencil is `uint16` (was `uint8`), so leaf ids go up to 65535 (a realistic tomato plant has 120–200 leaflets).
- **2**: `command_result.hit_lesion_ids`; lesion stages `latent` / `active` / `controlled` (was `latent` / `visible`).
- **1**: first version.
