import json
import math

import numpy as np
import pytest

from profiles import EDGE_ROOT
from world_model.leaves import Leaf, LeafRegistry

DIAMOND = ((0.5, 0.0), (1.0, 0.5), (0.5, 1.0), (0.0, 0.5))


def leaf(mm_per_u=20.0, mm_per_v=50.0, outline=DIAMOND) -> Leaf:
    return Leaf(1, 0, "a", 500.0, mm_per_u, mm_per_v, outline, ())


def write(tmp_path, doc) -> str:
    path = tmp_path / "leaf_ids.json"
    path.write_text(json.dumps(doc))
    return path


def test_contains_inside_the_outline_only():
    l = leaf()
    assert l.contains((0.5, 0.5))
    assert not l.contains((0.05, 0.05))  # corner of the UV square: transparent texture
    assert not l.contains((0.9, 0.9))
    assert not l.contains((1.5, 0.5))


def test_distance_uses_the_scale_of_each_axis():
    l = leaf()
    assert l.distance_mm((0.0, 0.0), (1.0, 0.0)) == pytest.approx(20.0)
    assert l.distance_mm((0.0, 0.0), (0.0, 1.0)) == pytest.approx(50.0)
    assert l.distance_mm((0.1, 0.1), (0.4, 0.5)) == pytest.approx(math.hypot(6.0, 20.0))
    assert l.mm_per_uv == pytest.approx(math.sqrt(1000.0))
    for angle in (0.0, 1.0, 2.5, -2.0):
        moved = l.offset_uv((0.5, 0.5), 7.0, angle)
        assert l.distance_mm((0.5, 0.5), moved) == pytest.approx(7.0)


def test_edge_distance_in_mm():
    l = leaf(mm_per_u=40.0, mm_per_v=40.0, outline=((0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0)))
    assert l.edge_distance_mm((0.5, 0.5)) == pytest.approx(20.0)
    assert l.edge_distance_mm((0.1, 0.5)) == pytest.approx(4.0)


def test_random_points_inside_with_margin():
    l = leaf()
    rng = np.random.default_rng(0)
    points = [l.random_point(rng, edge_margin_mm=3.0) for _ in range(200)]
    assert all(l.contains(p) and l.edge_distance_mm(p) >= 3.0 for p in points)
    us, vs = zip(*points)
    assert min(us) < 0.35 and max(us) > 0.65 and min(vs) < 0.3 and max(vs) > 0.7  # spread over the leaflet


def test_tiny_leaflet_still_gets_a_point():
    l = leaf(mm_per_u=2.0, mm_per_v=4.0)  # too small for a 5 mm margin
    p = l.random_point(np.random.default_rng(1), edge_margin_mm=5.0)
    assert l.contains(p)


def test_bad_leaf_values_rejected():
    with pytest.raises(ValueError, match="mm_per_u"):
        leaf(mm_per_u=0.0)
    with pytest.raises(ValueError, match="3 points"):
        leaf(outline=((0.0, 0.0), (1.0, 1.0)))


def test_old_format_registry_is_a_clear_error(tmp_path):
    old = {"leaves": [{"leaf_id": 1, "plant_id": 0, "area_mm2": 1000.0, "mm_per_uv": 45.0, "neighbours": []}]}
    with pytest.raises(ValueError, match="re-export it from Unreal"):
        LeafRegistry.load(write(tmp_path, old))


def test_outline_index_must_exist(tmp_path):
    doc = {
        "leaves": [{"leaf_id": 1, "plant_id": 0, "area_mm2": 1.0, "mm_per_u": 1.0, "mm_per_v": 1.0, "outline": 2}],
        "outlines": [list(map(list, DIAMOND))],
    }
    with pytest.raises(ValueError, match="outline 2"):
        LeafRegistry.load(write(tmp_path, doc))


def test_exported_registry_matches_its_outlines():
    leaves = LeafRegistry.load(EDGE_ROOT / "config" / "leaf_ids.json")
    outlines = {leaf.outline for leaf in leaves}
    assert 1 <= len(outlines) <= 64  # a handful of shapes, shared by many leaflets
    for l in leaves:
        assert l.mm_per_u < l.mm_per_v  # leaflets are longer than wide
        poly = np.asarray(l.outline)
        area_uv = 0.5 * abs(np.dot(poly[:, 0], np.roll(poly[:, 1], -1)) - np.dot(poly[:, 1], np.roll(poly[:, 0], -1)))
        # registry values are rounded to 0.1, so allow a little
        assert area_uv * l.mm_per_u * l.mm_per_v == pytest.approx(l.area_mm2, rel=0.02)
        u0, v0 = poly.min(axis=0)
        u1, v1 = poly.max(axis=0)
        assert l.contains(((u0 + u1) / 2, (v0 + v1) / 2))  # the middle of a leaflet is leaf
        assert not l.contains((0.001, 0.001))
