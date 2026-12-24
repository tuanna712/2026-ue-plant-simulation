import json

import numpy as np
import pytest
from PIL import Image

import make_lesion_stamps as mls


def opaque_extent(alpha: np.ndarray) -> int:
    """Longest side of the box around the opaque (alpha > 127) pixels."""
    rows, cols = np.nonzero(alpha > 127)
    return int(max(rows.max() - rows.min() + 1, cols.max() - cols.min() + 1))


@pytest.fixture
def plantseg(tmp_path):
    """Tiny PlantSeg-shaped dataset: one 64 x 48 image with two lesions and a speck."""
    root = tmp_path / "plantseg"
    for split in ("train", "val"):
        (root / "images" / split).mkdir(parents=True)
        (root / "annotations" / split).mkdir(parents=True)
    rgb = np.zeros((48, 64, 3), np.uint8)
    rgb[..., 1] = 160  # green leaf
    mask = np.zeros((48, 64), np.uint8)
    mask[5:15, 5:20] = 3  # lesion A, class 3
    mask[30:40, 40:48] = 3  # lesion B
    mask[30:34, 44:46] = 0  # hole inside B
    mask[2, 60] = 3  # speck, below the minimum area
    rgb[mask > 0] = (120, 70, 30)
    for split in ("train", "val"):
        Image.fromarray(rgb).save(root / "images" / split / "leaf_0001.jpg", quality=100)
        Image.fromarray(mask).save(root / "annotations" / split / "leaf_0001.png")
    return root, rgb, mask


def test_refuses_non_train_split(plantseg, tmp_path):
    root, _, _ = plantseg
    for split in ("val", "test"):
        with pytest.raises(ValueError, match="train"):
            mls.cut_stamps(root, split, tmp_path / "out", count=5)
    with pytest.raises(SystemExit):
        mls.main(["--plantseg", str(root), "--split", "val", "--out", str(tmp_path / "out")])


def test_crop_alpha_matches_mask(plantseg, tmp_path):
    root, _, mask = plantseg
    out = tmp_path / "out"
    written = mls.cut_stamps(root, "train", out, count=10, size=None, pad=2, min_area=20)
    assert len(written) == 2  # the speck is dropped
    index = json.loads((out / "stamps.json").read_text())
    assert [s["file"] for s in index["stamps"]] == [p.name for p in written]

    for entry, path in zip(index["stamps"], written):
        stamp = np.asarray(Image.open(path))
        assert stamp.shape[2] == 4
        x0, y0, x1, y1 = entry["box"]  # padded box in the source image
        expected = (mask[y0:y1, x0:x1] > 0).astype(np.uint8) * 255
        assert np.array_equal(stamp[..., 3], expected)
        assert entry["source"] == "images/train/leaf_0001.jpg"
    # the hole in lesion B stays transparent
    b = np.asarray(Image.open(written[1]))
    assert b[..., 3].min() == 0 and b[2 + 2, 2 + 5, 3] == 0


def test_stamps_resized_to_square(plantseg, tmp_path):
    root, _, _ = plantseg
    written = mls.cut_stamps(root, "train", tmp_path / "out", count=1, size=64)
    assert len(written) == 1
    stamp = Image.open(written[0])
    assert stamp.size == (64, 64) and stamp.mode == "RGBA"
    assert opaque_extent(np.asarray(stamp)[..., 3]) == pytest.approx(mls.OPAQUE_FRACTION * 64, abs=2)


def test_synthetic_stamps_have_alpha(tmp_path):
    out = tmp_path / "synthetic"
    written = mls.synthetic_stamps(out, count=3, size=128, seed=1)
    assert [p.name for p in written] == ["lesion_stamp_001.png", "lesion_stamp_002.png", "lesion_stamp_003.png"]
    alphas = []
    for path in written:
        img = np.asarray(Image.open(path))
        assert img.shape == (128, 128, 4)
        alpha = img[..., 3]
        assert alpha[64, 64] == 255  # opaque centre
        assert alpha[0, 0] == 0 and alpha[-1, -1] == 0  # transparent corners
        assert 0 < (alpha > 0).mean() < 0.8
        assert opaque_extent(alpha) == pytest.approx(mls.OPAQUE_FRACTION * 128, abs=3)
        assert ((alpha > 0) & (alpha < 255)).any()  # soft edge
        centre = img[60:68, 60:68, :3].astype(int)
        assert (centre[..., 0] > centre[..., 2]).all()  # brown, not blue or green
        alphas.append(alpha)
    assert not np.array_equal(alphas[0], alphas[1])  # each blotch differs
    again = mls.synthetic_stamps(tmp_path / "again", count=1, size=128, seed=1)
    assert np.array_equal(np.asarray(Image.open(again[0])), np.asarray(Image.open(written[0])))
    index = json.loads((out / "stamps.json").read_text())
    assert index["source"] == "synthetic" and len(index["stamps"]) == 3


def test_cli_synthetic_uses_profile_default(tmp_path, monkeypatch):
    monkeypatch.setattr(mls, "default_out_dir", lambda profile: tmp_path / "stamps")
    assert mls.main(["--synthetic", "2"]) == 0
    assert len(list((tmp_path / "stamps").glob("lesion_stamp_*.png"))) == 2


def test_missing_dataset_is_a_clear_error(tmp_path):
    with pytest.raises(FileNotFoundError, match="images/train"):
        mls.cut_stamps(tmp_path / "nothing", "train", tmp_path / "out", count=1)
