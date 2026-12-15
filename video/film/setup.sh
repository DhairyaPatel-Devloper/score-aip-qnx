#!/bin/sh
# One-time setup before building the film: Twinlane's fonts from the site (and TTF copies for the
# captions), GSAP for the template scenes, and the dashboard replay for the drive scene.
# The getdesign.md video templates are a paid download and are not in this repo: put website-kit-104, -124,
# -128 and -150 in video/film/templates/ (see README.md). The two photographs are fetched here.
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
python3 scenes/title4/make_data.py ../../results/qnx-20261214-2025
# the 3D street (b3d/): Blender as a Python module, the free models and textures, then the renders
# (about an hour on two CPU cores; re-running resumes), the lens-blur plates and the hook's frames
if [ "${FILM_3D:-1}" = 1 ]; then
  (cd b3d && uv venv -q -p 3.13 .venv-bpy && uv pip install -q --python .venv-bpy bpy==5.3.0 numpy pillow opencv-python-headless)
  b3d/.venv-bpy/bin/python -I b3d/fetch_assets.py
  ./b3d/render_3d.sh
  python3 b3d/make_plates.py && python3 b3d/prepare_frames.py
fi
