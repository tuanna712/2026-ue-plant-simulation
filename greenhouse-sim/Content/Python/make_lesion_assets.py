"""Import lesion stamps (checklist step B2.2). The leaf material (B2.3) moved to make_plant_assets.py in B1b.7.

Run headless (from the repo root, after tools/make_lesion_stamps.py has written the stamps):
    UnrealEditor-Cmd greenhouse-sim/GreenhouseSim.uproject -run=pythonscript \
        -script=make_lesion_assets.py -unattended -nullrhi -nosplash -nosound
then make_greenhouse_row.py, which gives the lesion manager the imported stamps.

- greenhouse-edge/data/lesion_stamps/lesion_stamp_###.png -> /Game/GreenhouseSim/Lesions/T_LesionStamp_##_A
  (re-import replaces existing ones; stamps beyond the files on disk are left alone).
"""

import os

import unreal

STAMPS_DIR = os.path.join(unreal.Paths.project_dir(), "..", "greenhouse-edge", "data", "lesion_stamps")
LESIONS = "/Game/GreenhouseSim/Lesions"

assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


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


def main():
    import_stamps()


main()
