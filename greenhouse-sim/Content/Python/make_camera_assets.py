"""Build the camera assets (checklist steps B1.7 and B3.5).

Run headless (from the repo root):
    UnrealEditor-Cmd greenhouse-sim/GreenhouseSim.uproject -run=pythonscript \
        -script=make_camera_assets.py -unattended -nullrhi -nosplash -nosound

- /Game/GreenhouseSim/Camera/M_PP_StencilView: post-process material that replaces the tonemapper with
  CustomStencil / 255 where the leaflet is the nearest surface (custom depth <= scene depth + 0.5 cm), else 0.
  ASimCameraRig captures it in linear HDR and rounds value * 255 to the leaf id (0 = not a leaflet).
"""

import unreal

CAMERA = "/Game/GreenhouseSim/Camera"
OCCLUSION_TOLERANCE_CM = 0.5  # leaflet vs scene depth; both draw the same triangles, so they match closely

assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary


def log(msg):
    print(f"make_camera_assets: {msg}")


def scene_texture(material, texture_id, x, y):
    """Red channel of a scene texture."""
    node = mel.create_material_expression(material, unreal.MaterialExpressionSceneTexture, x, y)
    node.set_editor_property("scene_texture_id", texture_id)
    red = mel.create_material_expression(material, unreal.MaterialExpressionComponentMask, x + 220, y)
    for channel, keep in (("r", True), ("g", False), ("b", False), ("a", False)):
        red.set_editor_property(channel, keep)
    mel.connect_material_expressions(node, "Color", red, "")
    return red


def build_stencil_view():
    path = f"{CAMERA}/M_PP_StencilView"
    if assets.does_asset_exist(path):
        assets.delete_asset(path)  # rebuilt from scratch so the graph always matches this script
    material = tools.create_asset("M_PP_StencilView", CAMERA, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    material.set_editor_property("blendable_location", unreal.BlendableLocation.BL_REPLACING_TONEMAPPER)

    # Leaf id = CustomStencil, kept only where the leaflet in the custom depth pass is the nearest surface:
    # the custom depth pass draws leaflets alone, so a stem or other mesh in front must hide the id.
    stencil = scene_texture(material, unreal.SceneTextureId.PPI_CUSTOM_STENCIL, -900, -150)
    custom_depth = scene_texture(material, unreal.SceneTextureId.PPI_CUSTOM_DEPTH, -900, 50)
    scene_depth = scene_texture(material, unreal.SceneTextureId.PPI_SCENE_DEPTH, -900, 250)

    scale = mel.create_material_expression(material, unreal.MaterialExpressionDivide, -550, -150)
    scale.set_editor_property("const_b", 255.0)
    mel.connect_material_expressions(stencil, "", scale, "A")

    limit = mel.create_material_expression(material, unreal.MaterialExpressionAdd, -550, 250)
    limit.set_editor_property("const_b", OCCLUSION_TOLERANCE_CM)
    mel.connect_material_expressions(scene_depth, "", limit, "A")

    # visible = ceil(saturate(scene depth + tolerance - custom depth)): exactly 1 in front of or at the scene surface,
    # else 0. A hard step: where another mesh touches a leaflet (a leaflet stalk at its base) the two depths nearly
    # match, and a soft step would scale the id to a fraction.
    margin = mel.create_material_expression(material, unreal.MaterialExpressionSubtract, -400, 150)
    mel.connect_material_expressions(limit, "", margin, "A")
    mel.connect_material_expressions(custom_depth, "", margin, "B")
    clamp = mel.create_material_expression(material, unreal.MaterialExpressionSaturate, -250, 150)
    mel.connect_material_expressions(margin, "", clamp, "")
    visible = mel.create_material_expression(material, unreal.MaterialExpressionCeil, -150, 150)
    mel.connect_material_expressions(clamp, "", visible, "")

    out = mel.create_material_expression(material, unreal.MaterialExpressionMultiply, -150, 0)
    mel.connect_material_expressions(scale, "", out, "A")
    mel.connect_material_expressions(visible, "", out, "B")
    mel.connect_material_property(out, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    try:
        mel.recompile_material(material)
    except RuntimeError as error:  # -nullrhi: no renderer; the shaders compile on first use
        if "no renderer" not in str(error):
            raise
        log("no renderer: M_PP_StencilView saved uncompiled, it compiles on first use")
    assets.save_loaded_asset(material)
    log(f"built {path} (post process, replacing the tonemapper)")


build_stencil_view()
