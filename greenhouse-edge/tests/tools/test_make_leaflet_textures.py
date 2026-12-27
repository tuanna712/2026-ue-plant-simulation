import json

import numpy as np
import pytest
from PIL import Image

import make_leaflet_textures as mlt
import make_lesion_stamps as mls


def shoelace(poly: np.ndarray) -> float:
    u, v = poly[:, 0], poly[:, 1]
    return 0.5 * float(np.sum(u * np.roll(v, -1) - np.roll(u, -1) * v))


def segments_cross(p1, p2, q1, q2) -> bool:
    def orient(a, b, c):
        return np.sign((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]))
    return orient(p1, p2, q1) * orient(p1, p2, q2) < 0 and orient(q1, q2, p1) * orient(q1, q2, p2) < 0


@pytest.fixture(scope="module")
def generated(tmp_path_factory):
    out = tmp_path_factory.mktemp("leaflets")
    entries = mlt.generate_leaflets(out, count=4, size=512, seed=3)
    return out, entries


def test_same_seed_gives_same_images(generated, tmp_path):
    out, entries = generated
    again = mlt.generate_leaflets(tmp_path, count=4, size=512, seed=3)
    assert again == entries
    for entry in entries:
        for key in ("front", "back", "normal"):
            assert (out / entry[key]).read_bytes() == (tmp_path / entry[key]).read_bytes()
    other = mlt.generate_leaflets(tmp_path / "other", count=1, size=512, seed=4)
    assert other[0]["outline"] != entries[0]["outline"]


def test_leaflet_does_not_depend_on_count(generated, tmp_path):
    _, entries = generated
    fewer = mlt.generate_leaflets(tmp_path, count=2, size=512, seed=3)
    assert fewer == entries[:2]


def test_outline_is_a_simple_polygon_in_the_unit_square(generated):
    _, entries = generated
    for entry in entries:
        poly = np.array(entry["outline"])
        assert 200 <= len(poly) <= 300  # 120 points a side since B1b.9 (sharp serrations)
        assert poly.min() >= 0.0 and poly.max() <= 1.0
        m = entry["margin"]
        assert poly[:, 0].min() == pytest.approx(m) and poly[:, 0].max() == pytest.approx(1 - m)
        assert poly[:, 1].min() == pytest.approx(m) and poly[:, 1].max() == pytest.approx(1 - m)
        assert shoelace(poly) > 0.3  # positive orientation in (u, v), leaf fills a good part of its box
        n = len(poly)
        for i in range(n):
            for j in range(i + 2, n):
                if i == 0 and j == n - 1:
                    continue  # neighbours through the closing edge
                assert not segments_cross(poly[i], poly[(i + 1) % n], poly[j], poly[(j + 1) % n]), (i, j)
        # tip at the top (small v), base at the bottom (large v), both on the midrib
        tip, base = np.array(entry["tip_uv"]), np.array(entry["base_uv"])
        assert tip[1] == pytest.approx(m, abs=0.01) and base[1] == pytest.approx(1 - m, abs=0.01)
        assert abs(tip[0] - 0.5) < 0.1 and abs(base[0] - 0.5) < 0.1
        assert entry["area_uv"] == pytest.approx(shoelace(poly), rel=1e-6)
        assert 0.4 <= entry["width_to_length"] <= 0.75


def test_alpha_matches_outline_area(generated):
    out, entries = generated
    for entry in entries:
        front = np.asarray(Image.open(out / entry["front"]))
        back = np.asarray(Image.open(out / entry["back"]))
        assert front.shape == (512, 256, 4) and back.shape == front.shape
        coverage = front[..., 3].astype(np.float64).sum() / 255.0 / front[..., 3].size
        assert coverage == pytest.approx(entry["area_uv"], rel=0.02)
        assert np.array_equal(front[..., 3], back[..., 3])
        normal = np.asarray(Image.open(out / entry["normal"]))
        assert normal.shape == (512, 256, 3)
        n = normal.astype(np.float64) / 127.5 - 1.0
        assert np.allclose(np.linalg.norm(n, axis=2), 1.0, atol=0.03)
        assert n[..., 2].min() > 0.3  # gentle relief


def test_front_darker_than_back(generated):
    out, entries = generated
    for entry in entries:
        front = np.asarray(Image.open(out / entry["front"])).astype(np.float64)
        back = np.asarray(Image.open(out / entry["back"])).astype(np.float64)
        inside = front[..., 3] == 255
        assert front[inside, :3].mean() < back[inside, :3].mean()
        g = front[inside, 1].mean()
        assert g > front[inside, 0].mean() * 1.4 and g > front[inside, 2].mean() * 1.4  # green leaf


def test_index_lists_every_file(generated):
    out, entries = generated
    index = json.loads((out / "leaflets.json").read_text())
    assert index["source"] == "generated" and index["seed"] == 3 and index["size"] == [256, 512]
    assert index["leaflets"] == entries
    for i, entry in enumerate(entries):
        assert entry["index"] == i + 1
        assert entry["front"] == f"leaflet_{i + 1:02d}_front.png"
        for key in ("front", "back", "normal"):
            assert (out / entry[key]).is_file()
        assert all(0.0 <= c <= 1.0 for c in entry["translucency_rgb"])


def test_generated_leaflets_pass_healthy_check(tmp_path):
    entries = mlt.generate_leaflets(tmp_path, count=12, size=1024, seed=0)
    for entry in entries:
        for key in ("front", "back"):
            rgba = np.asarray(Image.open(tmp_path / entry[key]))
            assert mlt.lesion_like_regions(rgba) == [], (entry[key])


def paste(rgba: np.ndarray, patch: np.ndarray, centre: tuple[int, int]) -> np.ndarray:
    out = rgba.astype(np.float64).copy()
    h, w = patch.shape[:2]
    top, left = centre[0] - h // 2, centre[1] - w // 2
    a = patch[..., 3:4].astype(np.float64) / 255.0
    region = out[top:top + h, left:left + w, :3]
    out[top:top + h, left:left + w, :3] = region * (1 - a) + patch[..., :3] * a
    return np.round(out).astype(np.uint8)


def test_healthy_check_catches_a_lesion(tmp_path):
    entry = mlt.generate_leaflets(tmp_path, count=1, size=1024, seed=0)[0]
    front = np.asarray(Image.open(tmp_path / entry["front"]))
    # a 1 mm radius lesion on a 60 mm leaflet: 2 * 17 px / 0.72 wide stamp at 1024 px per leaflet length
    stamp = mls.synthetic_stamp(np.random.default_rng(1), 48)
    sick = paste(front, stamp, (520, 256))
    regions = mlt.lesion_like_regions(sick)
    assert len(regions) >= 1
    x0, y0, x1, y1 = regions[0]["box"]
    assert x0 <= 256 <= x1 and y0 <= 520 <= y1


def test_healthy_check_catches_dark_noise(tmp_path):
    entry = mlt.generate_leaflets(tmp_path, count=1, size=1024, seed=0)[0]
    front = np.asarray(Image.open(tmp_path / entry["front"])).copy()
    front[400:410, 200:240, :3] = (front[400:410, 200:240, :3] * 0.55).astype(np.uint8)  # dark squiggle
    assert len(mlt.lesion_like_regions(front)) == 1


def test_cli_generate_uses_profile_default(tmp_path, monkeypatch, capsys):
    monkeypatch.setattr(mlt, "default_out_dir", lambda profile: tmp_path / "leaflets")
    assert mlt.main(["--generate", "2", "--size", "256"]) == 0
    assert (tmp_path / "leaflets" / "leaflets.json").is_file()
    assert (tmp_path / "leaflets" / "leaflet_02_normal.png").is_file()
    assert "wrote 2 leaflets" in capsys.readouterr().out


def test_cli_needs_a_mode(tmp_path):
    with pytest.raises(SystemExit):
        mlt.main(["--out", str(tmp_path)])
    with pytest.raises(SystemExit):
        mlt.main(["--generate", "2", "--size", "300"])  # size must be a power of two


def test_outline_is_lobed_and_serrated():
    """Tomato leaflets (B1b.9): sharp teeth all round and deep sinuses near the base, not a smooth oval."""
    for i in range(1, 7):
        poly, _ = mlt.leaflet_outline(np.random.default_rng([0, i]))
        right = poly[poly[:, 0] > 0.5]
        right = right[np.argsort(right[:, 1])]  # tip (small v) to base
        half = right[:, 0] - 0.5
        # serrations: the width turns up and down many times along the side
        turns = np.sum(np.diff(np.sign(np.diff(half))) != 0)
        assert turns >= 16, f"leaflet {i}: only {turns} turns along the edge"
        # lobes: in the lower half (not the tapering base) the width dips well below its neighbourhood's maximum.
        # Smooth outlines (before B1b.9) dip to about 0.8 of it, lobed ones to about 0.45-0.65.
        lower = half[len(half) // 2:int(0.85 * len(half))]
        window = 15
        dips = [lower[k] / lower[max(0, k - window):k + window].max() for k in range(len(lower))]
        assert min(dips) < 0.7, f"leaflet {i}: no sinus deeper than 30 % in the lower half"

