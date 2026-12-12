<p align="center">
  <img src="docs/social-preview.png" alt="ps5-mvfg: frame generation for PS5 and PS5 Pro, 30 → 60 and 40 → 120 fps, with an in-game menu" width="100%">
</p>

> **This fork (`fsr4`, by [windystrife](https://github.com/windystrife))** adds **FSR4 upscaling**: **FSR4-SOLIZ LITE**,
> a lighter FSR4 model trained by windystrife for the base PS5, and the full **FSR 4.1.2**, both fitted into what
> ps5-mvfg already has - see [FSR4 in this fork](#fsr4-in-this-fork) below. It is built on
> **[ps5-mvfg](https://github.com/Swordpdf/ps5-mvfg) by [Swordpdf](https://github.com/Swordpdf)** (GPL-3.0): the
> payload, the motion-vector frame generation, the in-game menu (its F4 builds' footer reads "MENU BY WINDYSTRIFE" at
> the owner's wish - the menu's design and code are Swordpdf's) and everything below, with its contributors' work.

<p align="center"><img src="docs/readme/fsr4/x3-sunset-soliz.jpg" alt="GTA VI grabbed on a base PS5 at sunset: an orange and yellow pickup with a side stripe parked by a road, palm trees and big trees against a pink and orange sky, the sea behind a concrete barrier, the game's minimap bottom left. The payload's stats bar on top reads FRAME 115.6, REAL 39.2, GEN 76.4, GPU 89 %, UPS FSR4-SOLIZ 1080p to 1440p, OUT HDR 10-BIT." width="100%"></p>
<p align="center"><img src="docs/readme/fsr4/x3-sunset-game.jpg" alt="The same spot under two minutes earlier, with the game's own upscaling: the pickup at sunset under the palms, light through the trees on the right. The stats bar reads FRAME 119.2, REAL 40.4, GEN 78.8, UPS OFF 1080p to 1440p, OUT HDR 10-BIT." width="100%"></p>
<p align="center"><sub>GTA VI on a base PS5 at sunset with FSR3 x3 frame generation, 1080p → 1440p, HDR. Top: <b>FSR4-SOLIZ LITE</b>,
39.2 real fps + 76.4 generated = 115.6 on screen. Bottom: the game's own upscaling, 40.4 + 78.8 = 119.2. Generated frames,
grabbed remotely with the game's minimap and the payload's stats bar as shown.</sub></p>

<p align="center">
  <a href="https://github.com/Swordpdf/ps5-mvfg/releases/latest"><img src="https://img.shields.io/github/v/release/Swordpdf/ps5-mvfg?style=flat-square&color=ff2fd6&label=release" alt="Latest release"></a>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0-965aff?style=flat-square" alt="License: GPL-3.0"></a>
  <img src="https://img.shields.io/badge/PS5%20%C2%B7%20PS5%20Pro-jailbroken-2ee6ff?style=flat-square" alt="PS5 and PS5 Pro, jailbroken">
  <a href="https://github.com/Swordpdf/ps5-mvfg/actions/workflows/host-checks.yml"><img src="https://img.shields.io/github/actions/workflow/status/Swordpdf/ps5-mvfg/host-checks.yml?branch=main&style=flat-square&label=host%20tests" alt="Host tests"></a>
</p>

**ps5-mvfg** adds frame generation to a PS5 game on a jailbroken PS5 or PS5 Pro: **40 → 120 fps** on a 120 Hz screen,
**30 → 60** on a 60 Hz one. Its own generator, **MOTION**, builds the in-between frames from the game's own motion
vectors and depth, the same inputs FSR 3 and DLSS frame generation use. AMD's **FSR 3.1** frame interpolation and
**Lossless Scaling's LSFG** are one menu row away.

Everything is set from an in-game menu, nothing needs a PC after the first send, and the whole project is open source
under the GPL-3.0.

## Highlights

| Feature | What you get |
|---|---|
| ⚡ **Three generators, switched live** | **MOTION** (the game's motion vectors and depth), **FSR3** (AMD FidelityFX FSR 3.1 optical flow + frame interpolation) and **LSFG** (Lossless Scaling, with your own `Lossless.dll`). |
| ✦ **A clean picture where it counts** | The HUD and menus come from the real frame through exact masks of the game's own UI layer. The character guard keeps the player free of ghosting, and menus, pauses and camera cuts show real frames. |
| ☰ **An in-game menu** | **L1 + R1 + touchpad.** Presets, modes, sharpening and colour, upscaling and game patches, all while you play. |
| ▦ **Upscaling under your control** | On a Pro: PSSR at 35 % or the game's own TAA. Output 1440p or 4K, render 1440p / 1080p / 720p changed live, and texture detail that follows the render. |
| ⚙ **Game patches built in** | Frame rate and 120 Hz output, motion blur, vignette, dark screen edges, depth of field and lens flares off (on by default), lighter shadows on a base PS5 (more GPU time for frame generation), skip intro logos, the story-mode seasons or dynamic weather, field of view and the close-game fix, plus your own PS Patch System XML patches. No PS Patch System needed. |
| ★ **One file, any firmware** | One ELF for PS5 and PS5 Pro. A resident auto-launcher arms every launch, and a firmware without its own row runs the generic recipe. |
| ▤ **Stats overlay** | Real and total fps, CPU and GPU temperature, CPU use, GPU clock, fan and APU power. |

## FSR4 in this fork

The fork adds one thing, **FSR4 upscaling**, in place of the game's own TAA pass (the game's TAA dispatches are skipped
while it runs). Everything else ps5-mvfg has stays, and was fitted to run with it. Measured on a **base PS5** (GTA VI
01.002.003, HDR, render 1920x1080 → output 2560x1440 unless noted), December 2026.

<p align="center"><img src="docs/readme/fsr4/f7-x3-pickup.jpg" alt="Grabbed on a base PS5 with F7: an orange and yellow pickup with a side stripe parked on a road under palm trees and a blue sky with clouds. The payload's stats bar on top reads FRAME 99.9, REAL 33.3, GEN 66.6, GPU 100 %, UPS FSR4-SOLIZ 1080p to 1440p, OUT HDR 10-BIT. The picture is a frame FSR3 generated, the second of two after a real one" width="100%"></p>
<p align="center"><sub>F7 on a base PS5: FSR4-SOLIZ 1080p → 1440p with FSR3 x3 frame generation, 33.3 real fps + 66.6 generated
= 99.9 on screen. A generated frame, grabbed remotely with the payload's stats bar as shown.</sub></p>

<p align="center"><img src="docs/readme/fsr4/fsr4-vs-taa.jpg" alt="GTA VI on a base PS5, same still frame of a house among trees: the game's own TAA 1080p to 1440p on the left, FSR4-SOLIZ LITE 1080p to 1440p on the right, Sharpness off on both" width="100%"></p>

| Upscaler (Upscaling > Upscaler) | What it is | Cost on the GPU (base PS5) |
|---|---|---|
| ✦ **FSR4-SOLIZ LITE** | A lighter FSR4 model **trained by windystrife** for the base PS5's GPU time and memory: 1080p → 1440p (Quality), 720p → 1440p (Performance), or native AA at 1440p. | ~2.3 ms a frame (1080p → 1440p, F7) |
| ✦ **FSR 4.1.2** | The full-size FSR4 model, for the sharpest picture when there is GPU time to spare. Built when picked, inside the same memory. | ~4.2 ms a frame (1080p → 1440p, F7) |

**Sharper than the game's TAA, foliage most of all.** Same still frame, both 1080p → 1440p, Sharpness off on every shot:
FSR4-SOLIZ LITE keeps up to **1.31x** the edge detail of GAME TAA in the leaves, about 1.1x over the whole picture, and
is sharper in 83–88 % of the busy tiles.

<p align="center"><img src="docs/readme/fsr4/leaves-detail-1.jpg" alt="Zoomed windows of leaves against the sky, a palm, wires and a yard: GAME TAA, FSR4-SOLIZ LITE (detail x1.31, x1.18, x1.14, x1.08 vs GAME TAA) and FSR 4.1.2, all 1080p to 1440p, Sharpness off" width="100%"></p>

<p align="center"><img src="docs/readme/fsr4/leaves-detail-2.jpg" alt="Zoomed windows of leaves on a roof edge, branches against the sky, a deck and a fence: GAME TAA, FSR4-SOLIZ LITE and FSR 4.1.2, all 1080p to 1440p, Sharpness off" width="100%"></p>

<p align="center"><img src="docs/readme/fsr4/zoom-upscalers.jpg" alt="Zoomed crops of signs, wires and a fence: GAME TAA, FSR4-SOLIZ LITE and FSR 4.1.2, all 1080p to 1440p, Sharpness off" width="88%"></p>

**Grabbed on the console while playing** (a real frame with the menu open, taken by the payload itself): FSR4-SOLIZ LITE
1080p → 1440p with FSR3 frame generation, 37 real / 52 total fps, Sharpness MED, Color CINEMA, HDR tonemapped to SDR for
this page.

<p align="center"><img src="docs/readme/fsr4/in-game-shot.jpg" alt="GTA VI on a base PS5: an orange pickup in front of two boats on trailers under big trees, with the in-game menu's Upscaling page open on the right: Upscaler FSR4-SOLIZ, Output 1440P, Render resolution 1080P, 37 real and 15 generated frames, HDR 10-bit" width="100%"></p>

**1440p and 4K output, about 30 fps, a louder fan.** FSR4 runs at both **Output 1440P** and **Output 4K**. At either
one the game itself makes about 30 fps on a base PS5 (33–39 real fps measured; frame generation lifts that to 52–69
shown), and the GPU works flat out. **Turn the fan up** before long sessions: with
[OnionHEN Mod](#recommended-onionhen-mod), *Toolbox → System & Hardware → Fan control → Enable manual fan threshold*,
then lower *Adjust fan threshold* so the fan ramps up sooner.

**More from the console**, grabbed the same way while playing (FSR4-SOLIZ LITE 1080p → 1440p, FSR3 frame generation,
Color CINEMA, HDR tonemapped to SDR). With the menu open and the stats bar on top - the bar is
[OnionHEN Mod](#recommended-onionhen-mod)'s overlay, which ShellUI draws above the game, so it is redrawn onto these
pictures from the texts and colours OnionHEN Mod showed at that moment:

<p align="center"><img src="docs/readme/fsr4/gallery/ui-main-page.jpg" alt="A causeway by the water at sunset with a row of cars, the in-game menu's Main page open: Mode UNLOCK FG 120HZ, Frame gen ON, Generator FSR3, Sharpness MED, Color CINEMA; OnionHEN Mod's stats bar on top" width="49%"> <img src="docs/readme/fsr4/gallery/ui-upscaling-page.jpg" alt="The driver at the wheel inside the car, the in-game menu's Upscaling page open: Upscaler FSR4-SOLIZ, Output 1440P, Render resolution 1080P; OnionHEN Mod's stats bar on top" width="49%"></p>

With the menu closed (OnionHEN Mod's bar stays on top, as on the TV). The last two are frames **generated by FSR3**, not
rendered by the game:

<p align="center"><img src="docs/readme/fsr4/gallery/clean-pickup-sunset.jpg" alt="An orange Vapid pickup beside a black truck at the roadside, trees and a city skyline under a sunset sky; OnionHEN Mod's stats bar on top" width="49%"> <img src="docs/readme/fsr4/gallery/clean-causeway.jpg" alt="A road along the water seen from above, cars heading to a bridge, a power plant and the city in the distance; OnionHEN Mod's stats bar on top" width="49%"></p>
<p align="center"><img src="docs/readme/fsr4/gallery/clean-sunset-generated.jpg" alt="A frame generated by FSR3: cars and a boat on a trailer along the shore, the sun setting behind trees and an overpass; OnionHEN Mod's stats bar on top" width="49%"> <img src="docs/readme/fsr4/gallery/clean-bridge-generated.jpg" alt="A frame generated by FSR3: a line of cars on a shore road by an overpass bridge, sunlight through the trees; OnionHEN Mod's stats bar on top" width="49%"></p>

### Fitted into what ps5-mvfg already has

- **Upscaling page:** FSR4-SOLIZ and FSR 4.1.2 sit in the Upscaler row; Output 1440P / 4K and Render 1440p / 1080p /
  720p change live, and the launch profiles PERF 1080P / PERF 720P start the game at that render.
- **Frame generation:** MOTION or FSR3 runs beside FSR4, one generated frame after each real one in **UNLOCK FG 120HZ**
  or **30→60** (FSR3 block ~1.9–2.4 ms). With Frame gen **ON**, 40 LOCK 120HZ makes no generated frames: two do not
  fit beside FSR4's 4K pairs in the base PS5's memory. **ON X3** and **ON X4** make that room at Output 1440P
  ([below](#multi-frame-generation-on-x3--on-x4)).
- **Sharpness and Color & contrast** run as the last step of the FSR4 pass, before the game's post and tonemap, so the
  HUD keeps its colours: RCAS 0.30 ms, colour +0.05 ms on top.
- **Game TAA under FSR4** (Upscaling page, experimental): SKIP leaves the game's own TAA out on frames FSR4 upscales
  (about 1.4 ms of GPU). Its alpha stays old, and the TAA ghosts briefly when it runs again. Applies at once.
- **Capture rows** on the Upscaling page (*Capture comparison*, *frame gen set*) save the shown
  pictures to `/data/ps5-fg-compare/` for comparisons like the ones on this page.

Memory on a base PS5 is the hard limit: FSR4 holds one 286 MiB reservation for both models, MOTION's pool is 178 MiB, and
the game keeps at least 80 MiB free. All of it is checked at launch; when something would not fit, the FSR4 log says why
and that feature stays off.

<p align="center"><img src="docs/readme/fsr4/menu-upscaling.jpg" alt="Grabbed on the console: the in-game menu's Upscaling page beside an orange Vapid pickup and a black 4x4 at sunset. Upscaler FSR4-SOLIZ, Output 1440P, Render resolution 1080P, Texture detail AUTO, the three capture rows; OnionHEN Mod's stats bar on top" width="88%"></p>

### Multi frame generation: ON X3 / ON X4

The main page's **Frame gen** row is **OFF / ON / ON X3 / ON X4**, read at the next launch. ON is x2 (one generated
frame after each real one); **ON X3** allows up to two, **ON X4** up to three. FSR3 makes the extra frames (Generator
FSR3); MOTION keeps one.

<p align="center"><img src="docs/readme/fsr4/in-game-x3.jpg" alt="Grabbed on a base PS5 with F7: a yellow muscle car and a dark coupe on a causeway over the sea, power lines and clouds. The payload's stats bar on top reads FRAME 101.7, REAL 34.5, GEN 67.2, GPU 100 %, UPS FSR4-SOLIZ 1080p to 1440p, OUT HDR 10-BIT. The picture is a frame FSR3 generated, the second of two after a real one" width="88%"></p>
<p align="center"><sub>ON X3, Multiplier X3, UNLOCK FG 120HZ, FSR3 beside FSR4-SOLIZ 1080p → 1440p on a base PS5: 34.5 real fps
+ 67.2 generated = 101.7 on screen. This is one of the generated frames, grabbed remotely with the stats bar as shown.</sub></p>

- **Output 1440P only.** ON X3 and ON X4 hold Output at 1440P for the whole session: FSR4 leaves its 4K pairs out,
  and that memory carries the extra generated frames. The Output row is greyed at 1440P and says so. **Output 4K is
  x2 only:** pick Frame gen ON and restart the game for 4K with frame generation.
- **UNLOCK FG 120HZ picks the count by the game's own frame rate**, so the screen gets all 120: x2 above 50 fps, x3
  below 46.1, and with ON X4, x4 below 33.3 (back to x3 above 35.3). The limiter follows (60 / 40 / 30 real fps). A
  step down that the game takes straight back (the GPU was the limit) waits 15 s before the next try, doubling up to
  4 min. With ON X4, while the limiter is holding the game (x4 holds it at 30 fps) its own rate cannot be measured, so
  a step down from there is a try made after 60 s at the count; one taken back waits 2 min, doubling up to 16 min.
  **Below x4:** when x4 cannot hold 30 real fps either (its real frames 1 % or more late for ~8 s), the count falls
  back to 30 real + 1 generated, each frame on screen 2 vblanks (an even 60), the limiter still at 30. A try back to
  x4 comes once 30 has held there for 60 s; one that misses 30 again within 20 s waits 2 min, doubling up to 16 min.
  A fixed X4 (Multiplier) stays x4.
  With ON X3 / ON X4 the Mode row's first slot is **40→120**: 40 real + 2 generated, fixed.
- **Multiplier** (main page, live): what UNLOCK FG 120HZ does with the count, with Generator FSR3. **DYNAMIC (BETA)**
  picks it by the frame rate as above (beta: being tested for stability). **X2**, **X3** and **X4** hold it: X3 is 40 real fps + 2 generated, X4 is 30 real + 3 generated, whatever
  the game's own rate (a game slower than that shows fewer than 120). X3 needs Frame gen ON X3 or ON X4, X4 needs ON X4;
  without the layout X4 runs as x3 and both as x2. Picking X3 / X4 with Frame gen ON sets the Frame gen row to
  ON X3 / ON X4 itself (the layout then comes at the next launch). With the Generator row on MOTION (picked,
  even before the relaunch) the row reads X2, greyed: MOTION is x2 only. The generated frames are not free on the GPU (measured on a base
  console at 1440p: about 4.3 ms for x2's one, 6.9 ms for x3's two, 10.1 ms for x4's three, each real frame; table
  below), so a fixed X3 can be the faster choice where DYNAMIC keeps falling to x4.
**Measured on a base PS5 with F7** (12 December 2026; GTA VI 01.002.003, HDR, FSR4-SOLIZ LITE 1080p → 1440p,
UNLOCK FG 120HZ, Generator FSR3, Multiplier fixed; the same spot in the world, the game's idle camera drifting, 270 s
each). GPU times are the payload's own timestamps: wall time on a GPU the game is using too, so they grow in busier
scenes (x3 measured 5.6 ms at a quieter spot).

| Multiplier | Real fps | On screen | FSR3 frame generation, each real frame | Field + optical flow (once) | Each generated frame | FSR4-SOLIZ LITE |
|---|---|---|---|---|---|---|
| X2 | 36.3 | 72.8 | 4.3 ms | 1.6 ms | 2.5 ms | 2.27 ms |
| X3 | 31.6 | 94.2 | 6.9 ms | 1.9 ms | 2.4 ms | 2.30 ms |
| X4 | 29.6 | 118.4 | 10.1 ms | 2.3 ms | 2.5 ms | 2.26 ms |

X2 keeps the most real frames (the game answers the pad fastest); X4 fills the 120 Hz screen evenly (30 real × 4) for
about 10 ms of GPU time each real frame; X3 sits between them, its real frames short of the 40 its limiter allows here.
FSR4 itself at the same spot, 1080p → 1440p: **FSR4-SOLIZ LITE 2.3 ms**, **FSR 4.1.2 4.2 ms** a frame (150 s with X4).

- **Memory:** FSR4's 1440p pairs take 168 MiB and the x3 pool 232 MiB; the game keeps ~148 MiB (measured). The x4 pool
  is ~254 MiB (three outputs, three motion pyramids sharing their full-size level), so the game would keep ~126 MiB
  (estimated from the console's own allocation sizes). Both are checked at launch against the 80 MiB the game must keep.
- **When it does not fit:** ON X4 falls back to x3, then to x2 (Frame gen ON's layout, Output open again). The FSR4
  log's `F5: x4 asked` / `F5: x3 asked` lines say how much was missing, and the Frame gen row's help says so in the
  game. Without FSR3's third generated frame, the x4 layout runs x3.

| Switch in `/data` | What it does |
|---|---|
| `ps5-fg-f4-x3` / `ps5-fg-f4-x4` | ON X3 / ON X4 (the menu writes them; each clears the other), next launch |
| `ps5-fg-x3cap` | live: x3 at the most on the x4 layout, without a relaunch |
| `ps5-fg-f5-pin3` / `ps5-fg-f5-pin4` | live: the Multiplier row's X3 / X4 (X2 is `ps5-fg-f5-nodyn`) |
| `ps5-fg-f5-nodyn` / `ps5-fg-x2` | live: x2 in UNLOCK FG 120HZ, no dynamic count (`ps5-fg-x2` also sets one generated frame at 120 Hz when the session starts) |
| `ps5-fg-f5-copyfirst-off` | live: the x4 layout's present (a block's images copied into free display buffers first, flipped after) back to one image copied and flipped at a time; `ps5-fg-f5-copyfirst` turns it on for x3. If the copier thread does not copy for 2 s, copy first turns itself off for the session (`F5d: copy first OFF for this session` in `ps5-worker.txt`) |

**Status:** x3 has run on a base PS5 (December 2026). **x4 is new in this build and has not run on a console yet**; its
numbers above are estimates. The capture rows do not take x4 blocks (four images is all they hold). The worker log
(`ps5-worker.txt`) has a line for each dynamic change, e.g. `F5c: dynamic: x3 -> x4 (...)`, and
`F5h: dynamic: x4 -> x2 at 30 (...)` for the fallback below x4.

**Coming next:**

- **A fixed 30 → 120 mode** for ON X4 (30 real + 3 generated), beside the dynamic count in UNLOCK FG 120HZ.
- **Lossless Scaling (LSFG) beside FSR4.**

### Recommended: OnionHEN Mod

Run this fork with **[OnionHEN Mod](https://github.com/windystrife/onionhen-mod)**, windystrife's mod of OnionHEN (GPL-3.0,
built on upstream v1.0.0-beta3). Its in-game overlay (*Toolbox → Monitoring & Display → Overlay style*: Compact,
Detailed or FPS only) reads this payload's status file in GTA VI and shows **FG, UPSCALE, FRAME TOTAL / REAL / GEN,
OUTPUT, GPU TIME and PRIMS** next to its own DRAWS, frame pacing (1 % / 0.1 % lows, P99, stutters), temperatures, fan
duty and APU power. Its Toolbox also holds the **fan threshold** that FSR4 at 1440p / 4K wants turned down. Get it from
the repository's latest release, or add its payload manager source:
`https://raw.githubusercontent.com/windystrife/onionhen-mod/main/pldmgr/payloads.json`.

## How it works

<p align="center"><img src="docs/readme/how-it-works.png" alt="The game renders 40 real frames a second; frame generation builds two frames between each pair from the game's motion vectors and depth; the TV shows 120 frames a second" width="100%"></p>

The payload hooks two places in the game: the call that hands each frame to the display, and the upscaler call that
already receives the frame's **motion vectors and depth**. Each time the game finishes a frame, frame generation runs
as part of the game's own GPU work and paces the real and generated frames out evenly at 120 Hz (or 60).

**MOTION** moves both real frames along the game's motion vectors to the in-between moment and uses depth to decide
what is in front. Background that a moving object uncovers comes from the one real frame that shows it. The HUD,
menus and the player's own outline are kept from the real frame, so text stays sharp and nothing trails behind the
player. **FSR3** does the same job with AMD's optical flow, and **LSFG** with Lossless Scaling's, which needs no motion
vectors at all.

## The in-game menu

<p align="center"><img src="docs/readme/menu-pages.png" alt="The in-game menu's four pages in this fork's FSR4 build, drawn by the console's own menu code (native/tools/readme_pictures.py): Main with Mode UNLOCK FG 120HZ, Frame gen ON, Multiplier X2, Generator FSR3; Tuning; Upscaling with FSR4-SOLIZ from 1080p to 1440p; Game patches" width="88%"></p>

Hold **L1 + R1 and click the touchpad** to open it. Up / Down select, Left / Right / Cross change, Circle goes back.
Every change is saved at once and kept for the next launch.

| Page | Rows |
|---|---|
| **Main** | Preset (`AUTO` / `QUALITY` / `PERFORMANCE` / yours), Mode (`40 LOCK 120HZ`, `UNLOCK 120HZ` - `UNLOCK FG 120HZ` while frame generation runs -, `30 LOCK`, `UNLOCK 60HZ`, `OFF (30)`), Frame gen, Multiplier (`DYNAMIC (BETA)` / `X2` / `X3` / `X4`), Generator (`MOTION` / `LSFG` / `FSR3`), Sharpness, Color & contrast |
| **Tuning** | HUD, UI masks, Scene changes, Character guard, LSFG flow scale, LSFG in HDR, Anti-Lag, Fan, Save as preset (a generator's own rows show only while it is picked) |
| **Upscaling** | Upscaler (`OFF` / `GAME TAA` / `FSR4-SOLIZ` / `FSR4`), Output (1440p / 4K), Render resolution, Texture detail, Keep after restart, Graphics menu, Game graphics, Game TAA under FSR4, Capture comparison, Capture frame gen set |
| **Game patches** | Launch resolution, Launch upscale, Overlay, Motion blur, Skip intro logos, Dynamic weather, Story Mode Weather Fix, Field of view, Auto-launch, Your XML patches |

A small banner in the top-right corner says when frame generation starts and when a resolution change is applied.

**Fan** (Tuning, F5f, run on a console): the temperature the console's fan spins up at - `AUTO` (the console's own
curve, 77 °C) or 70 / 65 / 60 / 55 / 50 °C. Lower is cooler and louder. The menu writes `/data/ps5-fg-fan-<C>`; the
auto-launcher (or, without it, the payload while the game runs) writes the threshold to `/dev/icc_fan` every 2 s, as
[OnionHEN Mod](#recommended-onionhen-mod)'s fan control does, and the console's own 77 °C once when it goes back to
`AUTO`. Without such a switch nothing is written. Use one fan control at a time (not this and OnionHEN Mod's together).

**Stats bar** (Game patches > Overlay > `STATS`): [OnionHEN Mod](#recommended-onionhen-mod)'s game monitor bar, in its
colours and layout: FRAME / REAL / GEN fps, CPU temperature and use, GPU temperature, clock and busy share, fan duty, the render
size, draws and primitives a frame, the upscaler, APU power and the output format, centred at the top. It moves to the bottom centre while
OnionHEN Mod's own bar is on at the top (read from its `config.ini`); `/data/ps5-fg-statbar-top` or `-bottom` pins it,
and `/data/ps5-fg-statbar-old` brings back the small overlay in the top-left corner. A warm reading turns amber, a hot
one red.

The GPU's busy share (`GPU 61°C 2230MHz 63%`, FSR4 builds, F5f, not yet checked on a console) comes from the two GPU
timestamps the module already puts in each frame and the CPU's times around them: each frame counts
`min(span, label seen - submit) + FG block` against its whole period, over a second, so the time the GPU waits for the
game (the frame limiter, Anti-Lag, a CPU-bound scene) is left out. It can only read high, never low, for this game's
graphics work; other queues are not counted. No value until a second of frames has the timestamps.

<p align="center"><img src="docs/readme/stats-bar.png" alt="The stats bar, drawn by the payload's own code over a game frame with sample readings: FRAME 49.5, REAL 34.6, GEN 14.9, CPU 66 °C 26 %, GPU 48 °C 2230 MHz, FAN 55 %, RENDER 1920x1080, DRAW 2572, PRIM 1.14M; second row UPS FSR4-SOLIZ 1080p to 1440p, APU 222 W, OUT SDR 8-BIT" width="100%"></p>

## Getting started

**You need:**

- a jailbroken PS5 or PS5 Pro with an ELF loader on port 9021 (kstuff running);
- the game at version 01.002.001;
- your own `Lossless.dll` from Lossless Scaling 3.2.2.0 in `/data/ps5-lsfg/` (Lossless Scaling is a paid app, so it
  is not included: every player needs their own copy);
- if no logs show up in `/data/ps5-framegen-logs/` after a launch, the game cannot reach `/data` on your setup: start
  ShadowMount+ first.

**Install:**

1. Download the latest **[release](https://github.com/Swordpdf/ps5-mvfg/releases/latest)**. Its notes say which file
   to send. For FSR4-SOLIZ / FSR 4.1.2 with x3 / x4 frame generation, take `ps5-fg-f7.elf` (F7) from
   **[this fork's releases](https://github.com/windystrife/ps5-mvfg-fsr4/releases)** instead.
2. Close the game, then send the `.elf` to port 9021. It stays in the background and catches every launch until the
   console restarts.
3. Start the game and load your save. Frame generation starts once you are in the world, and the banner says
   **FRAME GEN ON**.
4. Open the menu with **L1 + R1 + touchpad**. A new install starts on the **AUTO** preset, which picks 40 → 120 on a
   Pro with a 120 Hz screen and 30 → 60 otherwise.

**Updating:** send the new file in place of the old one. Your settings, presets and XML patches are kept.

## Consoles and firmware

Any firmware runs: a firmware without its own row in `native/m2r/fw_profiles.h` gets the generic recipe, and the loader
log says it is untested. What decides whether a console has room is its free memory, not its firmware. On a base PS5
the payload makes the game's GPU block 1 GiB smaller by itself so frame generation fits.

| Console | Reported working |
|---|---|
| **PS5 Pro** | 11.60 · 13.00 · 13.40 · 13.60 |
| **PS5** (fat, slim) | 4.03 · 4.50 · 4.51 · 5.50 · 6.02 · 7.20 · 8.00 · 9.60 · 10.01 · 11.00 · 11.20 · 11.40 · 11.60 · 12.02 · 13.00 · 13.20 · 13.60 |

Our own test console is a PS5 Pro on 13.00. Patched copies of the game (backports, PSSR on or off) run too: every place
the payload writes is checked against the game's own bytes first and skipped if they differ.

## Settings, presets and problems

- **Presets:** `AUTO`, `QUALITY` and `PERFORMANCE` are built in and worked out for your console and screen. Save your
  own from the Tuning page, or write them as text files in `/data/ps5-fg-presets/`:
  ```
  name=Night drive
  mode=40-120          # 40-120 | 60-120 | 30-60 | unlocked | off
  generator=fsr3       # motion | lsfg | fsr3
  sharpness=med        # off | low | med | high
  color=cinema         # off | subtle | vivid | cinema
  ```
- **All settings in one file:** `/data/ps5-fg/settings.txt` lists every switch, grouped, with a few words on each.
  Edit it over FTP if you prefer that to the menu.
- **Your own XML patches:** PS Patch System XML files in `/data/ps5-fg-patches/` (and the PS Patch System's own
  file) show up on the menu's **Your XML patches** page. An entry is applied whole or not at all, and never over the
  mod's own code.
- **With the PS Patch System running:** it writes the entries switched on in its own settings after frame
  generation's code goes into the game's code padding. The payload reads those settings
  (`/data/user/patches/xml_prospero/!_settings.xml`) and keeps its code clear of them. When they leave no room, it
  writes nothing at that launch, so the game plays without frame generation, and the loader log names the entries to
  switch off. If something still writes over the launch hook before the game uses it, the game's own function is put
  back and the game starts without frame generation instead of crashing (issue #2).
- **Game graphics settings:** Upscaling > **Graphics menu** `ON` (next launch) adds the game's own hidden Graphics page
  as the first tab, `Graphics Settings`, of its Settings menu. With `/data/ps5-fg-patch-gfxprobe` (next launch) the payload notes
  the settings as the game runs them in `/data/ps5-framegen-logs/ps5-gfxset.txt`, and each change you make there gets
  a before / after record: real fps, GPU time, draws (`/data/ps5-fg-gfxset-shots`: a screenshot after each). It only
  reads; stand still while changing a row and wait about 10 s.
- **Game graphics (base PS5):** Upscaling > **Game graphics** `ON` (next launch) opens its own pages: a **Graphics
  preset** (`GAME`, `SERIES X`, `SERIES S`, `SERIES S LOW`: the game's own values for those consoles wherever this
  console's are higher) and a value per setting, saved in `/data/ps5-fg-game-graphics.txt` with the same keys as
  kittygasm's `settings.ini`. Every row only goes cheaper than the game’s own value. `SERIES X` also raises two rows
  (tinted shadows, grass distance) once one launch has noted the free memory, and stops raising them by itself
  after two early ends in a row or when memory runs short (`/data/ps5-fg-gfx-up-tripped.txt`; picking `SERIES X` again
  clears it).
  `/data/ps5-fg-patch-gamegfx-full` adds the full list: 99 settings, with the Textures and Post and more pages.
- **Something wrong?** Close the game and send `/data/ps5-fg/report.zip` with your console, firmware and mode. It holds
  the session's logs and your settings, nothing else.

## Built-in game patches

| Patch | What it does | Thanks to |
|---|---|---|
| Frame rate, 120 Hz output | The game's frame step for 40, 60 or unlocked, and 120 Hz output (the Mode row) | illusionyy (the 120 Hz call) |
| Motion blur off | No blur smearing what frame generation interpolates: the setting and the blur's strength. On by default (Motion blur `ON` turns it back on) | leomars32012-cyber, Lilpez, ZiZc3 |
| No vignette, no dark edges | No dark corners at speed or when aiming, no darkening at the screen's edges: frame generation warps that darkening with the world. On by default, no menu row (`/data/ps5-fg-patch-novignette-off`, `-nodarkedges-off`) | ZiZc3, OverkillLabs3 |
| No depth of field, no lens flare | A sharp background and no lens flares from the sun and lights, and GPU time back on a base PS5. On by default, no menu row (`/data/ps5-fg-patch-nodof-off`, `-nolensflare-off`; VI-Patch's No Bloom uses the lens flare's places: one of the two) | ZiZc3 |
| Skip intro logos | Straight to the title screen | ZiZc3 |
| Dynamic weather | Rain, clouds and storms again: the weather picks from all 181 of the game's cycles (experimental) | HSgod, arctco |
| Story Mode Weather Fix | The season follows the story chapter (winter, spring, summer, autumn) instead of winter all game; one weather patch at a time | ZiZc3, TaPiOn-, idarius |
| Field of view | A 10-40 % wider third-person view; first person as shipped | ZiZc3, Kemerd |
| Close game fix | No hang (CE-108255-1) closing the game after a save; on by default | Eizovoid |
| Lighter shadows | Simpler shadows and fog (volumetrics): GPU time for frame generation. On by itself on a base PS5, off on a Pro; no menu row (`/data/ps5-fg-patch-lightgfx-off` leaves it out, `/data/ps5-fg-patch-lightgfx` puts it on a Pro); next launch. While it is on, the Graphics menu's sun shadow and volumetrics rows change nothing | Lilpez (LPZ Framegen), Roospi22 |
| Graphics menu | The game's own hidden Graphics page as the first tab, `Graphics Settings`, of its Settings menu: its video, advanced graphics and graphics settings, named. Off by default, experimental; next launch | OverkillLabs3 (the settings' names), ZiZc3 |
| GPU memory -1 GiB | Room for frame generation on a base PS5, or beside PSSR on a Pro (automatic) | Lilpez (the approach), artjsalina5 |
| PSSR at 35 % | PSSR's own settings tuned for frame generation on a Pro | bsk193 |

## Building

See **[BUILD.md](BUILD.md)**. In short: a Linux or WSL shell (macOS works too), a PS5 payload SDK with its LLVM
toolchain, the Vulkan headers, and your own `Lossless.dll`, which the build reads the LSFG shaders from.

| Folder | What is in it |
|---|---|
| `native/one/` | the one-file payload: launch, game patches, settings |
| `native/auto/` | the auto-launcher that stays resident and arms every launch |
| `native/m3b3/` | the in-game module: frame generation (`mvfg.comp`), FSR3, LSFG, the menu |
| `native/m2r/`, `native/m3b2/` | the launch-time injector, firmware rows, and the loader's shared parts |
| `driver/` | the PS5 Vulkan driver the module links (GPL-3.0, Mihawk-99) |
| `third_party/lsfg-vk/` | the Lossless Scaling frame-generation backend (GPL-3.0, lsfg-vk + Eden Emulator Project) |
| `patches/` | the game patches as a PS Patch System XML file, and the script that builds them in |

**How it works in detail**, what is tied to the game and the firmware, and every switch behind the menu:
**[docs/technical.md](docs/technical.md)**. FSR3: [docs/fsr3.md](docs/fsr3.md).

Not included: `Lossless.dll` (each player needs their own copy), builds, frame captures.

## Contributors

This project is built on its contributors' work. Thank you:

- **[@bsk193](https://github.com/bsk193)**: 11.60 support, the per-firmware profiles, the "PSSR off" patch and the
  firmware probe (#4); the 11.60 Pro pacing fix (#92); PSSR at 35 % with frame generation (#164); the Pro's TAA mode
  with a clean L3 + R3, the status banner, `settings.txt` and `report.zip` (#188).
- **[@hadobedo](https://github.com/hadobedo)**: one ELF for every console and the Auto-launch row (#124), frame-rate
  modes that apply at once (#167, #168), the refresh-rate fix (#166), the HDR format veto (#42), FSR3 priming (#158),
  Keep after restart, sharpening once in HDR (#185), Mode OFF without a copy (#186), no `/data` I/O on the worker
  (#93), and showing that packed HDR output is the correct one.
- **[@arctco](https://github.com/arctco)**: AMD FidelityFX FSR 3.1 frame generation with HUD protection and the
  HUD-safe sharpening and colour pass (#128); exact UI masks, the LSFG head fix, the optical-flow fallback and HDR HUD
  fixes (#153); Anti-Lag and the weather 181-cycle fix (#178); FSR3 quality work and a PC replay of its shaders (#182).
- **[@ljk1291](https://github.com/ljk1291)**: LSFG with 10-bit (HDR) buffers (#29); the live render resolution and
  4K output (#157); the heat-haze fix after a live change (#194) and texture detail that follows the render (#195).
- **[@VibePorter](https://github.com/VibePorter)**: exact UI masks from the game's own UI layer (#138) and UI motion
  for prompts and markers (#163).
- **[@emoose](https://github.com/emoose)**: payloads that name themselves (#110); thin objects in front of the sky
  (#107); the character's double on camera turns (#123); UI masks after a resolution change (#183).
- **[@idarius](https://github.com/idarius)**: the 13.60 Pro row (#21) and its test sessions, frame generation with
  PSSR left on (#36), MOTION's shader optimised (#141), and the stock 13.60 work (#196).
- **[@dr00tb](https://github.com/dr00tb)**: HDR output (#8), the reproducible toolchain (#9), launch diagnostics
  (#10), probe labels (#11), the scrub check (#12), and the PSSR-check research (#7).
- **[@thenayr](https://github.com/thenayr)**: following the game's display buffers across re-registrations (#25),
  HUD boxes only while the minimap or compass is on screen (#27), and 13.60 with the stock game (#26).
- **[@holdmysocks](https://github.com/holdmysocks)**: the runtime PSSR + fallback upscaler hooks (#73), and the
  occlusion and edge rules for motion vectors (#75).
- **[@dilalej](https://github.com/dilalej)**: the host tests and CI (#55, #57-#61), isolated shader builds (#54), the
  test report form (#52), and the auto-launcher judging an OFF session correctly (#71).
- **[@illusionyy](https://github.com/illusionyy)** ([PS Patch System](https://github.com/illusionyy/ps-patch-system)):
  the 120 Hz output call the Mode row makes, and writing into the game one page at a time on 13.60 (#196).
- **[@matteobakalli](https://github.com/matteobakalli)**: the base PS5 12.02 row and the macOS build fixes (#187).
- **[@syedshaazam6-dev](https://github.com/syedshaazam6-dev)**: keeping clear of the PS Patch System's padding
  lines (#161).
- **[@XarquiZ](https://github.com/XarquiZ)**: the macOS toolchain (#51), and base PS5 / 13.60 MOTION-only work and the
  early patcher (#24).
- **[@artjsalina5](https://github.com/artjsalina5)**: the base PS5 11.40 results and docs (#6), the base PS5 row,
  GPU memory -1 GiB and the built-in FPS counter (from #15).
- **[@newHeath](https://github.com/newHeath)**: disocclusion and shadow tuning, the live near plane and render size,
  and the Zen 2 copy (#22).
- **[@unsuns06](https://github.com/unsuns06)**: base PS5 on 5.50 and the vblank fit (#100).
- **[@iliyanpetevpetrov](https://github.com/iliyanpetevpetrov)**: firmware 13.40 and waiting for the hook's result
  (#130).
- **[@JMUtechnologies](https://github.com/JMUtechnologies)** (4.50, #53), **[@Alez36](https://github.com/Alez36)**
  (base PS5 13.60 report, #56), **[@Dreh42](https://github.com/Dreh42)** (base PS5 13.60 memory findings, #5),
  **[@emrankha97](https://github.com/emrankha97)** (13.60 Pro with PSSR, #33) and
  **[@Aznracer](https://github.com/Aznracer)** (13.60 Pro tuning and packed HDR on 13.60, #34; FSR3: subtitles held over warped road, `still_ui`, #145).
- **[@Lilpez](https://github.com/Lilpez)** ([LPZ Framegen](https://github.com/Lilpez/LPZ-Framegen), GPL-3.0): the
  motion-blur-off patch as applied there, the "Lighter shadows" patch sites (its GFX_FIX), the launch-time GPU-memory cut and its base PS5 13.60 results, the Guard
  method behind the character guard, and ideas this project adopted (launcher, crash fallback, in-game menu).
- **[@ZiZc3](https://github.com/ZiZc3)** ([VI-Patch](https://github.com/ZiZc3/VI-Patch), GPL-3.0): the "Skip intro
  logos" patch, the "Field of view" code (VI-Patch's view cave) and the "Story Mode Weather Fix" (VI-Patch's Weather
  fix 3.3 with TaPiOn-'s chapter findings and idarius), "No Vignette", "No Motion Blur" (the blur's strength), "No
  depth of field" and "No lens flare", their bytes as VI-Patch publishes them (ported from Swordpdf/ps5-mvfg TEST 5X,
  4b66bf7 / 50e9470).
- **[@Roospi22](https://github.com/Roospi22)**: the "Lighter shadows and volumetrics" game patch (ps5-mvfg #170, from
  LPZ Framegen's GFX_FIX).
- **OverkillLabs3** (issue 20 of HSgod's unlocker): the names, offsets and defaults of the game's 108 graphics
  settings and of its video settings, which the "Graphics menu" rows and the settings log are named from. The Graphics
  menu itself is ps5-mvfg's (Swordpdf/ps5-mvfg, TEST 5V), ported here; VI-Patch's "Unlock hidden settings" showed which
  function gives the game its text and where the Settings tabs are added (no code included). Also the research and
  patch behind "No dark edges", as VI-Patch publishes it.
- **[@Kemerd](https://github.com/Kemerd)** ([Broadside-RT](https://github.com/Kemerd/Broadside-RT), GPL-3.0): the
  projection filter and widen rule the "Field of view" code is built on.
- **[@HSgod](https://github.com/HSgod)** (GPL-3.0): the "Dynamic weather" patch sites (its weather fix and 181-cycle
  fix; no code included).
- **[@Eizovoid](https://github.com/Eizovoid)**: the "Close game fix" patch.
- **[@leomars32012-cyber](https://github.com/leomars32012-cyber)**: the game-patch sites for motion blur (no code
  included).
- **[@X1NONs](https://github.com/X1NONs)** ([PrefBar](https://github.com/X1NONs/PrefBar), GPL-3.0): how the stats
  overlay reads the console's sensors (no code included).
- **[OnionHEN Mod](https://github.com/windystrife/onionhen-mod)** (GPL-3.0): the stats bar's fields, group colours,
  value formats and row packing, ported from its game monitor bar.
- **Tombons** (Discord): the base PS5 L3 + R3 findings behind the automatic fix there.
- Everyone testing in the Discord: your logs and captures made every release better.

## License

**GPL-3.0-or-later** (see [LICENSE](LICENSE)). The payload links the GPL-3.0 PS5 Vulkan driver in `driver/`
(Copyright (C) 2026 Mihawk-99), so the whole work is GPL-3.0. Menu text: DejaVu Sans
([license](third_party/dejavu-fonts/LICENSE)).
