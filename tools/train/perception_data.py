#!/usr/bin/env python3
"""Synthetic forward range scans for the emergency-braking perception model.

Each sample is a 64-beam range scan over the front sector (-30 to +30 degrees,
metres, 0 = no return) plus ego speed in m/s: 65 float32 values.

Classes:
  0 CLEAR         nothing in the ego path that needs action
  1 CAUTION       obstacle in the ego path, time to collision 1.8 to 4 s
                  (obstacles are stationary, so closing speed = ego speed)
  2 BRAKE         obstacle in the ego path, time to collision under 1.8 s or closer than 6 m
  3 SENSOR_FAULT  the scan cannot be trusted (mass dropout or stuck beams)

The labels come from geometry and kinematics, so the model learns a real
mapping, but it is synthetic data and not a validated perception function.

SPDX-License-Identifier: Apache-2.0
"""
import math

import numpy as np

N_BEAMS = 64
FOV_DEG = 60.0
MAX_RANGE = 100.0
LANE_HALF = 1.6  # metres either side of the ego centreline counted as "ego path"
CLASSES = ["CLEAR", "CAUTION", "BRAKE", "SENSOR_FAULT"]

ANGLES = np.radians(np.linspace(-FOV_DEG / 2, FOV_DEG / 2, N_BEAMS))


def _ray_hits_box(dist, lat, width, depth):
    """Range to an axis-aligned box ahead (x forward, y left) for each beam."""
    r = np.full(N_BEAMS, np.inf)
    c, s = np.cos(ANGLES), np.sin(ANGLES)
    with np.errstate(divide="ignore", invalid="ignore"):
        t_front = dist / c
        y_at_front = t_front * s
        hit = (c > 1e-6) & (np.abs(y_at_front - lat) <= width / 2)
        r = np.where(hit, t_front, r)
        # side faces
        for side in (lat - width / 2, lat + width / 2):
            t_side = side / s
            x_at = t_side * c
            hit_s = (np.abs(s) > 1e-6) & (t_side > 0) & (x_at >= dist) & (x_at <= dist + depth)
            r = np.where(hit_s & (t_side < r), t_side, r)
    return r


def make_sample(rng: np.random.Generator, speed_range=(3.0, 35.0), edge_range=(4.5, 8.0), spray=None):
    """One labelled sample. The defaults are the training distribution; the
    other values let tools/train/fit_monitor.py build conditions the model
    never saw (same code, so only the named condition differs). spray is a
    (lo, hi) fraction of beams replaced by short spurious returns."""
    speed = rng.uniform(*speed_range)  # ego m/s
    scan = np.full(N_BEAMS, np.inf)
    # road edges / guard rails
    for edge in (rng.uniform(*edge_range), -rng.uniform(*edge_range)):
        with np.errstate(divide="ignore", invalid="ignore"):
            t = edge / np.sin(ANGLES)
        scan = np.where((t > 0) & (t < scan), t, scan)

    label = 0
    ttc_min = np.inf
    n_obj = rng.choice([0, 1, 1, 2, 3], p=[0.15, 0.35, 0.2, 0.2, 0.1])
    for _ in range(n_obj):
        kind = rng.choice(["ped", "car", "truck", "debris"], p=[0.25, 0.45, 0.15, 0.15])
        width, depth = {"ped": (0.6, 0.6), "car": (1.9, 4.5), "truck": (2.5, 10.0),
                        "debris": (0.8, 0.5)}[kind]
        if rng.random() < 0.6:
            lat = rng.uniform(-1.4, 1.4)  # in or near the ego path
        else:
            lat = rng.choice([-1, 1]) * rng.uniform(2.2, 5.0)
        # Obstacles are stationary (the classic hard case for emergency
        # braking), so the closing speed is the ego speed and the label is
        # fully determined by what the scan and the speed input show.
        closing = speed
        if rng.random() < 0.5:  # bias distances toward the class boundaries
            dist = rng.uniform(0.5, 6.0) * closing
        else:
            dist = rng.uniform(3.0, 90.0)
        dist = float(np.clip(dist, 2.0, 95.0))
        r = _ray_hits_box(dist, lat, width, depth)
        scan = np.minimum(scan, r)
        # ego path test: any part of the object within the lane band
        if abs(lat) - width / 2 < LANE_HALF:
            ttc = dist / closing if closing > 0 else 1e9   # standing still: only the 6 m rule applies
            if ttc < ttc_min:
                ttc_min = ttc
                if ttc < 1.8 or dist < 6.0:
                    label = max(label, 2)
                elif ttc < 4.0:
                    label = max(label, 1)

    scan = np.where(np.isfinite(scan), scan, 0.0)
    scan = np.where(scan > MAX_RANGE, 0.0, scan)
    # sensor noise and occasional dropouts
    noise = rng.normal(0.0, rng.uniform(0.02, 0.25), N_BEAMS)
    scan = np.where(scan > 0, np.maximum(scan + noise, 0.3), 0.0)
    drop = rng.random(N_BEAMS) < rng.uniform(0.0, 0.08)
    scan = np.where(drop, 0.0, scan)
    if spray:  # spray or rain: spurious short returns, not in the training data
        hit = rng.random(N_BEAMS) < rng.uniform(*spray)
        scan = np.where(hit, rng.uniform(0.3, 6.0, N_BEAMS), scan)

    if rng.random() < 0.12:
        mode = rng.integers(0, 3)
        if mode == 0:  # mass dropout
            mask = rng.random(N_BEAMS) < rng.uniform(0.45, 0.95)
            scan = np.where(mask, 0.0, scan)
        elif mode == 1:  # stuck beams: a block repeats one value
            a = rng.integers(0, N_BEAMS - 24)
            b = a + rng.integers(20, 40)
            scan[a:b] = rng.uniform(0.3, 2.0)
        else:  # saturated / blinded sensor
            scan = np.full(N_BEAMS, rng.uniform(0.3, 1.2)) + rng.normal(0, 0.01, N_BEAMS)
        label = 3

    x = np.concatenate([scan.astype(np.float32), np.array([speed], dtype=np.float32)])
    return x, label


def dataset(n, seed, **conditions):
    rng = np.random.default_rng(seed)
    xs = np.zeros((n, N_BEAMS + 1), dtype=np.float32)
    ys = np.zeros(n, dtype=np.int64)
    for i in range(n):
        xs[i], ys[i] = make_sample(rng, **conditions)
    return xs, ys


if __name__ == "__main__":
    X, y = dataset(2000, 0)
    print(X.shape, np.bincount(y, minlength=4))
