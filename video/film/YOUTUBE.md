# YouTube upload: Twinlane film

**Title**

Twinlane: the brake never waits. Two AI models on one QNX OS 8.0 computer

**Visibility:** Public (Devpost needs a public link). **Thumbnail:** `twinlane-youtube.png` (1280×720). **Captions:** upload `captions.srt` as English subtitles.

**Description**

Twinlane runs a safety AI (the brake) and an LLM co-pilot on one QNX OS 8.0 computer, each in its own lane. A brake request is a message that carries the brake's priority, so it is served at that priority. The co-pilot runs on a kernel CPU budget. Every model must be signed. When the AI service dies, QNX cleans up and a fresh copy is back in 49 ms.

Try it: https://twinlane.dualmindlab.tech
Code and every result: https://github.com/DhairyaPatel-Devloper/score-aip-qnx
Run it on your own QNX SDP 8.0: ./twinlane qnx

Chapters
0:00 The moment: 31 m, 61 km/h, 1.8 s
0:10 Twinlane, and what it did on real QNX
0:29 Why it matters
0:53 The problem: one computer, two AI models
1:17 How it works, on real QNX OS 8.0
1:36 The drive, recorded on QNX
1:56 Why QNX
2:19 What the QNX kernel enforces
2:31 The numbers
2:42 Back on that street, who built it, and where to see more

What is real: QNX OS 8.0 in QEMU on a laptop (x86-64, 2 vCPUs, KVM), built with qcc. The drive and every number come from results/qnx-20261214-2025: 26 of 26 steps, 0 of 2,098 brake answers late, 0 of 100 brake requests preempted in QNX's kernel trace. What is not: the car and its sensor are simulated, and Twinlane is a research prototype, not a certified safety system. The street scenes are a 3D render (an illustration of the moment), and the chalk diagrams are illustrations.

Sources
- WHO, Global status report on road safety 2023: 1.19 million road deaths a year, 23% of them pedestrians.
- IIHS, J. Cicchino (2022): pedestrian automatic emergency braking, 27% fewer pedestrian crashes, 30% fewer injury crashes.
- NHTSA, FMVSS No. 127 final rule (2024); EU Regulation 2019/2144 (General Safety Regulation).
- McKinsey & GSA (June 2023): from 150+ ECUs to central and zonal computers.
- G. Reeves (JPL), "What really happened on Mars?" (1997).
- BlackBerry QNX (December 2025): QNX in more than 275 million vehicles.
- Braking figures are illustrative: 61 km/h, braking at 7 m/s² on a dry road.

Built by Harsh Bhanushali and Dhairya Patel for the QNX Global Hackathon (Automotive & Mobility).

Narration: Sarvam AI Bulbul v4 voices (Girish and Simran). Music and sound made in code. Four scenes built on getdesign.md video templates; the 3D street, the title, the drive and the end card are ours.
3D street: built and path-traced in Blender. Car model: "Car Concept" from the Khronos glTF Sample Assets (CC BY 4.0, after a public-domain model by Unity Fan), repainted, logos removed. Street lamps, tree, hydrant, textures and night sky: Poly Haven (CC0). Walking figure: the three.js examples' mannequin.
Photo: Mars Pathfinder and the Sojourner rover, July 1997: NASA/JPL (public domain). Icons: Phosphor Icons (MIT).
