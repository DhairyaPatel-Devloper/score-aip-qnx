#!/usr/bin/env python3
"""Fetch the film's two real photographs and prepare them (they are not stored in the repo):

- the street: Pexels photo 3089470 (free to use under the Pexels licence), cut to 16:9 with room to push
  in, with the van's badge and plate and the roadside sign's company logos blurred (no third-party marks);
- Mars Pathfinder and the Sojourner rover, July 1997: NASA/JPL PIA00621 (public domain), cut to a clean 16:9.

Writes photos/street/plate_street_clean.jpg (2880x1620) and photos/nasa/mars_pathfinder.jpg (1920x1080)."""
import io, json, os, urllib.request
from PIL import Image, ImageDraw, ImageFilter
HERE = os.path.dirname(os.path.abspath(__file__))
UA = {"User-Agent": "TwinlaneFilm/1.0 (video build script)"}
def get(url):
    with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=90) as r:
        return r.read()
os.makedirs(os.path.join(HERE, "street"), exist_ok=True)
os.makedirs(os.path.join(HERE, "nasa"), exist_ok=True)
# the street
im = Image.open(io.BytesIO(get("https://images.pexels.com/photos/3089470/pexels-photo-3089470.jpeg?auto=compress&cs=tinysrgb&w=3200"))).convert("RGB")
w, h = im.size; y0 = int(h * 0.52)
im = im.crop((0, y0, w, y0 + int(w * 9 / 16))).resize((2880, 1620), Image.LANCZOS)
S = 1.5                                   # boxes below are in the 1920x1080 layout
def blur(box, r, feather):
    x0, y0, x1, y1 = [int(v * S) for v in box]
    reg = im.crop((x0, y0, x1, y1)).filter(ImageFilter.GaussianBlur(r))
    m = Image.new("L", reg.size, 0); ImageDraw.Draw(m).rounded_rectangle((0, 0, reg.size[0] - 1, reg.size[1] - 1), radius=feather, fill=255)
    im.paste(reg, (x0, y0), m.filter(ImageFilter.GaussianBlur(feather / 2)))
blur((1180, 30, 1372, 330), 22, 18)       # the roadside sign: company logos and names
blur((578, 304, 632, 340), 9, 8)          # the van's maker badge
blur((578, 358, 634, 388), 9, 8)          # the van's number plate
im.save(os.path.join(HERE, "street", "plate_street_clean.jpg"), quality=93)
# Mars
meta = json.loads(get("https://images-api.nasa.gov/asset/PIA00621"))
href = [i["href"] for i in meta["collection"]["items"] if "~orig" in i["href"]][0].replace("http://", "https://")
mars = Image.open(io.BytesIO(get(href))).convert("RGB")
mars.crop((330, 0, 330 + 1650, 928)).resize((1920, 1080), Image.LANCZOS).save(os.path.join(HERE, "nasa", "mars_pathfinder.jpg"), quality=92)
print("photos ready")
