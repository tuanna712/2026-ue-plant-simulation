---
name: project-structure
description: Folder layout and file naming rules for this repo (Unreal project greenhouse-sim/, Python edge app greenhouse-edge/, plans, configs). Use before creating, moving or renaming any file or folder, adding an Unreal asset, C++ class, plugin module, Python module, test, config or script, and when reviewing that new files sit in the right place.
---

# Project structure and naming

Keep the repo predictable: anyone on the team (macOS, Windows or Linux) should guess where a file lives and what it is called without searching.

## Before you create a file

1. Find its home in the layout below. If none fits, put it next to its closest sibling and say so in your reply. Do not invent a new top-level folder without asking.
2. Name it with the rule for its kind (tables below).
3. Check the cross-platform rules (last section).
4. If you move or rename something, update every reference (code, configs, `.uproject`, docs, plans) in the same change.

## Repo layout

```
<repo root>/
├── CLAUDE.md, README.md, LICENSE, .gitignore, .gitattributes
├── .claude/
│   ├── plan/                   # yymmdd-hhmm-<kebab-topic>.md
│   └── skills/<kebab-name>/SKILL.md
├── greenhouse-sim/             # Unreal 5.9 project
│   ├── GreenhouseSim.uproject
│   ├── Config/                 # Default*.ini only
│   ├── Content/GreenhouseSim/  # all project assets live under this one folder
│   │   ├── Core/               # game mode, shared blueprints, data assets
│   │   ├── Plants/
│   │   ├── Lesions/
│   │   ├── Robot/
│   │   ├── Camera/
│   │   ├── UI/
│   │   └── Maps/
│   ├── Content/Python/         # editor Python scripts (Unreal adds this folder to sys.path), verb-first snake_case.py
│   ├── Source/GreenhouseSim/   # game module (Public/, Private/)
│   └── Plugins/SimBridge/
│       ├── SimBridge.uplugin
│       └── Source/
│           ├── SimBridge/{Public,Private}/
│           └── ThirdParty/zmq/{include,lib/<Mac|Linux|Win64>}/
└── greenhouse-edge/            # Python 3.12 (uv), later ROS 2
    ├── pyproject.toml
    ├── py/<package>/           # protocol, oracle_edge, fake_sim, world_model, evaluator, ...
    ├── ros_ws/src/<package>/   # ROS 2 packages (phase C)
    ├── config/                 # profiles/<profile>.yaml, other *.yaml / *.json
    ├── docker/                 # Dockerfile.<purpose>, compose.<purpose>.yaml
    ├── docs/                   # kebab-case.md specs (protocol-spec.md)
    ├── tools/                  # one-off CLI scripts
    ├── tests/                  # mirrors py/: tests/<package>/test_<module>.py
    ├── models/                 # git-ignored weights (*.onnx, *.engine)
    ├── data/                   # git-ignored datasets (plantseg/, lesion_stamps/), paths set in the profile
    └── runs/                   # git-ignored: runs/<profile>/<yyyymmdd-hhmmss>/run.sqlite
```

Inside a feature folder in `Content/GreenhouseSim/<Feature>/`, group by feature first, not by asset type. Add `Materials/`, `Textures/`, `Meshes/` subfolders only when a feature has more than about 10 assets.

Never put project assets loose in `Content/` or in another project's folder. Marketplace or imported packs go in `Content/ThirdParty/<PackName>/`, untouched.

## Unreal asset names

`Prefix_BaseName_Variant_Suffix`, PascalCase base name, no spaces.

| Asset | Prefix | Example |
| --- | --- | --- |
| Level / map | `L_` | `L_GreenhouseRow` |
| Blueprint | `BP_` | `BP_TomatoPlant` |
| Blueprint interface | `BPI_` | `BPI_Sprayable` |
| Blueprint function library | `BPFL_` | `BPFL_LesionMath` |
| Widget blueprint | `WBP_` | `WBP_DebugOverlay` |
| Enum / struct | `E_` / `F_` | `E_LesionStage`, `F_LesionState` |
| Data asset / data table | `DA_` / `DT_` | `DT_LesionSchedule` |
| Static mesh / skeletal mesh | `SM_` / `SK_` | `SM_Leaflet_A`, `SK_RobotArm` |
| Material / instance / function | `M_` / `MI_` / `MF_` | `M_Leaf`, `MI_Leaf_Healthy` |
| Texture | `T_` + suffix | `T_Leaf_D`, `T_Leaf_N`, `T_Leaf_ORM`, `T_LesionStamp_01_A` |
| Render target | `RT_` | `RT_LeafletLesions` |
| Niagara system / emitter | `NS_` / `NE_` | `NS_Spray` |
| Physics asset / animation | `PHYS_` / `AS_` / `ABP_` | `ABP_RobotArm` |
| Curve | `Curve_` | `Curve_LesionGrowth` |

Texture suffixes: `_D` base color, `_N` normal, `_ORM` packed occlusion/roughness/metallic, `_M` mask, `_A` alpha.
Variants: two-digit numbers (`_01`) or a short word (`_Healthy`), consistent within a folder.

Rename assets inside the editor (Content Browser), never in Finder or Git, then run "Fix Up Redirectors" on the folder before committing.

## C++ (Unreal coding standard)

- Class prefixes: `A` actors, `U` UObjects/components, `F` structs and plain classes, `E` enums, `I` interfaces, `T` templates. Booleans start with `b` (`bSprayOn`).
- One class per file pair; file name = class name without prefix: `ALeafletActor` → `LeafletActor.h` / `LeafletActor.cpp`.
- Headers in `Public/` if other modules use them, else `Private/`. Third-party code only under `Source/ThirdParty/`.
- Module names PascalCase and match their folder (`SimBridge`, `SimBridgeTests`).
- Message types mirror the Python protocol names exactly: `FFrameMsg` ↔ `FrameMsg`.

## Python

- Packages and modules: `snake_case`, short nouns (`protocol`, `oracle_edge`, `world_model`). No `utils.py` grab bags; name modules by what they do (`tiling.py`, `box_merge.py`).
- Classes `PascalCase`, functions and variables `snake_case`, constants `UPPER_SNAKE`.
- Entry points run as modules: `uv run -m oracle_edge`, each with a `__main__.py`.
- Tests: `tests/<package>/test_<module>.py`, test functions `test_<behavior>`.
- ROS 2 packages: `snake_case` names, node files `<name>_node.py`, launch files `<purpose>.launch.py`.

## Other files

| Kind | Rule | Example |
| --- | --- | --- |
| Config | `snake_case.yaml` / `.json` | `config/profiles/dev_mac.yaml` |
| Scripts in `tools/` | verb-first `snake_case.py` | `make_lesion_stamps.py` |
| Docker | `Dockerfile.<purpose>`, `compose.<purpose>.yaml` | `Dockerfile.dev` |
| Plans | `yymmdd-hhmm-<kebab-topic>.md` in `.claude/plan/` | `261223-2328-sim-first-plan.md` |
| Docs | `kebab-case.md` | `protocol-spec.md` |
| Run database | `runs/<profile>/<yyyymmdd-hhmmss>/run.sqlite` | `runs/dev_mac/20261223-120000/run.sqlite` |
| Data samples | lowercase, zero-padded index | `samples/frames/frame_000123.png` |

## Cross-platform rules (the team uses macOS, Windows and Linux)

- **ASCII only, no spaces** in any file or folder name.
- **Case:** macOS and Windows ignore case, Linux does not. Never have two names that differ only by case, and always reference a file with its exact case. Renaming only the case of a file needs `git mv` in two steps.
- **Path length:** Windows breaks on long paths (260 chars, cooked Unreal paths get long). Keep asset paths under about 140 characters from `Content/`, and folders no deeper than 4 levels below `Content/GreenhouseSim/`.
- **No OS-specific paths** in code or config: no `/Users/...`, no `C:\...`. Use paths relative to the repo or a profile setting.
- **Line endings:** `.gitattributes` sets `* text=auto`; shell scripts `eol=lf`, `.bat` files `eol=crlf`.
- **Binaries:** Unreal assets (`*.uasset`, `*.umap`) and source art (`*.fbx`, `*.png`, `*.exr`, `*.wav`) go through Git LFS. Platform libraries live in `ThirdParty/<lib>/lib/<Mac|Linux|Win64>/` and are committed on purpose (un-ignore them in `.gitignore`).
- Never commit generated folders: `Binaries/`, `Intermediate/`, `Saved/`, `DerivedDataCache/`, `*.xcworkspace`, `*.sln`, `.venv/`, `runs/`, `models/`.

## When reviewing a change

Check each new or renamed path against this file. Report a misplaced or misnamed file with the path it should have, and fix it before moving on.
