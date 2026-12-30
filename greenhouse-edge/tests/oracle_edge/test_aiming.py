import math

import numpy as np
import pytest

from oracle_edge.aiming import backproject, depth_at, nozzle_pose, rotate
from protocol import FrameMsg, Intrinsics, Pose

RGB_K = Intrinsics(width=40, height=30, fx=20.0, fy=20.0, cx=20.0, cy=15.0)
DEPTH_K = Intrinsics(width=20, height=15, fx=10.0, fy=10.0, cx=10.0, cy=7.5)


def frame_with_depth(depth: np.ndarray, pose: Pose = Pose.identity()) -> FrameMsg:
    return FrameMsg(
        frame_id=1,
        sim_day=0,
        sim_time_s=0.0,
        rgb=np.zeros((30, 40, 3), dtype=np.uint8),
        depth=depth.astype(np.uint16),
        rgb_intrinsics=RGB_K,
        depth_intrinsics=DEPTH_K,
        rgb_pose=pose,
        depth_pose=pose,
    )


def test_backproject_center_pixel():
    point = backproject(20.0, 15.0, 1.0, RGB_K, Pose.identity())
    assert np.allclose(point, [0.0, 0.0, 1.0])


def test_backproject_off_center_pixel():
    point = backproject(30.0, 15.0, 2.0, RGB_K, Pose.identity())
    assert np.allclose(point, [1.0, 0.0, 2.0])  # (30 - 20) / 20 * 2


def test_backproject_uses_pose_translation():
    pose = Pose((1.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0))
    assert np.allclose(backproject(20.0, 15.0, 1.0, RGB_K, pose), [1.0, 0.0, 1.0])


def test_backproject_uses_pose_rotation():
    # 90 degrees about world z: camera z axis (forward) stays z; camera x maps to world y
    half = math.sqrt(0.5)
    pose = Pose((0.0, 0.0, 0.0), (0.0, 0.0, half, half))
    point = backproject(30.0, 15.0, 2.0, RGB_K, pose)
    assert np.allclose(point, [0.0, 1.0, 2.0])


def test_depth_at_scales_rgb_to_depth_pixel():
    depth = np.zeros((15, 20))
    depth[:, 10:] = 800  # right half of the depth image
    depth[:, :10] = 300
    frame = frame_with_depth(depth)
    assert depth_at(frame, 35.0, 15.0) == pytest.approx(0.8)  # rgb x 35 -> depth x 17.5
    assert depth_at(frame, 5.0, 15.0) == pytest.approx(0.3)


def test_depth_at_ignores_zeros_in_patch():
    depth = np.full((15, 20), 500)
    depth[7, 10] = 0
    assert depth_at(frame_with_depth(depth), 20.0, 15.0) == pytest.approx(0.5)


def test_depth_at_all_zero_is_none():
    assert depth_at(frame_with_depth(np.zeros((15, 20))), 20.0, 15.0) is None


def test_depth_at_image_corner_is_clipped():
    assert depth_at(frame_with_depth(np.full((15, 20), 400)), 0.0, 0.0) == pytest.approx(0.4)


def test_nozzle_pose_standoff():
    pose = nozzle_pose(np.array([0.0, 0.0, 1.0]), Pose.identity(), 0.15)
    assert np.allclose(pose.position, [0.0, 0.0, 0.85])
    assert pose.orientation == Pose.identity().orientation


def test_nozzle_pose_aims_at_an_off_axis_target():
    # A lesion 30 degrees right of the camera axis: the nozzle sprays along the camera-to-lesion ray, not along the axis.
    camera = Pose((0.1, 0.2, 0.3), (0.0, 0.0, math.sin(0.2), math.cos(0.2)))  # rolled 0.4 rad about its z
    target = backproject(20.0 + 20.0 * math.tan(math.radians(30)), 15.0, 0.8, RGB_K, camera)
    pose = nozzle_pose(target, camera, 0.15)
    ray = (target - np.array(camera.position)) / np.linalg.norm(target - np.array(camera.position))
    assert np.allclose(np.array(pose.position) + 0.15 * ray, target)
    assert np.allclose(rotate(pose.orientation, np.array([0.0, 0.0, 1.0])), ray)
    assert math.isclose(np.linalg.norm(pose.orientation), 1.0)
    # The smallest turn from the camera: the axis the turn is about (camera y here) keeps its direction.
    assert np.allclose(rotate(pose.orientation, np.array([0.0, 1.0, 0.0])), rotate(camera.orientation, np.array([0.0, 1.0, 0.0])))
