#!/usr/bin/env python3
"""Train the perception MLP and export it in AIPW v1 and ONNX formats.

Input standardisation is folded into the first layer, so clients send raw
ranges (metres) and speed (m/s).

Usage:
  python3 tools/train/train_perception.py --out models/src/perception-1.0.0

Writes:
  <out>/perception.aipw   weights for backends/backend_mlp.c (docs/FORMATS.md)
  <out>/perception.onnx   the same network for the ONNX Runtime backend
  <out>/metrics.json      accuracy, confusion matrix, class counts
  <out>/testvec.bin       64 test inputs and expected logits for the C tests

SPDX-License-Identifier: Apache-2.0
"""
import argparse
import json
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(__file__))
import perception_data as pdata  # noqa: E402


def relu(x):
    return np.maximum(x, 0)


def forward(layers, x):
    h = x
    for i, (W, b, act) in enumerate(layers):
        h = h @ W.T + b
        if act == 1:
            h = relu(h)
    return h


def train_numpy(X, y, sizes, epochs, lr, seed, batch=256, wd=1e-4):
    """Plain numpy MLP with Adam; small enough to train in a minute on a CPU."""
    rng = np.random.default_rng(seed)
    dims = [X.shape[1]] + sizes + [4]
    params = []
    for i in range(len(dims) - 1):
        W = rng.normal(0, np.sqrt(2.0 / dims[i]), (dims[i + 1], dims[i])).astype(np.float32)
        b = np.zeros(dims[i + 1], dtype=np.float32)
        params += [W, b]
    m = [np.zeros_like(p) for p in params]
    v = [np.zeros_like(p) for p in params]
    t = 0
    n = X.shape[0]
    for ep in range(epochs):
        perm = rng.permutation(n)
        cur_lr = lr * (0.5 * (1 + np.cos(np.pi * ep / epochs)) * 0.95 + 0.05)
        for s in range(0, n, batch):
            idx = perm[s:s + batch]
            xb, yb = X[idx], y[idx]
            # forward
            acts = [xb]
            h = xb
            for li in range(len(dims) - 1):
                W, b = params[2 * li], params[2 * li + 1]
                z = h @ W.T + b
                h = relu(z) if li < len(dims) - 2 else z
                acts.append(h)
            logits = acts[-1]
            logits = logits - logits.max(1, keepdims=True)
            p = np.exp(logits)
            p /= p.sum(1, keepdims=True)
            grad = p
            grad[np.arange(len(yb)), yb] -= 1
            grad /= len(yb)
            grads = [None] * len(params)
            for li in reversed(range(len(dims) - 1)):
                W = params[2 * li]
                a_in = acts[li]
                grads[2 * li] = grad.T @ a_in + wd * W
                grads[2 * li + 1] = grad.sum(0)
                if li > 0:
                    grad = (grad @ W) * (acts[li] > 0)
            t += 1
            for i, g in enumerate(grads):
                m[i] = 0.9 * m[i] + 0.1 * g
                v[i] = 0.999 * v[i] + 0.001 * g * g
                mh = m[i] / (1 - 0.9 ** t)
                vh = v[i] / (1 - 0.999 ** t)
                params[i] -= (cur_lr * mh / (np.sqrt(vh) + 1e-8)).astype(np.float32)
    layers = []
    for li in range(len(dims) - 1):
        act = 1 if li < len(dims) - 2 else 0
        layers.append((params[2 * li], params[2 * li + 1], act))
    return layers


def fold_standardisation(layers, mean, std):
    W, b, act = layers[0]
    W2 = (W / std[None, :]).astype(np.float32)
    b2 = (b - (W * (mean / std)[None, :]).sum(1)).astype(np.float32)
    return [(W2, b2, act)] + layers[1:]


def export_aipw(layers, path):
    with open(path, "wb") as f:
        f.write(b"AIPW")
        f.write(struct.pack("<III", 1, len(layers), layers[0][0].shape[1]))
        for W, b, act in layers:
            f.write(struct.pack("<III", W.shape[1], W.shape[0], act))
            f.write(np.ascontiguousarray(W, dtype=np.float32).tobytes())
            f.write(np.ascontiguousarray(b, dtype=np.float32).tobytes())


def export_onnx(layers, path):
    import onnx
    from onnx import TensorProto, helper, numpy_helper

    nodes, inits = [], []
    cur = "scan"
    for i, (W, b, act) in enumerate(layers):
        inits.append(numpy_helper.from_array(W.T.astype(np.float32).copy(), f"W{i}"))
        inits.append(numpy_helper.from_array(b.astype(np.float32), f"b{i}"))
        mm = f"mm{i}"
        nodes.append(helper.make_node("MatMul", [cur, f"W{i}"], [mm]))
        add = f"add{i}" if act else "scores"
        nodes.append(helper.make_node("Add", [mm, f"b{i}"], [add]))
        if act:
            cur = f"relu{i}"
            nodes.append(helper.make_node("Relu", [add], [cur]))
        else:
            cur = add
    graph = helper.make_graph(
        nodes, "aeb_perception",
        [helper.make_tensor_value_info("scan", TensorProto.FLOAT, [1, layers[0][0].shape[1]])],
        [helper.make_tensor_value_info("scores", TensorProto.FLOAT, [1, 4])],
        inits)
    model = helper.make_model(graph, opset_imports=[helper.make_opsetid("", 13)],
                              producer_name="score-aip-qnx")
    model.ir_version = 8
    onnx.checker.check_model(model)
    onnx.save(model, path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--train-n", type=int, default=60000)
    ap.add_argument("--test-n", type=int, default=10000)
    ap.add_argument("--epochs", type=int, default=30)
    ap.add_argument("--seed", type=int, default=7)
    ap.add_argument("--speed-min", type=float, default=3.0,
                    help="lowest ego speed in the training data, m/s (1.0.0: 3; 1.1.0: 0, down to standstill)")
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)

    cond = {"speed_range": (args.speed_min, 35.0)}
    Xtr, ytr = pdata.dataset(args.train_n, args.seed, **cond)
    Xte, yte = pdata.dataset(args.test_n, args.seed + 1000, **cond)
    mean = Xtr.mean(0)
    std = Xtr.std(0) + 1e-3
    layers = train_numpy((Xtr - mean) / std, ytr, [128, 64], args.epochs, 2e-3, args.seed)
    layers = fold_standardisation(layers, mean.astype(np.float32), std.astype(np.float32))

    pred = forward(layers, Xte).argmax(1)
    acc = float((pred == yte).mean())
    cm = np.zeros((4, 4), dtype=int)
    for t, p in zip(yte, pred):
        cm[t, p] += 1
    # Missed brake = true BRAKE predicted as CLEAR or CAUTION: the safety-relevant error.
    missed_brake = int(cm[2, 0] + cm[2, 1])
    metrics = {
        "classes": pdata.CLASSES,
        "train_examples": int(args.train_n),
        "test_examples": int(args.test_n),
        "test_accuracy": round(acc, 4),
        "confusion_matrix_rows_true_cols_pred": cm.tolist(),
        "missed_brake": missed_brake,
        "brake_recall": round(float(cm[2, 2] / max(cm[2].sum(), 1)), 4),
        "fault_recall": round(float(cm[3, 3] / max(cm[3].sum(), 1)), 4),
        "class_counts_test": np.bincount(yte, minlength=4).tolist(),
        "params": int(sum(W.size + b.size for W, b, _ in layers)),
        "seed": args.seed,
        "speed_range": list(cond["speed_range"]),
    }
    export_aipw(layers, os.path.join(args.out, "perception.aipw"))
    export_onnx(layers, os.path.join(args.out, "perception.onnx"))
    # test vectors: n, in_dim, out_dim, then inputs and expected logits
    k = 64
    exp = forward(layers, Xte[:k]).astype(np.float32)
    with open(os.path.join(args.out, "testvec.bin"), "wb") as f:
        f.write(struct.pack("<III", k, Xte.shape[1], 4))
        f.write(Xte[:k].astype(np.float32).tobytes())
        f.write(exp.tobytes())
        f.write(yte[:k].astype(np.int32).tobytes())
    with open(os.path.join(args.out, "metrics.json"), "w") as f:
        json.dump(metrics, f, indent=2)
    print(json.dumps(metrics, indent=2))


if __name__ == "__main__":
    main()
