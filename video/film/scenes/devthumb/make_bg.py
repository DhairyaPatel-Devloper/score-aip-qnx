#!/usr/bin/env python3
"""The Devpost thumbnail's base: the frozen moment from the 3D street (b3d/frames/h3), cropped to 3:2,
with a warm bloom on the headlights and lamps, a dark pool where the name sits, and a vignette.
  python3 scenes/devthumb/make_bg.py && python3 render.py scenes/devthumb --still 0.1 --size 1800x1200"""
import os, cv2, numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); FILM = os.path.dirname(os.path.dirname(HERE))
im = cv2.imread(os.path.join(FILM, "b3d", "frames", "h3", "0000.jpg")).astype(np.float32) / 255
crop = np.clip(cv2.resize(im[:, 150:1770], (1800, 1200), interpolation=cv2.INTER_LANCZOS4), 0, 1)
h, w = crop.shape[:2]; yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
lin = crop ** 2.2
hi = np.clip(lin.max(axis=2, keepdims=True) - 0.45, 0, None) * lin / np.maximum(lin.max(axis=2, keepdims=True), 1e-4)
q = cv2.resize(hi, (w // 4, h // 4), interpolation=cv2.INTER_AREA)
glow = sum(cv2.GaussianBlur(q, (0, 0), s) * k for s, k in ((3, 0.9), (9, 0.7), (24, 0.5), (60, 0.35)))
glow = cv2.resize(glow, (w, h), interpolation=cv2.INTER_LINEAR) * np.array([0.78, 0.92, 1.12], np.float32)[None, None, :]
lin = lin * 1.18 + glow * 0.55
y = np.clip(lin * (2.51 * lin + 0.03) / (lin * (2.43 * lin + 0.59) + 0.14), 0, 1) ** (1 / 2.2)
y = np.clip((y - 0.5) * 1.06 + 0.5, 0, 1)
pool = np.exp(-(((xx - 900) / 780) ** 2 + ((yy - 290) / 250) ** 2)) * 0.58
vig = np.clip(((xx / w - 0.5) ** 2 * 1.3 + (yy / h - 0.52) ** 2 * 1.6) * 1.9, 0, 1) ** 1.3 * 0.62
y = y * (1 - pool)[..., None] * (1 - vig)[..., None]
g = np.random.default_rng(3).normal(0, 0.007, (h, w, 1)).astype(np.float32)
cv2.imwrite(os.path.join(HERE, "bg.jpg"), np.clip((y + g) * 255 + 0.5, 0, 255).astype(np.uint8), [cv2.IMWRITE_JPEG_QUALITY, 95])
print("bg.jpg")
