# Brand (/docs/project/brand)

**Twinlane** is the product: a car's safety AI and its LLM co-pilot on one
QNX OS 8.0 computer, each in its own lane. The code, the commands
(`score-aip`, `scoreai`), the protocol and the repository keep the name
**score-aip**, the S-CORE AI Platform on QNX. Write "Twinlane" where a
viewer or reader meets the product (the video, Devpost, the site, the
README title, the dashboard) and "score-aip" where they type or read code.

## Where the look comes from [#where-the-look-comes-from]

Two design systems from getdesign.md, mixed for a road:

- **Renault:** a stark canvas, one yellow and nothing else loud, solid colour
  blocks instead of shadows and glows, and bold condensed display type.
- **Linear:** a near-black canvas with a ladder of surfaces, hairline
  borders, precise panels, and the product itself as the hero picture.

The subject decides the rest. The yellow is road paint, the white is the
lane line, the type is drawn from highway signs, and every layout is split
the way the product is: a safety lane and a co-pilot lane.

## The mark [#the-mark]

Two lanes seen from the driver's seat, running to the horizon. The yellow
one is the safety lane; the gap between them is the line nobody crosses.
On light backgrounds the second lane is drawn in asphalt.

| File | Use |
|---|---|
| `brand/twinlane-mark.svg`, `-512.png`, `-180.png`, `-32.png` | the mark on its tile: avatars, favicons, app icons |
| `brand/twinlane-mark-bare.svg` | the mark without a tile, for headers on the dark canvas |
| `brand/twinlane-logo-dark.svg`, `-1200.png` | mark and name on dark backgrounds |
| `brand/twinlane-logo-light.svg`, `-1200.png` | mark and name on light backgrounds |
| `brand/twinlane-card.png` (1200 x 630) | link previews |
| `brand/twinlane-thumb.png` (2400 x 1600, 3:2) | the Devpost thumbnail |
| `brand/twinlane-youtube.png` (1280 x 720) | the film's YouTube thumbnail |

`tools/make_brand.py` writes the mark and the logos; the name is drawn as
outlines, so the logo looks the same without the font.
`tools/make_gallery.py` writes the thumbnails, the link card, the gallery
and the film's diagram frames, with every number read from a results folder.

## Colours [#colours]

| Name | Hex | Use |
|---|---|---|
| Asphalt | `#05080B` | the canvas |
| Surface 1, 2 | `#0B1015`, `#10161C` | panels, raised panels |
| Hairline | `#1E2730`, `#2B3540` | borders and rules |
| Lane white | `#F3F5F6` | headings, numbers, the co-pilot lane |
| Body | `#C7CED5` | text |
| Mute | `#8A949E` | secondary text, axes |
| Road-paint yellow | `#FFD400` | the safety lane, and nothing else; dark text on it, never white |

The tell-tale colours mean what they mean in a car and only that: green
`#31D07C` clear or passed, amber `#FF9F1C` caution or a fault, red
`#FF5A4E` brake, a refusal or a deadline line. Yellow is not amber: amber
is a warning, yellow is the lane.

## Type [#type]

All three are under the SIL Open Font License.

| Face | Use |
|---|---|
| Barlow Condensed SemiBold | the name, headings, every number (tabular figures) |
| Barlow Regular and SemiBold | text |
| JetBrains Mono | code: QNX API names, paths, commands; nowhere else |

Barlow is modelled on the signs of California's highways. Get it from
github.com/jpt/barlow (fonts/ttf) and JetBrains Mono from
github.com/JetBrains/JetBrainsMono; the picture tools need them installed
(`~/.fonts`). The dashboard carries Latin subsets of the two Barlow faces
inside the page (`demo/fonts`, `tools/embed_fonts.py`), so it looks the same
offline on a QNX target.

## Rules [#rules]

- One yellow element per picture or screen, at most: the safety lane, or one
  colour block that carries the key numbers.
- Every number shown is measured and says where it comes from: a source
  line on each gallery picture, the results folder on each chart.
- Simulated or injected things are named as such (the drive is a simulated
  car; its faults are injected).
- Sentence case everywhere. No gradients or glows as decoration; depth
  comes from the surface ladder and one deep shadow under a screenshot.

---

*From [docs/BRAND.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/BRAND.md) in the repository.*