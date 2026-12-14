#!/usr/bin/env python3
"""Build signed test packages, tampered variants and golden outputs.

Usage: tests/make_fixtures.py <out_dir> <perception.aipw> <planner.aipl> [<planner_b.aipl>]

Creates:
  <out>/trust/dev.pub, <out>/keys/dev.key, <out>/keys/other.{key,pub} (untrusted)
  <out>/pkgs/perception-1.0.0, perception-1.1.0, planner-1.0.0, planner-1.1.0, planner-1.2.0 (floor 1.2.0)
  <out>/pkgs/stub-fast-1.0.0, stub-timed-1.0.0 (aip-stub; timed has fixed sizes)
  <out>/bad/bad-sig, bad-model, bad-manifest, bom-unlisted, untrusted, runtime-new,
         traversal, conflict (same identity as planner-1.0.0, different content)

SPDX-License-Identifier: Apache-2.0
"""
import json
import os
import shutil
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
AIPKG = [sys.executable, os.path.join(ROOT, "tools", "aipkg.py")]


def run(*args):
    subprocess.run(list(args), check=True, stdout=subprocess.DEVNULL)


def build(out, name, version, runtime, model, inp, outp, floor, key, monitor=None):
    run(*AIPKG, "build", "--name", name, "--version", version, "--runtime", runtime,
        "--model", model, "--input", inp, "--output", outp, "--rollback-min", floor,
        "--key", key, "--out", out, *(["--monitor", monitor] if monitor else []))


def resign(pkg, key):
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
    seed = bytes.fromhex(open(key).read().strip())
    data = open(os.path.join(pkg, "manifest.json"), "rb").read()
    sig = Ed25519PrivateKey.from_private_bytes(seed).sign(data)
    open(os.path.join(pkg, "signatures", "manifest.sig"), "wb").write(sig)


def flip(path, offset=-20):
    b = bytearray(open(path, "rb").read())
    b[offset] ^= 0x01
    open(path, "wb").write(bytes(b))


def main():
    out, perc, plan = sys.argv[1], sys.argv[2], sys.argv[3]
    plan_b = sys.argv[4] if len(sys.argv) > 4 else plan
    if os.path.exists(out):
        shutil.rmtree(out)
    os.makedirs(os.path.join(out, "trust"))
    os.makedirs(os.path.join(out, "keys"))
    run(*AIPKG, "keygen", os.path.join(out, "keys", "dev"))
    run(*AIPKG, "keygen", os.path.join(out, "keys", "other"))
    shutil.copy(os.path.join(out, "keys", "dev.pub"), os.path.join(out, "trust", "dev.pub"))
    key = os.path.join(out, "keys", "dev.key")
    P = lambda n: os.path.join(out, "pkgs", n)  # noqa: E731
    B = lambda n: os.path.join(out, "bad", n)   # noqa: E731
    mlp = ("aip-native-mlp>=1.0.0", "scan:float32:1,65", "scores:float32:1,4")
    llm = ("aip-native-llm>=1.0.0", "scene:uint8:prompt_len", "plan:uint8:plan_len")
    # the operating-domain monitor fitted next to the weights (tools/train/fit_monitor.py)
    mon = os.path.join(os.path.dirname(perc), "monitor.aipm")
    mon = mon if os.path.exists(mon) else None
    build(P("perception-1.0.0"), "perception", "1.0.0", *mlp[:1], perc, mlp[1], mlp[2], "1.0.0", key, mon)
    # the retrained network next to it, for shadow runs (test_core): floor 1.0.0, so 1.0.0 stays a rollback
    perc11 = os.path.join(os.path.dirname(os.path.dirname(perc)), "perception-1.1.0", "perception.aipw")
    if os.path.exists(perc11):
        mon11 = os.path.join(os.path.dirname(perc11), "monitor.aipm")
        build(P("perception-1.1.0"), "perception", "1.1.0", *mlp[:1], perc11, mlp[1], mlp[2], "1.0.0", key,
              mon11 if os.path.exists(mon11) else None)
    build(P("planner-1.0.0"), "planner", "1.0.0", llm[0], plan, llm[1], llm[2], "1.0.0", key)
    build(P("planner-1.1.0"), "planner", "1.1.0", llm[0], plan_b, llm[1], llm[2], "1.0.0", key)
    build(P("planner-1.2.0"), "planner", "1.2.0", llm[0], plan_b, llm[1], llm[2], "1.2.0", key)
    stub_model = os.path.join(out, "stub-fast.txt")
    open(stub_model, "w").write("delay_ms=5")
    build(P("stub-fast-1.0.0"), "stub-fast", "1.0.0", "aip-stub>=1.0.0", stub_model,
          "in:uint8:n", "out:uint8:m", "1.0.0", key)
    # fixed sizes, so activation's timing admission can measure it (test_core)
    build(P("stub-timed-1.0.0"), "stub-timed", "1.0.0", "aip-stub>=1.0.0", stub_model,
          "in:uint8:1,16", "out:uint8:1,128", "1.0.0", key)

    # tampered variants, all of package "tamper" so they do not collide
    def variant(name):
        d = B(name)
        build(d, "tamper-" + name, "1.0.0", mlp[0], perc, mlp[1], mlp[2], "1.0.0", key, mon)
        return d

    flip(os.path.join(variant("bad-sig"), "signatures", "manifest.sig"), 5)
    flip(os.path.join(variant("bad-model"), "model", "perception.aipw"))
    if mon:
        flip(os.path.join(variant("bad-monitor"), "monitor", "domain.aipm"))
        # properly signed, but its monitor was made for a 64-input model
        wrong = os.path.join(out, "monitor-64.aipm")
        b = bytearray(open(mon, "rb").read())
        b[8:12] = struct.pack("<I", 64)
        open(wrong, "wb").write(bytes(b))
        build(B("monitor-mismatch"), "tamper-monitor-mismatch", "1.0.0", mlp[0], perc, mlp[1], mlp[2],
              "1.0.0", key, wrong)
        os.remove(wrong)
    d = variant("bad-manifest")
    m = json.load(open(os.path.join(d, "manifest.json")))
    m["rollback"]["min_version"] = "0.0.1"          # still schema-valid, not what was signed
    open(os.path.join(d, "manifest.json"), "w").write(json.dumps(m, separators=(",", ":")) + "\n")
    d = variant("bom-unlisted")
    m = json.load(open(os.path.join(d, "manifest.json")))
    m["files"] = [f for f in m["files"] if not f["path"].startswith("bom/")]
    h = __import__("hashlib").sha256()
    for f in m["files"]:
        h.update(f["path"].encode() + b"\0" + f["hash"].encode() + b"\n")
    m["hash"] = "sha256:" + h.hexdigest()
    open(os.path.join(d, "manifest.json"), "w").write(json.dumps(m, separators=(",", ":")) + "\n")
    resign(d, key)                                    # validly signed, but the BOM is not covered
    d = variant("untrusted")
    resign(d, os.path.join(out, "keys", "other.key"))
    d = B("runtime-new")
    build(d, "tamper-runtime-new", "1.0.0", "aip-native-mlp>=9.0.0", perc, mlp[1], mlp[2], "1.0.0", key)
    d = variant("traversal")
    m = json.load(open(os.path.join(d, "manifest.json")))
    m["files"][1]["path"] = "model/../../etc/passwd"
    open(os.path.join(d, "manifest.json"), "w").write(json.dumps(m, separators=(",", ":")) + "\n")
    resign(d, key)
    d = B("conflict")
    build(d, "planner", "1.0.0", mlp[0], perc, mlp[1], mlp[2], "0.9.0", key)   # same identity, other bytes
    print("fixtures in", out)


if __name__ == "__main__":
    main()
