#!/usr/bin/env python3
"""Voice every line of ../script.json with Sarvam Bulbul v4 Flash, one WAV per line.
Only lines whose text, speaker or pace changed are requested again (a hash per line).
Then trim the silence at both ends and write lines.json with each clip's duration."""
import hashlib, json, os, re, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sarvam_tts import tts

HERE = os.path.dirname(os.path.abspath(__file__))
S = json.load(open(os.path.join(HERE, "..", "script.json")))
os.makedirs(os.path.join(HERE, "raw"), exist_ok=True)
os.makedirs(os.path.join(HERE, "clips"), exist_ok=True)
state_path = os.path.join(HERE, "state.json")
state = json.load(open(state_path)) if os.path.exists(state_path) else {}


def spoken(text):
    for k, v in S["say"].items():
        text = re.sub(rf"\b{re.escape(k)}\b", v, text)
    return text


def dur(path):
    return float(subprocess.check_output(["ffprobe", "-v", "error", "-show_entries", "format=duration",
                                          "-of", "csv=p=0", path]).decode())


out = {}
only = set(sys.argv[1:])
for sc in S["scenes"]:
    for ln in sc["lines"]:
        v = S["voices"][ln["voice"]]
        text = spoken(ln["text"])
        h = hashlib.sha1(json.dumps([text, v["speaker"], v["pace"], v.get("temperature", 0.5)]).encode()).hexdigest()[:12]
        raw = os.path.join(HERE, "raw", ln["id"] + ".wav")
        clip = os.path.join(HERE, "clips", ln["id"] + ".wav")
        if state.get(ln["id"]) != h or not os.path.exists(raw) or (only and ln["id"] in only):
            tts(text, v["speaker"], raw, v["pace"], temperature=v.get("temperature", 0.5))
            state[ln["id"]] = h
            json.dump(state, open(state_path, "w"), indent=1)
            print("voiced", ln["id"])
        # trim leading and trailing silence, keep 60 ms of air at the start and 120 ms at the end
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", raw, "-af",
                        "silenceremove=start_periods=1:start_threshold=-45dB:start_silence=0.06,"
                        "areverse,silenceremove=start_periods=1:start_threshold=-45dB:start_silence=0.12,areverse",
                        "-ar", "48000", "-ac", "1", clip], check=True)
        out[ln["id"]] = {"scene": sc["id"], "voice": ln["voice"], "text": ln["text"], "seconds": round(dur(clip), 3)}
json.dump(out, open(os.path.join(HERE, "lines.json"), "w"), indent=1)
tot = sum(x["seconds"] for x in out.values())
words = sum(len(x["text"].split()) for x in out.values())
print(f"{len(out)} lines, {tot:.1f} s of speech, {words} words, {words / tot:.2f} words/s")
for sid in [s["id"] for s in S["scenes"]]:
    print(f"  {sid:8} {sum(x['seconds'] for x in out.values() if x['scene'] == sid):5.1f} s")
