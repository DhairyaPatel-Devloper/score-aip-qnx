#!/usr/bin/env python3
"""Lens-blur background plates from the path-traced street: the title sits on the frozen moment out of focus,
the end card on the stopped car out of focus. Highlights are pushed back up before the blur (a JPEG clips the
lamps), so the lamps open into round bokeh instead of grey smears.
  python3 b3d/make_plates.py            -> scenes/title4/plate.jpg, scenes/endcard2/plate.jpg, brand/bg_plate.jpg"""
import os, sys
import cv2, numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); FILM = os.path.dirname(HERE)

def disc(r):
    k = np.zeros((2 * r + 1, 2 * r + 1), np.float32); cv2.circle(k, (r, r), r, 1.0, -1, cv2.LINE_AA)
    return k / k.sum()

def plate(src, dst, radius=26, gain=0.62, push=(1.0, 1.0), lift=(0.010, 0.016, 0.026), warm=1.0):
    im = cv2.imread(src); assert im is not None, src
    im = cv2.resize(im, (960, 540), interpolation=cv2.INTER_AREA).astype(np.float32) / 255.0
    lin = im ** 2.2
    lum = lin.max(axis=2)
    # only small bright points (lamps, windows, tail lights) get their energy back: a top-hat finds them,
    # so the big wet-road reflection of the headlights stays soft instead of becoming a white wall
    small = np.clip(lum - cv2.morphologyEx(lum, cv2.MORPH_OPEN, cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (17, 17))), 0, None)
    lin = lin * (1.0 + 40.0 * small ** 1.3)[..., None] / (1.0 + 1.6 * cv2.GaussianBlur(lum, (0, 0), 9))[..., None]
    zx, zy = push; h, w = lin.shape[:2]
    M = cv2.getRotationMatrix2D((w * 0.56, h * 0.52), 0, zx); lin = cv2.warpAffine(lin, M, (w, h), borderMode=cv2.BORDER_REFLECT)
    b = cv2.filter2D(lin, -1, disc(radius), borderType=cv2.BORDER_REFLECT)
    b += cv2.GaussianBlur(b, (0, 0), 30) * 0.25                                   # a little glow around the discs
    b = b * gain * np.array([1.0, 1.0, warm], np.float32)[None, None, ::-1] + np.array(lift, np.float32)[None, None, ::-1]
    y = np.clip(b * (2.51 * b + 0.03) / (b * (2.43 * b + 0.59) + 0.14), 0, 1) ** (1 / 2.2)
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32); d = ((xx / w - 0.5) ** 2 * 1.1 + (yy / h - 0.5) ** 2) * 2.2
    y = y * (1 - 0.55 * np.clip(d, 0, 1) ** 1.2)[..., None]
    out = cv2.resize(y, (1920, 1080), interpolation=cv2.INTER_CUBIC)
    g = np.random.default_rng(7).normal(0, 0.006, (1080, 1920, 1)).astype(np.float32)   # dither: no banding in the dark gradient
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    cv2.imwrite(dst, np.clip((out + g) * 255 + 0.5, 0, 255).astype(np.uint8), [cv2.IMWRITE_JPEG_QUALITY, 94]); print("plate", dst)

F = os.path.join(HERE, "frames")
plate(os.path.join(F, "h3", "0000.jpg"), os.path.join(FILM, "scenes", "title4", "plate.jpg"), radius=30, gain=0.55, push=(1.12, 1.12))
end = os.path.join(F, "c1", "0150.jpg")
if not os.path.exists(end): end = sorted(p for p in (os.path.join(F, "c1", f) for f in os.listdir(os.path.join(F, "c1"))) if p.endswith(".jpg"))[-1]
plate(end, os.path.join(FILM, "scenes", "endcard2", "plate.jpg"), radius=22, gain=0.7, push=(1.06, 1.06))
print("end plate from", os.path.basename(end))
# the flat scenes' background (brand/bg.js): the same street, further out of focus and darker
plate(os.path.join(F, "h3", "0000.jpg"), os.path.join(FILM, "brand", "bg_plate.jpg"), radius=44, gain=0.42, push=(1.25, 1.25))
