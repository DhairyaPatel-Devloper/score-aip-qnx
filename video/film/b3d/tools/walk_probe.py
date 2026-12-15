"""Measure the Xbot walk cycle: foot heights and how fast a planted foot slides back, per action frame."""
import bpy, sys, os
from mathutils import Vector
A = sys.argv[-1]
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=os.path.join(A, "Xbot.glb"))
arm = bpy.data.objects["Armature"]; sc = bpy.context.scene
print("actions", [(a.name, tuple(a.frame_range)) for a in bpy.data.actions])
walk = bpy.data.actions["walk"]; arm.animation_data.action = walk
try:
    if len(walk.slots): arm.animation_data.action_slot = walk.slots[0]
except Exception as e: print("slot", e)
bones = [b.name for b in arm.pose.bones]
foot = {s: next(b for b in bones if b.lower().endswith(s + "foot")) for s in ("left", "right")}
toe = {s: next((b for b in bones if b.lower().endswith(s + "toebase")), None) for s in ("left", "right")}
hips = next(b for b in bones if b.lower().endswith("hips"))
print("bones", foot, toe, hips, "scale", tuple(arm.matrix_world.to_scale()))
f0, f1 = walk.frame_range; rows = []
f = f0
while f <= f1 + 0.001:
    sc.frame_set(int(f), subframe=f - int(f))
    mw = arm.matrix_world; r = {"f": round(f, 2)}
    for s in ("left", "right"):
        pb = arm.pose.bones[toe[s] or foot[s]]; p = mw @ pb.head; r[s] = (round(p.x, 4), round(p.y, 4), round(p.z, 4))
        pf = mw @ arm.pose.bones[foot[s]].head; r[s + "_ankle"] = (round(pf.x, 4), round(pf.y, 4), round(pf.z, 4))
    ph = mw @ arm.pose.bones[hips].head; r["hips"] = (round(ph.x, 4), round(ph.y, 4), round(ph.z, 4))
    rows.append(r); f += 0.5
import json; print("ROWS", json.dumps(rows))
