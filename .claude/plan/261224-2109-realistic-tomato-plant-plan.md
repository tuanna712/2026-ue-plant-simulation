# Realistic tomato plant plan

**Goal:** Replace the placeholder plant (a cylinder and 20 flat 60 × 35 mm leaflets) with greenhouse tomato plants that look real to the camera and to a detector, without breaking what B1–B5 built: one id per leaflet, lesions stamped in each leaflet's UV space, geometric ground truth, exact depth.

**Where it goes:** new Task B1b in [261224-0019-implementation-checklist.md](261224-0019-implementation-checklist.md), done before B6 (the arm needs the final plant to plan scan poses and sprays).

## 1. What the simulator needs from a plant model

A plant model is only usable here if it gives:

1. **One mesh section per leaflet.** Each leaflet carries its own `LeafId`, its own lesion render target and its own row in `leaf_ids.json`.
2. **Clean 0..1 UVs per leaflet,** with no overlap and a known number of mm per UV unit on each axis. Lesions are drawn in UV space, and `world_model` places and spreads lesions in UV space.
3. **Real geometry for the leaf outline,** not only a transparent texture on a flat card. Depth, line traces (used for ground truth and sprays) and the stencil all see triangles, so a lesion on the transparent part of a card would count as "visible".
4. **Healthy leaf textures.** A spot baked into a texture is a lesion the ground truth does not know about. It would count as a false positive for the detector.
5. **A licence that allows** committing the files to a team repository and rendering training and evaluation images from them.
6. **Seeded variation:** a different plant per `PlantId`, and the same plant every time for the same seed.

## 2. Options

| Option | What you get | Fits section 1? | Verdict |
| --- | --- | --- | --- |
| **A. Buy or download a model** (for example [Xfrog Cherry Tomato](https://www.cgtrader.com/3d-models/plant/other/xfrogplants-cherry-tomato), [Peak&Tower tomato, 8 life stages](https://www.renderhub.com/peakandtower/tomato-solanum-lycopersicum-48-models-8-life-stages), [TurboSquid Tomato Plant 08](https://www.turbosquid.com/3d-models/tomato-plant-08--3d-model-2372901)) | Artist-quality look straight away | Usually not. A whole compound leaf (or several) often sits on one alpha card. Leaflets share one texture atlas, so UVs overlap. Splitting a model into leaflets in Blender takes hours per plant and has to be redone for every variant. Standard store licences often forbid sharing the source files, even in a private repository. | Use as a **visual reference** only, or for fruit and flowers if the licence allows. |
| **B. Images → 3D** (photogrammetry such as RealityScan, Gaussian splats, AI image-to-3D such as TRELLIS or Hunyuan3D) | A mesh or splat from photos | No. Thin, overlapping leaves that move in air are the worst case for photogrammetry. The output is one fused mesh with holes and baked-in lighting. Splats have no triangles for depth, stencil or traces. AI generators invent the topology. None of them separates the leaflets. | **Don't use for the plant.** Do use photos for **leaf textures** (option C). |
| **C. Procedural plant + real leaf photos** (recommended) | Plant structure from botanical rules in our own generator; leaflet outline and colour from photos of real leaflets | Yes, by construction. The generator already makes one section per leaflet with its own UVs and ids (B1). Real outlines and textures give it the real look. | **Recommended.** |
| D. Unreal's Procedural Vegetation Editor ([docs](https://dev.epicgames.com/documentation/en-us/unreal-engine/procedural-vegetation-editor-in-unreal-engine)) | Graph-based vegetation that outputs Nanite skeletal assemblies; experimental since 5.7 | No per-leaflet control, ids or UVs; it is aimed at trees and foliage sets. | Skip. |
| E. Helios / PyHelios tomato ([PyHelios PlantArchitecture](https://plantsimulationlab.github.io/PyHelios/PlantArchitectureDoc.html); Helios LGPL-2.1, PyHelios MIT) | A research plant-architecture model with determinate and indeterminate tomato | Possibly; it is not yet checked whether its OBJ export keeps leaflets separate with their own UVs. | **Reference** for the architecture numbers and the silhouette (B1b.1). Not a runtime dependency. |

**Why C:** almost all the visual realism of a tomato leaf comes from three things: the serrated, uneven leaflet outline, the colour and veins (front darker than back), and how the leaf bends (midrib fold, drooping rachis, curled edges). Photos give the first two exactly. A small set of shape rules gives the third. The id, UV, lesion and ground-truth machinery keeps working because the generator still decides where every leaflet is.

## 3. Method

### 3.1 Leaflet outlines and textures

**Default (2026-12-26): generated, no photos needed.** A generator draws each leaflet from tomato leaf traits:
- an ovate outline with a long pointed tip;
- uneven, rounded teeth that lean towards the tip, plus 1–2 deeper lobes near the base;
- slight left/right asymmetry;
- a midrib, 6–8 curved side veins per side and a faint finer net;
- a darker front and a paler back;
- broad colour blotches;
- puckering between the veins, drawn only in the normal map.

A prototype (2D, numpy + Pillow) already gives a believable compound leaf. Its first version also showed a trap: noise in the colour image made dark squiggles that read as disease spots. So the generator comes with a healthy-leaf check: no dark blob above a size limit may appear in any base colour texture (B1b.2).

**Optional upgrade: photos of real leaflets,** done exactly as below, when photos are available. The rest of the pipeline is the same.


- **Photograph 20–30 healthy leaflets.** A mix of terminal, lateral and small intercalary leaflets, young and old, both sides.
  - Lay each one flat under glass on a flatbed scanner (600 dpi), or photograph it in shade on a white board with a ruler and a grey card in view.
  - Reject any leaflet with spots, holes or insect damage.
- **A tool cuts each photo into what Unreal needs:**
  - the outline (a polygon in UV space, scaled to mm with the ruler),
  - base colour for the front and the back (`_D`),
  - a normal map from the vein relief (`_N`),
  - a translucency colour,
  - the real length and width.
- **Front and back go into one texture each,** so `M_Leaf` can pick a side with `TwoSidedSign`.
- **No real leaflets?** Fall back to a public set of leaf scans whose licence allows reuse. Write the source and licence in the log, and check every image by eye for disease.

### 3.2 Leaflet mesh from an outline

- Triangulate the outline with interior points: about 150–400 triangles per leaflet.
- Bend it with a few seeded parameters:
  - midrib fold (5–25°),
  - lengthwise arch,
  - tip droop,
  - edge wave (amplitude 0–3 mm),
  - a small twist.
- The UVs are the flat outline coordinates. This keeps stamping unchanged, and the mm per UV unit is known on each axis. Points of the UV square outside the outline are not leaf: lesions may not be seeded or spread there.

### 3.3 Plant structure (greenhouse, indeterminate, high-wire)

Starting values. Tune them against photos taken at the robot camera's height in your greenhouse, and against the Helios tomato.

| Part | Starting value |
| --- | --- |
| Stem | 10–14 mm, tapering to about 6 mm at the head; slight zigzag at the nodes; hairy |
| Internode | 7–10 cm |
| Leaf arrangement | Spiral, about 137.5° (tune) |
| Leaf count | 15–18 leaves visible (old ones removed at the bottom) |
| Truss | One every 3 leaves |
| Compound leaf | 30–45 cm long (shorter at the young head); petiole 4–8 cm |
| Rachis | Droops 20–60° depending on leaf age |
| Leaflets per leaf | 3–4 opposite pairs plus a terminal leaflet; 0–2 small intercalary leaflets between pairs |
| Leaflet size | 40–100 mm long, terminal largest, pairs smaller towards the stem |
| Petiolule (leaflet stalk) | 5–15 mm |
| Age effects | Young leaves at the head are smaller and lighter green; old leaves are darker and droop more |
| Trusses | 4–8 fruits (green to red from the bottom up), plus flowers near the head |
| Fruit and flowers | No `LeafId` (id 0); they still hide leaflets in depth and in traces |
| Support | A string from the top wire, one per plant |

### 3.4 Beyond the plant (also no input needed)

These make camera frames more believable and help a detector trained on them work on real images:
- **Greenhouse surroundings.** Rows of plants behind the 5 id plants: instanced copies, no ids, never sprayed. Also stone wool slabs on a hanging gutter, the heating pipes the robot rides on, white ground film, support strings, and a glass roof with soft daylight. Today the plants stand in front of an empty grey background, which is the strongest giveaway in a frame.
- **Seeded variation per run:**
  - sun angle and cloudiness (direct versus diffuse light),
  - leaf colour and age,
  - leaf droop,
  - small changes to where plants stand.

  For a detector, variety matters as much as realism of any single image. The settings live in `DA_PlantConfig` and a new scene-variation section of the profile, with one seed per run.
- **Camera realism:**
  - RGB sensor noise and a slight lens softness, both switchable like the depth noise;
  - white balance and exposure taken from the D435's colour camera, not from Unreal defaults.

### 3.5 What this changes elsewhere

**Leaflet count goes above 255.** 15–18 leaves × 7–11 leaflets is about 120–200 leaflets per plant, so 600–1000 for 5 plants. Custom Stencil is 8 bit, and the protocol's stencil image is `uint8`. This brings in B1.6:
- **Protocol v3:** the stencil image becomes `uint16`, `SCHEMA_VERSION = 3`, and the golden files are rewritten.
- **Unreal:** the id image is made from two stencil captures, one for the low byte and one for the high byte. This reuses the tested `M_PP_StencilView` path, at the cost of one extra capture per frame.
- **Ids:** `LeafId = PlantId * MaxLeafletsPerPlant + index + 1`, with `MaxLeafletsPerPlant = 400`. Ids then stay stable when a plant has a variable number of leaflets.

**Leaf registry and world_model:**
- `leaf_ids.json` gains `mm_per_u`, `mm_per_v` and `outline` (UV polygon); `area_mm2` becomes the outline area.
- `world_model` seeds and spreads lesions only inside the outline, using the per-axis scale instead of `mm_per_uv` and the clamp to the unit square.
- `lesion_schedule.json` is regenerated for the new ids.

**Lesion placement:** `ATomatoPlant::LeafletWorldPoint` looks up the triangle that holds a UV and interpolates the point and normal. This replaces the placeholder formula, as noted in B2.5.

**Materials:**
- `M_Leaf` gets the leaflet textures (generated, or from photos), a normal map, the translucency colour, roughness of about 0.55, and a per-leaflet colour and age shift through custom primitive data. The lesion blend and controlled tint stay as they are.
- New: a stem material with fine hairs, and simple fruit and flower materials.

**Budget:** about 1000 leaflets × 300 triangles ≈ 0.3 M triangles plus the stems. The frame capture should stay under about 100 ms on the M5 Pro. Today it is 61–68 ms.

## 4. What would help (optional; work does not wait for it)

- **Leaflet photos or scans** as in 3.1, from the variety you grow if possible. Without them, the generated leaflets are used.
- **4–6 reference photos of a real row** (or any good public photos of greenhouse tomato rows), taken from about 45 cm height and about 50 cm from the plants (the robot camera's view). They are used to tune 3.3 and for the side-by-side check at the end.
- **Your call on growth stages.** By default, the plant shape stays fixed through a 30-day season and only lesions change. Letting the plants grow, with new leaves at the head and old ones removed at the bottom, would change the leaf registry each day. It can be added later as its own task.

## 5. Done when

- Every existing test passes, with the stencil and ground-truth tests updated for v3 ids. `StencilMatchesLeafRegistry` matches on every sampled pixel, and the probe lesions are still found (at least 70 %).
- The healthy-leaf check passes on every leaflet texture. No ground-truth lesion means nothing lesion-like is drawn.
- A season with the oracle runs end to end on the new plants with 0 resends.
- You check and accept a side-by-side image: a sim frame next to a reference photo from the same viewpoint, or a public greenhouse photo if you have none.
