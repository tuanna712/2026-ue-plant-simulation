import json
import math
from dataclasses import replace

import pytest

from profiles import EDGE_ROOT
from protocol import LesionStage
from run_store import RunInfo, RunStore
from world_model import DiseaseSettings, LeafRegistry, SeedSpec, WorldModel

BASE = DiseaseSettings(
    r_s_mm_per_day=0.5,
    spread_distance_mm=30.0,
    latent_days=4,
    r_spray_mm=25.0,
    infection_prob_per_day=0.0,
    spray_efficacy=0.9,
    protection_days=7,
    max_radius_mm=8.0,
    initial_radius_mm=1.0,
    neighbour_spread_share=0.3,
    leaf_death_severity=0.5,
    seeds=SeedSpec(per_plant=1, day=0),
)


# An elliptic leaflet filling most of the UV square: 30 mm per u across, 60 mm per v along (not square on purpose).
ELLIPSE = [[0.5 + 0.48 * math.sin(2 * math.pi * k / 48), 0.5 + 0.48 * math.cos(2 * math.pi * k / 48)] for k in range(48)]
MM_PER_U, MM_PER_V = 30.0, 60.0


def registry(tmp_path, n_leaves=4, area=1500.0, neighbours=True) -> LeafRegistry:
    leaves = [
        {
            "leaf_id": i + 1,
            "plant_id": 0,
            "name": f"leaf{i}",
            "area_mm2": area,
            "mm_per_u": MM_PER_U,
            "mm_per_v": MM_PER_V,
            "mm_per_uv": math.sqrt(MM_PER_U * MM_PER_V),
            "outline": 0,
            "neighbours": [j + 1 for j in (i - 1, i + 1) if neighbours and 0 <= j < n_leaves],
        }
        for i in range(n_leaves)
    ]
    path = tmp_path / "leaf_ids.json"
    path.write_text(json.dumps({"leaves": leaves, "outlines": [ELLIPSE]}))
    return LeafRegistry.load(path)


def stages(model: WorldModel) -> dict[int, LesionStage]:
    return {i: l.stage for i, l in model.lesions.items()}


def test_settings_and_registry_load_from_config():
    settings = DiseaseSettings.load(EDGE_ROOT / "config" / "disease_settings.yaml")
    assert settings.latent_days == 4 and settings.seeds.per_plant == 2
    leaves = LeafRegistry.load(EDGE_ROOT / "config" / "leaf_ids.json")
    per_plant = {p: len(ls) for p, ls in leaves.plants().items()}
    assert sorted(per_plant) == list(range(5))
    assert all(100 <= n <= 400 for n in per_plant.values())
    for leaf in leaves:
        assert leaf.plant_id == (leaf.leaf_id - 1) // 400  # leaf_id = plant_id * 400 + index + 1
        for n in leaf.neighbours:
            assert leaves[n].plant_id == leaf.plant_id and leaf.leaf_id in leaves[n].neighbours
    assert sum(1 for leaf in leaves if leaf.neighbours) >= len(leaves) // 2


def test_missing_setting_raises(tmp_path):
    path = tmp_path / "d.yaml"
    path.write_text("latent_days: 4\n")
    with pytest.raises(KeyError, match="r_s_mm_per_day"):
        DiseaseSettings.load(path)


def test_first_day_seeds_active_lesions(tmp_path):
    model = WorldModel(BASE, registry(tmp_path), seed=0)
    day0 = model.first_day()
    assert day0.sim_day == 0
    assert len(day0.lesions) == 1
    (lesion,) = day0.lesions
    assert lesion.stage == LesionStage.ACTIVE and lesion.radius_mm == 1.0


def test_seed_leaves_replace_random_picks(tmp_path):
    settings = replace(BASE, seeds=SeedSpec(per_plant=1, day=0, leaves=(2, 3)))
    day0 = WorldModel(settings, registry(tmp_path), seed=0).first_day()
    assert sorted(l.leaf_id for l in day0.lesions) == [2, 3]
    assert all(l.stage == LesionStage.ACTIVE for l in day0.lesions)


def test_unknown_seed_leaf_raises(tmp_path):
    settings = replace(BASE, seeds=SeedSpec(per_plant=1, day=0, leaves=(99,)))
    with pytest.raises(KeyError, match="99"):
        WorldModel(settings, registry(tmp_path), seed=0).first_day()


def test_scan_settings_seed_the_scanned_plant():
    base = DiseaseSettings.load(EDGE_ROOT / "config" / "disease_settings.yaml")
    scan = DiseaseSettings.load(EDGE_ROOT / "config" / "disease_settings_scan.yaml")
    assert base.seeds.leaves == ()
    assert replace(scan, seeds=base.seeds) == base  # only the seeds differ
    leaves = LeafRegistry.load(EDGE_ROOT / "config" / "leaf_ids.json")
    assert scan.seeds.leaves and all(leaves[i].plant_id == 2 for i in scan.seeds.leaves)


def test_same_seed_same_history(tmp_path):
    settings = replace(BASE, infection_prob_per_day=0.5)
    histories = []
    for _ in range(2):
        model = WorldModel(settings, registry(tmp_path), seed=11)
        days = [model.first_day()] + [model.next_day(frozenset()) for _ in range(10)]
        histories.append(days)
    assert histories[0] == histories[1]
    assert len(histories[0][-1].lesions) > 1  # it did spread


def test_different_seed_different_history(tmp_path):
    settings = replace(BASE, infection_prob_per_day=0.5)
    finals = []
    for seed in (1, 2):
        model = WorldModel(settings, registry(tmp_path), seed=seed)
        model.first_day()
        for _ in range(10):
            last = model.next_day(frozenset())
        finals.append(last)
    assert finals[0] != finals[1]


def test_latent_becomes_active_after_L_days(tmp_path):
    settings = replace(BASE, infection_prob_per_day=1.0, neighbour_spread_share=0.0)
    model = WorldModel(settings, registry(tmp_path), seed=0)
    model.first_day()
    model.next_day(frozenset())  # day 1: one new latent lesion
    (new_id,) = [i for i, s in stages(model).items() if s == LesionStage.LATENT]
    infected = model.lesions[new_id].infected_day
    while model.day < infected + BASE.latent_days - 1:
        model.next_day(frozenset())
        assert model.lesions[new_id].stage == LesionStage.LATENT
    model.next_day(frozenset())
    assert model.lesions[new_id].stage == LesionStage.ACTIVE
    assert model.lesions[new_id].radius_mm == BASE.initial_radius_mm


def test_active_grows_by_r_s_up_to_max(tmp_path):
    model = WorldModel(BASE, registry(tmp_path), seed=0)
    (lesion_id,) = [l.lesion_id for l in model.first_day().lesions]
    model.next_day(frozenset())
    assert model.lesions[lesion_id].radius_mm == pytest.approx(1.5)
    for _ in range(30):
        model.next_day(frozenset())
    assert model.lesions[lesion_id].radius_mm == BASE.max_radius_mm


def test_spray_efficacy_one_controls_all_hits(tmp_path):
    model = WorldModel(replace(BASE, spray_efficacy=1.0), registry(tmp_path), seed=0)
    (lesion,) = model.first_day().lesions
    day1 = model.next_day(frozenset({lesion.lesion_id}))
    (after,) = day1.lesions
    assert after.stage == LesionStage.CONTROLLED and after.sprayed
    assert after.radius_mm == lesion.radius_mm  # controlled: no growth


def test_spray_efficacy_zero_controls_none(tmp_path):
    model = WorldModel(replace(BASE, spray_efficacy=0.0), registry(tmp_path), seed=0)
    (lesion,) = model.first_day().lesions
    (after,) = model.next_day(frozenset({lesion.lesion_id})).lesions
    assert after.stage == LesionStage.ACTIVE and after.sprayed


def test_unknown_hits_are_ignored(tmp_path):
    model = WorldModel(BASE, registry(tmp_path), seed=0)
    model.first_day()
    model.next_day(frozenset({999}))


def test_controlled_does_not_grow_or_spread(tmp_path):
    settings = replace(BASE, spray_efficacy=1.0, infection_prob_per_day=1.0)
    model = WorldModel(settings, registry(tmp_path), seed=0)
    (lesion,) = model.first_day().lesions
    model.next_day(frozenset({lesion.lesion_id}))
    count = len(model.lesions)
    for _ in range(5):
        model.next_day(frozenset())
    assert len(model.lesions) == count
    assert model.lesions[lesion.lesion_id].radius_mm == lesion.radius_mm


def test_protected_area_blocks_new_infection(tmp_path):
    settings = replace(BASE, spray_efficacy=0.0, infection_prob_per_day=1.0, protection_days=5)
    leaves = registry(tmp_path, neighbours=False)
    model = WorldModel(settings, leaves, seed=3)
    (parent,) = model.first_day().lesions
    model.next_day(frozenset({parent.lesion_id}))  # hit on day 0 -> protected through day 5
    while model.day <= 5:
        for l in model.lesions.values():
            if l.parent_lesion_id == parent.lesion_id and l.infected_day <= 5:
                dist_mm = leaves[l.leaf_id].distance_mm((l.u, l.v), parent.uv)
                assert dist_mm > settings.r_spray_mm
        model.next_day(frozenset())


def test_spread_stays_within_d_or_on_a_neighbour(tmp_path):
    settings = replace(BASE, infection_prob_per_day=1.0)
    leaves = registry(tmp_path)
    model = WorldModel(settings, leaves, seed=5)
    model.first_day()
    for _ in range(8):
        model.next_day(frozenset())
    children = [l for l in model.lesions.values() if l.parent_lesion_id is not None]
    assert children
    for child in children:
        parent = model.lesions[child.parent_lesion_id]
        assert leaves[child.leaf_id].contains((child.u, child.v)), "spread off the leaflet"
        if child.leaf_id == parent.leaf_id:
            # Per-axis scale: one UV unit is 30 mm across but 60 mm along, so a single scale would overshoot along v.
            dist = leaves[child.leaf_id].distance_mm((child.u, child.v), (parent.u, parent.v))
            assert dist <= settings.spread_distance_mm + 1e-9
        else:
            assert child.leaf_id in leaves[parent.leaf_id].neighbours


def test_area_capped_by_leaf_and_leaf_dies(tmp_path):
    settings = replace(BASE, infection_prob_per_day=1.0, neighbour_spread_share=0.0, latent_days=1, r_s_mm_per_day=3.0)
    model = WorldModel(settings, registry(tmp_path, n_leaves=1, area=200.0, neighbours=False), seed=0)
    model.first_day()
    for _ in range(15):
        model.next_day(frozenset())
    leaf = model.leaf_state(1)
    assert leaf.diseased_area_mm2 <= 200.0
    assert leaf.dead
    count = len(model.lesions)
    model.next_day(frozenset())
    assert len(model.lesions) == count  # dead leaf: no more spread


def test_snapshot_written_each_day(tmp_path):
    store = RunStore.create(tmp_path / "runs", RunInfo("dev_mac", "test", 0, {}, None))
    leaves = registry(tmp_path)
    model = WorldModel(replace(BASE, infection_prob_per_day=0.5), leaves, seed=0, store=store)
    model.first_day()
    for _ in range(4):
        model.next_day(frozenset())
    per_day = store.query("select sim_day, count(*) from leaf_day group by sim_day order by sim_day")
    assert [tuple(r) for r in per_day] == [(d, 4) for d in range(5)]
    lesion_days = store.query("select count(distinct sim_day) from lesion_day")[0][0]
    assert lesion_days == 5
    assert store.query("select count(*) from lesion")[0][0] == len(model.lesions)
    assert len(store.day_summary()) == 5
    store.close()


def test_leaf_ids_above_255_are_allowed():
    from world_model.leaves import Leaf

    square = ((0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0))
    reg = LeafRegistry([Leaf(256, 12, "a", 1000.0, 30.0, 40.0, square, (65535,)), Leaf(65535, 12, "b", 1000.0, 30.0, 40.0, square, (256,))])
    assert [leaf.leaf_id for leaf in reg] == [256, 65535]
    for bad in (0, 65536):
        with pytest.raises(ValueError, match="1..65535"):
            LeafRegistry([Leaf(bad, 0, "c", 1000.0, 30.0, 40.0, square, ())])


def test_seeds_and_spread_stay_on_the_leaflet_outline():
    """Real registry (generated leaflet outlines): seeds sit inside the outline away from the edge, and spread lands
    only on leaf tissue, never in the transparent corners of the UV square."""
    leaves = LeafRegistry.load(EDGE_ROOT / "config" / "leaf_ids.json")
    settings = replace(BASE, seeds=SeedSpec(per_plant=40, day=0), infection_prob_per_day=1.0, latent_days=1, neighbour_spread_share=0.3)
    model = WorldModel(settings, leaves, seed=7)
    seeds = model.first_day().lesions
    for lesion in seeds:
        leaf = leaves[lesion.leaf_id]
        assert leaf.contains(lesion.uv)
        assert leaf.edge_distance_mm(lesion.uv) >= 5.0 / 16  # 5 mm, halved at most 4 times on the smallest leaflets
    assert sum(leaves[l.leaf_id].edge_distance_mm(l.uv) >= 5.0 for l in seeds) >= 0.8 * len(seeds)
    for _ in range(4):
        model.next_day(frozenset())
    children = [l for l in model.lesions.values() if l.parent_lesion_id is not None]
    assert len(children) > len(seeds)
    for child in children:
        assert leaves[child.leaf_id].contains((child.u, child.v))
