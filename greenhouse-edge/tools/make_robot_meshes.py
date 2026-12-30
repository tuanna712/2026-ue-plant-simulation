"""Convert the UR5e link meshes into OBJ files for Unreal, one per link, each in its DH frame.

The meshes come from Universal Robots' ``Universal_Robots_ROS2_Description`` (BSD-3-Clause), pinned to one
commit. Each visual mesh (Collada) is moved from its file frame into the frame of its link in the standard
UR Denavit-Hartenberg chain, so Unreal places a link with the DH forward kinematics alone
(``FUrArm``), with no URDF frames.

Output (git-ignored, read by ``greenhouse-sim/Content/Python/make_robot_assets.py``)::

    data/robot/ur5e/<link>.obj, <link>.mtl   positions in cm, ROS axes (Unreal's OBJ import negates y)
    data/robot/ur5e/robot_meshes.json         links, materials and their colours
    data/robot/ur5e/LICENSE                   the description's licence

Usage: ``uv run python tools/make_robot_meshes.py`` (downloads about 9 MB once into data/robot/ur5e/src).
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import urllib.request
import xml.etree.ElementTree as ET
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

REPO = "UniversalRobots/Universal_Robots_ROS2_Description"
COMMIT = "d2d53bb3dd80ff343852c01464474fd2aee18453"  # rolling, 2026-12-08
RAW_URL = f"https://raw.githubusercontent.com/{REPO}/{COMMIT}/"
OUT_DIR = Path(__file__).resolve().parent.parent / "data" / "robot" / "ur5e"

# Standard UR5e DH parameters (m, rad): T_i = Rz(theta_i) Tz(d_i) Tx(a_i) Rx(alpha_i). Frame 0 is the robot's
# "base" frame, frame 6 its flange ("tool0"). Keep in step with FUrArm::Ur5e() in UrArm.cpp.
DH_D = (0.1625, 0.0, 0.0, 0.1333, 0.0997, 0.0996)
DH_A = (0.0, -0.425, -0.3922, 0.0, 0.0, 0.0)
DH_ALPHA = (math.pi / 2, 0.0, 0.0, math.pi / 2, -math.pi / 2, 0.0)

# URDF chain of the description (config/ur5e/default_kinematics.yaml and urdf/ur_macro.xacro at COMMIT):
# joint origin (xyz, rpy) of each revolute joint, all about their local z.
URDF_JOINTS = (
    ((0.0, 0.0, 0.1625), (0.0, 0.0, 0.0)),  # shoulder_pan: base_link_inertia -> shoulder_link
    ((0.0, 0.0, 0.0), (math.pi / 2, 0.0, 0.0)),  # shoulder_lift -> upper_arm_link
    ((-0.425, 0.0, 0.0), (0.0, 0.0, 0.0)),  # elbow -> forearm_link
    ((-0.3922, 0.0, 0.1333), (0.0, 0.0, 0.0)),  # wrist_1 -> wrist_1_link
    ((0.0, -0.0997, -2.044881182297852e-11), (math.pi / 2, 0.0, 0.0)),  # wrist_2 -> wrist_2_link
    ((0.0, 0.09959999999999999, -2.042830148012698e-11), (1.570796326589793, math.pi, math.pi)),  # wrist_3
)


@dataclass(frozen=True)
class Link:
    name: str  # Unreal asset base name: SM_UR5e_<name>
    file: str  # meshes/ur5e/visual/<file>
    visual_xyz: tuple[float, float, float]  # URDF visual origin (config/ur5e/visual_parameters.yaml)
    visual_rpy: tuple[float, float, float]


LINKS = (
    Link("Base", "base.dae", (0.0, 0.0, 0.0), (0.0, 0.0, math.pi)),
    Link("Shoulder", "shoulder.dae", (0.0, 0.0, 0.0), (0.0, 0.0, math.pi)),
    Link("UpperArm", "upperarm.dae", (0.0, 0.0, 0.138), (math.pi / 2, 0.0, -math.pi / 2)),
    Link("Forearm", "forearm.dae", (0.0, 0.0, 0.007), (math.pi / 2, 0.0, -math.pi / 2)),
    Link("Wrist1", "wrist1.dae", (0.0, 0.0, -0.127), (math.pi / 2, 0.0, 0.0)),
    Link("Wrist2", "wrist2.dae", (0.0, 0.0, -0.0997), (0.0, 0.0, 0.0)),
    Link("Wrist3", "wrist3.dae", (0.0, -0.0005, -0.0989), (math.pi / 2, 0.0, 0.0)),
)

COLLADA_NS = {"c": "http://www.collada.org/2005/11/COLLADASchema"}


# ---------------------------------------------------------------------------------------------- kinematics


def rot_x(a: float) -> np.ndarray:
    c, s = math.cos(a), math.sin(a)
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]], dtype=float)


def rot_z(a: float) -> np.ndarray:
    c, s = math.cos(a), math.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]], dtype=float)


def rot_y(a: float) -> np.ndarray:
    c, s = math.cos(a), math.sin(a)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]], dtype=float)


def transform(rotation: np.ndarray | None = None, translation=(0.0, 0.0, 0.0)) -> np.ndarray:
    t = np.eye(4)
    if rotation is not None:
        t[:3, :3] = rotation
    t[:3, 3] = translation
    return t


def urdf_origin(xyz, rpy) -> np.ndarray:
    """URDF origin: fixed-axis roll, pitch, yaw (R = Rz(yaw) Ry(pitch) Rx(roll)), then the translation."""
    roll, pitch, yaw = rpy
    return transform(rot_z(yaw) @ rot_y(pitch) @ rot_x(roll), xyz)


def dh_frames(q) -> list[np.ndarray]:
    """Frames 0..6 of the DH chain in the base frame (frame 0 = identity)."""
    frames = [np.eye(4)]
    for i in range(6):
        step = transform(rot_z(q[i])) @ transform(None, (0, 0, DH_D[i])) @ transform(rot_x(DH_ALPHA[i]), (DH_A[i], 0, 0))
        frames.append(frames[-1] @ step)
    return frames


def urdf_frames(q) -> dict[str, np.ndarray]:
    """Link frames of the URDF chain, relative to the robot's "base" frame (base_link turned by pi about z)."""
    base_link = transform(rot_z(math.pi))  # base -> base_link (base_link-base_fixed_joint is rpy 0 0 pi)
    inertia = base_link @ transform(rot_z(math.pi))  # base_link -> base_link_inertia: rpy 0 0 pi
    frames = {"base_link": base_link}
    parent = inertia
    names = ("shoulder", "upper_arm", "forearm", "wrist_1", "wrist_2", "wrist_3")
    for (xyz, rpy), angle, name in zip(URDF_JOINTS, q, names):
        parent = parent @ urdf_origin(xyz, rpy) @ transform(rot_z(angle))
        frames[name] = parent
    flange = frames["wrist_3"] @ urdf_origin((0, 0, 0), (0, -math.pi / 2, -math.pi / 2))
    frames["tool0"] = flange @ urdf_origin((0, 0, 0), (math.pi / 2, 0, math.pi / 2))
    return frames


def link_offsets() -> list[np.ndarray]:
    """For each link (LINKS order): its URDF link frame in its DH frame; constant for every joint angle."""
    dh = dh_frames((0.0,) * 6)
    urdf = urdf_frames((0.0,) * 6)
    names = ("base_link", "shoulder", "upper_arm", "forearm", "wrist_1", "wrist_2", "wrist_3")
    return [np.linalg.inv(dh[i]) @ urdf[name] for i, name in enumerate(names)]


# ---------------------------------------------------------------------------------------------- collada


@dataclass
class MeshPart:
    material: str  # material name (Collada <material name>)
    positions: np.ndarray  # (n, 3) per corner, file frame after node matrices
    normals: np.ndarray  # (n, 3) per corner


@dataclass
class ColladaMesh:
    parts: list[MeshPart] = field(default_factory=list)
    colors: dict[str, tuple[float, float, float]] = field(default_factory=dict)


def _floats(element) -> np.ndarray:
    return np.array(element.text.split(), dtype=float)


def read_collada(text: str) -> ColladaMesh:
    """Triangles (polylists fanned) of every geometry instance in the visual scene, with node matrices applied."""
    root = ET.fromstring(text)
    q = lambda path, el=root: el.findall(path, COLLADA_NS)  # noqa: E731
    effects = {}
    for effect in q(".//c:library_effects/c:effect"):
        color = effect.find(".//c:diffuse/c:color", COLLADA_NS)
        effects[effect.get("id")] = tuple(_floats(color)[:3]) if color is not None else (0.5, 0.5, 0.5)
    materials = {}
    out = ColladaMesh()
    for material in q(".//c:library_materials/c:material"):
        name = material.get("name") or material.get("id")
        effect_url = material.find("c:instance_effect", COLLADA_NS).get("url").lstrip("#")
        materials[material.get("id")] = name
        out.colors[name] = tuple(float(c) for c in effects.get(effect_url, (0.5, 0.5, 0.5)))
    geometries = {g.get("id"): g for g in q(".//c:library_geometries/c:geometry")}

    def visit(node, parent: np.ndarray):
        matrix = node.find("c:matrix", COLLADA_NS)
        local = _floats(matrix).reshape(4, 4) if matrix is not None else np.eye(4)
        world = parent @ local
        for instance in node.findall("c:instance_geometry", COLLADA_NS):
            bindings = {
                b.get("symbol"): b.get("target").lstrip("#") for b in instance.findall(".//c:instance_material", COLLADA_NS)
            }
            add_geometry(geometries[instance.get("url").lstrip("#")], world, bindings)
        for child in node.findall("c:node", COLLADA_NS):
            visit(child, world)

    def add_geometry(geometry, world: np.ndarray, bindings: dict[str, str]):
        mesh = geometry.find("c:mesh", COLLADA_NS)
        sources = {s.get("id"): _floats(s.find("c:float_array", COLLADA_NS)).reshape(-1, 3) for s in mesh.findall("c:source", COLLADA_NS)}
        vertices = {v.get("id"): v.find("c:input[@semantic='POSITION']", COLLADA_NS).get("source").lstrip("#") for v in mesh.findall("c:vertices", COLLADA_NS)}
        normal_matrix = np.linalg.inv(world[:3, :3]).T
        for poly in mesh.findall("c:polylist", COLLADA_NS) + mesh.findall("c:triangles", COLLADA_NS):
            inputs = poly.findall("c:input", COLLADA_NS)
            stride = max(int(i.get("offset")) for i in inputs) + 1
            index = np.array(poly.find("c:p", COLLADA_NS).text.split(), dtype=int).reshape(-1, stride)
            counts = _floats(poly.find("c:vcount", COLLADA_NS)).astype(int) if poly.tag.endswith("polylist") else np.full(len(index) // 3, 3)
            corners = []
            start = 0
            for n in counts:  # fan each polygon into triangles
                corners += [c for k in range(1, n - 1) for c in (start, start + k, start + k + 1)]
                start += n
            corners = np.array(corners, dtype=int)
            pos = nrm = None
            for i in inputs:
                column = index[corners, int(i.get("offset"))]
                if i.get("semantic") == "VERTEX":
                    pos = sources[vertices[i.get("source").lstrip("#")]][column]
                elif i.get("semantic") == "NORMAL":
                    nrm = sources[i.get("source").lstrip("#")][column]
            pos = pos @ world[:3, :3].T + world[:3, 3]
            nrm = nrm @ normal_matrix.T
            nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-12)
            symbol = poly.get("material")
            name = materials.get(bindings.get(symbol, symbol), symbol or "Default")
            out.parts.append(MeshPart(name, pos, nrm))

    for scene in q(".//c:library_visual_scenes/c:visual_scene"):
        for node in scene.findall("c:node", COLLADA_NS):
            visit(node, np.eye(4))
    return out


# ---------------------------------------------------------------------------------------------- output


def move_parts(mesh: ColladaMesh, frame: np.ndarray) -> ColladaMesh:
    rotation, translation = frame[:3, :3], frame[:3, 3]
    parts = [MeshPart(p.material, p.positions @ rotation.T + translation, p.normals @ rotation.T) for p in mesh.parts]
    return ColladaMesh(parts, dict(mesh.colors))


def write_obj(mesh: ColladaMesh, path: Path) -> int:
    """OBJ with one group per material, positions in cm; returns the triangle count."""
    mtl = path.with_suffix(".mtl")
    lines = [f"# {path.stem}: UR5e link from {REPO}@{COMMIT[:7]} (BSD-3-Clause), DH link frame, cm", f"mtllib {mtl.name}", "vt 0 0"]
    triangles = 0
    offset = 1
    for part in mesh.parts:
        lines += [f"v {x:.5f} {y:.5f} {z:.5f}" for x, y, z in part.positions * 100.0]
        lines += [f"vn {x:.5f} {y:.5f} {z:.5f}" for x, y, z in part.normals]
        lines.append(f"usemtl {part.material}")
        for t in range(len(part.positions) // 3):
            a, b, c = (offset + 3 * t + k for k in range(3))
            lines.append(f"f {a}/1/{a} {b}/1/{b} {c}/1/{c}")
        offset += len(part.positions)
        triangles += len(part.positions) // 3
    path.write_text("\n".join(lines) + "\n")
    used = sorted({p.material for p in mesh.parts})
    mtl.write_text("".join(f"newmtl {m}\nKd {' '.join(f'{c:.4f}' for c in mesh.colors.get(m, (0.5, 0.5, 0.5)))}\n" for m in used))
    return triangles


def download(rel: str, cache: Path) -> bytes:
    target = cache / rel
    if not target.exists():
        target.parent.mkdir(parents=True, exist_ok=True)
        with urllib.request.urlopen(RAW_URL + rel, timeout=60) as response:  # noqa: S310 (fixed https URL)
            target.write_bytes(response.read())
    return target.read_bytes()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", type=Path, default=OUT_DIR)
    args = parser.parse_args(argv)
    out: Path = args.out
    cache = out / "src"
    out.mkdir(parents=True, exist_ok=True)
    (out / "LICENSE").write_bytes(download("LICENSE", cache))
    offsets = link_offsets()
    summary = {"source": f"https://github.com/{REPO}/tree/{COMMIT}", "license": "BSD-3-Clause", "units": "cm",
               "frame": "DH link frame, ROS axes", "links": [], "colors": {}}
    for link, offset in zip(LINKS, offsets):
        mesh = read_collada(download(f"meshes/ur5e/visual/{link.file}", cache).decode("utf-8"))
        frame = offset @ urdf_origin(link.visual_xyz, link.visual_rpy)  # mesh file frame -> DH link frame
        triangles = write_obj(move_parts(mesh, frame), out / f"{link.name}.obj")
        summary["links"].append({"name": link.name, "obj": f"{link.name}.obj", "triangles": triangles,
                                 "materials": sorted({p.material for p in mesh.parts})})
        summary["colors"].update({k: list(v) for k, v in mesh.colors.items()})
        print(f"{link.name}: {triangles} triangles")
    (out / "robot_meshes.json").write_text(json.dumps(summary, indent=2) + "\n")
    print(f"wrote {len(LINKS)} links to {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
