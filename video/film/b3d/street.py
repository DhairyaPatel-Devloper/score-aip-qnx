#!/usr/bin/env python3
"""Twinlane's night street, built in Blender (bpy) and path-traced with Cycles on the CPU.

A wet two-lane street at dusk: lanterns, trees, parked cars, lit windows. A car comes at 61 km/h; a person
steps off the kerb 31 m ahead. Shots (all from one world, on one clock; world time 0 is the frozen moment):
  h1  the car, tracked from a low front quarter
  h2  the car's view down the road as the person steps out and time slows
  h3  the frozen moment from above the far pavement (one still)
  c1  the same view as time resumes: the car brakes at 7 m/s2 and stops 10.5 m short; the person crosses
Each frame is rendered to linear EXR, then graded here (bloom, filmic curve, grain) and saved as a JPEG,
with a JSON track of the screen positions the film's overlays need.

  .venv-bpy/bin/python -I street.py --shot h3 [--preview] [--frames a:b] [--spp N] [--res WxH] [--fog 1]
"""
import bpy, sys, os, math, json, random
import numpy as np, cv2, mathutils
from mathutils import Vector
from bpy_extras.object_utils import world_to_camera_view

HERE = os.path.dirname(os.path.abspath(__file__)); A = os.path.join(HERE, "assets")
def arg(name, default=None):
    return sys.argv[sys.argv.index(name) + 1] if name in sys.argv else default
SHOT = arg("--shot", "h3"); PREVIEW = "--preview" in sys.argv
W, H = (640, 360) if PREVIEW else tuple(map(int, arg("--res", "1920x1080").split("x")))
SPP = int(arg("--spp", "16" if PREVIEW else "48")); FOG = float(arg("--fog", "1")); TREES = "--no-trees" not in sys.argv
FPS = 30; V0 = 61 / 3.6; GAP = 31.0; DEC = 7.0; TSTOP = V0 / DEC
CAR_X = -1.75; PED_X0 = -2.6; PED_V = 1.45
OUT = os.path.join(HERE, "frames", SHOT + ("-preview" if PREVIEW else "")); os.makedirs(OUT, exist_ok=True)
rng = random.Random(7)

bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
bpy.context.preferences.edit.keyframe_new_interpolation_type = 'LINEAR'

# ───────────────────────── materials ─────────────────────────
def img(path, data=False):
    im = bpy.data.images.load(path)
    if data: im.colorspace_settings.name = 'Non-Color'
    return im
def new_mat(name):
    m = bpy.data.materials.new(name); m.use_nodes = True
    nt = m.node_tree; bsdf = next(n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED'); return m, nt, bsdf
def pbr(name, folder, tile, wet=0.0, tint=(1, 1, 1), rough_mul=1.0):
    m, nt, bsdf = new_mat(name); N, L = nt.nodes, nt.links
    tc = N.new('ShaderNodeTexCoord'); mp = N.new('ShaderNodeMapping'); mp.inputs['Scale'].default_value = (1 / tile,) * 3
    L.new(tc.outputs['Object'], mp.inputs['Vector'])
    def tex(file, data):
        t = N.new('ShaderNodeTexImage'); t.image = img(os.path.join(A, folder, file), data); t.projection = 'BOX'; t.projection_blend = 0.2
        L.new(mp.outputs['Vector'], t.inputs['Vector']); return t
    d, r, n = tex("diff.jpg", False), tex("rough.jpg", True), tex("nor.jpg", True)
    mul = N.new('ShaderNodeMix'); mul.data_type = 'RGBA'; mul.blend_type = 'MULTIPLY'; mul.inputs[0].default_value = 1
    L.new(d.outputs['Color'], mul.inputs[6]); mul.inputs[7].default_value = (*tint, 1)
    nm = N.new('ShaderNodeNormalMap'); L.new(n.outputs['Color'], nm.inputs['Color'])
    rm = N.new('ShaderNodeMath'); rm.operation = 'MULTIPLY'; rm.inputs[1].default_value = rough_mul; L.new(r.outputs['Color'], rm.inputs[0])
    if wet > 0:
        # puddles: a soft noise mask where the surface is smooth, dark and flat
        ns = N.new('ShaderNodeTexNoise'); ns.inputs['Scale'].default_value = 0.22; ns.inputs['Detail'].default_value = 3.0
        L.new(tc.outputs['Object'], ns.inputs['Vector'])
        ramp = N.new('ShaderNodeValToRGB'); ramp.color_ramp.elements[0].position = 0.50 - 0.1 * wet; ramp.color_ramp.elements[1].position = 0.62 - 0.1 * wet
        L.new(ns.outputs['Fac'] if 'Fac' in ns.outputs else ns.outputs[0], ramp.inputs[0])
        rmix = N.new('ShaderNodeMix'); rmix.data_type = 'FLOAT'; L.new(ramp.outputs['Color'], rmix.inputs[0]); L.new(rm.outputs[0], rmix.inputs[2]); rmix.inputs[3].default_value = 0.02
        L.new(rmix.outputs[0], bsdf.inputs['Roughness'])
        cmix = N.new('ShaderNodeMix'); cmix.data_type = 'RGBA'; L.new(ramp.outputs['Color'], cmix.inputs[0]); L.new(mul.outputs[2], cmix.inputs[6]); cmix.inputs[7].default_value = (0.012, 0.014, 0.017, 1)
        L.new(cmix.outputs[2], bsdf.inputs['Base Color'])
        st = N.new('ShaderNodeMath'); st.operation = 'SUBTRACT'; st.inputs[0].default_value = 0.6; st.use_clamp = True; L.new(ramp.outputs['Color'], st.inputs[1]); L.new(st.outputs[0], nm.inputs['Strength'])
    else:
        L.new(rm.outputs[0], bsdf.inputs['Roughness']); L.new(mul.outputs[2], bsdf.inputs['Base Color'])
    L.new(nm.outputs['Normal'], bsdf.inputs['Normal'])
    return m
def flat(name, color, rough=0.6, emit=None, strength=0.0, metal=0.0):
    m, nt, bsdf = new_mat(name)
    bsdf.inputs['Base Color'].default_value = (*color, 1); bsdf.inputs['Roughness'].default_value = rough; bsdf.inputs['Metallic'].default_value = metal
    if emit: bsdf.inputs['Emission Color'].default_value = (*emit, 1); bsdf.inputs['Emission Strength'].default_value = strength
    return m

def box(name, x0, x1, y0, y1, z0, z1, mat):
    bpy.ops.mesh.primitive_cube_add(size=1, location=((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2))
    o = bpy.context.active_object; o.name = name; o.scale = (x1 - x0, y1 - y0, z1 - z0); o.data.materials.append(mat); return o

# ───────────────────────── the street ─────────────────────────
Y0, Y1 = -230.0, 150.0
asphalt = pbr("asphalt", "asphalt_04", 3.0, wet=1.0, tint=(0.36, 0.37, 0.4), rough_mul=0.5)
pave = pbr("pavement", "concrete_pavement", 3.0, wet=0.6, tint=(0.6, 0.6, 0.62), rough_mul=0.75)
kerbm = flat("kerb", (0.32, 0.32, 0.33), 0.55)
paint = flat("paint", (0.78, 0.78, 0.74), 0.45)
box("road", -3.5, 3.5, Y0, Y1, -0.2, 0.0, asphalt)
for sx in (-1, 1):
    box("pavement", sx * 3.75, sx * 8.6, Y0, Y1, -0.2, 0.15, pave) if sx > 0 else box("pavement", -8.6, -3.75, Y0, Y1, -0.2, 0.15, pave)
    box("kerb", min(sx * 3.5, sx * 3.75), max(sx * 3.5, sx * 3.75), Y0, Y1, -0.2, 0.16, kerbm)
    box("edge", sx * 3.18 - 0.06, sx * 3.18 + 0.06, Y0, Y1, 0.0, 0.004, paint)
y = Y0
while y < Y1:
    box("dash", -0.07, 0.07, y, y + 3.0, 0.0, 0.004, paint); y += 9.0

# buildings: a wall, then real sills, frames, glass and lit rooms as geometry (they catch the lamps and cast shadows)
import bmesh
def bumpy(name, color, rough, scale=18.0, strength=0.25):
    m, nt, bsdf = new_mat(name); N, L = nt.nodes, nt.links
    bsdf.inputs['Base Color'].default_value = (*color, 1); bsdf.inputs['Roughness'].default_value = rough
    tc = N.new('ShaderNodeTexCoord'); ns = N.new('ShaderNodeTexNoise'); ns.inputs['Scale'].default_value = scale; ns.inputs['Detail'].default_value = 6
    L.new(tc.outputs['Object'], ns.inputs['Vector']); bp = N.new('ShaderNodeBump'); bp.inputs['Strength'].default_value = strength
    L.new(ns.outputs[0], bp.inputs['Height']); L.new(bp.outputs[0], bsdf.inputs['Normal'])
    mixc = N.new('ShaderNodeMix'); mixc.data_type = 'RGBA'; L.new(ns.outputs[0], mixc.inputs[0]); mixc.inputs[6].default_value = (*[c * 0.7 for c in color], 1); mixc.inputs[7].default_value = (*[c * 1.25 for c in color], 1)
    L.new(mixc.outputs[2], bsdf.inputs['Base Color']); return m
WALLS = [bumpy("plaster_grey", (0.085, 0.085, 0.09), 0.9), bumpy("plaster_warm", (0.12, 0.10, 0.08), 0.9),
         pbr("brick", "brick_wall_001", 2.2, tint=(0.42, 0.36, 0.33)), bumpy("concrete", (0.07, 0.072, 0.078), 0.8, 6.0, 0.4)]
M_FRAME = flat("frame", (0.085, 0.085, 0.09), 0.7); M_GLASS = flat("glass", (0.008, 0.01, 0.014), 0.06); M_SHUT = bumpy("shutter", (0.028, 0.028, 0.03), 0.88, 40.0, 0.3)
M_DOOR = flat("door", (0.03, 0.022, 0.018), 0.45); M_PLINTH = bumpy("plinth", (0.05, 0.05, 0.052), 0.8, 9.0, 0.5)
M_LIT = [flat("lit_warm", (0.03, 0.025, 0.02), 0.5, emit=(1.0, 0.60, 0.26), strength=0.85), flat("lit_amber", (0.03, 0.025, 0.02), 0.5, emit=(1.0, 0.72, 0.42), strength=0.5),
         flat("lit_tv", (0.02, 0.025, 0.03), 0.5, emit=(0.45, 0.6, 1.0), strength=0.3), flat("lit_dim", (0.03, 0.025, 0.02), 0.5, emit=(1.0, 0.5, 0.2), strength=0.22)]
M_BLIND = flat("blind", (0.05, 0.04, 0.03), 0.7, emit=(1.0, 0.62, 0.3), strength=0.2)
DETAIL_MATS = [M_FRAME, M_GLASS, M_DOOR, M_PLINTH, M_BLIND] + M_LIT + [M_SHUT]
def building(sx, y0, y1, hgt, wall):
    xf = 7.0 + rng.uniform(0.0, 0.9)                       # the street face
    box("bldg", xf if sx > 0 else -xf - 12, xf + 12 if sx > 0 else -xf, y0, y1, 0.0, hgt, wall)
    bm = bmesh.new()
    def cube(cx, cy, cz, dx, dy, dz, mi):                    # dx is depth out of the wall
        geo = bmesh.ops.create_cube(bm, size=1.0, matrix=mathutils.Matrix.Translation((sx * (xf - cx), cy, cz)) @ mathutils.Matrix.Diagonal((dx, dy, dz, 1)))
        for v in geo['verts']:
            for fc in v.link_faces: fc.material_index = mi
    cube(0.04, (y0 + y1) / 2, 0.5, 0.12, y1 - y0, 1.0, 3)                                   # plinth
    cube(0.10, (y0 + y1) / 2, 3.72, 0.26, y1 - y0, 0.16, 0); cube(0.14, (y0 + y1) / 2, hgt - 0.12, 0.36, y1 - y0, 0.3, 0)   # string course, cornice
    nb = max(2, int((y1 - y0 - 1.0) / 2.7)); bay = (y1 - y0) / nb; nf = int((hgt - 3.9) / 3.1)
    door = rng.randrange(nb)
    for bi in range(nb):
        cy = y0 + (bi + 0.5) * bay
        if bi == door:
            cube(0.02, cy, 1.25, 0.06, 1.15, 2.5, 2); cube(0.06, cy, 2.58, 0.14, 1.4, 0.14, 0)
        else:
            lit = rng.random() < 0.07
            cube(0.01, cy, 2.0, 0.03, bay * 0.66, 1.9, 8 if lit else 9); cube(0.07, cy, 1.0, 0.16, bay * 0.72, 0.1, 0)
        for fl in range(nf):
            cz = 3.9 + fl * 3.1 + 1.55; ww, wh = min(1.25, bay * 0.5), 1.7
            lit = rng.random() < 0.17
            cube(0.01, cy, cz, 0.03, ww, wh, 5 + rng.randrange(4) if lit else 1)
            if lit and rng.random() < 0.5: cube(0.03, cy, cz + wh * 0.22, 0.02, ww, wh * 0.56, 4)
            cube(0.08, cy, cz - wh / 2 - 0.06, 0.2, ww + 0.3, 0.1, 0); cube(0.05, cy, cz + wh / 2 + 0.07, 0.12, ww + 0.2, 0.12, 0)
            for s_ in (-1, 1): cube(0.04, cy + s_ * (ww / 2 + 0.04), cz, 0.09, 0.07, wh, 0)
            cube(0.035, cy, cz, 0.04, 0.045, wh, 0)
    me = bpy.data.meshes.new("facade"); bm.to_mesh(me); bm.free()
    for m_ in DETAIL_MATS: me.materials.append(m_)
    o = bpy.data.objects.new("facade", me); scene.collection.objects.link(o)
for sx in (-1, 1):
    y = Y0
    while y < Y1:
        wdt = rng.uniform(9, 16); hgt = rng.choice([10.1, 13.2, 13.2, 16.3, 19.4])
        building(sx, y, y + wdt - 0.25, hgt, WALLS[rng.randrange(4)])
        y += wdt

def import_gltf(path):
    before = set(bpy.data.objects); bpy.ops.import_scene.gltf(filepath=path)
    return [o for o in bpy.data.objects if o not in before]
def group(objs, name):
    e = bpy.data.objects.new(name, None); scene.collection.objects.link(e)
    for o in objs:
        if o.parent is None: o.parent = e
    return e
def clone(root, name):
    m = {}
    def rec(o, parent):
        c = o.copy(); scene.collection.objects.link(c); c.parent = parent; m[o] = c
        for ch in o.children: rec(ch, c)
        return c
    c = rec(root, None); c.name = name; return c

# lanterns: the Poly Haven post, a glowing globe and a warm point light
lamp_src = group(import_gltf(os.path.join(A, "street_lamp_01", "street_lamp_01.gltf")), "lamp0")
glow = flat("lampglow", (1, 1, 1), 0.3, emit=(1.0, 0.56, 0.22), strength=60.0)
LAMPS = []
def lantern(x, y, first=False):
    e = lamp_src if first else clone(lamp_src, "lamp")
    e.location = (x, y, 0.15); e.scale = (1.25,) * 3
    bpy.ops.mesh.primitive_uv_sphere_add(radius=0.11, location=(x, y, 0.15 + 3.52 * 1.25), segments=12, ring_count=8)
    bpy.context.active_object.data.materials.append(glow)
    l = bpy.data.lights.new("lamp", 'POINT'); l.energy = 1700; l.color = (1.0, 0.60, 0.27); l.shadow_soft_size = 0.12
    o = bpy.data.objects.new("lampL", l); o.location = (x, y, 0.15 + 3.2 * 1.25); scene.collection.objects.link(o); LAMPS.append(o)
i = 0; y = Y0 + 12
while y < Y1:
    lantern(-4.15 if i % 2 == 0 else 4.15, y, first=(i == 0)); y += 17.0; i += 1

if TREES:
    tree_src = group(import_gltf(os.path.join(A, "tree_small_02", "tree_small_02.gltf")), "tree0")
    k = 0
    for sx in (-1, 1):
        y = -205.0 + (6 if sx > 0 else 0)
        while y < 70:
            if not (sx < 0 and -6 < y < 6):          # keep the spot where the person steps out clear
                e = tree_src if k == 0 else clone(tree_src, "tree"); k += 1
                e.location = (sx * 5.6, y + rng.uniform(-2, 2), 0.15); e.rotation_euler = (0, 0, rng.uniform(0, 6.28)); e.scale = (rng.uniform(1.25, 1.7),) * 3
            y += rng.choice([17.0, 34.0])

hyd = group(import_gltf(os.path.join(A, "fire_hydrant", "fire_hydrant.gltf")), "hydrant"); hyd.location = (-4.5, 3.4, 0.15); hyd.rotation_euler = (0, 0, 0.6)

# the car: Khronos "Car Concept" (CC BY 4.0), repainted pearl, its plate and emblem blanked (no third-party marks)
car_objs = import_gltf(os.path.join(A, "CarConcept.glb"))
plain = flat("plain", (0.02, 0.02, 0.022), 0.4)
for o in car_objs:
    if o.type == 'MESH':
        if o.name in ("License Plate", "InteriorSteeringEmblem"):
            o.data.materials.clear(); o.data.materials.append(plain)
        for s in o.material_slots:
            if s.material and s.material.name.endswith("Carmine"):
                alt = bpy.data.materials.get(s.material.name.replace("Carmine", "Pearl"))
                if alt: s.material = alt
# the model's textures carry Khronos marks (plate, rim and caliper glows, tyre walls): unlink every one of them
for m in bpy.data.materials:
    if not m.node_tree: continue
    for n in list(m.node_tree.nodes):
        if n.type == 'TEX_IMAGE' and n.image and (tuple(n.image.size) == (512, 128) or m.name == "Tireside"):
            for l in list(m.node_tree.links):
                if l.from_node == n: m.node_tree.links.remove(l)
    if m.name == "Tireside":
        b_ = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED'); b_.inputs['Base Color'].default_value = (0.015, 0.015, 0.016, 1); b_.inputs['Roughness'].default_value = 0.8
    if m.name in ("Hardware", "Mirror", "Brake", "Rim1", "Rim2"):
        b_ = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED'); b_.inputs['Emission Strength'].default_value = 0.0
car_root = group(car_objs, "CarRoot")
front_y = bpy.data.objects["WheelFrontL"].matrix_world.translation.y
CS = 0.9
car_root.scale = (CS,) * 3; car_root.location = (0, 0, 0.16 * CS)
if front_y < 0: car_root.rotation_euler = (0, 0, math.pi)
rig = bpy.data.objects.new("CarRig", None); scene.collection.objects.link(rig); car_root.parent = rig
NOSE = 2.42 * CS
WHEELS = [bpy.data.objects[n] for n in ("WheelFrontL", "WheelFrontR", "WheelRearL", "WheelRearR")]
WR = 0.33 * CS
def mat_emit(name, color, strength):
    m = bpy.data.materials.get(name)
    if not m: return None
    b = next(n for n in m.node_tree.nodes if n.type == 'BSDF_PRINCIPLED')
    b.inputs['Emission Color'].default_value = (*color, 1); b.inputs['Emission Strength'].default_value = strength
    for l in list(m.node_tree.links):
        if l.to_node == b and l.to_socket.name in ('Emission Color', 'Emission Strength'): m.node_tree.links.remove(l)
    return b
mat_emit("Headlight", (1.0, 0.95, 0.86), 7.0)
BRAKE = mat_emit("Brakelight", (1.0, 0.03, 0.01), 3.0)
HEAD = []
for sx in (-1, 1):
    l = bpy.data.lights.new("head", 'SPOT'); l.energy = 2600; l.color = (1.0, 0.96, 0.88); l.spot_size = math.radians(58); l.spot_blend = 0.55; l.shadow_soft_size = 0.05
    o = bpy.data.objects.new("headL", l); o.parent = rig; o.location = (sx * 0.72, NOSE - 0.12, 0.62)
    o.rotation_euler = (math.radians(90 - 3.2), 0, math.radians(-sx * 1.5)); scene.collection.objects.link(o); HEAD.append(o)

# parked cars on the far kerb: the same model, repainted, lights off
def parked(x, y, paint_name, face=math.pi):
    r = clone(car_root, "parked"); r.parent = None; r.location = (x, y, 0.16 * CS); r.rotation_euler = (0, 0, face + (math.pi if front_y < 0 else 0))
    def rec(o):
        if o.type == 'MESH':
            o.data = o.data.copy()
            for s in o.material_slots:
                n = s.material.name if s.material else ""
                if n.endswith("Pearl"):
                    alt = bpy.data.materials.get(n.replace("Pearl", paint_name)); s.material = alt or s.material
                if n in ("Headlight", "Brakelight"): s.material = plain
        for c in o.children: rec(c)
    rec(r)
for (x, y, p) in ((2.45, -52.0, "Graphite"), (2.45, -21.0, "Carmine"), (2.45, 19.5, "Graphite"), (-2.5, 44.0, "Carmine")):
    parked(x, y, p, face=math.pi if x > 0 else 0)

# the person: a mannequin with a walk cycle, dressed dark (a figure at night, never a face)
ped_objs = import_gltf(os.path.join(A, "Xbot.glb"))
for o in ped_objs:
    if o.name.startswith("Icosphere"): bpy.data.objects.remove(o)
arm = bpy.data.objects["Armature"]
coat = flat("coat", (0.012, 0.013, 0.016), 0.92); skin = flat("trim", (0.012, 0.013, 0.016), 0.92)
bpy.data.objects["Beta_Surface"].data.materials.clear(); bpy.data.objects["Beta_Surface"].data.materials.append(coat)
bpy.data.objects["Beta_Joints"].data.materials.clear(); bpy.data.objects["Beta_Joints"].data.materials.append(skin)
def bone_child(o, bone):
    o.parent = arm; o.parent_type = 'BONE'; o.parent_bone = bone; o.data.materials.append(coat)
bones = [b.name for b in arm.data.bones]
spine = next((b for b in bones if b.endswith("Spine2")), None); head = next((b for b in bones if b.endswith("Head")), None)
print("BONES", spine, head)
if False and spine and head:
    bpy.ops.mesh.primitive_cube_add(size=1); pk = bpy.context.active_object; pk.scale = (30, 34, 15); bone_child(pk, spine); pk.location = (0, -12, -17)
    bev = pk.modifiers.new("b", 'BEVEL'); bev.width = 4; bev.segments = 3
    bpy.ops.mesh.primitive_uv_sphere_add(radius=1, segments=16, ring_count=10); hd = bpy.context.active_object; hd.scale = (12.5, 13.5, 13.0); bone_child(hd, head); hd.location = (0, -8, -2.5)
ped = bpy.data.objects.new("Ped", None); scene.collection.objects.link(ped); arm.parent = ped
ped.rotation_euler = (0, 0, math.radians(90)); ped.scale = (0.97,) * 3
walk = bpy.data.actions["walk"]; ad = arm.animation_data or arm.animation_data_create(); ad.action = None
tr = ad.nla_tracks.new(); strip = tr.strips.new("walk", -60, walk)
strip.repeat = 40.0                     # the strip spans frames -60 to ~870: past its end Blender would hold a single pose
try:
    if strip.action_slot is None and len(walk.slots): strip.action_slot = walk.slots[0]
except Exception as ex: print("slot:", ex)
strip.use_animated_time = True; strip.use_animated_time_cyclic = True
CYC = walk.frame_range[1] - walk.frame_range[0]
WALK_PHASE0 = 40.0 * 24.0 * 0.86 + 5.0  # the pose at the frozen moment (kept: the 1080p still is drawn with it)
WALK_RATE = PED_V / (0.071 * 0.97)      # action frames per second so the planted foot does not slide

# air: a thin haze so lamps bloom and the headlights draw beams
if FOG > 0:
    vm = bpy.data.materials.new("haze"); vm.use_nodes = True; nt = vm.node_tree; nt.nodes.clear()
    vs = nt.nodes.new('ShaderNodeVolumeScatter'); vs.inputs['Density'].default_value = 0.0028 * FOG; vs.inputs['Anisotropy'].default_value = 0.55
    vo = nt.nodes.new('ShaderNodeOutputMaterial'); nt.links.new(vs.outputs[0], vo.inputs['Volume'])
    hz = box("haze", -30, 30, Y0, Y1, -0.1, 26, vm); hz.visible_shadow = False

# sky: a real night sky (Poly Haven, CC0), pushed toward dusk blue
world = bpy.data.worlds.new("W"); scene.world = world; world.use_nodes = True; nt = world.node_tree; nt.nodes.clear()
env = nt.nodes.new('ShaderNodeTexEnvironment'); env.image = img(os.path.join(A, "sky_night.hdr"))
bg = nt.nodes.new('ShaderNodeBackground'); bg.inputs['Strength'].default_value = 1.6
tint = nt.nodes.new('ShaderNodeMix'); tint.data_type = 'RGBA'; tint.blend_type = 'MULTIPLY'; tint.inputs[0].default_value = 1; tint.inputs[7].default_value = (0.55, 0.75, 1.25, 1)
nt.links.new(env.outputs['Color'], tint.inputs[6]); nt.links.new(tint.outputs[2], bg.inputs['Color'])
wo = nt.nodes.new('ShaderNodeOutputWorld'); nt.links.new(bg.outputs[0], wo.inputs['Surface'])

# ───────────────────────── the clock and the shots ─────────────────────────
def smooth(x): x = min(1, max(0, x)); return x * x * (3 - 2 * x)
def h2_rate(t): return 1.0 if t < 2.3 else 1.0 - 0.965 * smooth((t - 2.3) / 2.3)
H2_T = 4.7; _n = 4700; _acc = np.cumsum([h2_rate((i + 0.5) * H2_T / _n) * H2_T / _n for i in range(_n)]); H2_TOTAL = float(_acc[-1])
def h2_w(t): t = min(max(t, 0), H2_T); return -H2_TOTAL + float(np.interp(t, np.linspace(0, H2_T, _n + 1), np.concatenate([[0], _acc])))
C_B0 = 0.85                      # c1: scene seconds before time starts again; then it ramps up over 0.3 s
def c1_w(t):
    u = t - C_B0
    return 0.0 if u <= 0 else (u * u / 0.6 if u < 0.3 else u - 0.15)
LEAD_T = 1.5                     # lead: the last moments before the freeze, slowing to a stop
def lead_w(t):
    t = min(max(t, 0.0), LEAD_T); n = 300; dt = (LEAD_T - t) / n
    return -sum(0.85 * (1 - smooth((t + (i + 0.5) * dt) / LEAD_T)) * dt for i in range(n))
SHOTS = {"h1": dict(n=int(1.9 * FPS) + 1, w=lambda t: -7.4 + t, cam="track", exposure=1.1),
         "h2": dict(n=int(H2_T * FPS), w=h2_w, cam="pov", exposure=1.5),
         "lead": dict(n=int(LEAD_T * FPS), w=lead_w, cam="wide", exposure=0.95),
         "h3": dict(n=1, w=lambda t: 0.0, cam="wide", exposure=0.95),
         "c1": dict(n=int(5.0 * FPS) + 1, w=c1_w, cam="wide", exposure=0.95)}
S = SHOTS[SHOT]
def car_travel(w):               # metres the nose has moved past its frozen place
    if w <= 0: return V0 * w
    u = min(w, TSTOP); return V0 * u - 0.5 * DEC * u * u
def car_speed(w): return V0 if w <= 0 else max(0.0, V0 - DEC * w)
def ped_x(w): return PED_X0 + PED_V * w
def ped_z(x): return 0.15 * (1 - smooth((x + 3.62) / 0.3)) if x < 0 else 0.15 * smooth((x - 3.35) / 0.3)

cams = {}
def cam(name, lens, fstop, focus):
    c = bpy.data.cameras.new(name); c.lens = lens; c.sensor_width = 36; c.dof.use_dof = True; c.dof.aperture_fstop = fstop; c.dof.focus_distance = focus; c.clip_end = 600
    o = bpy.data.objects.new(name, c); scene.collection.objects.link(o); cams[name] = o; return o
def look(o, target, roll=0.0):
    d = Vector(target) - o.location; q = d.to_track_quat('-Z', 'Y'); o.rotation_euler = q.to_euler()
c_track = cam("track", 32, 2.2, 6.0); c_track.parent = rig
c_pov = cam("pov", 62, 3.2, 34.0); c_pov.parent = rig
c_wide = cam("wide", 60, 2.8, 14.0)
scene.camera = cams[S["cam"]]
N = S["n"]
for f in range(-1, N + 2):
    t = f / FPS; w = S["w"](t)
    nose = -GAP + car_travel(w)
    dive = 0.0
    if 0 < w < TSTOP + 0.6:
        dive = math.radians(1.3) * (smooth(w / 0.25) if w < TSTOP else math.exp(-(w - TSTOP) / 0.12) * math.cos((w - TSTOP) * 14))
    rig.location = (CAR_X, nose - NOSE, 0); rig.rotation_euler = (-dive, 0, 0)
    rig.keyframe_insert("location", frame=f); rig.keyframe_insert("rotation_euler", frame=f)
    ang = (nose + GAP) / WR
    for wh in WHEELS:
        wh.rotation_mode = 'XYZ'; wh.rotation_euler = (ang, 0, 0); wh.keyframe_insert("rotation_euler", frame=f)
    px = ped_x(w); ped.location = (px, 0.0, ped_z(px)); ped.keyframe_insert("location", frame=f)
    strip.strip_time = WALK_PHASE0 + WALK_RATE * w; strip.keyframe_insert("strip_time", frame=f)
    if BRAKE:
        BRAKE.inputs['Emission Strength'].default_value = 40.0 if 0 < w else 3.0
        BRAKE.inputs['Emission Strength'].keyframe_insert("default_value", frame=f)
    if S["cam"] == "track":
        k = smooth(t / 2.0)
        c_track.location = (2.9 - 0.5 * k, NOSE + 4.6 - 0.6 * k, 0.42 + 0.1 * k); look(c_track, (0.1, NOSE - 0.9, 0.55))
        c_track.keyframe_insert("location", frame=f); c_track.keyframe_insert("rotation_euler", frame=f)
    elif S["cam"] == "pov":
        c_pov.location = (0.0, NOSE - 1.1, 1.18); look(c_pov, (-0.75, NOSE + 60.0, 0.75))
        c_pov.data.dof.focus_distance = max(8.0, -nose + 1.1); c_pov.data.dof.keyframe_insert("focus_distance", frame=f)
        c_pov.keyframe_insert("location", frame=f); c_pov.keyframe_insert("rotation_euler", frame=f)
c_wide.location = (1.6, 14.0, 2.6); look(c_wide, (-3.0, -11.0, 0.9)); c_wide.data.dof.focus_distance = (c_wide.location - Vector((PED_X0, 0, 1))).length

# ───────────────────────── render ─────────────────────────
r = scene.render; r.engine = 'CYCLES'; r.resolution_x, r.resolution_y, r.resolution_percentage = W, H, 100; r.fps = FPS
cy = scene.cycles; cy.device = 'CPU'; cy.samples = SPP; cy.use_adaptive_sampling = True; cy.adaptive_threshold = 0.05 if PREVIEW else 0.02; cy.adaptive_min_samples = 8
cy.use_denoising = True; cy.denoiser = 'OPENIMAGEDENOISE'; cy.sample_clamp_indirect = 6.0; cy.sample_clamp_direct = 0.0
cy.caustics_reflective = False; cy.caustics_refractive = False; cy.max_bounces = 5; cy.diffuse_bounces = 2; cy.glossy_bounces = 3; cy.transmission_bounces = 4; cy.volume_bounces = 0
cy.volume_step_rate = 4.0
r.use_motion_blur = SHOT != "h3"; r.motion_blur_shutter = 0.5
r.use_persistent_data = True; r.threads_mode = 'FIXED'; r.threads = 2
try: r.image_settings.media_type = 'IMAGE'
except Exception: pass
r.image_settings.file_format = 'OPEN_EXR'; r.image_settings.color_depth = '16'; r.image_settings.color_mode = 'RGB'

HI_CAP, BLOOM_K = (60.0, 0.55) if SHOT == "h1" else (10.0, 0.4)   # h1 has no figure and keeps its first grade
def aces(x):
    return np.clip(x * (2.51 * x + 0.03) / (x * (2.43 * x + 0.59) + 0.14), 0, 1)
def grade(lin, exposure, seed):
    x = lin * exposure
    h, w = x.shape[:2]
    # bloom and halation from the highlights, blurred at quarter size: wide levels fainter and redder
    hi = np.clip(x - 1.2, 0, HI_CAP); q = cv2.resize(hi, (w // 4, h // 4), interpolation=cv2.INTER_AREA)
    bloom = np.zeros_like(q)
    for k, (sig, wt) in enumerate(((2.5, 0.55), (7, 0.32), (20, 0.2), (52, 0.12))):
        b = cv2.GaussianBlur(q, (0, 0), sig * w / 1920 * 1.0 + 0.5); bloom += b * wt * np.array([1.0, 1.0 - 0.08 * k, 1.0 - 0.15 * k], np.float32)
    streak = cv2.GaussianBlur(q, (0, 0), sigmaX=90 * w / 1920, sigmaY=1.2) * np.array([0.55, 0.75, 1.0], np.float32) * 0.05
    x = x + cv2.resize(bloom + streak, (w, h), interpolation=cv2.INTER_LINEAR) * BLOOM_K
    # a cool lift in the shadows, warm highlights
    x = x * np.array([1.02, 1.0, 0.98], np.float32) + np.array([0.0015, 0.0028, 0.0052], np.float32)
    y = aces(x) ** (1 / 2.2)
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32); d = ((xx / w - 0.5) ** 2 * 1.2 + (yy / h - 0.5) ** 2) * 2.0
    y = y * (1 - 0.42 * np.clip(d, 0, 1) ** 1.3)[..., None]
    g = np.random.default_rng(seed).normal(0, 0.012, (h, w, 1)).astype(np.float32)
    return np.clip(y + g * (1.2 - y), 0, 1)

def project(p):
    v = world_to_camera_view(scene, scene.camera, Vector(p)); return [round(v.x, 5), round(1 - v.y, 5), round(v.z, 3)]
a, b = (0, N) if not arg("--frames") else tuple(map(int, arg("--frames").split(":")))
track_path = os.path.join(OUT, "track.json"); track = json.load(open(track_path)) if os.path.exists(track_path) else {}
tmp = os.path.join(OUT, "_tmp.exr")
import time; T0 = time.time()
for f in range(a, b):
    jpg = os.path.join(OUT, f"{f:04d}.jpg")
    scene.frame_set(f); bpy.context.view_layer.update()
    t = f / FPS; w = S["w"](t); nose = -GAP + car_travel(w); px = ped_x(w); pz = ped_z(px)
    box8 = [project((px + dx, dy, pz + dz)) for dx in (-0.32, 0.32) for dy in (-0.3, 0.3) for dz in (0.0, 1.8)]
    track[str(f)] = {"t": round(t, 4), "w": round(w, 4), "kmh": round(car_speed(w) * 3.6, 2), "gap": round(-nose, 3),
                     "ped": [min(p[0] for p in box8), min(p[1] for p in box8), max(p[0] for p in box8), max(p[1] for p in box8)],
                     "ped_feet": project((px, 0, pz)), "ped_head": project((px, 0, pz + 1.8)),
                     "nose": project((-0.35, nose, 0.02)), "line_end": project((-0.35, 0.0, 0.02)), "nose_c": project((CAR_X, nose, 0.5)),
                     "stop": project((-0.35, -GAP + V0 * TSTOP / 2, 0.02)), "car_roof": project((CAR_X, nose - 2.0, 1.25)),
                     "nose_g": project((CAR_X + 0.2, nose + 0.3, 0.02)), "cross_g": project((CAR_X + 0.2, -0.35, 0.02))}
    if os.path.exists(jpg) and "--force" not in sys.argv: continue
    r.filepath = tmp; bpy.ops.render.render(write_still=True)
    im = bpy.data.images.load(tmp); px_ = np.empty(W * H * 4, np.float32); im.pixels.foreach_get(px_); bpy.data.images.remove(im)
    lin = px_.reshape(H, W, 4)[::-1, :, :3].copy()
    out = grade(lin, S["exposure"], f)
    cv2.imwrite(jpg, (out[..., ::-1] * 255 + 0.5).astype(np.uint8), [cv2.IMWRITE_JPEG_QUALITY, 95])
    json.dump(track, open(track_path, "w"))
    print(f"FRAME {SHOT} {f} done, {time.time() - T0:.0f} s elapsed", flush=True)
json.dump(track, open(track_path, "w"))
print("DONE", SHOT)
