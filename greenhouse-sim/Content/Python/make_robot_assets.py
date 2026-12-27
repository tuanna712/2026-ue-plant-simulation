"""Import the UR5e link meshes and build the robot's materials and DA_RobotConfig (checklist step B6.1).

Run headless (from the repo root), after make_greenhouse_assets.py (for M_Surface) and
``cd greenhouse-edge && uv run python tools/make_robot_meshes.py``:
    UnrealEditor-Cmd greenhouse-sim/GreenhouseSim.uproject -run=pythonscript \
        -script=make_robot_assets.py -unattended -nullrhi -nosplash -nosound
then make_greenhouse_row.py, which places the robot.

- /Game/GreenhouseSim/Robot/Meshes/SM_UR5e_<Link>: base, shoulder, upper arm, forearm, wrist 1-3, each in its DH frame
  (the OBJ files hold ROS axes in cm; Unreal's OBJ import negates y, which is the ROS -> Unreal flip). No collision:
  the arm does not take part in traces.
- /Game/GreenhouseSim/Robot/Materials/MI_Robot_<Material>: instances of Core/M_Surface in the description's colours.
- /Game/GreenhouseSim/Robot/Materials/M_Spray: unlit translucent mist for the drawn spray cone.
- /Game/GreenhouseSim/Core/DA_RobotConfig: URobotConfig with these meshes (other values: the C++ defaults).
The meshes come from Universal Robots' description (BSD-3-Clause), see THIRD_PARTY_NOTICES.md.
Exits non-zero (in the commandlet) if a check fails.
"""

import json
import os

import unreal

ROBOT = "/Game/GreenhouseSim/Robot"
MESHES = f"{ROBOT}/Meshes"
MATERIALS = f"{ROBOT}/Materials"
CORE = "/Game/GreenhouseSim/Core"
LINKS = ["Base", "Shoulder", "UpperArm", "Forearm", "Wrist1", "Wrist2", "Wrist3"]
# Roughness and metal per material name of the description (colours come from robot_meshes.json).
FINISH = {"URBlue": (0.45, 0.0), "LinkGrey": (0.35, 0.6), "JointGrey": (0.5, 0.0), "Black": (0.6, 0.0)}
SPRAY_OPACITY = 0.18
SPRAY_GLOW = 0.6

assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary


def log(msg):
    print(f"make_robot_assets: {msg}")


def fail(msg):
    unreal.log_error(f"make_robot_assets: {msg}")
    raise RuntimeError(msg)


def source_dir():
    project = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())
    return os.path.normpath(os.path.join(project, "..", "greenhouse-edge", "data", "robot", "ur5e"))


def new_asset(folder, name, cls, factory):
    path = f"{folder}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)  # rebuilt from scratch so the asset always matches this script
    asset = tools.create_asset(name, folder, cls, factory)
    if asset is None:
        fail(f"could not create {path}")
    return asset


def build_materials(colors):
    surface = unreal.load_asset(f"{CORE}/M_Surface")
    if surface is None:
        fail(f"{CORE}/M_Surface missing: run make_greenhouse_assets.py first")
    instances = {}
    for name, rgb in sorted(colors.items()):
        roughness, metallic = FINISH.get(name, (0.5, 0.0))
        mi = new_asset(MATERIALS, f"MI_Robot_{name}", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(mi, surface)
        mel.set_material_instance_vector_parameter_value(mi, "Color", unreal.LinearColor(*rgb, 1.0))
        mel.set_material_instance_scalar_parameter_value(mi, "Roughness", roughness)
        mel.set_material_instance_scalar_parameter_value(mi, "Metallic", metallic)
        assets.save_loaded_asset(mi)
        instances[name] = mi
    log(f"{len(instances)} robot materials: {', '.join(sorted(instances))}")
    return instances


def build_spray_material():
    material = new_asset(MATERIALS, "M_Spray", unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("two_sided", True)
    glow = mel.create_material_expression(material, unreal.MaterialExpressionConstant3Vector, -400, -100)
    glow.set_editor_property("constant", unreal.LinearColor(SPRAY_GLOW, SPRAY_GLOW, SPRAY_GLOW, 1.0))
    opacity = mel.create_material_expression(material, unreal.MaterialExpressionConstant, -400, 100)
    opacity.set_editor_property("r", SPRAY_OPACITY)
    if not (mel.connect_material_property(glow, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
            and mel.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)):
        fail("could not wire M_Spray")
    try:
        mel.recompile_material(material)
    except RuntimeError as error:  # -nullrhi: no renderer; shaders compile on first use
        if "no renderer" not in str(error):
            raise
    assets.save_loaded_asset(material)
    return material


def import_link(src, link, materials):
    name = f"SM_UR5e_{link}"
    path = f"{MESHES}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    task = unreal.AssetImportTask()
    task.filename = os.path.join(src, f"{link}.obj")
    task.destination_path = MESHES
    task.destination_name = name
    task.automated = True
    task.replace_existing = True
    task.save = False
    tools.import_asset_tasks([task])
    mesh = None
    for imported in task.imported_object_paths:
        asset = unreal.load_asset(imported)
        if isinstance(asset, unreal.StaticMesh):
            mesh = asset
        elif isinstance(asset, unreal.MaterialInterface):
            assets.delete_asset(imported.split(".")[0])  # the importer's own material; MI_Robot_* replaces it
    if mesh is None:
        fail(f"importing {task.filename} gave no static mesh")
    slots = mesh.static_materials
    for index, slot in enumerate(slots):
        slot_name = str(slot.material_slot_name)
        material = materials.get(slot_name)
        if material is None:
            fail(f"{name}: slot {slot_name} has no MI_Robot_ material")
        mesh.set_material(index, material)
    assets.save_loaded_asset(mesh)
    return mesh, [str(s.material_slot_name) for s in slots]


def build_config(meshes, spray_material):
    config = new_asset(CORE, "DA_RobotConfig", unreal.RobotConfig, unreal.DataAssetFactory())
    config.set_editor_property("link_meshes", meshes)
    config.set_editor_property("spray_material", spray_material)
    assets.save_loaded_asset(config)
    log(f"built {CORE}/DA_RobotConfig with {len(meshes)} link meshes")
    return config


def main():
    src = source_dir()
    summary_path = os.path.join(src, "robot_meshes.json")
    if not os.path.exists(summary_path):
        fail(f"{summary_path} missing: run `uv run python tools/make_robot_meshes.py` in greenhouse-edge first")
    with open(summary_path) as f:
        summary = json.load(f)
    if [link["name"] for link in summary["links"]] != LINKS:
        fail(f"robot_meshes.json lists {[link['name'] for link in summary['links']]}, expected {LINKS}")
    materials = build_materials({name: tuple(rgb) for name, rgb in summary["colors"].items()})
    meshes = []
    for link in summary["links"]:
        mesh, slots = import_link(src, link["name"], materials)
        box = mesh.get_bounding_box()
        size = box.max - box.min
        log(f"SM_UR5e_{link['name']}: {link['triangles']} triangles, slots {slots}, size {size.x:.1f} x {size.y:.1f} x {size.z:.1f} cm")
        if max(size.x, size.y, size.z) < 5.0 or max(size.x, size.y, size.z) > 60.0:
            fail(f"SM_UR5e_{link['name']}: size {size} cm is not a UR5e link (units?)")
        meshes.append(mesh)
    build_config(meshes, build_spray_material())


main()
