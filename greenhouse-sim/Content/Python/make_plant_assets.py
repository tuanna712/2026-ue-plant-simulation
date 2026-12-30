"""Import the leaflet textures and build the plant materials (checklist step B1b.7).

Run headless (from the repo root, after greenhouse-edge/tools/make_leaflet_textures.py --generate 12):
    UnrealEditor-Cmd greenhouse-sim/GreenhouseSim.uproject -run=pythonscript \
        -script=make_plant_assets.py -unattended -nullrhi -nosplash -nosound
then make_greenhouse_row.py, which rebuilds the plants with these materials.

- greenhouse-edge/data/leaflets/leaflet_##_{front,back,normal}.png
  -> /Game/GreenhouseSim/Plants/Textures/T_Leaflet_##_{Front_D,Back_D,N}
- /Game/GreenhouseSim/Plants/Materials/M_Leaf: one-sided, Two Sided Foliage shading.
  - Base colour: the front or the back texture, picked by vertex colour (ATomatoPlant paints the front section white
    and the back section black), times a per-leaflet shade from custom primitive data (0 = brightness offset,
    1 = youth: lighter, yellower green at the head), and by a crop-wide LeafTint (a yellower green, B1b.9).
  - Lesions blend over it as before: lerp(leaf, LesionRT.rgb, LesionRT.a * LesionAmount), and pass no light.
  - Normal map, roughness 0.55; transmission colour per leaflet (LeafTransmission).
- MI_Leaf_##: M_Leaf with leaflet ##'s textures and transmission colour.
- M_Stem: green, rough, with a pale rim from the hairs. M_Fruit: glossy (roughness 0.2), colour parameter "Color" (ATomatoPlant
  tints each fruit by ripeness).
- DA_PlantConfig: LeafletOutlines (outline + MI_Leaf_## per leaflet, from leaflets.json), LeafletMaterial = M_Leaf,
  StemMaterial = M_Stem, FruitMaterial = M_Fruit.
Exits non-zero (in the commandlet) if a check fails.
"""

import json
import os

import unreal

LEAFLETS_DIR = os.path.join(unreal.Paths.project_dir(), "..", "greenhouse-edge", "data", "leaflets")
PLANTS = "/Game/GreenhouseSim/Plants"
TEXTURES = f"{PLANTS}/Textures"
MATERIALS = f"{PLANTS}/Materials"
CONFIG = "/Game/GreenhouseSim/Core/DA_PlantConfig"
OLD_LEAF_MATERIAL = f"{PLANTS}/M_Leaf"  # before B1b.7 (make_lesion_assets.py)
ROUGHNESS = 0.55
YOUNG_TINT = unreal.LinearColor(1.25, 1.3, 0.75, 1.0)  # young leaves: lighter, yellower green
# Whole-crop tint over the leaflet textures: the reference photo's leaves are a yellower green (red / green about 0.77;
# the textures alone gave about 0.6 in the sim). B1b.9.
LEAF_TINT = unreal.LinearColor(1.3, 1.0, 0.8, 1.0)
STEM_COLOR = unreal.LinearColor(0.15, 0.30, 0.07, 1.0)  # lighter since B1b.9: the photo's stems are a fresh green
HAIR_COLOR = unreal.LinearColor(0.42, 0.50, 0.32, 1.0)
FRUIT_COLOR = unreal.LinearColor(0.55, 0.03, 0.02, 1.0)
LEAF_PARAMS = ["LeafBack", "LeafFront", "LeafNormal", "LeafTint", "LeafTransmission", "LesionAmount", "LesionRT"]

assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary


def log(msg):
    print(f"make_plant_assets: {msg}")


def fail(msg):
    unreal.log_error(f"make_plant_assets: {msg}")
    raise RuntimeError(msg)


def srgb_to_linear(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def expr(material, cls, x, y, **props):
    node = mel.create_material_expression(material, cls, x, y)
    for key, value in props.items():
        node.set_editor_property(key, value)
    return node


def connect(a, a_pin, b, b_pin):
    if not mel.connect_material_expressions(a, a_pin, b, b_pin):
        fail(f"could not connect {a.get_name()}.{a_pin} -> {b.get_name()}.{b_pin}")


def output(material, node, pin, prop):
    if not mel.connect_material_property(node, pin, prop):
        fail(f"could not connect {node.get_name()}.{pin} -> {prop}")


def new_material(name, folder, cls=unreal.Material, factory=None):
    path = f"{folder}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)  # rebuilt from scratch so the asset always matches this script
    return tools.create_asset(name, folder, cls, factory or unreal.MaterialFactoryNew())


def compile_and_save(material):
    try:
        mel.recompile_material(material)
    except RuntimeError as error:  # -nullrhi: no renderer; shaders compile on first use
        if "no renderer" not in str(error):
            raise
    assets.save_loaded_asset(material)


# ---------- textures ----------

def load_leaflets():
    path = os.path.normpath(os.path.join(LEAFLETS_DIR, "leaflets.json"))
    if not os.path.exists(path):
        fail(f"no {path}; run greenhouse-edge/tools/make_leaflet_textures.py --generate 12 first")
    with open(path, encoding="utf-8") as f:
        leaflets = sorted(json.load(f)["leaflets"], key=lambda e: e["index"])
    if not leaflets:
        fail(f"{path} lists no leaflets")
    return leaflets


def import_textures(leaflets):
    folder = os.path.normpath(LEAFLETS_DIR)
    jobs = []  # (task, kind)
    for entry in leaflets:
        n = entry["index"]
        for key, suffix in (("front", "Front_D"), ("back", "Back_D"), ("normal", "N")):
            task = unreal.AssetImportTask()
            task.set_editor_property("filename", os.path.join(folder, entry[key]))
            task.set_editor_property("destination_path", TEXTURES)
            task.set_editor_property("destination_name", f"T_Leaflet_{n:02d}_{suffix}")
            task.set_editor_property("replace_existing", True)
            task.set_editor_property("automated", True)
            task.set_editor_property("save", False)
            jobs.append((task, key))
    tools.import_asset_tasks([task for task, _ in jobs])
    textures = {}
    for (task, key), entry in zip(jobs, [e for e in leaflets for _ in range(3)]):
        paths = task.get_editor_property("imported_object_paths")
        if not paths:
            fail(f"import failed: {task.get_editor_property('filename')}")
        texture = unreal.load_asset(paths[0])
        if key == "normal":
            texture.set_editor_property("srgb", False)
            texture.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        else:
            texture.set_editor_property("srgb", True)
        texture.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
        texture.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        assets.save_loaded_asset(texture)
        textures[(entry["index"], key)] = texture
    log(f"imported {len(textures)} leaflet textures into {TEXTURES}")
    return textures


# ---------- materials ----------

def build_leaf_material(default_textures):
    material = new_material("M_Leaf", MATERIALS)
    material.set_editor_property("two_sided", False)  # the leaflet mesh has its own back section
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)

    front = expr(material, unreal.MaterialExpressionTextureSampleParameter2D, -1400, -300,
                 parameter_name="LeafFront", texture=default_textures["front"])
    back = expr(material, unreal.MaterialExpressionTextureSampleParameter2D, -1400, -50,
                parameter_name="LeafBack", texture=default_textures["back"])
    side = expr(material, unreal.MaterialExpressionVertexColor, -1400, 200)
    leaf = expr(material, unreal.MaterialExpressionLinearInterpolate, -1100, -150)
    connect(back, "RGB", leaf, "A")
    connect(front, "RGB", leaf, "B")
    connect(side, "R", leaf, "Alpha")

    # Per-leaflet shade: (1 + brightness) * lerp(1, young tint, youth).
    brightness = expr(material, unreal.MaterialExpressionScalarParameter, -1400, 350, parameter_name="LeafBrightness",
                      use_custom_primitive_data=True, primitive_data_index=0)
    youth = expr(material, unreal.MaterialExpressionScalarParameter, -1400, 500, parameter_name="LeafYouth",
                 use_custom_primitive_data=True, primitive_data_index=1)
    one_plus = expr(material, unreal.MaterialExpressionAdd, -1150, 350, const_b=1.0)
    connect(brightness, "", one_plus, "A")
    young = expr(material, unreal.MaterialExpressionConstant3Vector, -1400, 650, constant=YOUNG_TINT)
    white = expr(material, unreal.MaterialExpressionConstant3Vector, -1400, 800, constant=unreal.LinearColor(1, 1, 1, 1))
    age_tint = expr(material, unreal.MaterialExpressionLinearInterpolate, -1150, 650)
    connect(white, "", age_tint, "A")
    connect(young, "", age_tint, "B")
    connect(youth, "", age_tint, "Alpha")
    shade = expr(material, unreal.MaterialExpressionMultiply, -950, 450)
    connect(one_plus, "", shade, "A")
    connect(age_tint, "", shade, "B")
    tint = expr(material, unreal.MaterialExpressionVectorParameter, -1100, 100, parameter_name="LeafTint", default_value=LEAF_TINT)
    tinted = expr(material, unreal.MaterialExpressionMultiply, -950, -150)
    connect(leaf, "", tinted, "A")
    connect(tint, "", tinted, "B")
    shaded = expr(material, unreal.MaterialExpressionMultiply, -800, -100)
    connect(tinted, "", shaded, "A")
    connect(shade, "", shaded, "B")

    # Lesions, as before B1b.7.
    lesion = expr(material, unreal.MaterialExpressionTextureSampleParameter2D, -900, 150,
                  parameter_name="LesionRT", texture=unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
    amount = expr(material, unreal.MaterialExpressionScalarParameter, -900, 400, parameter_name="LesionAmount", default_value=0.0)
    alpha = expr(material, unreal.MaterialExpressionMultiply, -650, 300)
    connect(lesion, "A", alpha, "A")
    connect(amount, "", alpha, "B")
    blend = expr(material, unreal.MaterialExpressionLinearInterpolate, -400, 0)
    connect(shaded, "", blend, "A")
    connect(lesion, "RGB", blend, "B")
    connect(alpha, "", blend, "Alpha")
    output(material, blend, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Light through the leaf: the leaflet's transmission colour, shaded like the leaf; none through lesions.
    transmission = expr(material, unreal.MaterialExpressionVectorParameter, -900, 600, parameter_name="LeafTransmission",
                        default_value=unreal.LinearColor(0.18, 0.30, 0.04, 1.0))
    trans_shaded = expr(material, unreal.MaterialExpressionMultiply, -650, 600)
    connect(transmission, "", trans_shaded, "A")
    connect(shade, "", trans_shaded, "B")
    black = expr(material, unreal.MaterialExpressionConstant3Vector, -650, 800, constant=unreal.LinearColor(0, 0, 0, 1))
    through = expr(material, unreal.MaterialExpressionLinearInterpolate, -400, 600)
    connect(trans_shaded, "", through, "A")
    connect(black, "", through, "B")
    connect(alpha, "", through, "Alpha")
    output(material, through, "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR)

    normal = expr(material, unreal.MaterialExpressionTextureSampleParameter2D, -900, -450, parameter_name="LeafNormal",
                  texture=default_textures["normal"], sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    output(material, normal, "RGB", unreal.MaterialProperty.MP_NORMAL)
    roughness = expr(material, unreal.MaterialExpressionConstant, -400, 300, r=ROUGHNESS)
    output(material, roughness, "", unreal.MaterialProperty.MP_ROUGHNESS)

    compile_and_save(material)
    params = mel.get_scalar_parameter_names(material) + mel.get_texture_parameter_names(material) + mel.get_vector_parameter_names(material)
    names = sorted(str(p) for p in params if str(p) not in ("LeafBrightness", "LeafYouth"))
    if names != LEAF_PARAMS:
        fail(f"M_Leaf parameters are {names}, expected {LEAF_PARAMS}")
    log(f"built {MATERIALS}/M_Leaf")
    return material


def build_leaf_instances(material, leaflets, textures):
    instances = {}
    for entry in leaflets:
        n = entry["index"]
        mi = new_material(f"MI_Leaf_{n:02d}", MATERIALS, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(mi, material)
        for param, key in (("LeafFront", "front"), ("LeafBack", "back"), ("LeafNormal", "normal")):
            mel.set_material_instance_texture_parameter_value(mi, param, textures[(n, key)])
        r, g, b = (srgb_to_linear(c) for c in entry["translucency_rgb"])
        mel.set_material_instance_vector_parameter_value(mi, "LeafTransmission", unreal.LinearColor(r, g, b, 1.0))
        assets.save_loaded_asset(mi)
        instances[n] = mi
    log(f"built {len(instances)} leaflet material instances in {MATERIALS}")
    return instances


def build_stem_material():
    material = new_material("M_Stem", MATERIALS)
    color = expr(material, unreal.MaterialExpressionVectorParameter, -700, -100, parameter_name="StemColor", default_value=STEM_COLOR)
    hair = expr(material, unreal.MaterialExpressionConstant3Vector, -700, 100, constant=HAIR_COLOR)
    # Fine hairs catch light at grazing angles: a pale rim (Fresnel).
    rim = expr(material, unreal.MaterialExpressionFresnel, -700, 250, exponent=2.5, base_reflect_fraction=0.0)
    rim_amount = expr(material, unreal.MaterialExpressionMultiply, -450, 250, const_b=0.3)  # 0.6 washed stems grey
    connect(rim, "", rim_amount, "A")
    blend = expr(material, unreal.MaterialExpressionLinearInterpolate, -250, 0)
    connect(color, "", blend, "A")
    connect(hair, "", blend, "B")
    connect(rim_amount, "", blend, "Alpha")
    output(material, blend, "", unreal.MaterialProperty.MP_BASE_COLOR)
    output(material, expr(material, unreal.MaterialExpressionConstant, -250, 200, r=0.8), "", unreal.MaterialProperty.MP_ROUGHNESS)
    compile_and_save(material)
    log(f"built {MATERIALS}/M_Stem")
    return material


def build_fruit_material():
    material = new_material("M_Fruit", MATERIALS)
    color = expr(material, unreal.MaterialExpressionVectorParameter, -500, -100, parameter_name="Color", default_value=FRUIT_COLOR)
    output(material, color, "", unreal.MaterialProperty.MP_BASE_COLOR)
    output(material, expr(material, unreal.MaterialExpressionConstant, -500, 100, r=0.2), "", unreal.MaterialProperty.MP_ROUGHNESS)
    compile_and_save(material)
    log(f"built {MATERIALS}/M_Fruit")
    return material


# ---------- config ----------

def update_config(leaflets, leaf, instances, stem, fruit):
    config = assets.load_asset(CONFIG)
    if config is None:
        fail(f"{CONFIG} missing; run make_greenhouse_row.py once first")
    outlines = []
    for entry in leaflets:
        outline = unreal.LeafletOutline()
        outline.set_editor_property("outline", [unreal.Vector2D(u, v) for u, v in entry["outline"]])
        outline.set_editor_property("tip_uv", unreal.Vector2D(*entry["tip_uv"]))
        outline.set_editor_property("base_uv", unreal.Vector2D(*entry["base_uv"]))
        outline.set_editor_property("margin", entry["margin"])
        outline.set_editor_property("width_to_length", entry["width_to_length"])
        outline.set_editor_property("material", instances[entry["index"]])
        outlines.append(outline)
    config.set_editor_property("leaflet_outlines", outlines)
    config.set_editor_property("leaflet_material", leaf)
    config.set_editor_property("stem_material", stem)
    config.set_editor_property("fruit_material", fruit)
    assets.save_loaded_asset(config, only_if_is_dirty=False)
    log(f"{CONFIG}: {len(outlines)} leaflet outlines with materials, M_Leaf, M_Stem, M_Fruit")


def main():
    leaflets = load_leaflets()
    textures = import_textures(leaflets)
    first = leaflets[0]["index"]
    leaf = build_leaf_material({key: textures[(first, key)] for key in ("front", "back", "normal")})
    instances = build_leaf_instances(leaf, leaflets, textures)
    stem = build_stem_material()
    fruit = build_fruit_material()
    update_config(leaflets, leaf, instances, stem, fruit)
    if assets.does_asset_exist(OLD_LEAF_MATERIAL):
        assets.delete_asset(OLD_LEAF_MATERIAL)
        log(f"removed {OLD_LEAF_MATERIAL} (now {MATERIALS}/M_Leaf)")


main()
