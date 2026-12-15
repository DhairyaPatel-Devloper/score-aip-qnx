#!/usr/bin/env python3
"""Fetch the 3D set's assets (not stored in the repo). All are free to use:
- CarConcept.glb: Khronos glTF Sample Assets, CC BY 4.0 (from a public-domain model by Unity Fan); its logos are removed in the scene.
- Xbot.glb: the three.js examples' mannequin with a walk cycle (used only as a dark, distant figure).
- Poly Haven (CC0): road and pavement textures, two street lamps, a hydrant, a tree, and a night sky."""
import json, os, sys, urllib.request
HERE = os.path.dirname(os.path.abspath(__file__)); A = os.path.join(HERE, "assets"); os.makedirs(A, exist_ok=True)
UA = {"User-Agent": "TwinlaneFilm/1.0 (video build script)"}
def get(u):
    return urllib.request.urlopen(urllib.request.Request(u, headers=UA), timeout=120).read()
def save(u, p):
    if os.path.exists(p) and os.path.getsize(p) > 0: return
    os.makedirs(os.path.dirname(p), exist_ok=True); open(p, "wb").write(get(u)); print("got", os.path.relpath(p, A), os.path.getsize(p) // 1024, "KB", flush=True)
save("https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Assets/main/Models/CarConcept/glTF-Binary/CarConcept.glb", os.path.join(A, "CarConcept.glb"))
save("https://raw.githubusercontent.com/mrdoob/three.js/dev/examples/models/gltf/Xbot.glb", os.path.join(A, "Xbot.glb"))
def files(i): return json.loads(get("https://api.polyhaven.com/files/" + i))
for tex, res in (("asphalt_04", "2k"), ("concrete_pavement", "2k"), ("brick_wall_001", "2k")):
    f = files(tex)
    for kind, name in (("Diffuse", "diff"), ("nor_gl", "nor"), ("Rough", "rough")):
        if kind in f:
            save(f[kind][res]["jpg"]["url"], os.path.join(A, tex, name + ".jpg"))
        else:
            print("no", kind, "for", tex, list(f.keys()))
for mdl, res in (("street_lamp_01", "1k"), ("street_lamp_02", "1k"), ("fire_hydrant", "1k"), ("tree_small_02", "1k")):
    f = files(mdl)["gltf"][res]["gltf"]
    save(f["url"], os.path.join(A, mdl, mdl + ".gltf"))
    for rel, inc in f.get("include", {}).items():
        save(inc["url"], os.path.join(A, mdl, rel))
h = files("preller_drive")["hdri"]["2k"]["hdr"]["url"]
save(h, os.path.join(A, "sky_night.hdr"))
print("3D assets ready")
