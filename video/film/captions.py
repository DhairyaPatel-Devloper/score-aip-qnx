#!/usr/bin/env python3
"""Captions from the same script and timings as the voice: captions.srt (every line, for YouTube) and
burn.ass (the burned-in captions, skipping lines whose words are already on screen)."""
import json, os, re
HERE = os.path.dirname(os.path.abspath(__file__))
T = json.load(open(os.path.join(HERE, "timeline.json")))
SKIP_BURN = {"mind2", "reveal1", "reveal2", "stats1", "stats2", "close2", "drive2"}
TOP = {"drive1", "drive3"}
MAXC = 46
# the voice reads words; the captions show digits
DIGITS = [("thirty-one metres", "31 metres"), ("doing sixty-one.", "doing 61."), ("one point eight seconds", "1.8 seconds"),
          ("one point one nine million", "1.19 million"), ("one in four", "1 in 4"), ("At sixty-one,", "At 61 km/h,"),
          ("one point seven metres", "1.7 metres"), ("doing thirty-four", "doing 34"), ("Over a hundred", "Over 100"),
          ("twenty-six", "26"), ("ninety-nine percent", "99%"), ("ten milliseconds", "10 milliseconds"),
          ("two thousand and ninety-eight", "2,098"), ("forty-nine milliseconds", "49 milliseconds"),
          ("served at thirty", "served at 30"), ("at zero", "at 0"), ("twenty percent", "20%"), ("squeezed to eight", "squeezed to 8%"),
          ("zero of one hundred", "0 of 100"), ("two hundred and seventy-five million", "275 million")]
def digits(t):
    for a, b in DIGITS: t = t.replace(a, b)
    return t
def split_balanced(x):
    if len(x) <= 48: return [x]
    words = x.split(); best = None
    for i in range(1, len(words)):
        p, q = " ".join(words[:i]), " ".join(words[i:])
        score = max(len(p), len(q))
        if p.endswith(",") and min(len(p), len(q)) >= 16: score -= 16
        if words[i].lower() in ("and", "because", "but", "so", "like"): score -= 6
        if best is None or score < best[0]: best = (score, p, q)
    return split_balanced(best[1]) + split_balanced(best[2])
def chunks(text):
    out = []
    for sent in re.split(r"(?<=[.?!:])\s+", text.strip()):
        out += split_balanced(sent)
    return out
events = []
for s in T["scenes"]:
    for l in s["lines"]:
        start = l["start"] if l["start"] >= s["start"] - 1e-6 else s["start"] + l["start"]
        end = l["end"] if l["end"] > start else s["start"] + l["end"]
        cs = chunks(digits(l["text"])); total = sum(len(c) for c in cs); t = start
        for c in cs:
            d = (end - start) * len(c) / total
            events.append((l["id"], t, t + d, c)); t += d
def ts_srt(x): h = int(x // 3600); m = int(x % 3600 // 60); s = x % 60; return f"{h:02d}:{m:02d}:{int(s):02d},{int(round((s - int(s)) * 1000)):03d}".replace(",1000", ",999")
def ts_ass(x): h = int(x // 3600); m = int(x % 3600 // 60); s = x % 60; return f"{h}:{m:02d}:{s:05.2f}"
with open(os.path.join(HERE, "captions.srt"), "w") as f:
    for i, (_, a, b, c) in enumerate(events, 1):
        f.write(f"{i}\n{ts_srt(a)} --> {ts_srt(b - 0.02)}\n{c}\n\n")
ass = ["[Script Info]", "ScriptType: v4.00+", "PlayResX: 1920", "PlayResY: 1080", "WrapStyle: 2", "ScaledBorderAndShadow: yes", "",
       "[V4+ Styles]",
       "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding",
       "Style: Cap,Barlow SemiBold,44,&H00F6F5F3,&H00F6F5F3,&H2B0B0805,&H2B0B0805,0,0,0,0,100,100,0.3,0,3,14,0,2,200,200,74,1",
       "Style: CapTop,Barlow SemiBold,44,&H00F6F5F3,&H00F6F5F3,&H2B0B0805,&H2B0B0805,0,0,0,0,100,100,0.3,0,3,14,0,8,200,200,40,1",
       "", "[Events]", "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text"]
for lid, a, b, c in events:
    if lid in SKIP_BURN: continue
    ass.append(f"Dialogue: 0,{ts_ass(a)},{ts_ass(b - 0.03)},{'CapTop' if lid in TOP else 'Cap'},,0,0,0,,{c}")
open(os.path.join(HERE, "burn.ass"), "w").write("\n".join(ass) + "\n")
print(len(events), "caption events;", sum(1 for e in events if e[0] not in SKIP_BURN), "burned")
