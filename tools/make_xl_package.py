#!/usr/bin/env python3
"""make_xl_package.py - a perception network too big for the safety lane.

Writes an AIPW v1 dense network with the perception model's interface
(65 inputs, 4 scores) but three hidden layers of 2048 units: about 8.5 million
parameters instead of 16,964, so roughly 500 times the work per frame. Its
weights are a fixed small pattern, not trained: it exists to show the timing
admission in docs/ARCHITECTURE.md refusing it ("perception-xl" has
budget_us=2000 in models/deploy.conf), never to drive.

It is packaged and signed like any other model, with a key made for the
purpose, so the service checks its signature and hashes before measuring it.

usage: tools/make_xl_package.py OUT_DIR
  writes OUT_DIR/perception-xl-1.0.0 (the package) and OUT_DIR/xl.pub (add it
  to the service's trust directory before the service starts)
SPDX-License-Identifier: Apache-2.0
"""
import array
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
LAYERS = [(65, 2048, 1), (2048, 2048, 1), (2048, 2048, 1), (2048, 4, 0)]


def write_aipw(path):
    with open(path, "wb") as f:
        f.write(b"AIPW" + struct.pack("<III", 1, len(LAYERS), LAYERS[0][0]))
        for n_in, n_out, act in LAYERS:
            f.write(struct.pack("<III", n_in, n_out, act))
            row = array.array("f", [0.001, -0.001] * (n_in // 2) + [0.0] * (n_in % 2))
            if sys.byteorder != "little":
                row.byteswap()
            data = row.tobytes()
            for _ in range(n_out):
                f.write(data)
            f.write(array.array("f", [0.0] * n_out).tobytes())
    return sum(i * o + o for i, o, _ in LAYERS)


def main():
    if len(sys.argv) != 2:
        print(__doc__.strip().split("\n\n")[-2], file=sys.stderr)
        return 2
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    model = os.path.join(out, "perception-xl.aipw")
    params = write_aipw(model)
    aipkg = [sys.executable, os.path.join(HERE, "aipkg.py")]
    subprocess.run(aipkg + ["keygen", os.path.join(out, "xl")], check=True, stdout=subprocess.DEVNULL)
    pkg = os.path.join(out, "perception-xl-1.0.0")
    subprocess.run(aipkg + ["build", "--name", "perception-xl", "--version", "1.0.0",
                            "--runtime", "aip-native-mlp>=1.0.0", "--model", model,
                            "--input", "scan:float32:1,65", "--output", "scores:float32:1,4",
                            "--rollback-min", "1.0.0", "--key", os.path.join(out, "xl.key"),
                            "--out", pkg], check=True, stdout=subprocess.DEVNULL)
    os.remove(model)
    os.remove(os.path.join(out, "xl.key"))          # the package is signed; the key is not needed again
    print("%s: %d parameters (perception 1.0.0 has 16,964); trust %s" % (pkg, params, os.path.join(out, "xl.pub")))
    return 0


if __name__ == "__main__":
    sys.exit(main())
