"""Build Core/DA_PlantConfig and Maps/L_GreenhouseRow, check leaf ids, and export the leaf registry.

Run headless (from the repo root):
    UnrealEditor-Cmd greenhouse-sim/GreenhouseSim.uproject -run=pythonscript \
        -script=make_greenhouse_row.py -unattended -nullrhi -nosplash -nosound
Or in the editor: Tools > Execute Python Script.
Re-running rebuilds the level from scratch; DA_PlantConfig is kept if it exists (edit it in the editor), except its
leaflet outlines, which are copied from greenhouse-edge/data/leaflets/leaflets.json (make_leaflet_textures.py) when
that file exists; without it the plants use the built-in generated outlines.
Run make_lesion_assets.py first so the lesion manager gets the stamps and leaflets use M_Leaf,
and make_camera_assets.py so the camera rig (D435Rig) finds its stencil material.
Exits non-zero (in the commandlet) if a check fails.
"""

import json
import os

import unreal

LEVEL = "/Game/GreenhouseSim/Maps/L_GreenhouseRow"
CONFIG_DIR = "/Game/GreenhouseSim/Core"
CONFIG_NAME = "DA_PlantConfig"
LESIONS = "/Game/GreenhouseSim/Lesions"
SHOW_SCHEDULE_DAY = 2  # lesion_schedule.json day shown in the editor and on Play
NUM_PLANTS = 5
PLANT_SPACING_CM = 50.0
FLOOR_SIZE_M = (10.0, 4.0)
SUN_LUX = 6.0
FLOOR_BOUNCE_LUX = 2.5  # about 40 % of the sun: light floor cover (raised from 2.0 for the denser B1b.5 canopy)
CAMERA_POSE_CM = (0.0, -85.0, 70.0)  # D435 rig: in the aisle beside the middle plant, looking across the row (+Y)
LEAFLETS_JSON = "../greenhouse-edge/data/leaflets/leaflets.json"  # relative to the project folder
MAX_LEAFLETS_PER_PLANT = 400  # UPlantIdentityComponent::MaxLeafletsPerPlant: leaf_id = plant_id * 400 + index + 1

assets = unreal.EditorAssetLibrary
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def log(msg):
    print(f"make_greenhouse_row: {msg}")


def fail(msg):
    unreal.log_error(f"make_greenhouse_row: {msg}")
    raise RuntimeError(msg)


def plant_config():
    path = f"{CONFIG_DIR}/{CONFIG_NAME}"
    if assets.does_asset_exist(path):
        return assets.load_asset(path)
    factory = unreal.DataAssetFactory()
    factory.set_editor_property("data_asset_class", unreal.PlantConfig)
    config = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        CONFIG_NAME, CONFIG_DIR, unreal.PlantConfig, factory
    )
    if config is None:
        fail(f"could not create {path}")
    assets.save_loaded_asset(config)
    log(f"created {path}")
    return config


def load_leaflet_outlines(config):
    path = os.path.normpath(os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), LEAFLETS_JSON))
    if not os.path.exists(path):
        unreal.log_warning(f"make_greenhouse_row: no {path}; plants use the built-in generated outlines "
                           "(run greenhouse-edge/tools/make_leaflet_textures.py --generate 12)")
        config.set_editor_property("leaflet_outlines", [])
    else:
        with open(path, encoding="utf-8") as f:
            leaflets = json.load(f)["leaflets"]
        outlines = []
        for entry in sorted(leaflets, key=lambda e: e["index"]):
            outline = unreal.LeafletOutline()
            outline.set_editor_property("outline", [unreal.Vector2D(u, v) for u, v in entry["outline"]])
            outline.set_editor_property("tip_uv", unreal.Vector2D(*entry["tip_uv"]))
            outline.set_editor_property("base_uv", unreal.Vector2D(*entry["base_uv"]))
            outline.set_editor_property("margin", entry["margin"])
            outline.set_editor_property("width_to_length", entry["width_to_length"])
            outlines.append(outline)
        config.set_editor_property("leaflet_outlines", outlines)
        log(f"{len(outlines)} leaflet outlines from {path}")
    assets.save_loaded_asset(config, only_if_is_dirty=False)


def spawn(cls, location, rotation=unreal.Rotator(0, 0, 0), label=None):
    actor = actors.spawn_actor_from_class(cls, location, rotation)
    if label:
        actor.set_actor_label(label)
    return actor


def build_lighting():
    sun = spawn(unreal.DirectionalLight, unreal.Vector(0, 0, 500), unreal.Rotator(0, -50, 30), "Sun")
    sun.light_component.set_editor_property("atmosphere_sun_light", True)
    sun.light_component.set_intensity(SUN_LUX)
    # The sun, not the floor bounce, lights translucency and volumetric fog (two equal priorities warn on screen).
    sun.light_component.set_editor_property("forward_shading_priority", 1)
    # Floor bounce: a greenhouse floor reflects sunlight up onto leaf undersides, which the sky light alone leaves
    # nearly black. A weak shadowless light from below stands in for it (B3 lighting check: LevelView test).
    bounce = spawn(unreal.DirectionalLight, unreal.Vector(0, 0, 20), unreal.Rotator(0, 60, 210), "FloorBounce")
    bounce.light_component.set_intensity(FLOOR_BOUNCE_LUX)
    bounce.light_component.set_editor_property("cast_shadows", False)
    bounce.light_component.set_editor_property("atmosphere_sun_light", False)
    bounce.light_component.set_editor_property("forward_shading_priority", 0)
    spawn(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0), label="SkyAtmosphere")
    sky = spawn(unreal.SkyLight, unreal.Vector(0, 0, 300), label="SkyLight")
    sky.light_component.set_editor_property("real_time_capture", True)
    sky.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    spawn(unreal.ExponentialHeightFog, unreal.Vector(0, 0, 0), label="HeightFog")


def build_floor():
    floor = spawn(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), label="Floor")
    mesh = unreal.load_asset("/Engine/BasicShapes/Plane.Plane")  # 1 m x 1 m
    floor.static_mesh_component.set_static_mesh(mesh)
    floor.set_actor_scale3d(unreal.Vector(FLOOR_SIZE_M[0], FLOOR_SIZE_M[1], 1.0))


def build_plants(config):
    plants = []
    start = -PLANT_SPACING_CM * (NUM_PLANTS - 1) / 2
    for plant_id in range(NUM_PLANTS):
        plant = spawn(
            unreal.TomatoPlant,
            unreal.Vector(start + plant_id * PLANT_SPACING_CM, 0, 0),
            label=f"TomatoPlant_{plant_id:02d}",
        )
        plant.set_editor_property("config", config)
        plant.set_plant_id(plant_id)
        plants.append(plant)
    return plants


def lesion_stamps():
    paths = sorted(p for p in assets.list_assets(LESIONS, recursive=False) if "/T_LesionStamp_" in p)
    return [unreal.load_asset(p.split(".")[0]) for p in paths]


def build_lesion_manager():
    manager = spawn(unreal.LesionManager, unreal.Vector(0, 0, 0), label="LesionManager")
    stamps = lesion_stamps()
    manager.set_editor_property("stamps", stamps)
    manager.set_editor_property("schedule_day", SHOW_SCHEDULE_DAY)
    log(f"lesion manager with {len(stamps)} stamps, schedule day {SHOW_SCHEDULE_DAY}")
    if not stamps:
        unreal.log_warning("make_greenhouse_row: no T_LesionStamp_* yet; run make_lesion_assets.py, then this script again")
    return manager


def build_camera():
    rig = spawn(unreal.SimCameraRig, unreal.Vector(*CAMERA_POSE_CM), unreal.Rotator(0, 0, 90), "D435Rig")
    log(f"camera rig at {CAMERA_POSE_CM} cm, looking along +Y")
    return rig


def check_plants(plants):
    seen = set()
    for plant in plants:
        plant_id = plant.get_plant_id()
        leaflets = plant.identity.get_editor_property("leaflets")
        if not 100 <= len(leaflets) <= MAX_LEAFLETS_PER_PLANT:
            fail(f"plant {plant_id}: {len(leaflets)} leaflets, expected 100..{MAX_LEAFLETS_PER_PLANT}")
        for index, info in enumerate(leaflets):
            expected = plant_id * MAX_LEAFLETS_PER_PLANT + index + 1
            stencil = info.component.get_editor_property("custom_depth_stencil_value")
            if info.leaf_id != expected or stencil != expected & 0xFF:
                fail(f"plant {plant_id} leaflet {index}: leaf_id {info.leaf_id}, stencil {stencil}, expected {expected}")
            if not info.component.get_editor_property("render_custom_depth"):
                fail(f"plant {plant_id} leaflet {index}: custom depth is off")
            seen.add(info.leaf_id)
        log(f"plant {plant_id}: {plant.get_editor_property('num_leaves')} leaves, {len(leaflets)} leaflets, "
            f"{plant.get_editor_property('num_fruits')} fruits")
    if max(seen) > 65535:
        fail(f"leaf ids above 65535: max {max(seen)}")
    log(f"{len(seen)} leaflets, leaf ids {min(seen)}..{max(seen)}, stencils match")


def main():
    config = plant_config()
    load_leaflet_outlines(config)
    world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    if world is None:
        fail("could not create a blank map")
    build_lighting()
    build_floor()
    plants = build_plants(config)
    check_plants(plants)
    build_lesion_manager()
    build_camera()

    # Unreal Python drops a bool return value and gives the out params; None when the call returned false.
    result = unreal.LeafRegistryLibrary.export_leaf_registry(world, "")
    if result is None:
        fail("leaf registry export failed (see the LogPython / LogTemp lines above)")
    error, count = result
    if error or count == 0:
        fail(f"leaf registry export failed: {error}")
    log(f"wrote {count} leaflets to {unreal.LeafRegistryLibrary.default_export_path()}")

    if not unreal.EditorLoadingAndSavingUtils.save_map(world, LEVEL):
        fail(f"could not save {LEVEL}")
    log(f"saved {LEVEL}")


main()
