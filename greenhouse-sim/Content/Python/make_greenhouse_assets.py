"""Build the greenhouse surface materials (checklist step B1b.8).

Run headless (from the repo root):
    UnrealEditor-Cmd greenhouse-sim/GreenhouseSim.uproject -run=pythonscript \
        -script=make_greenhouse_assets.py -unattended -nullrhi -nosplash -nosound
then make_greenhouse_row.py, which builds the greenhouse with them.

- /Game/GreenhouseSim/Core/M_Surface: opaque, parameters Color, Roughness, Metallic.
- MI_GroundFilm (grey-beige woven ground cloth, as in data/reference/row_01.png), MI_Substrate (dark coir slabs), MI_Gutter (white coated
  steel), MI_DripLine (black drip tubes),
  MI_HeatingPipe (galvanized pipe rail), MI_Steel (posts, trusses, wires).
- M_Glass: diffusing greenhouse glass for the roof and walls. Unlit translucent white that glows by DiffuseGlow:
  scattered daylight seen through it, so gaps in the canopy show bright white as in the reference photo, not blue
  sky. make_greenhouse_row.py turns off its shadows.
Exits non-zero (in the commandlet) if a check fails.
"""

import unreal

CORE = "/Game/GreenhouseSim/Core"
# name: (linear colour, roughness, metallic)
SURFACES = {
    "MI_GroundFilm": ((0.30, 0.28, 0.24), 0.9, 0.0),
    "MI_Substrate": ((0.07, 0.05, 0.035), 0.95, 0.0),
    "MI_Gutter": ((0.72, 0.73, 0.72), 0.45, 0.0),
    "MI_DripLine": ((0.02, 0.02, 0.02), 0.5, 0.0),
    "MI_HeatingPipe": ((0.55, 0.56, 0.57), 0.35, 1.0),
    "MI_Steel": ((0.50, 0.51, 0.52), 0.45, 1.0),
}
RETIRED = ["MI_StoneWool"]  # before B1b.9: tan stone wool; the reference photo shows dark coir in a white trough
GLASS_OPACITY = 0.85
GLASS_GLOW = 1.25  # emissive: about white at the camera's fixed exposure (EV100 0)

assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary


def log(msg):
    print(f"make_greenhouse_assets: {msg}")


def fail(msg):
    unreal.log_error(f"make_greenhouse_assets: {msg}")
    raise RuntimeError(msg)


def expr(material, cls, x, y, **props):
    node = mel.create_material_expression(material, cls, x, y)
    for key, value in props.items():
        node.set_editor_property(key, value)
    return node


def output(material, node, pin, prop):
    if not mel.connect_material_property(node, pin, prop):
        fail(f"could not connect {node.get_name()}.{pin} -> {prop}")


def new_asset(name, cls, factory):
    path = f"{CORE}/{name}"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)  # rebuilt from scratch so the asset always matches this script
    asset = tools.create_asset(name, CORE, cls, factory)
    if asset is None:
        fail(f"could not create {path}")
    return asset


def compile_and_save(material):
    try:
        mel.recompile_material(material)
    except RuntimeError as error:  # -nullrhi: no renderer; shaders compile on first use
        if "no renderer" not in str(error):
            raise
    assets.save_loaded_asset(material)


def build_surface():
    material = new_asset("M_Surface", unreal.Material, unreal.MaterialFactoryNew())
    color = expr(material, unreal.MaterialExpressionVectorParameter, -500, -150, parameter_name="Color",
                 default_value=unreal.LinearColor(0.5, 0.5, 0.5, 1.0))
    rough = expr(material, unreal.MaterialExpressionScalarParameter, -500, 50, parameter_name="Roughness", default_value=0.6)
    metal = expr(material, unreal.MaterialExpressionScalarParameter, -500, 200, parameter_name="Metallic", default_value=0.0)
    output(material, color, "", unreal.MaterialProperty.MP_BASE_COLOR)
    output(material, rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    output(material, metal, "", unreal.MaterialProperty.MP_METALLIC)
    compile_and_save(material)
    return material


def build_instances(surface):
    for name, (rgb, roughness, metallic) in SURFACES.items():
        mi = new_asset(name, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
        mel.set_material_instance_parent(mi, surface)
        mel.set_material_instance_vector_parameter_value(mi, "Color", unreal.LinearColor(*rgb, 1.0))
        mel.set_material_instance_scalar_parameter_value(mi, "Roughness", roughness)
        mel.set_material_instance_scalar_parameter_value(mi, "Metallic", metallic)
        assets.save_loaded_asset(mi)
    log(f"built M_Surface and {len(SURFACES)} instances in {CORE}")


def build_glass():
    material = new_asset("M_Glass", unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    material.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    material.set_editor_property("two_sided", True)
    tint = expr(material, unreal.MaterialExpressionVectorParameter, -700, -150, parameter_name="GlassTint",
                default_value=unreal.LinearColor(0.95, 0.97, 1.0, 1.0))
    glow = expr(material, unreal.MaterialExpressionScalarParameter, -700, 50, parameter_name="DiffuseGlow", default_value=GLASS_GLOW)
    emissive = expr(material, unreal.MaterialExpressionMultiply, -400, -50)
    if not (mel.connect_material_expressions(tint, "", emissive, "A") and mel.connect_material_expressions(glow, "", emissive, "B")):
        fail("could not wire M_Glass")
    output(material, emissive, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    output(material, expr(material, unreal.MaterialExpressionConstant, -400, 150, r=GLASS_OPACITY), "", unreal.MaterialProperty.MP_OPACITY)
    compile_and_save(material)
    log(f"built {CORE}/M_Glass")


def main():
    build_instances(build_surface())
    build_glass()
    for name in RETIRED:
        if assets.does_asset_exist(f"{CORE}/{name}"):
            assets.delete_asset(f"{CORE}/{name}")
            log(f"removed {CORE}/{name}")


main()
