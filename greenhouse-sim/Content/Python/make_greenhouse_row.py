"""Build Core/DA_PlantConfig and Maps/L_GreenhouseRow, check leaf ids, and export the leaf registry.

Run headless (from the repo root):
    UnrealEditor-Cmd greenhouse-sim/GreenhouseSim.uproject -run=pythonscript \
        -script=make_greenhouse_row.py -unattended -nullrhi -nosplash -nosound
Or in the editor: Tools > Execute Python Script.
Re-running rebuilds the level from scratch; DA_PlantConfig is kept if it exists (edit it in the editor).
make_plant_assets.py fills its leaflet outlines and plant materials; without them the plants use the built-in
generated outlines and plain colours.
Run make_lesion_assets.py first so the lesion manager gets the stamps, make_plant_assets.py so the plants get
their leaflet outlines and materials, make_camera_assets.py so the camera rig (D435Rig) finds its stencil material,
and make_greenhouse_assets.py for the floor film, slabs, pipes, steel and glass; make_robot_assets.py for the spray robot
(DA_RobotConfig).

The greenhouse (B1b.8): the row of plants with leaf ids (y = 0), background plants without ids around it (the rest of
the row, its partner row and the next double row), gutters with stone wool slabs, heating pipes (pipe rail) in the
aisles, white ground film, crop wires, posts, trusses and a glass roof. GreenhouseScene varies sun, cloudiness and the
plants per run (-SceneSeed=N; 0 = as built here).
Exits non-zero (in the commandlet) if a check fails.
"""

import math
import os

import unreal

LEVEL = "/Game/GreenhouseSim/Maps/L_GreenhouseRow"
CONFIG_DIR = "/Game/GreenhouseSim/Core"
CONFIG_NAME = "DA_PlantConfig"
LESIONS = "/Game/GreenhouseSim/Lesions"
SHOW_SCHEDULE_DAY = 2  # lesion_schedule.json day shown in the editor and on Play
NUM_PLANTS = 5
PLANT_SPACING_CM = 50.0
FLOOR_SIZE_M = (20.0, 12.0)
FLOOR_CENTER_CM = (0.0, 100.0)
SUN_LUX = 4.0
# Under diffusing glass most light is diffuse: a strong sky light (default 1), so fruit and leaves in the canopy's
# shade are not near black (B1b.9, reference photo).
SKY_INTENSITY = 2.5
# Wall fill: diffusing glass walls scatter daylight sideways into the rows. The sky light barely gets into a dense
# canopy, so a weak shadowless light across the aisle (towards +Y, the camera's view) stands in for it, as FloorBounce
# does for the floor. Without it fruit and leaves in the canopy's shade are near black.
WALL_FILL_LUX = 1.5
SUN_SOURCE_ANGLE_DEG = 3.0  # diffusing glass scatters the sun: soft shadows (a clear sky gives about 0.5)
FLOOR_BOUNCE_LUX = 2.5  # about 40 % of the sun: light floor cover (raised from 2.0 for the denser B1b.5 canopy)
CAMERA_POSE_CM = (0.0, -85.0, 70.0)  # D435 rig: in the aisle beside the middle plant, looking across the row (+Y)
# The level saves the plants' settings, not their generated geometry (rebuilt on load). It was 2.6 GB when the
# geometry was saved; GitHub refuses Git LFS files over 2 GB.
MAX_LEVEL_MB = 100
# Background plants (no leaf ids): x positions per row y. The id row continues past the 5 plants with ids.
BACKGROUND_FIRST_ID = 1000
ROW_X_CM = [x * PLANT_SPACING_CM for x in range(-8, 9)]  # -400 .. 400
BACKGROUND_ROWS_CM = {
    0.0: [x for x in [x * PLANT_SPACING_CM for x in range(-9, 10)] if abs(x) > 100.0],
    60.0: ROW_X_CM,
    220.0: ROW_X_CM,
    280.0: ROW_X_CM,
}
ROW_LENGTH_CM = 950.0
# Gutter: a white trough on the floor (as in data/reference/row_01.png) holding dark coir slabs, two drip lines on top.
GUTTER_CM = (28.0, 11.0, 1.5)  # width, wall height, wall and base thickness
SLAB_CM = (95.0, 20.0, 8.0)  # length, width, height (on the trough base)
DRIP_LINE_CM = 1.6  # tube diameter
PIPE_DIAMETER_CM = 5.1
PIPE_Z_CM = 10.0
AISLES_Y_CM = (-85.0, 140.0)  # pipe rail centre lines; the rails are 55 cm apart
PIPE_GAUGE_CM = 55.0
WIRE_Z_CM = 350.0
POSTS_X_CM = (-400.0, 0.0, 400.0)
POSTS_Y_CM = (-300.0, 380.0)  # the aisle side leaves room for the reference view (B1b.9)
EAVES_Z_CM = 450.0
RIDGE_Z_CM = 520.0
GREENHOUSE_LENGTH_CM = 1200.0
CORE = "/Game/GreenhouseSim/Core"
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


def check_leaflet_outlines(config):
    outlines = config.get_editor_property("leaflet_outlines")
    if not outlines:
        unreal.log_warning("make_greenhouse_row: DA_PlantConfig has no leaflet outlines; plants use the built-in generated "
                           "outlines and plain green leaflets (run make_plant_assets.py first)")
    else:
        log(f"{len(outlines)} leaflet outlines in DA_PlantConfig")


def spawn(cls, location, rotation=unreal.Rotator(0, 0, 0), label=None):
    actor = actors.spawn_actor_from_class(cls, location, rotation)
    if label:
        actor.set_actor_label(label)
    return actor


def build_lighting():
    """Returns (sun, floor bounce, sky light) for GreenhouseScene."""
    sun = spawn(unreal.DirectionalLight, unreal.Vector(0, 0, 500), unreal.Rotator(0, -50, 30), "Sun")
    sun.light_component.set_editor_property("atmosphere_sun_light", True)
    sun.light_component.set_intensity(SUN_LUX)
    sun.light_component.set_editor_property("light_source_angle", SUN_SOURCE_ANGLE_DEG)
    sun.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)  # GreenhouseScene turns it per run
    # The sun, not the floor bounce, lights translucency and volumetric fog (two equal priorities warn on screen).
    sun.light_component.set_editor_property("forward_shading_priority", 1)
    # Floor bounce: a greenhouse floor reflects sunlight up onto leaf undersides, which the sky light alone leaves
    # nearly black. A weak shadowless light from below stands in for it (B3 lighting check: LevelView test).
    bounce = spawn(unreal.DirectionalLight, unreal.Vector(0, 0, 20), unreal.Rotator(0, 60, 210), "FloorBounce")
    bounce.light_component.set_intensity(FLOOR_BOUNCE_LUX)
    bounce.light_component.set_editor_property("cast_shadows", False)
    bounce.light_component.set_editor_property("atmosphere_sun_light", False)
    bounce.light_component.set_editor_property("forward_shading_priority", 0)
    fill = spawn(unreal.DirectionalLight, unreal.Vector(0, -150, 100), unreal.Rotator(0, -15, 90), "WallFill")
    fill.light_component.set_intensity(WALL_FILL_LUX)
    fill.light_component.set_editor_property("cast_shadows", False)
    fill.light_component.set_editor_property("atmosphere_sun_light", False)
    fill.light_component.set_editor_property("forward_shading_priority", 0)
    spawn(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0), label="SkyAtmosphere")
    sky = spawn(unreal.SkyLight, unreal.Vector(0, 0, 300), label="SkyLight")
    sky.light_component.set_editor_property("real_time_capture", True)
    sky.light_component.set_intensity(SKY_INTENSITY)
    sky.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    spawn(unreal.ExponentialHeightFog, unreal.Vector(0, 0, 0), label="HeightFog")
    return sun, bounce, sky


def surface(name):
    path = f"{CORE}/{name}"
    if not assets.does_asset_exist(path):
        unreal.log_warning(f"make_greenhouse_row: no {path}; run make_greenhouse_assets.py first (plain grey for now)")
        return None
    return unreal.load_asset(path)


def box(label, center, size, material, shape="Cube", rotation=unreal.Rotator(0, 0, 0), shadows=True):
    """A basic-shape static mesh (Cube, Cylinder or Plane: 100 cm) scaled to size (cm) around center."""
    actor = spawn(unreal.StaticMeshActor, unreal.Vector(*center), rotation, label)
    component = actor.static_mesh_component
    component.set_static_mesh(unreal.load_asset(f"/Engine/BasicShapes/{shape}.{shape}"))
    actor.set_actor_scale3d(unreal.Vector(*(c / 100.0 for c in size)))
    if material:
        component.set_material(0, material)
    component.set_editor_property("cast_shadow", shadows)
    actor.set_folder_path("Greenhouse")
    return actor


def build_structure():
    gutter, slab, drip, pipe, steel, glass = (surface(n) for n in ("MI_Gutter", "MI_Substrate", "MI_DripLine", "MI_HeatingPipe",
                                                                 "MI_Steel", "M_Glass"))
    along_x = unreal.Rotator(0, 90, 0)  # a basic-shape cylinder stands along Z; pitch 90 lays it along X
    count = 0
    for y in BACKGROUND_ROWS_CM:
        width, wall, thick = GUTTER_CM
        length = ROW_LENGTH_CM + 50
        box(f"Gutter_{y:+.0f}_Base", (0, y, thick / 2), (length, width, thick), gutter)
        for side in (-1, 1):
            box(f"Gutter_{y:+.0f}_Wall{side:+d}", (0, y + side * (width - thick) / 2, wall / 2), (length, thick, wall), gutter)
        n = int(ROW_LENGTH_CM // 100)
        for i in range(n + 1):
            x = (i - n / 2) * 100.0
            box(f"Slab_{y:+.0f}_{i:02d}", (x, y, thick + SLAB_CM[2] / 2), SLAB_CM, slab)
            count += 1
        for side in (-1, 1):
            box(f"DripLine_{y:+.0f}{side:+d}", (0, y + side * 0.3 * SLAB_CM[1], thick + SLAB_CM[2] + DRIP_LINE_CM / 2),
                (DRIP_LINE_CM, DRIP_LINE_CM, length), drip, "Cylinder", along_x)
        box(f"CropWire_{y:+.0f}", (0, y, WIRE_Z_CM), (0.5, 0.5, GREENHOUSE_LENGTH_CM), steel, "Cylinder", along_x, shadows=False)
    for aisle in AISLES_Y_CM:
        for side in (-0.5, 0.5):
            y = aisle + side * PIPE_GAUGE_CM
            box(f"HeatingPipe_{y:+.1f}", (0, y, PIPE_Z_CM), (PIPE_DIAMETER_CM, PIPE_DIAMETER_CM, GREENHOUSE_LENGTH_CM), pipe, "Cylinder", along_x)
    for x in POSTS_X_CM:
        for y in POSTS_Y_CM:
            box(f"Post_{x:+.0f}_{y:+.0f}", (x, y, EAVES_Z_CM / 2), (8, 8, EAVES_Z_CM), steel)
        span = POSTS_Y_CM[1] - POSTS_Y_CM[0]
        box(f"Truss_{x:+.0f}", (x, sum(POSTS_Y_CM) / 2, EAVES_Z_CM), (6, span, 12), steel)
    for y in POSTS_Y_CM:
        box(f"Eave_{y:+.0f}", (0, y, EAVES_Z_CM), (GREENHOUSE_LENGTH_CM, 10, 10), steel)
    # Glass roof: two panes from the eaves up to the ridge. Shadowless, so sun and sky still reach the crop.
    ridge_y = sum(POSTS_Y_CM) / 2
    half = (POSTS_Y_CM[1] - POSTS_Y_CM[0]) / 2
    rise = RIDGE_Z_CM - EAVES_Z_CM
    slope = math.degrees(math.atan2(rise, half))
    width = math.hypot(rise, half)
    for name, y, roll in (("RoofGlass_Front", ridge_y - half / 2, slope), ("RoofGlass_Back", ridge_y + half / 2, -slope)):
        box(name, (0, y, (EAVES_Z_CM + RIDGE_Z_CM) / 2), (GREENHOUSE_LENGTH_CM, width, 1.0), glass, "Plane",
            unreal.Rotator(roll, 0, 0), shadows=False)
    # Diffusing glass walls: the far side and both ends (the camera never looks back across the aisle).
    far_y, ends_x = POSTS_Y_CM[1] + 20.0, GREENHOUSE_LENGTH_CM / 2
    box("GlassWall_Far", (0, far_y, EAVES_Z_CM / 2), (GREENHOUSE_LENGTH_CM, EAVES_Z_CM, 1.0), glass, "Plane",
        unreal.Rotator(90, 0, 0), shadows=False)
    span = far_y - POSTS_Y_CM[0]
    for name, x in (("GlassWall_Left", -ends_x), ("GlassWall_Right", ends_x)):
        box(name, (x, POSTS_Y_CM[0] + span / 2, EAVES_Z_CM / 2), (span, EAVES_Z_CM, 1.0), glass, "Plane",
            unreal.Rotator(90, 0, 90), shadows=False)
    log(f"greenhouse: {len(BACKGROUND_ROWS_CM)} gutters with {count} slabs, {2 * len(AISLES_Y_CM)} heating pipes, "
        f"{len(POSTS_X_CM) * len(POSTS_Y_CM)} posts, glass roof")


def build_floor():
    floor = spawn(unreal.StaticMeshActor, unreal.Vector(FLOOR_CENTER_CM[0], FLOOR_CENTER_CM[1], 0), label="Floor")
    mesh = unreal.load_asset("/Engine/BasicShapes/Plane.Plane")  # 1 m x 1 m
    floor.static_mesh_component.set_static_mesh(mesh)
    floor.set_actor_scale3d(unreal.Vector(FLOOR_SIZE_M[0], FLOOR_SIZE_M[1], 1.0))
    # Nothing lies below the floor; a shadow caster this large overflows the virtual shadow map's non-Nanite queue.
    floor.static_mesh_component.set_editor_property("cast_shadow", False)
    film = surface("MI_GroundFilm")
    if film:
        floor.static_mesh_component.set_material(0, film)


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


def build_background_plants(config):
    plants = []
    plant_id = BACKGROUND_FIRST_ID
    for y, xs in BACKGROUND_ROWS_CM.items():
        for x in xs:
            plant = spawn(unreal.TomatoPlant, unreal.Vector(x, y, 0), label=f"BackgroundPlant_{plant_id}")
            plant.set_editor_property("config", config)
            plant.set_editor_property("background", True)
            plant.set_plant_id(plant_id)  # rebuilds it as a background plant
            plant.set_folder_path("BackgroundPlants")
            plants.append(plant)
            plant_id += 1
    return plants


def check_background(plants):
    for plant in plants:
        if plant.identity.get_editor_property("leaflets"):
            fail(f"background plant {plant.get_plant_id()} has leaflets with ids")
        if plant.get_editor_property("canopy") is None:
            fail(f"background plant {plant.get_plant_id()} has no canopy")
    log(f"{len(plants)} background plants (ids {BACKGROUND_FIRST_ID}..{BACKGROUND_FIRST_ID + len(plants) - 1}, no leaf ids)")


def build_scene(sun, bounce, sky):
    scene = spawn(unreal.GreenhouseScene, unreal.Vector(0, 0, 0), label="GreenhouseScene")
    scene.set_editor_property("sun", sun)
    scene.set_editor_property("floor_bounce", bounce)
    scene.set_editor_property("sky_light", sky)
    return scene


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


def build_robot():
    """The spraying robot on the aisle's pipe rail, parked down the aisle until the link starts its scan (B6)."""
    robot = spawn(unreal.SprayRobot, unreal.Vector(0.0, AISLES_Y_CM[0], 0.0), unreal.Rotator(0, 0, 0), "SprayRobot")
    config = unreal.load_asset(f"{CORE}/DA_RobotConfig")
    if config is None:
        unreal.log_warning("make_greenhouse_row: no DA_RobotConfig yet; run make_robot_assets.py, then this script again")
    else:
        robot.set_editor_property("config", config)  # reruns the construction: meshes, parked pose
    log(f"spray robot on the rail at y = {AISLES_Y_CM[0]} cm")
    return robot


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
    check_leaflet_outlines(config)
    world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    if world is None:
        fail("could not create a blank map")
    sun, bounce, sky = build_lighting()
    build_floor()
    build_structure()
    plants = build_plants(config)
    check_plants(plants)
    check_background(build_background_plants(config))
    build_scene(sun, bounce, sky)
    build_lesion_manager()
    build_camera()
    build_robot()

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
    path = unreal.Paths.convert_relative_path_to_full(
        os.path.join(unreal.Paths.project_content_dir(), "GreenhouseSim/Maps/L_GreenhouseRow.umap"))
    size_mb = os.path.getsize(path) / 1e6
    if size_mb > MAX_LEVEL_MB:
        fail(f"{LEVEL} is {size_mb:.0f} MB (limit {MAX_LEVEL_MB}): generated geometry is being saved again")
    log(f"{LEVEL}: {size_mb:.1f} MB")


main()
