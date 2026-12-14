# Twinlane: name and look

**Twinlane** is the product: a car's safety AI and its LLM co-pilot on one
QNX OS 8.0 computer, each in its own lane. The code, the commands
(`score-aip`, `scoreai`), the protocol and the repository keep the name
**score-aip**, the S-CORE AI Platform on QNX. Write "Twinlane" where a
viewer or reader meets the product (the video, Devpost, the README title,
the dashboard) and "score-aip" where they type or read code.

## The mark

A two-lane road seen from the driver's seat. The edges run towards the
horizon; the solid amber centre line is the one the co-pilot never crosses;
the co-pilot's outer edge is dashed. It needs no words: the safety lane is
kept, the other lane can change.

| File | Use |
|---|---|
| `brand/twinlane-mark.svg`, `-512.png`, `-180.png`, `-32.png` | the mark alone: avatars, favicons, app icons |
| `brand/twinlane-logo-dark.svg`, `-1200.png` | mark and name on dark backgrounds |
| `brand/twinlane-logo-light.svg`, `-1200.png` | mark and name on light backgrounds |
| `brand/twinlane-card.png` (1200 x 630) | link previews |
| `brand/twinlane-thumb.png` (1200 x 800) | the Devpost thumbnail |

Every file is written by `tools/make_brand.py` (Barlow fonts in
`~/.fonts`, from github.com/jpt/barlow). The name is drawn as outlines, so
the logo looks the same without the font.

## Colours

The drive dashboard's (`demo/drive_ui.html`), so the brand and the product
are one picture in the video.

| Name | Hex | Use |
|---|---|---|
| Night | `#0E1A24` | backgrounds, the mark's tile |
| Lane | `#E8EEF2` | text and lane lines on night |
| Amber | `#FFB000` | the centre line only: the brand's one accent |
| Rule | `#213649` | lines and the faint road behind cards |
| Mute | `#7F93A6` | secondary text |

The dashboard's signal colours (go `#3DDC97`, stop `#FF4D4D`, info
`#4DA3FF`) mean what they mean in the product and stay out of the brand.

## Type

Barlow (SIL Open Font License), modelled on the signs of California's
highways: SemiBold for the name and headings, Medium and Regular for text.
The dashboard asks for Bahnschrift or DIN first and falls back to Barlow.
