#!/usr/bin/env python3
"""The film's scene changes: twelve different, hand-made transitions (OpenCV, 1920x1080, uint8).
Each takes the outgoing frame A, the incoming frame B and progress p in 0..1, and returns the blended frame.
All motion is eased; wide blurs are done at reduced size."""
import math
import numpy as np, cv2
W, H = 1920, 1080
YY, XX = np.mgrid[0:H, 0:W].astype(np.float32)
def smooth(x): x = min(1.0, max(0.0, x)); return x * x * (3 - 2 * x)
def eio(x): x = min(1.0, max(0.0, x)); return 4 * x * x * x if x < 0.5 else 1 - (-2 * x + 2) ** 3 / 2
def ein(x): x = min(1.0, max(0.0, x)); return x * x * x
def eout(x): x = min(1.0, max(0.0, x)); return 1 - (1 - x) ** 3
def scale_about(img, s, cx=W / 2, cy=H / 2, tx=0.0, ty=0.0, border=cv2.BORDER_REPLICATE, value=(11, 8, 5)):
    M = np.float32([[s, 0, cx * (1 - s) + tx], [0, s, cy * (1 - s) + ty]])
    return cv2.warpAffine(img, M, (W, H), flags=cv2.INTER_LINEAR, borderMode=border, borderValue=value)
def blur(img, sigma):
    if sigma < 0.5: return img
    k = 4 if sigma >= 10 else 2
    small = cv2.resize(img, (W // k, H // k), interpolation=cv2.INTER_AREA)
    return cv2.resize(cv2.GaussianBlur(small, (0, 0), sigma / k), (W, H), interpolation=cv2.INTER_LINEAR)
def zoom_blur(img, amount, cx=W / 2, cy=H / 2):
    if amount < 0.004: return img
    small = cv2.resize(img, (W // 2, H // 2), interpolation=cv2.INTER_AREA).astype(np.float32); acc = np.zeros_like(small)
    for i in range(6):
        s = 1 + amount * i / 5; M = np.float32([[s, 0, cx / 2 * (1 - s)], [0, s, cy / 2 * (1 - s)]])
        acc += cv2.warpAffine(small, M, (W // 2, H // 2), flags=cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)
    return cv2.resize((acc / 6).astype(np.uint8), (W, H), interpolation=cv2.INTER_LINEAR)
def mix(a, b, w): return cv2.addWeighted(a, 1 - w, b, w, 0)
def lerp_mask(a, b, m): return (a.astype(np.float32) * (1 - m[..., None]) + b.astype(np.float32) * m[..., None]).astype(np.uint8)
def screen(base, light): return (255 - (255 - base.astype(np.float32)) * (255 - light) / 255).astype(np.uint8)

_DISC = {}
def lens_blur(img, r):
    """A real lens defocus at quarter size: highlights get their energy back first, so lamps open into discs."""
    if r < 0.6: return img
    q = cv2.resize(img, (W // 4, H // 4), interpolation=cv2.INTER_AREA).astype(np.float32) / 255.0
    lin = q * q; lum = lin.max(axis=2)
    lin *= (1.0 + 7.0 * np.clip(lum - 0.45, 0, None) ** 1.5)[..., None]
    rr = max(1, int(round(r)))
    if rr not in _DISC:
        k = np.zeros((2 * rr + 1, 2 * rr + 1), np.float32); cv2.circle(k, (rr, rr), rr, 1.0, -1, cv2.LINE_AA); _DISC[rr] = k / k.sum()
    lin = cv2.filter2D(lin, -1, _DISC[rr], borderType=cv2.BORDER_REFLECT)
    out = np.sqrt(np.clip(lin / (1.0 + 0.35 * lin), 0, 1)) * 255.0
    return cv2.resize(out.astype(np.uint8), (W, H), interpolation=cv2.INTER_LINEAR)

def headlight_bloom(A, B, p, cx=W / 2, cy=H / 2):
    """Push into the frozen street's headlights while the lens loses focus: the lamps open into bokeh, which is
    exactly the out-of-focus street the title sits on, so the title arrives out of the same picture."""
    q = eio(min(1.0, p / 0.8))
    a = lens_blur(scale_about(A, 1 + 0.32 * q * q, cx, cy), 30 * q ** 1.4 / 4)
    halo = np.exp(-(((XX - cx) ** 2 + (YY - cy) ** 2) / (W * (0.12 + 0.35 * q)) ** 2)) * (0.32 * math.sin(math.pi * min(1, p * 1.1)))
    a = screen(a, (halo[..., None] * np.array([215, 238, 255], np.float32)))
    w = smooth((p - 0.38) / 0.55)
    if w <= 0: return a
    return mix(a, scale_about(B, 1 + 0.05 * (1 - w)), w)

def whip(A, B, p, direction=-1):
    """A whip pan: both frames travel together with motion blur, fast in the middle, soft at both ends."""
    x = int(round(eio(p) * W)); out = np.empty_like(A)
    if direction < 0:
        out[:, :W - x] = A[:, x:]; out[:, W - x:] = B[:, :x]
    else:
        out[:, x:] = A[:, :W - x]; out[:, :x] = B[:, W - x:]
    k = int(1 + 260 * math.sin(math.pi * p) ** 1.5)
    if k > 2:
        small = cv2.resize(out, (W // 2, H // 2), interpolation=cv2.INTER_AREA)
        out = cv2.resize(cv2.blur(small, (k // 2 | 1, 1)), (W, H), interpolation=cv2.INTER_LINEAR)
    return out

def zoom_through(A, B, p, cx=W / 2, cy=H / 2):
    """Fly through the outgoing frame into the next one, which settles from slightly small."""
    a = zoom_blur(scale_about(A, 1 + 2.2 * ein(p), cx, cy), 0.16 * math.sin(math.pi * p), cx, cy)
    b = zoom_blur(scale_about(B, 0.78 + 0.22 * eout(p)), 0.10 * math.sin(math.pi * p))
    return mix(a, b, smooth((p - 0.22) / 0.5))

_side = ((XX - W / 2) * math.cos(math.radians(18)) + (YY - H / 2) * math.sin(math.radians(18)))   # signed distance to a steep diagonal
def lane_split(A, B, p):
    """The frame parts along a lane-shaped diagonal: two halves slide away, the next scene waits underneath."""
    d = eio(p) * W * 0.62; nx, ny = math.cos(math.radians(18)), math.sin(math.radians(18))
    under = scale_about(B, 1.07 - 0.07 * eout(p)); under = (under.astype(np.float32) * (0.55 + 0.45 * smooth(p / 0.7))).astype(np.uint8)
    out = under.astype(np.float32)
    shade = np.zeros((H, W), np.float32)
    for sgn in (-1, 1):
        M = np.float32([[1, 0, sgn * d * nx], [0, 1, sgn * d * ny]])
        half = cv2.warpAffine(A, M, (W, H), flags=cv2.INTER_LINEAR, borderMode=cv2.BORDER_CONSTANT)
        m = np.clip((sgn * (_side - sgn * d)) / 1.5 + 0.5, 0, 1)        # the half's own side of the cut, moved with it
        out = out * (1 - m[..., None]) + half.astype(np.float32) * m[..., None]
        shade = np.maximum(shade, np.clip(1 - np.abs(sgn * (_side - sgn * d) + 26) / 60, 0, 1) * (1 - m))
    out *= (1 - 0.45 * shade * math.sin(math.pi * min(1, p * 1.2)))[..., None]
    return out.astype(np.uint8)

_card = np.zeros((H, W), np.uint8); cv2.rectangle(_card, (40, 0), (W - 40, H), 255, -1); cv2.rectangle(_card, (0, 40), (W, H - 40), 255, -1)
for _c in ((40, 40), (W - 40, 40), (40, H - 40), (W - 40, H - 40)): cv2.circle(_card, _c, 40, 255, -1, cv2.LINE_AA)
def cards(A, B, p):
    """Both scenes shrink into cards and travel up like a deck; the next one grows to fill the frame."""
    s = 1 - 0.16 * math.sin(math.pi * p) ** 0.8; off = eio(p) * (H + 70) * 1.0
    out = np.full((H, W, 3), (11, 8, 5), np.float32)
    k = math.sin(math.pi * p)
    for img, ty in ((A, -off), (B, (H + 70) - off)):
        c = scale_about(img, s, ty=ty * s, border=cv2.BORDER_CONSTANT)
        m = scale_about(_card if k > 0.02 else np.full((H, W), 255, np.uint8), s, ty=ty * s, border=cv2.BORDER_CONSTANT, value=0).astype(np.float32) / 255
        out = out * (1 - m[..., None]) + c.astype(np.float32) * m[..., None]
    out = out.astype(np.uint8); kb = int(1 + 24 * k ** 2)
    return cv2.blur(out, (1, kb | 1)) if kb > 2 else out

def rack_focus(A, B, p):
    """A focus pull: the outgoing scene falls out of focus, the next one comes into focus from the same blur."""
    a = blur(A, 52 * smooth(p / 0.62)); b = blur(B, 52 * (1 - smooth((p - 0.38) / 0.62)))
    return mix(a, b, smooth((p - 0.3) / 0.4))

_u = (XX + 0.42 * (H - YY)) / (W + 0.42 * H)
def glass_sweep(A, B, p):
    """A wide, soft diagonal sweep with a band of light on its leading edge, like light crossing glass."""
    f = 0.26; E = eio(p) * (1 + f)
    m = np.clip((E - _u) / f, 0, 1); m = m * m * (3 - 2 * m)
    out = lerp_mask(A, B, m)
    band = np.exp(-(((_u - E + f * 0.5) / (f * 0.33)) ** 2)) * 0.34 * math.sin(math.pi * p)
    return screen(out, (band[..., None] * np.array([190, 235, 255], np.float32)))

def iris(A, B, p, cx=W / 2, cy=H / 2):
    """A soft iris that opens from one point, with a thin ring of light on its edge."""
    dist = np.sqrt((XX - cx) ** 2 + (YY - cy) ** 2); R = math.hypot(max(cx, W - cx), max(cy, H - cy)) + 160
    r = eio(p) * R; m = np.clip((r - dist) / 130 + 0.5, 0, 1); m = m * m * (3 - 2 * m)
    out = lerp_mask(A, scale_about(B, 1.06 - 0.06 * eout(p), cx, cy), m)
    ring = np.exp(-(((dist - r) / 16) ** 2)) * 0.26 * math.sin(math.pi * p)
    return screen(out, ring[..., None] * np.array([0, 212, 255], np.float32))

def breath(A, B, p):
    """Out through the dark and in again on one slow move: the old scene drifts closer as it goes, the new one settles."""
    a = scale_about(A, 1 + 0.06 * p).astype(np.float32) * (1 - smooth(p / 0.58))
    b = scale_about(B, 1.06 - 0.06 * eout(p)).astype(np.float32) * smooth((p - 0.42) / 0.58)
    return np.clip(a + b, 0, 255).astype(np.uint8)

def beam_sweep(A, B, p):
    """A passing car's headlights sweep across the frame and leave us back on the street: the beam's leading
    edge carries the change from A to B, slanted like light thrown along a road."""
    span = W + 900; e = -450 + eio(p) * span
    h, w = H // 4, W // 4; yy, xx = np.mgrid[0:h, 0:w].astype(np.float32); xx *= 4; yy *= 4
    edge = e + (yy - H / 2) * 0.42
    m = np.clip((edge - xx) / 300 + 0.5, 0, 1); m = m * m * (3 - 2 * m)
    k = math.sin(math.pi * p)
    glow = (np.exp(-((xx - edge) / 150) ** 2) * 0.7 + np.exp(-((xx - edge) / 520) ** 2) * 0.22) * k
    base = lerp_mask(A, B, cv2.resize(m, (W, H), interpolation=cv2.INTER_LINEAR))
    light = cv2.resize(glow, (W, H), interpolation=cv2.INTER_LINEAR)[..., None] * np.array([228, 242, 255], np.float32)
    return screen(base, np.clip(light, 0, 255))

def defocus_under(A, B, p):
    """The street falls out of focus and dims; the card resolves over its lights."""
    a = blur(A, 44 * smooth(p / 0.7)).astype(np.float32) * (1 - 0.5 * smooth(p))
    w = smooth((p - 0.25) / 0.75)
    return np.clip(a * (1 - w) + B.astype(np.float32) * w, 0, 255).astype(np.uint8)

def dissolve(A, B, p): return mix(A, B, smooth(p))
