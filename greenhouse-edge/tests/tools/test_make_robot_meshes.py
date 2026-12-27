import math

import numpy as np

import make_robot_meshes as m

LINK_NAMES = ("base_link", "shoulder", "upper_arm", "forearm", "wrist_1", "wrist_2", "wrist_3")

QUAD_DAE = """<?xml version="1.0" encoding="utf-8"?>
<COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.1">
  <library_effects><effect id="Blue-effect"><profile_COMMON><technique sid="common"><phong>
    <diffuse><color sid="diffuse">0.1 0.2 0.9 1</color></diffuse></phong></technique></profile_COMMON></effect></library_effects>
  <library_materials><material id="Blue-material" name="Blue"><instance_effect url="#Blue-effect"/></material></library_materials>
  <library_geometries><geometry id="quad-mesh"><mesh>
    <source id="quad-positions"><float_array id="p" count="12">0 0 0 1 0 0 1 1 0 0 1 0</float_array></source>
    <source id="quad-normals"><float_array id="n" count="3">0 0 1</float_array></source>
    <vertices id="quad-vertices"><input semantic="POSITION" source="#quad-positions"/></vertices>
    <polylist material="Blue-material" count="1">
      <input semantic="VERTEX" source="#quad-vertices" offset="0"/>
      <input semantic="NORMAL" source="#quad-normals" offset="1"/>
      <vcount>4</vcount><p>0 0 1 0 2 0 3 0</p>
    </polylist></mesh></geometry></library_geometries>
  <library_visual_scenes><visual_scene id="Scene"><node id="quad">
    <matrix sid="transform">2 0 0 10 0 2 0 0 0 0 2 0 0 0 0 1</matrix>
    <instance_geometry url="#quad-mesh"><bind_material><technique_common>
      <instance_material symbol="Blue-material" target="#Blue-material"/></technique_common></bind_material></instance_geometry>
  </node></visual_scene></library_visual_scenes>
</COLLADA>
"""


def test_dh_chain_matches_the_urdf_flange():
    rng = np.random.default_rng(0)
    for _ in range(50):
        q = rng.uniform(-math.pi, math.pi, 6)
        assert np.allclose(m.dh_frames(q)[6], m.urdf_frames(q)["tool0"], atol=1e-9)


def test_upright_arm_is_its_nominal_height():
    flange = m.dh_frames((0.0, -math.pi / 2, 0.0, -math.pi / 2, 0.0, 0.0))[6]
    # d1 + |a2| + |a3| + d5 up; with wrist 2 at zero the offsets d4 and d6 both point along -y
    assert np.allclose(flange[:3, 3], (0.0, -(0.1333 + 0.0996), 0.1625 + 0.425 + 0.3922 + 0.0997), atol=1e-9)


def test_link_offsets_do_not_depend_on_the_joint_angles():
    offsets = m.link_offsets()
    rng = np.random.default_rng(1)
    for _ in range(20):
        q = rng.uniform(-math.pi, math.pi, 6)
        dh, urdf = m.dh_frames(q), m.urdf_frames(q)
        for i, name in enumerate(LINK_NAMES):
            assert np.allclose(np.linalg.inv(dh[i]) @ urdf[name], offsets[i], atol=1e-9)


def test_read_collada_fans_polygons_and_applies_node_matrices():
    mesh = m.read_collada(QUAD_DAE)
    assert len(mesh.parts) == 1
    part = mesh.parts[0]
    assert part.material == "Blue"
    assert mesh.colors["Blue"] == (0.1, 0.2, 0.9)
    assert part.positions.shape == (6, 3)  # one quad -> two triangles
    assert np.allclose(part.positions[:3], [(10, 0, 0), (12, 0, 0), (12, 2, 0)])
    assert np.allclose(part.normals, (0, 0, 1))


def test_write_obj_writes_centimetres_and_a_group_per_material(tmp_path):
    mesh = m.move_parts(m.read_collada(QUAD_DAE), m.transform(m.rot_z(math.pi / 2)))
    path = tmp_path / "Quad.obj"
    assert m.write_obj(mesh, path) == 2
    lines = path.read_text().splitlines()
    vertices = [tuple(float(c) for c in line.split()[1:]) for line in lines if line.startswith("v ")]
    assert np.allclose(vertices[1], (0.0, 1200.0, 0.0))  # (12, 0, 0) m turned to +y, in cm
    assert lines.count("usemtl Blue") == 1
    assert sum(line.startswith("f ") for line in lines) == 2
    assert "Kd 0.1000 0.2000 0.9000" in (tmp_path / "Quad.mtl").read_text()
