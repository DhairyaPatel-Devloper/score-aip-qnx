#!/usr/bin/env python3
"""One Sarvam Bulbul request -> one WAV. The key comes from $SARVAM_API_KEY or video/film/.sarvam_key (ignored by git) and is never printed."""
import base64, json, os, sys, urllib.request

KEY_FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".sarvam_key")
KEY = os.environ.get("SARVAM_API_KEY") or (open(KEY_FILE).read().strip() if os.path.exists(KEY_FILE) else "")
if not KEY:
    raise SystemExit("set SARVAM_API_KEY, or put the key in video/film/.sarvam_key (ignored by git)")


def tts(text, speaker, out, pace=1.0, temperature=0.5, model="bulbul:v4-flash", rate=48000):
    body = {"text": text, "target_language_code": "en-IN", "speaker": speaker, "model": model,
            "pace": pace, "temperature": temperature, "speech_sample_rate": rate,
            "output_audio_codec": "wav", "enable_preprocessing": True}
    req = urllib.request.Request("https://api.sarvam.ai/text-to-speech", data=json.dumps(body).encode(),
                                 headers={"api-subscription-key": KEY, "Content-Type": "application/json"})
    try:
        with urllib.request.urlopen(req, timeout=90) as r:
            data = json.loads(r.read())
    except urllib.error.HTTPError as e:
        raise SystemExit(f"sarvam: HTTP {e.code}: {e.read().decode(errors='replace')[:400]}")
    with open(out, "wb") as f:
        f.write(base64.b64decode(data["audios"][0]))
    return out


if __name__ == "__main__":
    text, speaker, out = sys.argv[1], sys.argv[2], sys.argv[3]
    pace = float(sys.argv[4]) if len(sys.argv) > 4 else 1.0
    tts(text, speaker, out, pace)
    print("wrote", out)
