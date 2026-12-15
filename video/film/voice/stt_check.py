#!/usr/bin/env python3
"""Transcribe clips with Sarvam speech-to-text, to check what the voice actually says."""
import json, os, sys, urllib.request, uuid
HERE = os.path.dirname(os.path.abspath(__file__))
KEY_FILE = os.path.join(HERE, "..", ".sarvam_key")
KEY = os.environ.get("SARVAM_API_KEY") or (open(KEY_FILE).read().strip() if os.path.exists(KEY_FILE) else "")
if not KEY:
    raise SystemExit("set SARVAM_API_KEY, or put the key in video/film/.sarvam_key (ignored by git)")
def stt(path):
    b = uuid.uuid4().hex
    body = b""
    for k, v in (("model", "saarika:v2.5"), ("language_code", "en-IN")):
        body += f"--{b}\r\nContent-Disposition: form-data; name=\"{k}\"\r\n\r\n{v}\r\n".encode()
    body += f"--{b}\r\nContent-Disposition: form-data; name=\"file\"; filename=\"a.wav\"\r\nContent-Type: audio/wav\r\n\r\n".encode()
    body += open(path, "rb").read() + f"\r\n--{b}--\r\n".encode()
    req = urllib.request.Request("https://api.sarvam.ai/speech-to-text", data=body,
                                 headers={"api-subscription-key": KEY, "Content-Type": f"multipart/form-data; boundary={b}"})
    try:
        return json.loads(urllib.request.urlopen(req, timeout=90).read()).get("transcript", "")
    except urllib.error.HTTPError as e:
        return f"HTTP {e.code}: {e.read().decode(errors='replace')[:200]}"
for lid in sys.argv[1:]:
    print(f"{lid}: {stt(os.path.join(HERE, 'clips', lid + '.wav'))}")
