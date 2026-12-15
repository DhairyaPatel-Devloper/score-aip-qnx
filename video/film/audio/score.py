#!/usr/bin/env python3
"""The film's score, made in code (numpy): no samples, no third-party music. A D-minor pulse under the
problem, a lift into F major at the reveal, a driving pulse through the proof, a resolve at the close.
Cues come from timeline.json, so the music follows the narration. Writes music.wav and sfx.wav (48 kHz stereo)."""
import json, os, wave
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
T = json.load(open(os.path.join(HERE, "..", "timeline.json")))
SC = {s["id"]: s for s in T["scenes"]}
LN = {l["id"]: l for s in T["scenes"] for l in s["lines"]}
SR = 48000
END = T["seconds"] + 1.0
N = int(END * SR)
mus = np.zeros((N, 2)); sfx = np.zeros((N, 2))
rng = np.random.default_rng(7)
def S(t): return int(max(0, t) * SR)
def add(buf, t0, sig, pan=0.0, gain=1.0):
    i = S(t0); j = min(N, i + len(sig))
    if j <= i: return
    sig = sig[: j - i] * gain
    l, r = np.cos((pan + 1) * np.pi / 4), np.sin((pan + 1) * np.pi / 4)
    buf[i:j, 0] += sig * l * 1.414; buf[i:j, 1] += sig * r * 1.414
def env(n, a, r, sus=1.0):
    e = np.ones(n) * sus
    na, nr = max(1, int(a * SR)), max(1, int(r * SR))
    e[:na] = np.linspace(0, sus, na) ** 2 if na < n else np.linspace(0, sus, n) ** 2
    if nr < n: e[-nr:] *= np.linspace(1, 0, nr) ** 1.5
    return e
def pad(f, dur, amp, bright=6, det=0.004):
    n = int(dur * SR); t = np.arange(n) / SR; out = np.zeros(n)
    for d in (-det, 0, det):
        for k in range(1, bright + 1):
            out += np.sin(2 * np.pi * f * (1 + d) * k * t + k * 0.7) / (k ** 1.35)
    out *= amp / 3 * env(n, min(1.2, dur / 3), min(1.6, dur / 2.5))
    return out * (1 + 0.08 * np.sin(2 * np.pi * 0.21 * t))
def pluck(f, amp, dec=0.42):
    n = int((dec * 5) * SR); t = np.arange(n) / SR
    s = (np.sin(2 * np.pi * f * t) + 0.35 * np.sin(4 * np.pi * f * t) + 0.12 * np.sin(6 * np.pi * f * t)) * np.exp(-t / dec)
    s[: int(0.004 * SR)] *= np.linspace(0, 1, int(0.004 * SR)); return s * amp
def kick(amp):
    n = int(0.45 * SR); t = np.arange(n) / SR
    f = 46 + 90 * np.exp(-t / 0.035); ph = 2 * np.pi * np.cumsum(f) / SR
    return np.sin(ph) * np.exp(-t / 0.16) * amp
def hat(amp, dec=0.035):
    n = int(0.2 * SR); x = rng.standard_normal(n); x = np.diff(x, prepend=0); x = np.diff(x, prepend=0)
    return x / 4 * np.exp(-np.arange(n) / SR / dec) * amp
def tick(amp, f=1650):
    n = int(0.09 * SR); t = np.arange(n) / SR
    return (np.sin(2 * np.pi * f * t) + 0.4 * np.sin(2 * np.pi * f * 2.01 * t)) * np.exp(-t / 0.018) * amp
def thump(amp):
    n = int(0.35 * SR); t = np.arange(n) / SR
    return np.sin(2 * np.pi * (52 + 30 * np.exp(-t / 0.03)) * t) * np.exp(-t / 0.09) * amp
def whoosh(dur, amp, rise=0.6):
    n = int(dur * SR); x = rng.standard_normal(n)
    # a sweeping one-pole low-pass: cutoff rises then falls
    k = np.arange(n) / n; fc = 300 + 5200 * np.sin(np.pi * np.clip(k / rise, 0, 1) * 0.5) ** 2 * (1 - np.clip((k - rise) / (1 - rise), 0, 1))
    a = np.exp(-2 * np.pi * fc / SR); y = np.zeros(n); acc = 0.0
    for i in range(n): acc = a[i] * acc + (1 - a[i]) * x[i]; y[i] = acc
    e = np.sin(np.pi * k) ** 1.5
    return y * e * amp * 3
def bell(f, amp, dec=1.6):
    n = int(dec * 4 * SR); t = np.arange(n) / SR
    s = sum(np.sin(2 * np.pi * f * m * t) * w * np.exp(-t / (dec / m ** 0.5)) for m, w in ((1, 1), (2.01, 0.5), (3.02, 0.25), (4.17, 0.12)))
    s[: int(0.003 * SR)] *= np.linspace(0, 1, int(0.003 * SR)); return s * amp

def road(dur, amp, f0=180.0, f1=420.0):
    """Tyres on a wet road: noise through a slow one-pole low-pass that opens as the car passes."""
    n = int(dur * SR); x = rng.standard_normal(n); k = np.arange(n) / n
    fc = f0 + (f1 - f0) * np.sin(np.pi * k) ** 2; a = np.exp(-2 * np.pi * fc / SR); y = np.zeros(n); acc = 0.0
    for i in range(n): acc = a[i] * acc + (1 - a[i]) * x[i]; y[i] = acc
    return y * np.sin(np.pi * k) ** 0.7 * amp * 6
def scrub(dur, amp):
    """Braking on a wet road: a band of noise that falls in pitch and fades."""
    n = int(dur * SR); x = rng.standard_normal(n); t = np.arange(n) / SR
    y = x * np.sin(2 * np.pi * (1500 - 500 * t / dur) * t) ; y = np.convolve(y, np.ones(24) / 24, mode="same")
    return y * np.exp(-t / (dur * 0.45)) * amp * 2.2
hz = lambda n: 440 * 2 ** ((n - 69) / 12)
CH = {"Dm": [50, 53, 57], "Bb": [46, 50, 53], "F": [53, 57, 60], "C": [48, 52, 55], "Gm": [55, 58, 62]}
BASS = {"Dm": 38, "Bb": 34, "F": 41, "C": 36, "Gm": 43}
BEAT = 0.6; BAR = 4 * BEAT
st = lambda sid: SC[sid]["start"]
en = lambda sid: SC[sid]["end"]

# 1 · the moment: the car passes, the street, a rise as time slows, a hit when it stops, a heartbeat while it holds
M2 = LN["moment2"]["start"]; CUT1, FREEZE = 1.9, 3.4
add(mus, 0.0, pad(hz(38), M2 + 0.6, 0.09, bright=4), 0, 1)
add(mus, 0.0, pad(hz(45), M2 + 0.6, 0.05, bright=3), 0.2, 1)
add(sfx, 0.0, road(2.2, 0.20), -0.25); add(sfx, CUT1 - 0.05, thump(0.5))
add(sfx, CUT1, whoosh(FREEZE - CUT1 + 0.1, 0.26, rise=0.97))            # time slowing
add(sfx, FREEZE, kick(1.0)); add(sfx, FREEZE, thump(0.9)); add(sfx, FREEZE + 0.02, bell(hz(50), 0.10, 2.4))
for k in range(4):
    t0 = FREEZE + 0.75 + k * 0.92
    add(sfx, t0, thump(0.5)); add(sfx, t0 + 0.22, thump(0.34))
add(sfx, FREEZE + 0.3, tick(0.14, 1900), 0.2); add(sfx, FREEZE + 1.55, tick(0.14, 1700), -0.2)
add(sfx, M2, kick(0.8)); add(sfx, M2 + 0.02, bell(hz(62), 0.07, 1.8))
add(mus, M2, pad(hz(26), en("moment") - M2 + 0.8, 0.10, bright=2), 0, 1)
add(sfx, en("moment") - 0.45, whoosh(0.8, 0.3, rise=0.6))                # out through the headlights

# 2 · the title (the Day One Reel): keys while ./twinlane qnx types, a blip per row, a ping for the dot,
# a boom into the manifesto, a whoosh on the wipe, rolling ticks under each count, pops for the pills
t0 = st("title"); T1 = LN["title1"]["start"]; T2 = LN["title2"]["start"]
add(sfx, t0 - 0.6, whoosh(0.9, 0.22, rise=0.9))
for i in range(9):
    add(sfx, t0 + 0.25 + i * 0.085, tick(0.10, 2600 + (i % 3) * 180), -0.2 + 0.05 * i)
for i in range(5):
    add(sfx, t0 + 1.2 + i * 0.15, tick(0.13, 1500 + i * 90), 0.1)
add(sfx, t0 + 2.4, bell(hz(93), 0.06, 0.5))
add(mus, t0 + 2.6, kick(0.75)); add(mus, t0 + 2.6, bell(hz(77), 0.09)); add(mus, t0 + 2.6, bell(hz(84), 0.05))
add(sfx, T2 - 0.62, whoosh(0.7, 0.22, rise=0.7))
for i in range(26):
    add(sfx, T2 + 0.2 + i * 0.1, tick(0.05 + 0.03 * (i / 26), 1800 + i * 25), 0.15)
add(sfx, T2 + 2.8, bell(hz(88), 0.06, 0.8))
for i in range(3):
    add(sfx, T2 + 2.1 + i * 0.2, tick(0.16, 1300 + i * 120), -0.1)
add(sfx, T2 + 4.8, whoosh(0.45, 0.2, rise=0.4))
for i in range(18):
    add(sfx, T2 + 5.4 + i * 0.2, tick(0.04 + 0.04 * (i / 18), 1600 + i * 40), -0.15)
add(sfx, T2 + 9.0, bell(hz(91), 0.07, 0.9)); add(sfx, T2 + 9.0, kick(0.5))

def progression(t_start, t_end, chords, amp_pad=0.07, amp_pl=0.05, kick_every=None, hats=False, octave=0, accents=()):
    t = t_start; ci = 0
    while t < t_end - 0.05:
        ch = chords[ci % len(chords)]; dur = min(2 * BAR, t_end - t)
        for n in CH[ch]:
            add(mus, t, pad(hz(n), dur + 0.9, amp_pad), (n % 3 - 1) * 0.3)
        add(mus, t, pad(hz(BASS[ch]), dur + 0.6, amp_pad * 1.2, bright=3), 0)
        arp = CH[ch] + [CH[ch][0] + 12]
        for b in range(int(dur / (BEAT / 2))):
            n = arp[(b * 3) % len(arp)] + 12 + octave
            add(mus, t + b * BEAT / 2, pluck(hz(n), amp_pl * (1.0 if b % 2 == 0 else 0.6)), 0.35 * np.sin(b))
        if kick_every:
            for b in range(int(dur / BEAT)):
                if b % kick_every == 0: add(mus, t + b * BEAT, kick(0.55), 0)
        if hats:
            for b in range(int(dur / (BEAT / 2))):
                add(mus, t + b * BEAT / 2 + BEAT / 4, hat(0.10 if b % 2 else 0.06), 0.25)
        t += 2 * BAR; ci += 1

# 3 · stakes and the problem: a dark progression, building
progression(st("stakes"), st("problem") + 0.0, ["Dm", "Bb", "F", "C"], 0.055, 0.035, kick_every=4)
progression(st("problem"), en("problem"), ["Dm", "Bb", "Gm", "C"], 0.06, 0.04, kick_every=2)
add(sfx, st("problem") + 16.2 + 4.1, thump(0.6))                       # the Mars reset
add(sfx, st("stakes") - 0.38, whoosh(0.75, 0.3, rise=0.5)); add(sfx, st("problem") - 0.4, whoosh(0.85, 0.24, rise=0.8))

# 4 · the title and how it works: a lift into F major, then a calm explanation
progression(st("title") + 0.35, en("title"), ["F", "C", "Dm", "Bb"], 0.065, 0.045, kick_every=4, octave=12)
progression(st("how"), en("how"), ["F", "C"], 0.06, 0.04, kick_every=4)
add(sfx, st("how") - 0.4, whoosh(0.7, 0.2))
H2 = LN["how2"]["start"]
add(sfx, H2 + 0.35, tick(0.18, 2000)); add(sfx, H2 + 2.2 + 3.0, tick(0.16, 1300))

# 5 · proof and drive: a driving pulse
progression(st("proof"), en("drive"), ["Dm", "Bb", "F", "C"], 0.06, 0.045, kick_every=1, hats=True)
P0 = st("proof") + LN["proof1"]["start"] - SC["proof"]["start"]
for dt in (0.3, 2.0, 3.6):
    add(sfx, st("proof") + 0.3 + dt, tick(0.20))
add(sfx, st("proof") + 0.3 + 7.65, bell(hz(84), 0.07, 0.8))
d0 = st("drive"); D2 = LN["drive2"]["start"]; D3 = LN["drive3"]["start"]
add(sfx, D2, kick(0.9)); add(sfx, D2, hat(0.4, 0.12))                    # Brake.
add(sfx, D3 + 1.25, thump(0.9)); add(sfx, D3 + 1.25, whoosh(0.35, 0.12)) # the kill
add(sfx, D3 + 5.5, bell(hz(81), 0.08, 0.9))                              # back in 49 ms
add(sfx, st("drive") - 0.3, whoosh(0.6, 0.16))

# 6 · why QNX, the kernel rules, the numbers
progression(st("race"), en("stats"), ["Dm", "Bb", "F", "C"], 0.055, 0.04, kick_every=2, hats=False)
add(sfx, st("race") - 0.35, whoosh(0.7, 0.2))
R2 = LN["race2"]["start"]; R3 = LN["race3"]["start"]
add(sfx, R2 + 2.65, tick(0.18)); add(sfx, R2 + 4.3, tick(0.22, 2000)); add(sfx, R2 + 7.6, tick(0.16, 1200))
add(sfx, R3 + 1.4, tick(0.2, 2000)); add(sfx, R3 + 5.2, tick(0.16, 1200))
for dt in (1.15, 3.2, 5.3, 7.6, 9.6, 11.5):
    add(sfx, st("dial") + dt, tick(0.16, 1900), 0.1)
add(sfx, st("stats") + 2.3, bell(hz(81), 0.06, 0.7)); add(sfx, st("stats") + 6.25, whoosh(0.4, 0.14)); add(sfx, st("stats") + 8.4, bell(hz(88), 0.05, 1.0))

# 7 · the close: time starts again, the car brakes and stops, a resolve; then the name, and where to see more
c0 = st("close"); B0 = c0 + 0.85; STOP = B0 + 0.15 + (61 / 3.6) / 7
add(sfx, c0 - 0.5, whoosh(0.9, 0.2))
for n in CH["F"] + [65]:
    add(mus, c0, pad(hz(n), en("close") - c0 + 0.8, 0.07), (n % 3 - 1) * 0.3)
add(mus, c0, pad(hz(41), en("close") - c0 + 0.8, 0.08, bright=3))
add(sfx, B0, kick(0.7)); add(sfx, B0 + 0.05, scrub(STOP - B0, 0.22), 0.1)
add(sfx, STOP, thump(0.6)); add(sfx, STOP + 0.25, bell(hz(77), 0.07, 1.4))
for i, n in enumerate([72, 77, 81]):
    add(mus, STOP + 0.4 + i * 0.5, pluck(hz(n), 0.05, 0.7), -0.3 + 0.3 * i)
e0 = c0 + 4.95; L3 = LN["close3"]["start"]
add(sfx, e0 - 0.1, whoosh(0.8, 0.14, rise=0.5))
add(mus, e0 + 0.45, bell(hz(77), 0.11, 2.2)); add(mus, e0 + 0.45, bell(hz(84), 0.07, 2.2)); add(mus, e0 + 0.45, kick(0.6))
for i in range(4): add(sfx, e0 + 0.95 + i * 0.09, tick(0.12, 1500 + i * 120), -0.3 + 0.2 * i)
add(sfx, L3 - 0.5, whoosh(0.7, 0.16, rise=0.55)); add(mus, L3 + 0.1, bell(hz(81), 0.08, 1.8)); add(mus, L3 + 0.1, bell(hz(89), 0.05, 1.8))
add(sfx, L3 + 0.75, tick(0.16, 2100)); add(sfx, L3 + 2.0, bell(hz(93), 0.05, 1.2))
# gentle fade at the very end
fade = np.ones(N); i0 = S(T["seconds"] - 1.2); fade[i0:] = np.linspace(1, 0, N - i0) ** 1.4
mus *= fade[:, None]; sfx *= fade[:, None]

def wr(path, x):
    x = x / max(1e-9, np.abs(x).max()) * 0.95; w = wave.open(path, "wb"); w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR)
    w.writeframes((x * 32767).astype("<i2").tobytes()); w.close()
wr(os.path.join(HERE, "music.wav"), mus * 0.9)
wr(os.path.join(HERE, "sfx.wav"), sfx * 0.9)
print("music peak", float(np.abs(mus).max()), "sfx peak", float(np.abs(sfx).max()), "seconds", END)
