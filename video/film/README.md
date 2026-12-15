# The Twinlane film

A 2:56 film for the QNX Global Hackathon: the problem first, then Twinlane, then why QNX. Every number
in it comes from a primary source or from our own QNX run, and it says so on screen.

| Part | Time | What it shows |
|---|---|---|
| The moment | 0:00 | A path-traced 3D night street: a car at 61 km/h, a person crossing 31 m ahead, time freezes on 1.8 s |
| Twinlane | 0:09 | The two lanes of the mark rise like road paint and become the name; the brake AI and the co-pilot (its real words from our drive) on one QNX computer; then the drive itself, drawn from its own data: 2,098 brake answers, 0 late, the crash and the 49 ms restart |
| Why it matters | 0:29 | WHO road deaths, what automatic braking does (IIHS), the law (EU, US), what a delay costs |
| The problem | 0:53 | Many computers become one; the brake's AI gets an LLM neighbour; Mars Pathfinder, 1997 (a real NASA photo, then chalk) |
| How it works | 1:17 | The two lanes: no queue for the brake, a fixed CPU budget for the co-pilot |
| Proof | 1:26 | Real output of the QNX run: QNX OS 8.0, built with qcc, one command, 26 of 26 steps |
| The drive | 1:36 | The drive recorded on QNX OS 8.0, replayed in the real dashboard: the brake, the kill, back in 49 ms |
| Why QNX | 1:56 | Same code on Linux and on QNX: priority 30 against 0, the co-pilot at 20% against 8% |
| Kernel rules | 2:19 | Kernel deadlines, a kernel budget, signed models, the microkernel cleaning up |
| The numbers | 2:31 | 0 of 100 brake requests preempted in QNX's kernel trace; QNX in 275M+ vehicles |
| The close | 2:42 | Back on the 3D street: the car brakes and stops 10.5 m short |
| End card | 2:48 | The results, who built it (Harsh Bhanushali, Dhairya Patel), the live site with a QR code, the repo |

Each scene change has its own transition (`transitions.py`): out through the headlights, a whip, a zoom
through, a dissolve, the frame parting into two lanes, cards, a rack focus, a glass sweep, an iris, a breath,
a light leak, and the street falling out of focus under the end card. The flat scenes, the title and the end
card sit on the same night street, out of focus (`b3d/make_plates.py`, `brand/bg.js`).

The street is our own 3D set (`b3d/street.py`), built in code and path-traced with Blender's Cycles: wet
asphalt, buildings with real window geometry, street lamps, trees, parked cars, the hero car, a walking
figure. Each frame is rendered to linear EXR and graded (bloom, filmic curve, grain). The opening's moving shots and the frozen
moment are rendered at 1920x1080; the braking shot at the close is rendered at 720p and scaled up.
The walking figure uses the mannequin's walk cycle, stepped at the rate that keeps its planted foot
still on the road (measured with `b3d/tools/walk_probe.py`). The opening and the
close are drawn over those frames with the 3D positions of the car and the person, so the measuring lines
sit exactly on the road.

The voices are Sarvam's Bulbul v4 Flash: `girish_en_documentary` for the story and `simran_en_automobile`
for the explainer, at temperature 0.3. QNX is written as "QNX": these pure-English voices say it right, and
Sarvam's speech-to-text reads every clip back to check it. The music and the sound are made in code
(`audio/score.py`). The why-it-matters, problem, kernel-rules and numbers scenes are built on getdesign.md
video templates (website-kit-104, -124, -128 and -150); the street, the title, the proof, the drive, the race,
how it works, the Mars diagram and the end card are ours.

## Credits for what we did not make

- Car: "Car Concept" from the Khronos glTF Sample Assets (CC BY 4.0, after a public-domain model by Unity
  Fan), repainted; every Khronos mark on it (plate, rims, calipers, tyre walls) is removed.
- Street lamps, tree, hydrant, asphalt, concrete and brick textures, night sky: Poly Haven (CC0).
- The walking figure: the three.js examples' mannequin (`Xbot.glb`), shown as a dark silhouette.
- Mars Pathfinder and the Sojourner rover, July 1997: NASA/JPL (public domain).
- Icons in the template scenes: Phosphor Icons (MIT).

`b3d/fetch_assets.py` downloads all of these; none of them are stored in this repo.

## What is real, and what is not

- Real: QNX OS 8.0 in QEMU on a laptop, the binaries built with qcc, the drive and every measurement,
  all from [results/qnx-20261214-2025](../../results/qnx-20261214-2025/). The title's chart is drawn from
  that run's `drive_trace.jsonl` (412 sampled answers of 2,098, the crash at 38.0 s, the 49 ms outage, the
  2 fail-safe frames); the zoomed marks are one per brake answer at the drive's 50 a second. The Linux
  figures are from [results/linux-20261213](../../results/linux-20261213/), with the same code.
- Not real: the car and its sensor are simulated. The street is a 3D render, labelled on screen as an
  illustration of the moment, and the chalk diagrams are illustrations. Twinlane is a research prototype,
  not a certified safety system. The end card says so.
- Both systems met every brake deadline in our test. The film says this on screen and never claims Linux
  missed one; it shows only what we measured as different (the priority the brake is served at, and the
  co-pilot's share beside a CPU hog).

## Files

| Path | What it is |
|---|---|
| `script.json` | The narration, scene by scene, with each scene's template and minimum length |
| `voice/` | `make_voice.py` voices each changed line with Sarvam (`sarvam_tts.py`), trims it and writes `lines.json`; `stt_check.py` reads the clips back with Sarvam speech-to-text to check the words |
| `timeline.py` | Sets every scene's length from its voice lines and writes `timeline.json` and each scene's `cues.js` |
| `scenes/` | Our own scenes, and `build_*.py`, which restyle the templates and put our words and timings in them |
| `render.py`, `render_all.py` | Film each scene frame by frame in Chrome (every frame is a pure function of time), with transition handles |
| `audio/` | `score.py` (music and effects from the timeline) and `mix.py` (voice, ducked music, -15 LUFS) |
| `captions.py` | `captions.srt` for YouTube and the burned-in captions, from the same text and timings |
| `b3d/` | The 3D street: `street.py` (the set, the camera moves, the render and grade, and each frame's 3D track), `fetch_assets.py`, `render_3d.sh`, `make_plates.py` (lens-blur backgrounds) and `prepare_frames.py` (frames and tracks for the scenes) |
| `scenes/title4/` | The title, drawn on a canvas from `data.js`, which `make_data.py` writes from the QNX drive trace |
| `scenes/hook/`, `scenes/close3d/`, `scenes/endcard2/` | The 3D opening, the 3D close and the end card |
| `transitions.py` | The hand-made transitions, one per scene change |
| `assemble.py` | Streams the scenes through the transitions, burns the captions and adds the mix |
| `YOUTUBE.md` | Title, description, chapters and sources for the upload |

## Rebuild it

You need Python 3 with Playwright, Chrome, ffmpeg, fontTools, a Sarvam API key, and the getdesign.md
templates website-kit-104, -124, -128 and -150 in `templates/` (a paid download, not in this repo). The 3D
renders need about 8 GB of memory and take about an hour on two CPU cores; `setup.sh` runs them (set
`FILM_3D=0` to skip).

```sh
cd video/film && ./setup.sh
export SARVAM_API_KEY=...            # or put it in video/film/.sarvam_key (ignored by git)
python3 voice/make_voice.py          # only changed lines are voiced again
python3 timeline.py
for b in scenes/build_*.py; do python3 "$b"; done
python3 b3d/make_plates.py && python3 b3d/prepare_frames.py
python3 render_all.py                # skips scenes already rendered; pass names to re-render them
python3 audio/score.py && python3 audio/mix.py
python3 captions.py && python3 assemble.py   # out/twinlane-film.mp4
```

To change one line: edit `script.json`, then run `voice/make_voice.py`, `timeline.py`, and
`render_all.py <scene>` for the scenes whose times moved, then the audio, captions and assembly steps.
