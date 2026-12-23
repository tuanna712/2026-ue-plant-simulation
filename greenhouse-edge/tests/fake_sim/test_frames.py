import json

import numpy as np
from PIL import Image

from fake_sim.frames import DEFAULT_DEPTH_K, DEFAULT_RGB_K, LESION_RGB, load_pair, synthetic_pair
from protocol import DayStateMsg, LesionStage, LesionState


def day(*lesions: LesionState) -> DayStateMsg:
    return DayStateMsg(2, lesions)


ACTIVE = LesionState(1, 0, 3, (0.25, 0.5), 8.0, LesionStage.ACTIVE, False)
LATENT = LesionState(2, 0, 4, (0.75, 0.5), 0.0, LesionStage.LATENT, False)
CONTROLLED = LesionState(3, 1, 7, (0.5, 0.25), 6.0, LesionStage.CONTROLLED, True)


def test_synthetic_pair_shapes_match_intrinsics():
    frame, gt = synthetic_pair(5, 2, day(ACTIVE))
    assert frame.frame_id == gt.frame_id == 5
    assert frame.sim_day == 2
    assert frame.rgb.shape == (DEFAULT_RGB_K.height, DEFAULT_RGB_K.width, 3)
    assert frame.depth.shape == (DEFAULT_DEPTH_K.height, DEFAULT_DEPTH_K.width)
    assert frame.depth_pose == frame.rgb_pose


def test_gt_box_covers_lesion_pixels():
    frame, gt = synthetic_pair(1, 2, day(ACTIVE))
    (lesion,) = gt.lesions
    ys, xs = np.nonzero(np.all(frame.rgb == LESION_RGB[LesionStage.ACTIVE], axis=-1))
    assert lesion.box.x_min <= xs.min() and xs.max() + 1 <= lesion.box.x_max
    assert lesion.box.y_min <= ys.min() and ys.max() + 1 <= lesion.box.y_max
    assert lesion.size_px == len(xs)
    assert (lesion.lesion_id, lesion.plant_id, lesion.leaf_id) == (1, 0, 3)


def test_latent_lesions_not_drawn():
    frame, gt = synthetic_pair(1, 2, day(LATENT))
    assert gt.lesions == ()
    assert not np.any(np.all(frame.rgb == LESION_RGB[LesionStage.ACTIVE], axis=-1))


def test_controlled_lesions_drawn_and_in_gt():
    frame, gt = synthetic_pair(1, 2, day(ACTIVE, CONTROLLED))
    assert {l.lesion_id for l in gt.lesions} == {1, 3}
    assert np.any(np.all(frame.rgb == LESION_RGB[LesionStage.CONTROLLED], axis=-1))


def test_load_pair_from_png_and_sidecar(tmp_path):
    rgb = np.zeros((DEFAULT_RGB_K.height, DEFAULT_RGB_K.width, 3), dtype=np.uint8)
    png = tmp_path / "frame_000001.png"
    Image.fromarray(rgb).save(png)
    sidecar = {"lesions": [{"lesion_id": 4, "plant_id": 0, "leaf_id": 2, "box": [1, 2, 5, 6], "size_px": 12}]}
    (tmp_path / "frame_000001.json").write_text(json.dumps(sidecar))
    frame, gt = load_pair(png, frame_id=9, sim_day=1)
    assert frame.frame_id == 9 and np.array_equal(frame.rgb, rgb)
    assert gt.lesions[0].lesion_id == 4
