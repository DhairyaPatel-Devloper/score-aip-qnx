#!/usr/bin/env python3
"""Mix the voice clips (placed on the timeline), the code-made music (ducked under every spoken line) and
the effects, then loudness-normalise with ffmpeg (two-pass loudnorm, -15 LUFS, true peak -1.5 dBTP)."""
import json, os, subprocess, wave
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
FILM = os.path.dirname(HERE)
T = json.load(open(os.path.join(FILM, "timeline.json")))
SR = 48000
def rd(path):
    w = wave.open(path); sr = w.getframerate(); ch = w.getnchannels(); n = w.getnframes()
    x = np.frombuffer(w.readframes(n), dtype="<i2").astype(np.float64) / 32768.0
    x = x.reshape(-1, ch); w.close()
    if sr != SR:
        idx = np.arange(int(len(x) * SR / sr)) * sr / SR
        x = np.stack([np.interp(idx, np.arange(len(x)), x[:, c]) for c in range(x.shape[1])], 1)
    return x
mus = rd(os.path.join(HERE, "music.wav")); sfx = rd(os.path.join(HERE, "sfx.wav"))
N = len(mus)
voice = np.zeros(N)
placed = []
for s in T["scenes"]:
    for l in s["lines"]:
        start = l["start"] if l["start"] >= s["start"] - 1e-6 else s["start"] + l["start"]
        x = rd(os.path.join(FILM, "voice", "clips", l["id"] + ".wav")).mean(1)
        i = int(start * SR); j = min(N, i + len(x))
        voice[i:j] += x[: j - i]
        placed.append((l["id"], round(start, 3), round(start + len(x) / SR, 3)))
voice /= max(1e-9, np.abs(voice).max()); voice *= 0.89
# duck: a smoothed envelope of the voice, 60 ms attack, 450 ms release, music down 11 dB while someone speaks
env = np.abs(voice)
win = int(0.02 * SR); env = np.convolve(env, np.ones(win) / win, mode="same")
gate = (env > 0.01).astype(float)
att, rel = np.exp(-1 / (0.06 * SR)), np.exp(-1 / (0.45 * SR))
g = np.zeros(N); acc = 0.0
# vectorised-ish one-pole follower in chunks
for i in range(N):
    x = gate[i]
    acc = (att * acc + (1 - att) * x) if x > acc else (rel * acc + (1 - rel) * x)
    g[i] = acc
duck = 10 ** ((-11 * g) / 20)
mix = np.zeros((N, 2))
mix += voice[:, None] * 1.0
mix += mus * (0.30 * duck)[:, None]
mix += sfx * 0.42
mix /= max(1.0, np.abs(mix).max() / 0.98)
raw = os.path.join(HERE, "mix_raw.wav")
w = wave.open(raw, "wb"); w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR); w.writeframes((np.clip(mix, -1, 1) * 32767).astype("<i2").tobytes()); w.close()
# two-pass loudnorm
p1 = subprocess.run(["ffmpeg", "-hide_banner", "-i", raw, "-af", "loudnorm=I=-15:TP=-1.5:LRA=11:print_format=json", "-f", "null", "-"], capture_output=True, text=True).stderr
js = json.loads(p1[p1.rindex("{"): p1.rindex("}") + 1])
af = ("loudnorm=I=-15:TP=-1.5:LRA=11:measured_I={input_i}:measured_TP={input_tp}:measured_LRA={input_lra}:measured_thresh={input_thresh}:offset={target_offset}:linear=true,aresample=48000").format(**js)
out = os.path.join(HERE, "mix.wav")
subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", raw, "-af", af, "-ar", "48000", out], check=True)
json.dump(placed, open(os.path.join(HERE, "placed.json"), "w"), indent=0)
print("input loudness", js["input_i"], "LUFS; placed", len(placed), "lines; wrote", out)
