#!/bin/sh
# One-time setup before building the film: Twinlane's fonts from the site (and TTF copies for the
# captions), GSAP for the template scenes, and the dashboard replay for the drive scene.
# The getdesign.md video templates are a paid download and are not in this repo: put website-kit-63, -94,
# -104, -124, -128 and -150 in video/film/templates/ (see README.md). The two photographs are fetched here.
set -e
cd "$(dirname "$0")"
for f in Barlow-Regular Barlow-SemiBold BarlowCondensed-SemiBold JetBrainsMono-Regular; do
  cp ../../site/public/fonts/$f.woff2 brand/
done
curl -fsSL https://cdn.jsdelivr.net/npm/gsap@3.14.2/dist/gsap.min.js -o brand/gsap.min.js
mkdir -p brand/ttf
python3 -c "
from fontTools.ttLib import TTFont
for n in ['Barlow-SemiBold', 'Barlow-Regular', 'BarlowCondensed-SemiBold']:
    f = TTFont('brand/%s.woff2' % n); f.flavor = None; f.save('brand/ttf/%s.ttf' % n)
"
python3 scenes/drive/make_dash.py
python3 scenes/icons.py
python3 photos/fetch_photos.py
