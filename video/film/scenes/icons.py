#!/usr/bin/env python3
"""The film's icons: Phosphor Icons (MIT licence, phosphoricons.com), duotone weight, in Twinlane's ink.
Fetches the ones the template scenes use and writes each scene's assets/logos/<slot>.svg."""
import os, urllib.request
HERE = os.path.dirname(os.path.abspath(__file__)); CACHE = os.path.join(HERE, "..", "brand", "ph"); os.makedirs(CACHE, exist_ok=True)
WEIGHT = "duotone"
USE = {
    "stakes": {"car": "car-profile", "walk": "person-simple-walk", "shield": "shield-check", "law": "gavel", "calendar": "calendar-check",
               "globe": "globe-hemisphere-east", "clock": "timer", "chip": "cpu", "gauge": "gauge"},
    "problem": {"brakes": "disc", "steering": "steering-wheel", "camera": "video-camera", "radar": "broadcast", "airbag": "seatbelt", "brakeai": "brain",
                "dash": "speedometer", "nav": "map-pin", "copilot": "chat-circle-dots", "voice": "microphone", "climate": "thermometer-simple"},
    "title63": {"restart": "arrows-clockwise", "shield": "shield-check", "chip": "cpu", "clock": "timer"},
}
def icon(name):
    p = os.path.join(CACHE, f"{name}-{WEIGHT}.svg")
    if not os.path.exists(p):
        url = f"https://cdn.jsdelivr.net/npm/@phosphor-icons/core@2.1.1/assets/{WEIGHT}/{name}-{WEIGHT}.svg"
        open(p, "wb").write(urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "TwinlaneFilm/1.0"}), timeout=30).read())
    return open(p).read().replace("currentColor", "#05080B")
for scene, slots in USE.items():
    d = os.path.join(HERE, scene, "assets", "logos"); os.makedirs(d, exist_ok=True)
    for old in os.listdir(d):
        if old.endswith(".svg"): os.remove(os.path.join(d, old))
    for slot, name in slots.items():
        open(os.path.join(d, slot + ".svg"), "w").write(icon(name))
print("icons written for", ", ".join(USE))
