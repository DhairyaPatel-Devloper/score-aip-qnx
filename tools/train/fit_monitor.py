#!/usr/bin/env python3
"""Fit the operating-domain monitor of the perception model (AIPM v1).

The monitor travels inside the signed package (monitor/domain.aipm) and the
service runs it on every request before the model (core/aip_monitor.c):

  1. trained bounds: for every input element, the smallest and largest value
     the model saw in training (zero is "no return" for the range beams and
     is not checked), widened by a small margin;
  2. novelty: a small autoencoder trained on the same data to reconstruct its
     input; a scan it reconstructs badly is unlike anything in training. The
     threshold is the 99.9th percentile of its score on the training data.

It regenerates the model's own training stream (seed and size from
metrics.json), then measures, with the real model weights, how often each
check fires and how the model does: on held-out data from the training
distribution and on conditions it never saw. Everything printed goes to
monitor.json next to the weights; the C implementation is cross-checked
against monitor_testvec.bin.

Usage: tools/train/fit_monitor.py [--src models/src/perception-1.0.0]

SPDX-License-Identifier: Apache-2.0
"""
import argparse
import json
import os
import struct
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import perception_data as pdata  # noqa: E402

N = pdata.N_BEAMS + 1
GROUPS = [  # first, last, flags (1: zero means no reading), name, unit
    (0, pdata.N_BEAMS - 1, 1, "range", "m"),
    (pdata.N_BEAMS, pdata.N_BEAMS, 0, "ego_speed", "m/s"),
]
MARGIN = 0.0025        # bounds widened by 0.25% of each element's trained span
QUANTILE = 0.999       # novelty threshold: 99.9th percentile on training data
AE_DIMS = [N, 64, 16, 64, N]
CONDITIONS = [  # name, generator conditions, what it stands for
    ("in-domain (held out)", {}, "the training distribution, samples the model never saw"),
    ("motorway 36-45 m/s", {"speed_range": (36.0, 45.0)}, "faster than any training sample"),
    ("creeping 0.5-2.5 m/s", {"speed_range": (0.5, 2.5)}, "slower than any training sample"),
    ("wide road, edges 9-12 m", {"edge_range": (9.0, 12.0)}, "road edges farther out than trained (4.5-8 m)"),
    ("tunnel walls 2.2-3.5 m", {"edge_range": (2.2, 3.5)}, "walls closer than trained road edges"),
    ("spray 10-30% of beams", {"spray": (0.10, 0.30)}, "spurious short returns, never in training"),
]


def load_aipw(path):
    b = open(path, "rb").read()
    assert b[:4] == b"AIPW"
    _, nl, _ = struct.unpack_from("<III", b, 4)
    off, layers = 16, []
    for _ in range(nl):
        i, o, act = struct.unpack_from("<III", b, off)
        off += 12
        W = np.frombuffer(b, np.float32, i * o, off).reshape(o, i)
        off += 4 * i * o
        bias = np.frombuffer(b, np.float32, o, off)
        off += 4 * o
        layers.append((W, bias, act))
    return layers


def forward(layers, x):
    h = x
    for W, b, act in layers:
        h = h @ W.T + b
        if act == 1:
            h = np.maximum(h, 0)
    return h


def aipw_bytes(layers):
    out = bytearray(b"AIPW" + struct.pack("<III", 1, len(layers), layers[0][0].shape[1]))
    for W, b, act in layers:
        out += struct.pack("<III", W.shape[1], W.shape[0], act)
        out += np.ascontiguousarray(W, np.float32).tobytes() + np.ascontiguousarray(b, np.float32).tobytes()
    return bytes(out)


def reading_mask(X):
    m = np.ones(X.shape, bool)
    for first, last, flags, _, _ in GROUPS:
        if flags & 1:
            m[:, first:last + 1] = X[:, first:last + 1] != 0
    return m


def fit_bounds(X):
    m = reading_mask(X)
    lo = np.where(m, X, np.inf).min(0)
    hi = np.where(m, X, -np.inf).max(0)
    span = np.maximum(hi - lo, 1e-3)
    return (lo - MARGIN * span).astype(np.float32), (hi + MARGIN * span).astype(np.float32)


def bounds_flag(X, lo, hi):
    return (reading_mask(X) & ((X < lo) | (X > hi))).any(1)


def train_ae(Z, M, epochs, seed):
    rng = np.random.default_rng(seed)
    P = [[(rng.standard_normal((o, i)) * np.sqrt(2 / i)).astype(np.float32), np.zeros(o, np.float32)]
         for i, o in zip(AE_DIMS[:-1], AE_DIMS[1:])]
    mom = [[np.zeros_like(w), np.zeros_like(b)] for w, b in P]
    var = [[np.zeros_like(w), np.zeros_like(b)] for w, b in P]
    t, lr = 0, 2e-3
    for ep in range(epochs):
        order = rng.permutation(len(Z))
        for s in range(0, len(Z), 256):
            j = order[s:s + 256]
            hs = [Z[j]]
            for li, (W, b) in enumerate(P):
                z = hs[-1] @ W.T + b
                hs.append(np.maximum(z, 0) if li < len(P) - 1 else z)
            g = 2 * (hs[-1] - Z[j]) * M[j] / len(j)
            t += 1
            for li in range(len(P) - 1, -1, -1):
                W = P[li][0]
                grads = (g.T @ hs[li], g.sum(0))
                if li:
                    g = (g @ W) * (hs[li] > 0)
                for k in (0, 1):
                    mom[li][k] = 0.9 * mom[li][k] + 0.1 * grads[k]
                    var[li][k] = 0.999 * var[li][k] + 0.001 * grads[k] ** 2
                    P[li][k] -= lr * (mom[li][k] / (1 - 0.9 ** t)) / (np.sqrt(var[li][k] / (1 - 0.999 ** t)) + 1e-8)
    return [(W, b, 1 if li < len(P) - 1 else 0) for li, (W, b) in enumerate(P)]


def novelty(ae, mean, scale, X):
    Z = ((X - mean) / scale).astype(np.float32)
    M = reading_mask(X)
    d = (forward(ae, Z) - Z) * M
    return (d * d).sum(1) / np.maximum(M.sum(1), 1)


def write_aipm(path, lo, hi, threshold, mean, scale, ae):
    out = bytearray(b"AIPM" + struct.pack("<III", 1, N, len(GROUPS)))
    for first, last, flags, name, unit in GROUPS:
        out += struct.pack("<IIII", first, last, flags, 0)
        out += name.encode().ljust(24, b"\0") + unit.encode().ljust(8, b"\0")
    out += lo.tobytes() + hi.tobytes()
    net = aipw_bytes(ae)
    out += struct.pack("<If", 1, threshold) + mean.astype(np.float32).tobytes() + scale.astype(np.float32).tobytes()
    out += struct.pack("<I", len(net)) + net
    with open(path, "wb") as f:
        f.write(out)
    return len(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", default="models/src/perception-1.0.0")
    ap.add_argument("--epochs", type=int, default=25)
    ap.add_argument("--condition-n", type=int, default=5000)
    a = ap.parse_args()
    meta = json.load(open(os.path.join(a.src, "metrics.json")))
    seed, n_train = meta["seed"], meta["train_examples"]
    trained = {"speed_range": tuple(meta.get("speed_range", (3.0, 35.0)))}   # 1.0.0 predates the field
    t0 = time.time()
    Xtr, _ = pdata.dataset(n_train, seed, **trained)
    print(f"training stream: {n_train} samples, seed {seed}, speeds {trained['speed_range']} m/s "
          f"({time.time() - t0:.0f} s)")

    lo, hi = fit_bounds(Xtr)
    mean = Xtr.mean(0).astype(np.float32)
    scale = (Xtr.std(0) + 1e-3).astype(np.float32)
    ae = train_ae(((Xtr - mean) / scale).astype(np.float32), reading_mask(Xtr).astype(np.float32), a.epochs, 1)
    threshold = float(np.quantile(novelty(ae, mean, scale, Xtr), QUANTILE))
    size = write_aipm(os.path.join(a.src, "monitor.aipm"), lo, hi, threshold, mean, scale, ae)
    print(f"monitor.aipm: {size} bytes; novelty threshold {threshold:.4f}; "
          f"speed bounds {lo[-1]:.2f}..{hi[-1]:.2f} m/s")

    model = load_aipw(os.path.join(a.src, "perception.aipw"))
    rows, examples = [], []
    for k, (name, cond, what) in enumerate(CONDITIONS):
        X, y = pdata.dataset(a.condition_n, seed + 1000 if not cond else 5000 + k, **(cond or trained))
        b = bounds_flag(X, lo, hi)
        nv = novelty(ae, mean, scale, X) > threshold
        p = forward(model, X).argmax(1)
        brake = y == 2
        row = {
            "condition": name, "means": what, "n": int(len(X)),
            "flagged_bounds": round(float(b.mean()) * 100, 1),
            "flagged_novelty": round(float(nv.mean()) * 100, 1),
            "flagged_any": round(float((b | nv).mean()) * 100, 1),
            "model_accuracy": round(float((p == y).mean()) * 100, 1),
            "missed_brake": round(float((brake & (p < 2)).sum() / max(brake.sum(), 1)) * 100, 1),
            "false_brake": round(float(((y < 2) & (p == 2)).mean()) * 100, 1),
        }
        rows.append(row)
        # one sample per condition for the C cross-check: a clean one from the
        # training distribution, a flagged one from every other condition
        flagged = b | nv
        idx = int(np.argmin(flagged)) if not cond else (int(np.argmax(flagged)) if flagged.any() else 0)
        examples.append(X[idx])
    hdr = f"{'condition':26s} {'bounds':>7s} {'novelty':>8s} {'either':>7s} | {'model ok':>8s} {'missed brake':>12s} {'false brake':>11s}"
    print(hdr + "\n" + "-" * len(hdr))
    for r in rows:
        print(f"{r['condition']:26s} {r['flagged_bounds']:6.1f}% {r['flagged_novelty']:7.1f}% {r['flagged_any']:6.1f}% | "
              f"{r['model_accuracy']:7.1f}% {r['missed_brake']:11.1f}% {r['false_brake']:10.1f}%")

    E = np.stack(examples).astype(np.float32)
    flags = bounds_flag(E, lo, hi).astype(np.uint32) * 2 | (novelty(ae, mean, scale, E) > threshold).astype(np.uint32) * 4
    ratio = (novelty(ae, mean, scale, E) / threshold).astype(np.float32)
    with open(os.path.join(a.src, "monitor_testvec.bin"), "wb") as f:
        f.write(struct.pack("<II", len(E), N) + E.tobytes() + flags.tobytes() + ratio.tobytes())
    report = {
        "format": "AIPM v1", "file": "monitor/domain.aipm in the package", "bytes": size,
        "training": {"examples": n_train, "seed": seed, "speed_range": list(trained["speed_range"])},
        "bounds": {"margin_of_span": MARGIN, "speed_m_s": [round(float(lo[-1]), 3), round(float(hi[-1]), 3)]},
        "novelty": {"autoencoder": AE_DIMS, "epochs": a.epochs, "threshold": threshold,
                    "threshold_quantile_on_training": QUANTILE},
        "conditions": rows,
        "notes": "percentages are of the samples in each condition; missed brake is of the samples labelled BRAKE",
    }
    with open(os.path.join(a.src, "monitor.json"), "w") as f:
        json.dump(report, f, indent=2)


if __name__ == "__main__":
    main()
