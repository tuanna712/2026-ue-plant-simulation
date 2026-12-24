"""Import lesion stamps and build the leaf material (checklist steps B2.2, B2.3).

Run headless (from the repo root, after tools/make_lesion_stamps.py has written the stamps):
    UnrealEditor-Cmd greenhouse-sim/GreenhouseSim.uproject -run=pythonscript \
        -script=make_lesion_assets.py -unattended -nullrhi -nosplash -nosound
then make_greenhouse_row.py, which gives the lesion manager the imported stamps.

- greenhouse-edge/data/lesion_stamps/lesion_stamp_###.png -> /Game/GreenhouseSim/Lesions/T_LesionStamp_##_A
  (re-import replaces existing ones; stamps beyond the files on disk are left alone).
- /Game/GreenhouseSim/Plants/M_Leaf: base color = lerp(LeafColor, LesionRT.rgb, LesionRT.a * LesionAmount),
  two-sided, Two Sided Foliage shading (LeafTransmission lights the far side, none through lesions). ALesionManager sets LesionRT (render target) and LesionAmount (0/1) per leaflet.
- DA_PlantConfig.LeafletMaterial = M_Leaf.
"""

import os

import unreal

STAMPS_DIR = os.path.join(unreal.Paths.project_dir(), "..", "greenhouse-edge", "data", "lesion_stamps")
LESIONS = "/Game/GreenhouseSim/Lesions"
PLANTS = "/Game/GreenhouseSim/Plants"
CONFIG = "/Game/GreenhouseSim/Core/DA_PlantConfig"
LEAF_COLOR = unreal.LinearColor(0.08, 0.32, 0.06, 1.0)
LEAF_TRANSMISSION = unreal.LinearColor(0.18, 0.30, 0.04, 1.0)  # yellow-green light through a tomato leaf

assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary


def log(msg):
    print(f"make_lesion_assets: {msg}")


def fail(msg):
    unreal.log_error(f"make_lesion_assets: {msg}")
    raise RuntimeError(msg)


def import_stamps():
    stamps_dir = os.path.normpath(STAMPS_DIR)
    files = sorted(f for f in os.listdir(stamps_dir) if f.startswith("lesion_stamp_") and f.endswith(".png")) if os.path.isdir(stamps_dir) else []
    if not files:
        fail(f"no lesion_stamp_###.png in {stamps_dir}; run tools/make_lesion_stamps.py first")
    tasks = []
    for index, name in enumerate(files, start=1):
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", os.path.join(stamps_dir, name))
        task.set_editor_property("destination_path", LESIONS)
        task.set_editor_property("destination_name", f"T_LesionStamp_{index:02d}_A")
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("automated", True)
        task.set_editor_property("save", False)
        tasks.append(task)
    tools.import_asset_tasks(tasks)

    textures = []
    for task in tasks:
        paths = task.get_editor_property("imported_object_paths")
        if not paths:
            fail(f"import failed: {task.get_editor_property('filename')}")
        texture = unreal.load_asset(paths[0])
        texture.set_editor_property("srgb", True)
        texture.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        texture.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
        texture.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        assets.save_loaded_asset(texture)
        textures.append(texture)
    log(f"imported {len(textures)} stamps into {LESIONS}")
    return textures


def build_leaf_material():
    path = f"{PLANTS}/M_Leaf"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)  # rebuilt from scratch so the graph always matches this script
    material = tools.create_asset("M_Leaf", PLANTS, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("two_sided", True)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)

    color = mel.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -900, -100)
    color.set_editor_property("parameter_name", "LeafColor")
    color.set_editor_property("default_value", LEAF_COLOR)

    lesion = mel.create_material_expression(material, unreal.MaterialExpressionTextureSampleParameter2D, -900, 100)
    lesion.set_editor_property("parameter_name", "LesionRT")
    lesion.set_editor_property("texture", unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))

    amount = mel.create_material_expression(material, unreal.MaterialExpressionScalarParameter, -900, 350)
    amount.set_editor_property("parameter_name", "LesionAmount")
    amount.set_editor_property("default_value", 0.0)

    alpha = mel.create_material_expression(material, unreal.MaterialExpressionMultiply, -550, 250)
    mel.connect_material_expressions(lesion, "A", alpha, "A")
    mel.connect_material_expressions(amount, "", alpha, "B")

    blend = mel.create_material_expression(material, unreal.MaterialExpressionLinearInterpolate, -300, 0)
    mel.connect_material_expressions(color, "", blend, "A")
    mel.connect_material_expressions(lesion, "RGB", blend, "B")
    mel.connect_material_expressions(alpha, "", blend, "Alpha")
    mel.connect_material_property(blend, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Leaves pass light: Two Sided Foliage lights the far side with the transmission color; lesions (dead tissue) pass none.
    transmission = mel.create_material_expression(material, unreal.MaterialExpressionVectorParameter, -900, 550)
    transmission.set_editor_property("parameter_name", "LeafTransmission")
    transmission.set_editor_property("default_value", LEAF_TRANSMISSION)
    black = mel.create_material_expression(material, unreal.MaterialExpressionConstant3Vector, -900, 750)
    black.set_editor_property("constant", unreal.LinearColor(0.0, 0.0, 0.0, 1.0))
    through = mel.create_material_expression(material, unreal.MaterialExpressionLinearInterpolate, -300, 550)
    mel.connect_material_expressions(transmission, "", through, "A")
    mel.connect_material_expressions(black, "", through, "B")
    mel.connect_material_expressions(alpha, "", through, "Alpha")
    mel.connect_material_property(through, "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR)

    roughness = mel.create_material_expression(material, unreal.MaterialExpressionConstant, -300, 250)
    roughness.set_editor_property("r", 0.65)
    mel.connect_material_property(roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)

    try:
        mel.recompile_material(material)
    except RuntimeError as error:  # -nullrhi: no renderer; the editor compiles the shaders when it opens
        if "no renderer" not in str(error):
            raise
        log("no renderer: M_Leaf saved uncompiled, the editor compiles it on first use")
    assets.save_loaded_asset(material)
    params = mel.get_scalar_parameter_names(material) + mel.get_texture_parameter_names(material) + mel.get_vector_parameter_names(material)
    names = sorted(str(p) for p in params)
    if names != ["LeafColor", "LeafTransmission", "LesionAmount", "LesionRT"]:
        fail(f"M_Leaf parameters are {names}")
    log(f"built {path} with parameters {names}")
    return material


def use_leaf_material(material):
    config = assets.load_asset(CONFIG)
    if config is None:
        fail(f"{CONFIG} missing; run make_greenhouse_row.py once first")
    config.set_editor_property("leaflet_material", material)
    assets.save_loaded_asset(config)
    log(f"{CONFIG}.LeafletMaterial = M_Leaf")


def main():
    import_stamps()
    use_leaf_material(build_leaf_material())


main()
