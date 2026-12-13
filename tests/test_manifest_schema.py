#!/usr/bin/env python3
"""Every package we ship validates against the S-CORE draft schema
(eclipse-score/ai_platform PR #19) and verifies with the committed key.

SPDX-License-Identifier: Apache-2.0
"""
import glob
import json
import os
import subprocess
import sys

from jsonschema import Draft202012Validator

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
schema = json.load(open(os.path.join(ROOT, "third_party/score_model_package/manifest.schema.json")))
Draft202012Validator.check_schema(schema)
validator = Draft202012Validator(schema)
pkgs = sorted(p for p in glob.glob(os.path.join(ROOT, "models/packages/*")) if os.path.isdir(p)
              and os.path.basename(p) != "bad")
bad = 0
for p in pkgs:
    m = json.load(open(os.path.join(p, "manifest.json")))
    errs = list(validator.iter_errors(m))
    for e in errs:
        print("FAIL", p, list(e.path), e.message)
    bad += bool(errs)
    r = subprocess.run([sys.executable, os.path.join(ROOT, "tools/aipkg.py"), "verify", p,
                        "--pub", os.path.join(ROOT, "models/trust/dev.pub")], capture_output=True, text=True)
    if r.returncode:
        print("FAIL verify", p, r.stdout, r.stderr)
        bad += 1
# the upstream example itself must still validate (guards our vendored copy)
import yaml  # noqa: E402
ex = yaml.safe_load(open(os.path.join(ROOT, "third_party/score_model_package/tiny-onnx.yaml")))
if list(validator.iter_errors(ex)):
    print("FAIL upstream example no longer validates")
    bad += 1
print(f"test_manifest_schema: {len(pkgs)} packages checked, {bad} failures")
sys.exit(1 if bad else 0)
