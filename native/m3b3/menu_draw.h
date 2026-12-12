/* menu_draw.h - the in-game menu's look and its compositing, with no console dependencies: menu.inc runs it on the
 * console, menu_preview.cpp on a PC (the same code, so a preview shows what the TV will).
 *
 * The menu owns a 1024 x 1152 region at the right of the screen, 8 x 9 of the display buffers' 64KB_R_X tiles
 * (128 x 128 texels each, 64 KiB contiguous; a texel's byte offset in its tile is dx(x) ^ dy(y)).
 *   md_render:     draws the menu into a canvas (premultiplied RGBA, 16 bits a channel).
 *   md_convert:    the canvas -> the region in tile order, premultiplied, in the display format: RGBA8 (alpha in the
 *                  top byte) for SDR; packed 2:10:10:10 PQ BT.2020 (1.0 = 203 cd/m2) plus an alpha byte a texel for HDR.
 *   md_copy_frame: a whole frame copied into a display buffer (streaming stores), the region's tiles blended with the
 *                  menu on the way (dst = menu + frame * (1 - alpha)); the display buffer itself is never read.
 * The design follows the approved mock-up (a neon panel: magenta -> violet -> cyan border, glowing selection, pills).
 * Text: DejaVu Sans (menu_font.h, gen_menu_font.py; license third_party/dejavu-fonts/LICENSE). */
#pragma once
#include <immintrin.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "menu_font.h"
/* F4z2 part B: the Series S rows (seriess_rows.h) and the own-choices file's reader / writer, shared with the payload.
 * The same path as gfxset.inc's "../one/seriess_build.h" (one copy of the rows in a build); a flat copy beside this
 * file is the fallback */
#if __has_include("../one/gamegfx_file.h")
#include "../one/gamegfx_file.h"
#else
#include "gamegfx_file.h"
#endif
/* F5f: the Fan row's values and switches, shared with the payload's rewrite loop (native/one/sensors.inc) */
#if __has_include("../one/fan_switch.h")
#include "../one/fan_switch.h"
#else
#include "fan_switch.h"
#endif

#define MD_W 1024
#define MD_H 1152
#define MD_INSET 34
#define MD_RAD 46
#define MD_L (MD_INSET + 54)
#define MD_ROW_H 98
#define MD_Y0 (MD_INSET + 272)
#define MD_TX0 20u /* the region's first tile column (x 2560) */
#define MD_TY0 4u  /* its first tile row (y 512: the panel centred on the 2160 lines) */
#define MD_TW 8u
#define MD_TH 9u
#define MD_TILES (MD_TW * MD_TH)
#define MD_TILE_TEXELS 16384u
#define MD_BUF_TPR 30u /* tiles in a display-buffer row (3840 / 128) */
#ifndef MD_VERSION
#define MD_VERSION "V0.10 TEST 2"
#endif
#ifndef G6_FSR3
#define G6_FSR3 1 /* PC menu_preview.cpp builds without g6_build_config.h */
#endif

/* ---- the items: each one maps to /data/ps5-fg-* switches (menu.inc). Four pages of them - the main page, Tuning,
 * Game patches and Upscaling, each showing only the rows that apply now (md_build_pages) - and one with the players'
 * own XML patches (built at run time, menu.inc). Circle goes back a page, or closes the menu on the main page. ---- */
enum
{
    IT_PRESET, /* the main page */
    IT_MODE,
    IT_GEN,
    IT_RCAS,
    IT_COLOR,
    IT_TUNING,  /* -> the tuning page */
    IT_PATCHES, /* -> the game patches page */
    IT_HUD,     /* tuning */
    IT_UIMASK,  /* the exact UI masks (mvfg.inc): /data/ps5-fg-nouimask, /data/ps5-fg-uimaskdebug */
    IT_SCENE,
    IT_GUARD,
    IT_FLOW,
    IT_LSFGHDR,
    IT_SAVE,    /* "Save as preset" */
    IT_OVERLAY, /* game patches */
    IT_BLUR,
    IT_SKIPINTRO,
    IT_WEATHER, /* "Dynamic weather" (HSgod's weather_fix, next launch) */
    IT_RES,     /* the game's launch render resolution: no row since 2026-12-04 (RENDER RESOLUTION, live) */
    IT_AUTO,    /* the auto-launcher arms the launches (native/auto, #124) */
    IT_XML,     /* -> the players' own XML patches */
    IT_OUTPUT,  /* upscaling: the output resolution (live, GAME TAA) */
    IT_RENDER,  /* upscaling: the render resolution, live */
    IT_UPSCALE, /* the main page: -> the upscaling page */
    IT_UPSCALER, /* upscaling: the upscaler the game uses (MD_UPS_*) */
    IT_ANTILAG,  /* tuning: Anti-Lag 2-style pre-input pacer (/data/ps5-fg-antilag) */
    IT_F4JIT,    /* upscaling, F4 builds only: the sign of FSR4's jitter - both negated (default) / the game's / x / y
                  * (/data/ps5-fg-fsr4-jit-game, -jit-x, -jit-y) */
    IT_F4EXP,    /* upscaling, F4 builds only (F4e): FSR4's exposure moves smoothly (default) / in steps with a history
                  * reset, as up to F4d (/data/ps5-fg-fsr4-exp-step) */
    IT_F4TAA,    /* upscaling, F4 builds only (F4f, experimental): the game's TAA runs under FSR4 (default) / its
                  * dispatches are skipped on frames with FSR4's block (/data/ps5-fg-fsr4-skip-taa; fsr4_f4.inc) */
    IT_F4LUP,    /* game patches, F4 builds only (F4g): the launch render (BALANCED / FAST / PERF 1116P) goes into the
                  * game's own 1440p post chain, so the game's TAA has an upscale step FSR4 can replace
                  * (/data/ps5-fg-launch-upscale, next launch; native/one/patches.inc) */
    IT_F4FG,     /* the main page, F4 builds only (F4i), in the Generator row's place: MOTION frame generation x2 beside
                  * FSR4 (/data/ps5-fg-f4-fg, next launch; fsr4/fsr4_f4.inc f4fg_build) */
    IT_F4K_CMP,  /* upscaling, F4 builds only (F4k): an action row - one shot per upscaler, the camera still
                  * (fsr4/fsr4_f4k.inc; /data/ps5-fg-compare/) */
    IT_F4K_FG,   /* upscaling, F4 builds only (F4k): an action row - a real / generated / real set, Frame gen running */
    IT_F4R_KIT,  /* upscaling, F4 builds only (F4r): an action row - the render-switch test set (fsr4/fsr4_f4k.inc s8.85) */
    IT_TAAMODE,  /* game patches: PS5 Pro, PSSR at 35 % or the game's TAA (/data/ps5-fg-patch-ps5-preset-taa, next launch) */
    IT_ULKEEP,   /* upscaling: the Upscaling picks kept across launches (/data/ps5-fg-upscale-keep, upscale_live.inc) */
    IT_LODBIAS,  /* upscaling: the game's texture LOD bias (lod_bias.inc, /data/ps5-fg-lodbias-auto) */
    IT_FOV,      /* game patches: Field of view (/data/ps5-fg-patch-fov-110 .. -140, next launch) */
    IT_WSTORY,   /* game patches: Story Mode Weather Fix (VI-Patch's Weather fix 3.3: the season follows the story
                  * chapter; /data/ps5-fg-patch-weather-story, next launch; one weather patch at a time with
                  * IT_WEATHER) */
    IT_GFXTAB,   /* upscaling (F4z, from upstream V0.10 TEST 5V): the game's hidden Graphics page as the first tab of its
                  * Settings menu, Graphics Settings (/data/ps5-fg-patch-gfxtab, gfxtab.inc, next launch) */
    IT_GAMEGFX,  /* upscaling (F4z2 part B): an action row -> the Game graphics page (page 5; md_build_gg_pages) */
    IT_FAN,      /* tuning (F5f): the custom fan threshold, AUTO / 70..50 C (/data/ps5-fg-fan-<C>, fan_switch.h; the
                  * payload / auto-launcher writes it to the fan controller, sensors.inc) */
    IT_FGMULT,   /* main, F4 builds (F5g): the generated-frame count in UNLOCK FG 120HZ on the x3 / x4 layout, live -
                  * DYNAMIC (by the frame rate) / X2 (/data/ps5-fg-f5-nodyn) / X3 (-f5-pin3) / X4 (-f5-pin4) */
    IT_COUNT
};
/* the rows' values (a row's last name, past the ones a press steps through, is shown only: switches set by hand that
 * no value stands for - the menu leaves those switches alone until the row is changed) */
enum
{
    MODE_40_120,
    MODE_60_120,
    MODE_30_60,
    MODE_UNLOCKED,
    MODE_OFF,
    MODE_OTHER
};
enum
{
    GEN_MOTION,
    GEN_LSFG,
    GEN_FSR3
};
/* F4s step 4: FSR3's state this session, for the F4 builds' Generator row (fsr4/fsr4_f4s.inc f4s_menu_state) */
enum
{
    F4S_MS_NONE,   /* the row is not FSR3 */
    F4S_MS_WAIT,   /* FSR3 picked: built in a moment (once a session) */
    F4S_MS_WAIT4K, /* FSR3 picked at Output 4K: no room in the kernel to build it */
    F4S_MS_LIVE,   /* FSR3 runs */
    F4S_MS_FAILED, /* the build failed this session */
    F4S_MS_OFF,    /* not this session: /data/ps5-fg-f4s-off, the last build did not finish, no diet store */
    F4S_MS_COUNT
};
enum
{
    HUD_DETECT,
    HUD_ALWAYS,
    HUD_SOFT,
    HUD_OTHER
};
enum
{
    UIM_ON,
    UIM_OFF,
    UIM_SHOW
};
enum
{
    SCENE_REAL,
    SCENE_BLEND,
    SCENE_MIXED
};
enum
{
    GUARD_ON,
    GUARD_OFF
};
enum
{
    BLUR_ON,
    BLUR_OFF
};
enum
{
    OVL_OFF,
    OVL_STATS, /* bit 0: the stats overlay (at once) */
    OVL_GAME,  /* bit 1: the game's own FPS counter (next launch) */
    OVL_BOTH
};
enum
{
    OUT_1440,
    OUT_4K
};
/* the Upscaler row: the upscalers it can show. The first MD_UPS_PICK are the ones a press steps through (each with its
 * switches in menu.inc); the rest are shown only, when the game runs them. A new upscaler: its entry before UPS_PSSR,
 * MD_UPS_PICK + 1, and its switch in menu.inc. */
enum
{
    UPS_OFF,  /* the game's upscaler as shipped: no hook in it (the default) */
    UPS_TAA,  /* the game's own TAA upscaler, with the live render resolution (/data/ps5-fg-upscaler-taa) */
    UPS_FSR4, /* FSR4 fork, F4: GAME TAA's machinery + the student chain over its output (/data/ps5-fg-upscaler-fsr4,
               * fsr4/fsr4_f4.inc); a press reaches it only in a G6_FSR4_F4 build */
    UPS_FSR4FULL, /* F4c: the same with the teacher chain, FSR4-Lite FP16 (/data/ps5-fg-upscaler-fsr4full) */
    UPS_PSSR, /* PSSR, kept on a PS5 Pro (/data/ps5-fg-keep-pssr): shown only */
    UPS_COUNT
};
#ifndef G6_FSR4_F4
#define G6_FSR4_F4 0 /* PC menu_preview.cpp, and every build but the F4 one */
#endif
#define MD_UPS_PICK (G6_FSR4_F4 ? 4 : 2)
/* the names shown (2026-12-05, the owner's): FSR4-SOLIZ is the student, FSR4 the teacher (2026-12-04: FSR4-SOLIZ
 * LITE / FSR 4.1.2; up to F4h they read FSR4 / FSR4 FULL). Display only: the switches (upscaler-fsr4,
 * upscaler-fsr4full), the status file's ups= values and the logs' chain names (S3_*, P5h_*) and wording are unchanged */
static const char *const MD_UPS_NAMES[UPS_COUNT] = {"OFF", "GAME TAA", "FSR4-SOLIZ", "FSR4", "PSSR"};
static const char *const MD_UPS_HELP[UPS_COUNT] = {
    "The game’s upscaler as shipped, nothing changed in it.\nEach launch starts here unless Keep after restart is ON.",
    "The game’s own TAA upscales from the render resolution\nbelow, until the game closes. OFF: native at once.",
    "FSR4-SOLIZ (the small network) over GAME TAA, for\nthe size pairs it has. Any other: GAME TAA shows.",
    "FSR4 (the full network, FP16): more GPU time. Same\npairs as FSR4-SOLIZ. Any other: GAME TAA shows.",
    "PSSR, kept on this PS5 Pro (/data/ps5-fg-keep-pssr).\nShown only: it cannot be changed here."};
/* a Pro's Upscaler row (IT_TAAMODE shown as "Upscaler"): PSSR 35% or GAME TAA, changed at the next launch */
static const char *const MD_UPS_PRO_NEXT_HELP[2] = {
    "PSSR 35% at the next launch: restart the game to apply.\nGAME TAA runs until then.",
    "GAME TAA at the next launch: restart the game to apply.\nPSSR 35% runs until then."};
/* the Render resolution row while a Pro runs PSSR */
static const char *const MD_RENDER_PSSR_PRO_HELP =
    "PSSR 35% renders at its own 1344x756. Pick GAME TAA\nabove (next launch) to change the render resolution.";
/* OFF picked while a lower render runs and the game's reset did not take the launch render back */
static const char *const MD_UPS_STUCK_HELP =
    "OFF at the next launch: the render could not go back\nwhile the game runs. Restart the game to apply.";
static const char *const MD_RENDER_OFF_HELP =
    "Upscaler OFF: the game renders as it launched. Pick\nGAME TAA above to change the render resolution.";
/* 0 main, 1 tuning, 2 game patches, 3 your XML patches, 4 upscaling; F4z2 part B: 5 Game graphics, 6 Shadows,
 * 7 Lighting, 8 Draw distance, 9 Effects and water (MD_GG, md_build_gg_pages); F4z3: 10 Textures, 11 Post and more
 * (the full list: reached only with /data/ps5-fg-patch-gamegfx-full) */
#define MD_PAGES 12
#define MD_MAX_ITEMS 10 /* rows on a page, at most (F4r: the upscaling page's ninth, 72 px a row; the merge of v0.9: the game patches page's tenth in F4 builds, 64 px a row) */
#define MD_MAX_VALS 16
struct md_item
{
    const char *icon, *label;
    int nvals;                     /* the values a press steps through; 0: an action row */
    const char *vals[MD_MAX_VALS]; /* vals[nvals], when set: shown only (see above) */
    const char *help;              /* one or two lines ('\n') */
    bool info = false;             /* an action row that only tells something: no chevron */
    bool greyed = false;           /* shown, not changeable now (help says why) */
};
static const char *const MD_GEN_NAMES[3] = {"MOTION", "LSFG", "FSR3"};
static const md_item MD_IT[IT_COUNT] = {
    {"★", "Preset", 0, {}, ""}, /* values and help from md_state: the built-in presets and the players' own */
#if G6_FSR4_F4 /* F4d: no generated frames in FSR4 builds - the same modes and switches, named for the real frames */
    {"⚡", "Mode", 5, {"40 LOCK 120HZ", "UNLOCK 120HZ", "30 LOCK", "UNLOCK 60HZ", "OFF (30)", "OTHER"}, ""},
#else
    {"⚡", "Mode", 5, {"40→120", "60→120", "30→60", "UNLOCKED", "OFF", "OTHER"}, ""}, /* help: MD_MODE_HELP */
#endif
    {"✦", "Generator", G6_FSR3 ? 3 : 2, {"MOTION", "LSFG", "FSR3"}, ""},  /* help: MD_GEN_HELP */
    {"◈", "Sharpness", 4, {"OFF", "LOW", "MED", "HIGH"},
     "FidelityFX RCAS sharpening on real & generated frames.\nSkips HUD elements. Applies at once (SDR + HDR)."},
    {"☀", "Color & contrast", 4, {"OFF", "SUBTLE", "VIVID", "CINEMA"},
     "Vibrance & highlight-safe contrast in the RCAS pass.\nApplies at once (SDR + HDR; free when RCAS is on)."},
    {"☰", "Tuning", 0, {}, "The HUD, Anti-Lag, scene changes, character guard, LSFG\nsettings - and saving your own preset."},
    {"⚙", "Game patches", 0, {}, "Overlay, blur, intro, weather, view, auto-launch and\nyour own XML patches: no PS Patch System needed."},
    {"▣", "HUD", 3, {"DETECT", "ALWAYS", "SOFT", "OTHER"}, ""}, /* help: MD_HUD_HELP */
    {"▦", "UI masks", 3, {"ON", "OFF", "SHOW"},
     "ON: the game’s own UI layer keeps all HUD and subtitles\nsharp. OFF: the HUD setting above. SHOW tints it."},
    {"✂", "Scene changes", 2, {"REAL", "BLEND", "MIXED"},
     "Menus, pauses and camera cuts: REAL shows the real\nframe, BLEND generates frames across them anyway."},
    {"◉", "Character guard", 2, {"ON", "OFF"},
     "The player from the real frame inside their outline:\nno ghosting around them. MOTION (SDR) and LSFG."},
    {"≋", "LSFG flow scale", 4, {"AUTO", "50%", "75%", "100%"},
     "LSFG’s optical-flow resolution: lower is faster.\nApplies at the next launch."},
    {"☀", "LSFG in HDR", 2, {"OFF", "ON"}, "Lets LSFG run with HDR output.\nExperimental: tested on a base PS5 only."},
    {"✚", "Save as preset", 0, {}, ""}, /* help from md_state */
    {"▤", "Overlay", 4, {"OFF", "STATS", "GAME FPS", "BOTH"},
     "STATS: fps, temperatures, clocks, fan, APU watts (at once).\nGAME FPS: the game’s own counter (next launch)."},
    {"≈", "Motion blur", 2, {"ON", "OFF"}, "OFF (default): no blur smearing the generated frames.\nApplies at the next launch."},
    {"⇥", "Skip intro logos", 2, {"OFF", "ON"},
     "Skips the logo movie at startup (ZiZc3’s patch).\nApplies at the next launch."},
    {"☀", "Dynamic weather", 2, {"OFF", "ON"},
     "Rain, clouds & storms instead of always sunny.\nHSgod’s fix (experimental). At the next launch."},
#if G6_FSR4_F4 /* F4g: two more, render only - the output stays the game's 1440p (patches.inc, launch upscale).
                * The first four keep their places: the switches in /data are theirs */
    {"▦", "Launch resolution", 6,
     {"QUALITY 1440P", "BALANCED 1260P", "FAST 1188P", "PERF 1116P", "PERF 1080P", "PERF 720P"},
     "The game’s launch render: lower is faster. PERF 1080P /\n720P keep a 1440p output (untested). At the next launch."},
#else
    {"▦", "Launch res.", 4, {"QUALITY 1440P", "BALANCED 1260P", "FAST 1188P", "PERF 1116P"},
     "The game’s launch render resolution, upscaled to 4K:\nlower is faster (GPU headroom). At the next launch."},
#endif
    {"⚡", "Auto-launch", 2, {"ON", "OFF"},
     "With the auto-launcher ELF. OFF: launches run without\nframe generation until it is started again."},
    {"◈", "Your XML patches", 0, {},
     "Your own patches in the PS Patch System's XML format,\nfrom /data/ps5-fg-patches/ or its xml_prospero folder."},
    {"▦", "Output", 2, {"1440P", "4K"}, ""}, /* help: MD_OUT_HELP */
    {"◷", "Render resolution", 3, {"1440P", "1080P", "720P"}, /* from the launch render down (md_page_set) */
     "Below the output, the game’s TAA upscales: more fps, a\nsofter picture. Applies at once (a short hitch)."},
    {"▦", "Upscaling", 0, {}, "The game’s upscaler, its output (1440p / 4K) and the\nresolution it renders at."},
    {"✦", "Upscaler", MD_UPS_PICK, {}, ""}, /* values and help: MD_UPS_NAMES / MD_UPS_HELP (md_page_set) */
    {"⚡", "Anti-Lag", 2, {"OFF", "ON"},
     "Paces controller input just before GPU/frame deadlines\n(-11 to -20 ms latency, no FPS drop). Applies at once."},
    {"≋", "FSR4 jitter", 4, {"BOTH FLIPPED", "GAME", "X FLIPPED", "Y FLIPPED"},
     "Test: the jitter’s sign given to both FSR4 upscalers.\nBOTH FLIPPED is the default. GAME: the game’s. At once."},
    {"☀", "FSR4 exposure", 2, {"SMOOTH", "STEP"},
     "SMOOTH: FSR4’s exposure follows the scene, no history\nreset. STEP: resets at each stop (as before). At once."},
    {"⚡", "Game TAA under FSR4", 2, {"RUN", "SKIP"},
     "Test. SKIP: the game’s TAA is not computed under FSR4.\nAlpha stays old; TAA ghosts briefly after. At once."},
    {"▦", "Launch upscale", 2, {"OFF", "TO 1440P"},
     "TO 1440P: 1260P / 1188P / 1116P render into a 1440p\noutput, so FSR4 can run (untested). At the next launch."},
    /* F4i; F5: ON X3; F5d: ON X4; help: MD_F4FG_HELP / MD_F5_X3_HELP / MD_F5_X4_HELP (md_page_set) */
    {"✦", "Frame gen", 4, {"OFF", "ON", "ON X3", "ON X4"}, ""},
    {"◉", "Capture comparison", 0, {}, /* F4k; help: the last run's result once there is one (md_page_set) */
     "Stand still. Shoots each upscaler in turn (~30 s),\nthen restores your pick. Files: /data/ps5-fg-compare."},
    {"◉", "Capture frame gen set", 0, {},
     "Keep moving: after 3 s saves real, generated, real.\nNeeds Frame gen ON this session."},
    {"◉", "Capture render-switch test", 0, {}, /* F4r; help: the last run's result once there is one (md_page_set) */
     "Stand still ~3 min: switches Render and resets the game,\nthen restores your pick. Files: /data/ps5-fg-compare."},
    {"✦", "Upscaler", 2, {"PSSR 35%", "GAME TAA"}, /* a Pro's Upscaler row (md_build_pages) */
     "PSSR 35%: sharpest; small dots can flicker on foliage\nagainst bright sky. GAME TAA: none, softer. Next launch."},
    {"↻", "Keep after restart", 2, {"OFF", "ON"},
     "ON: these picks come back each launch (one short hitch\nonce loaded)."},
    {"◈", "Texture detail", 2, {"OFF", "AUTO"},
     "The game’s own texture LOD bias. AUTO: textures as\nsharp as the render size allows. Applies at once."},
    {"◉", "Field of view", 5, {"OFF", "110 %", "120 %", "130 %", "140 %"},
     "Wider third-person view (ZiZc3’s VI-Patch FOV);\nfirst person as shipped. Applies at the next launch."},
    {"☀", "Story Mode Weather Fix", 2, {"OFF", "ON"},
     "The season follows the story chapter, not winter all\ngame (VI-Patch’s fix). Next launch; Dynamic weather off."},
    {"☰", "Graphics menu", 2, {"OFF", "ON"},
     "The game’s hidden Graphics page as the first tab of its\nSettings menu. Experimental. Applies next launch."},
    {"▦", "Game graphics", 0, {}, /* F4z2 part B: help from md_build_gg_pages (the page's state) */
     "The game’s own graphics settings, each one lower than\nits own value if you like (kittygasm’s keys). Next launch."},
    /* F5f: values k_fan_names (fan_switch.h); AUTO writes nothing unless a threshold was held */
    {"≋", "Fan", FAN_NVALS, {"AUTO", "70°C", "65°C", "60°C", "55°C", "50°C"},
     "Lower: the fan spins up earlier - cooler and louder.\nAUTO: the console’s own, 77 C. Held by launcher/payload."},
    /* F5g: live; X3 / X4 need the x3 / x4 layout (Frame gen ON X3 / ON X4) - without it X4 is x3, and both are x2.
     * F6f: picking X3 / X4 with Frame gen ON (Generator FSR3) raises Frame gen to ON X3 / ON X4 (menu.inc) */
    {"✦", "Multiplier", 4, {"DYNAMIC (BETA)", "X2", "X3", "X4"},
     "UNLOCK FG 120HZ, FSR3. DYNAMIC (beta): by frame rate.\nX3: 40 real fps, X4: 30. X2 / X3 / X4: its layout next launch."},
};
static_assert(FAN_NVALS == 6, "the Fan row's values are k_fan_names");
/* the Render resolution row's values, the highest first: the row starts at the one the game launched with */
static const char *const MD_RENDER_VALS[3] = {"1440P", "1080P", "720P"};
/* the help of the rows whose values differ most: one a value */
#if G6_FSR4_F4 /* F4d: what each mode does with frame generation off (loop_label_inline.inc: gens forced 0) */
static const char *const MD_MODE_HELP[6] = {
    "FSR4 build: no generated frames. 40 real fps; the output\ngoes to 120 Hz at once where the screen offers it.",
    "FSR4 build: no generated frames. No cap, up to 120 fps:\nthe output goes to 120 Hz at once where offered.",
    "FSR4 build: no generated frames. 30 real fps. At once\non a 120 Hz output; else at the next launch.",
    "FSR4 build: no generated frames. No 30 fps cap, at once:\nup to the output’s rate. FPS: Overlay → GAME FPS.",
    "FSR4 build: no generated frames. The game’s own 30 fps.\nThe frame rate: at the next launch.",
    "Your /data switches make a mix no mode stands for.\nLeft / right picks a mode."};
#else
static const char *const MD_MODE_HELP[6] = {
    "40 real fps, 2 generated after each: 120 Hz output.\nA 120 Hz screen. Applies at once.",
    "60 real fps, 1 generated after each: 120 Hz output. A\n120 Hz screen; dips in busy places. Applies at once.",
    "30 real fps, 1 generated after each: 60 on screen.\nAt once on a 120 Hz output; else at the next launch.",
    "No 30 fps cap and no frame generation: real frames\nonly, as fast as the game runs. Applies at once.",
    "No frame generation: the game’s own 30 fps, real\nframes only. The frame rate: at the next launch.",
    "Your /data switches make a mix no mode stands for.\nLeft / right picks a mode."};
#endif
#if G6_FSR4_F4
/* F4l: the Sharpness row in FSR4 builds drives FSR4's own RCAS, the chain's last dispatch (fsr4_f4.inc); the display
 * RCAS (post_rcas.inc) is not built there. Greyed while the upscaler is not FSR4 (md_state.rcas_f4, menu.inc) */
static const char *const MD_RCAS_F4_HELP =
    "FSR4’s own RCAS, as in AMD’s SDK: sharpens the upscaled\npicture before the game’s post and tonemap. At once.";
static const char *const MD_RCAS_F4_OFF_HELP =
    "Sharpens the FSR4 chains’ output only: pick FSR4-SOLIZ\nor FSR4 (Upscaling). GAME TAA is not sharpened here.";
/* F4u: the Color & contrast row in FSR4 builds grades the colour in the same last dispatch (fsr4_f4.inc, scene-linear,
 * before the game's post); the display grade (post_rcas.inc) is not built there. Greyed as Sharpness is */
static const char *const MD_COLOR_F4_HELP =
    "Vibrance & contrast on FSR4’s picture, before the\ngame’s post and tonemap. The HUD keeps its colours.";
static const char *const MD_COLOR_F4_OFF_HELP =
    "Grades the FSR4 chains’ output only: pick FSR4-SOLIZ\nor FSR4 (Upscaling). GAME TAA is not graded here.";
#endif
/* F4i: the Frame gen row's help - [its value][MOTION runs beside FSR4 this session] - and, while it runs, the Mode
 * row's names and help (one generated frame a real frame; none in 40 -> 120: two do not fit beside FSR4) */
/* F6g (owner 12-12): the row reads OFF / ON - its value keeps the layout (1 ON, 2 ON X3, 3 ON X4: the switches, the
 * help below; the Multiplier row raises it for FSR3, menu.inc) and every ON value shows what runs now: [f4fg_mult] */
static const char *const MD_F4FG_ON_NAMES[5] = {"ON", "ON", "ON X2", "ON X3", "ON X4"};
/* a press: OFF from any ON; from OFF, ON at the layout it had (last_on 1..3), else 1 */
static inline int md_f4fg_press(int cur, int last_on)
{
    return cur >= 1 ? 0 : last_on >= 1 && last_on <= 3 ? last_on : 1;
}
/* the layout the Multiplier row asks for (menu.inc menu_write_switches, the next launch): with Frame gen ON (f4fg 1..3)
 * and Generator FSR3 - X4 (mult 3) ON X4; X3 (2) at least ON X3 (ON X4 can run x3); F6g: X2 (1) plain ON (the x2
 * layout: Output 4K's pairs back) unless Mode 40->120, which runs on the x3 layout; DYNAMIC (0) leaves it. MOTION
 * (the row greyed at X2) and OFF leave it too */
static inline int md_f4fg_layout(int f4fg, bool fsr3, int mult, bool mode_40_120)
{
    if (f4fg < 1 || f4fg > 3 || !fsr3)
        return f4fg;
    if (mult == 3)
        return 3;
    if (mult == 2)
        return f4fg < 2 ? 2 : f4fg;
    if (mult == 1 && !mode_40_120)
        return 1;
    return f4fg;
}
static const char *const MD_F4FG_HELP[2][2] = {
    {"MOTION frame generation beside FSR4, 30→60. ON: at the\nnext launch, with PERF 1080P / PERF 720P.",
     "OFF at the next launch: real frames only then.\nIt runs this session until the game closes."},
    {"ON at the next launch (PERF 1080P / PERF 720P). If\nit cannot fit beside FSR4, the FSR4 log says why.",
     "MOTION beside FSR4: one generated frame after each\nreal one (Mode 30→60 or UNLOCK FG). OFF: next launch."}};
/* F4j: slot 1 (MODE_60_120) is UNLOCK FG 120HZ - no cap, 1 generated after each real frame, its phase following the
 * real frame rate (loop_label_inline.inc f4j_sample, mvfg.inc pc.t0) */
static const char *const MD_MODE_FG_NAMES[6] = {"40 LOCK 120HZ", "UNLOCK FG 120HZ", "30→60", "UNLOCK 60HZ", "OFF (30)",
                                                "OTHER"};
static const char *const MD_MODE_FG_HELP[6] = {
    "No generated frames: two do not fit beside FSR4.\n40 real fps; 120 Hz at once where the screen offers it.",
    "No cap, up to 60 real fps, 1 generated after each.\nThe generated frame is timed to the real frame rate.",
    "30 real fps, 1 generated after each: 60 on screen.\nThe pair for FSR4. Applies at once.",
    "No generated frames at a 60 Hz output. With Frame gen:\nMode UNLOCK FG 120HZ. No 30 fps cap, at once.",
    "No generated frames. The game’s own 30 fps.\nThe frame rate: at the next launch.",
    "Your /data switches make a mix no mode stands for.\nLeft / right picks a mode."};
/* F5 (THIET-KE-F5-X3-FSR3.md S6): the Frame gen row at ON X3 (/data/ps5-fg-f4-x3, next launch) - [the x3 layout runs
 * this session] - and, while it runs, the Mode row's first slot: upstream's 40→120 (40 real + 2 generated), by FSR3.
 * Without x3 that slot keeps its name 40 LOCK 120HZ: the lock at 40 on a 120 Hz screen, no generated frames */
static const char *const MD_F5_X3_HELP[2] = {
    "x3 at the next launch: UNLOCK 120HZ picks x2 or x3 by the\nframe rate (FSR3), 40→120 is x3. Output stays 1440P.",
    "x3 runs (Generator FSR3): UNLOCK 120HZ picks x2 or x3 by\nthe frame rate, 40→120 is x3. Output stays 1440P."};
static const char *const MD_F5_MODE_NAME = "40→120";
static const char *const MD_F5_MODE_HELP =
    "40 real fps, 2 generated after each (Generator FSR3):\n120 Hz output. With MOTION: 40 real fps, none generated.";
/* F5d (THIET-KE-F5D-X4.md S7): the Frame gen row at ON X4 (/data/ps5-fg-f4-x4, next launch; it clears ON X3's switch
 * and ON X3 clears it) - [0] at the next launch; [1] the x4 layout runs this session; [2] ON X4 was there at this
 * launch and did not fit in memory (x3, else x2 runs: the FSR4 log's "F5: x4 asked" line says how much was missing);
 * [3] Output 4K runs now - x2 only there (the owner's rule, 12-11): ON X4 holds Output at 1440P from the next launch.
 * While x4 runs, the Mode row's UNLOCK slot: x2, x3 or x4 by the frame rate (f5_dyn_step with n_max 4, FSR3); its
 * 40→120 slot stays x3 */
static const char *const MD_F5_X4_HELP[4] = {
    "x4 at the next launch: UNLOCK 120HZ picks x2, x3 or\nx4 by the frame rate (FSR3). Output stays 1440P.",
    "x4 runs (Generator FSR3): UNLOCK 120HZ picks x2, x3\nor x4 by the frame rate, 40→120 is x3. Output 1440P.",
    "x4 did not fit in memory this launch: x3 or x2 runs\n(the FSR4 log says why). It tries again next launch.",
    "Output 4K is x2 only. ON X4 holds Output at 1440P\nfrom the next launch: then x2, x3 or x4 (UNLOCK 120HZ)."};
static const char *const MD_F5_X4_UNLOCK_HELP =
    "x2, x3 or x4 by the frame rate (Generator FSR3): 60,\n40 or 30 real fps + 1, 2 or 3; 30 + 1 if x4 is late.";
static const char *const MD_GEN_HELP[3] = {
    "The game’s own motion vectors: the sharpest picture.\nThe character guard (Tuning) keeps the player clean.",
    "Lossless Scaling’s frame generation: the cleanest HUD\nand menus. Its flow scale (Tuning) sets its cost.",
    "AMD FidelityFX FSR 3.1 frame generation: sharp, and\nnative in HDR."};
#if G6_FSR4_F4
/* F4s step 4: the Generator row in FSR4 builds - MOTION / FSR3 beside FSR4 (no LSFG there yet), live. [F4S_MS_*] for
 * FSR3 picked; MOTION's own; LSFG set by hand; Frame gen not running (greyed) */
static const char *const MD_GEN_F4_FSR3_HELP[F4S_MS_COUNT] = {
    "AMD FidelityFX FSR 3.1: optical flow + interpolation,\nthe lighter generator beside FSR4. Live.",
    "FSR3 starts in a moment: built once a session, Frame\ngen pauses ~2 s for it. MOTION until then.",
    "FSR3: pick it at Output 1440P once, or restart (no\nroom to build it at 4K). MOTION until then.",
    "AMD FidelityFX FSR 3.1: optical flow + interpolation,\nthe lighter generator beside FSR4. Live.",
    "FSR3 could not start this session (the FSR4 log says\nwhy). MOTION runs; it tries at the next launch.",
    "FSR3 is off this session (/data/ps5-fg-f4s-off, or\nits last build did not finish). MOTION runs."};
static const char *const MD_GEN_F4_MOTION_HELP =
    "MOTION: the game’s motion vectors. FSR3: AMD FSR 3.1\noptical flow + interpolation, lighter. Live.";
static const char *const MD_GEN_F4_LSFG_HELP =
    "LSFG is not in the FSR4 build: MOTION runs.\nLeft / right picks MOTION or FSR3.";
static const char *const MD_GEN_F4_OFF_HELP =
    "Frame gen does not run this session (Frame gen row).\nThe generator is picked while it runs.";
/* F6f: the Multiplier row while the Generator row is on MOTION (x2 only) */
static const char *const MD_FGMULT_X2_HELP =
    "MOTION is x2 only: 1 generated after each real frame.\nPick Generator FSR3 for DYNAMIC / X3 / X4.";
#endif
static const char *const MD_HUD_HELP[4] = {
    "The minimap and HUD from the real frame while they\nare seen, their rectangles kept sharp.",
    "The minimap and HUD boxes always from the real frame.\nBest in HDR, where seeing them is harder.",
    "As DETECT, but the HUD rectangles are generated with\nthe rest instead of taken from the real frame.",
    "ALWAYS with generated HUD rectangles (set in /data).\nLeft / right picks one of the three."};

/* the Output row's help: [the value][the output the game runs at now: as chosen, or the other one]; live, through the
 * game's reset (upscale_live.inc) */
static const char *const MD_OUT_HELP[2][2] = {
    {"The game’s own 2560x1440, at the render size below.\nApplies at once (the game resets: a short hitch).",
     "Back to 1440p at the game’s next reset (a moment).\nStays at 4K if the game cannot reset now."},
#if G6_FSR4_F4 /* F4: 1440 into 4K too (upscale_live.inc, UL_4K_KEEP_IS_1080) */
    {"The game’s TAA upscales to 3840x2160 from the render\nbelow. 1440P in: the most memory, may crash.",
     "4K at the game’s next reset (a moment), from the\nrender below. 1440P in: the most memory."}};
#else
    {"The game’s TAA upscales to 3840x2160 from 1080p or\n720p below. Applies at once. Costs GPU time.",
     "4K at the game’s next reset (a moment). The render\ngoes to 1080p. Costs GPU time."}};
#endif
/* the Output row greyed: Upscaler OFF */
static const char *const MD_OUT_OFF_HELP =
    "The game’s own 1440p, no upscaling.\nPick GAME TAA for 4K.";
/* ... the game did not launch at its own 1440p (a launch size set by hand), or its upscaler is not hooked */
#if G6_FSR4_F4 /* F4j: the output is live at every launch profile, except with Frame gen asked at launch */
static const char *const MD_OUT_NOLIVE_HELP =
    "Frame gen is ON this launch: the output stays 1440p.\n4K: Frame gen OFF (main page), then restart the game.";
#else
static const char *const MD_OUT_NOLIVE_HELP =
    "4K output needs the game’s own 1440p launch:\nrestart the game (the menu set it back to 1440p).";
#endif
/* F5 / F5d (THIET-KE-F5D-X4.md 2): the x3 or x4 layout runs (Frame gen ON X3 / ON X4; FSR4 builds only - md_state.f5_x3
 * is never set elsewhere) - FSR4 holds its 1440p pairs only, the Output row is greyed at 1440P this session. Output 4K
 * is x2 only: Frame gen ON (x2) opens it again at the next launch, OFF is not needed (MD_OUT_NOLIVE_HELP's way) */
static const char *const MD_OUT_X34_HELP =
    "Frame gen x3 / x4 runs: Output stays 1440P. 4K is\nx2 only: Frame gen ON (main page), then restart.";
/* ... PSSR runs */
static const char *const MD_OUT_PSSR_HELP = "PSSR upscales to the game’s own output.\nShown only.";
/* F4n (THIET-KE-F4N-4K-FG.md): the Output row while Frame gen asked at launch can give way to 4K - [0] at 1440P (MOTION
 * runs, 4K not picked), [1] 4K picked (MOTION stopping); F4q (THIET-KE-F4Q-4K-FG-KIT.md 4.7): [2] 4K waits for the
 * kernel (the gate's WAITK, or the store given and the kernel short), [3] the staged route of a launch with no upscale
 * step, [4] its render step did not come */
static const char *const MD_OUT_YIELD_HELP[5] = {
    "4K here stops Frame gen until the next launch: its\nmemory goes to FSR4’s 4K. 1440P keeps Frame gen.",
    "Stopping Frame gen for 4K (a few seconds), then the\ngame resets to 3840x2160. Frame gen: next launch.",
    "4K waits for free memory (64 MiB for the game’s\nreset). It opens by itself; 1440P cancels.",
    "4K in 3 steps: Render 1080P, Output 4K, then\nRender back to 1440P. About 15 s.",
    "The render step for 4K did not come. Output stays\n1440P; pick 4K again to retry."};
/* ... and the Frame gen row once Output 4K took its memory */
static const char *const MD_F4FG_YIELD_HELP =
    "Stopped this session: Output 4K took its memory.\nStill ON: it runs again at the next launch.";

/* what the pages are built from */
struct md_state
{
    int v[IT_COUNT]; /* the values; v[IT_PRESET] indexes preset_names */
    bool hdr;
    int npresets;                          /* the presets a press steps through */
    const char *preset_names[MD_MAX_VALS]; /* [npresets]: the shown-only name (CUSTOM / STOCK) */
    const char *preset_help, *save_help;
    int out_now; /* the output the game runs at (OUT_*), -1: not known */
    int render_top; /* the Render resolution row: its first value (MD_RENDER_VALS), the launch render; -1 no row */
    bool render_off; /* the Render resolution row greyed: Upscaler OFF */
    bool out_off;    /* the Output row greyed: Upscaler OFF, or no live output */
    bool ups_stuck;  /* Upscaler OFF picked, but the hook stays in until the next launch (upscale_live.inc) */
    bool ups_greyed; /* the Upscaler row can change nothing (no live upscaler, or another launch render) */
    bool pro;        /* a PS5 Pro: its Upscaler row is PSSR 35% / GAME TAA (next launch) while one of them runs */
    bool pro_taa;    /* this launch runs the Pro's TAA mode: live control of the game's TAA is on by itself */
    /* when set (menu.inc, with what runs now): the Upscaler and Render rows' help, the greyed Output row's help */
    const char *ups_help = nullptr, *render_help = nullptr, *out_off_help = nullptr;
    bool f4fg_now = false; /* F4i: MOTION runs beside FSR4 this session (menu.inc: g_f4fg_on) */
    bool f5_x3 = false;    /* F5: and on the x3 layout (menu.inc: g_f5_x3) - the Mode row's first slot is 40→120 */
    bool f5_x4 = false;    /* F5d: and on the x4 layout (menu.inc: g_f5_x4; f5_x3 is true with it) */
    bool f5_x4_short = false; /* F5d: ON X4 was there at this launch and did not fit (menu.inc: g_f5_x4_asked) */
    int f4fg_mult = 0; /* F6g: the frames on screen a real one makes now - 2, 3 or 4 (menu.inc, as the status line's
                        * gens + 1); 0: no generated frames now */
    int out_yield = 0;       /* F4n: g_f4n_yield (0 none, 1 can give way to 4K, 2 stopping, 3 done, 4 waits: F4q) */
    int out_gate = 0;        /* F4q: g_f4q_gate (0 idle, 1 the render step, 2 waits for the kernel, 3 open) */
    bool out_step_fail = false; /* F4q: the render step did not come (Output went back to 1440P) */
    bool f4fg_yield = false; /* F4n: Frame gen stopped this session for Output 4K (its row still ON) */
    const char *f4k_help = nullptr, *f4k_fg_help = nullptr; /* F4k: the rows' last result (menu.inc g_f4k_last) */
    const char *f4r_help = nullptr;                        /* F4r: the render-switch test's last result */
    bool rcas_f4 = false; /* F4l: the upscaler is FSR4 (either): the Sharpness row drives the chain's RCAS */
    int f4s_gen = 0;      /* F4s step 4: FSR3's state for the Generator row (F4S_MS_*, fsr4/fsr4_f4s.inc) */
};
/* pages 0-2 and 4: the rows that apply now (md_build_pages), with the item each one is (page 3 is built in menu.inc) */
static md_item g_md_rows[MD_PAGES][MD_MAX_ITEMS];
static int g_md_rowid[MD_PAGES][MD_MAX_ITEMS];
static volatile int g_md_rcount[MD_PAGES] = {};
/* page 3, the players' own XML patches: rows built at run time from the list the payload writes at launch (menu.inc
 * mx_build_rows; menu_preview.cpp fills samples). Every vals[] slot always points at a string. */
static md_item g_md_xitems[MD_MAX_ITEMS];
static volatile int g_md_xcount = 0;

static void md_page_set(int page, const int *ids, int n, const md_state &s)
{
    for (int i = 0; i < n && i < MD_MAX_ITEMS; i++)
    {
        const int id = ids[i];
        md_item it = MD_IT[id];
        const int v = s.v[id];
        if (id == IT_PRESET)
        {
            it.nvals = s.npresets;
            for (int j = 0; j < MD_MAX_VALS; j++)
                it.vals[j] = j <= s.npresets && s.preset_names[j] ? s.preset_names[j] : "";
            it.help = s.preset_help ? s.preset_help : "";
        }
        else if (id == IT_MODE)
        {
            it.help = MD_MODE_HELP[v >= 0 && v <= MODE_OTHER ? v : 0];
            if (s.f4fg_now) /* F4i */
            {
                it.help = MD_MODE_FG_HELP[v >= 0 && v <= MODE_OTHER ? v : 0];
                for (int j = 0; j < 6; j++)
                    it.vals[j] = MD_MODE_FG_NAMES[j];
                if (s.f5_x3) /* F5: two generated frames fit - the slot is upstream's 40→120 again */
                {
                    it.vals[MODE_40_120] = MD_F5_MODE_NAME;
                    if (v == MODE_40_120)
                        it.help = MD_F5_MODE_HELP;
                }
                if (s.f5_x4 && v == MODE_60_120) /* F5d: UNLOCK picks x2 / x3 / x4 */
                    it.help = MD_F5_X4_UNLOCK_HELP;
            }
        }
        else if (id == IT_F4FG)
        {
            /* F6g: ON, ON X3 and ON X4 all read as what runs now (OFF stays OFF) */
            for (int j = 1; j < it.nvals && j < MD_MAX_VALS; j++)
                it.vals[j] = MD_F4FG_ON_NAMES[s.f4fg_mult >= 0 && s.f4fg_mult <= 4 ? s.f4fg_mult : 0];
            it.help = s.f4fg_yield ? MD_F4FG_YIELD_HELP
                      : v == 3    ? MD_F5_X4_HELP[s.f5_x4                ? 1 /* F5d: ON X4 runs */
                                                   : s.f5_x4_short        ? 2 /* ...did not fit this launch */
                                                   : s.out_now == OUT_4K ? 3 /* ...Output 4K: x2 only */
                                                                          : 0]
                      : v == 2 ? MD_F5_X3_HELP[s.f5_x3 && !s.f5_x4 ? 1 : 0] /* F5: ON X3 (x4 runs: the next launch's) */
                               : MD_F4FG_HELP[v == 1 ? 1 : 0][s.f4fg_now ? 1 : 0];
        }
        else if (id == IT_F4K_CMP && s.f4k_help)
            it.help = s.f4k_help;
        else if (id == IT_F4R_KIT) /* F4r */
        {
            it.greyed = s.render_top < 0; /* no Render row this launch: nothing to switch */
            if (s.f4r_help)
                it.help = s.f4r_help;
        }
        else if (id == IT_F4K_FG)
        {
            it.greyed = !s.f4fg_now; /* MOTION does not run this session */
            if (s.f4k_fg_help)
                it.help = s.f4k_fg_help;
        }
#if G6_FSR4_F4
        else if (id == IT_RCAS) /* F4l */
        {
            it.help = s.rcas_f4 ? MD_RCAS_F4_HELP : MD_RCAS_F4_OFF_HELP;
            it.greyed = !s.rcas_f4;
        }
        else if (id == IT_COLOR) /* F4u: the same footing as Sharpness */
        {
            it.help = s.rcas_f4 ? MD_COLOR_F4_HELP : MD_COLOR_F4_OFF_HELP;
            it.greyed = !s.rcas_f4;
        }
#endif
#if G6_FSR4_F4
        else if (id == IT_GEN) /* F4s step 4: MOTION / FSR3 beside FSR4 (menu.inc steps over LSFG) */
        {
            it.greyed = !s.f4fg_now;
            it.help = !s.f4fg_now    ? MD_GEN_F4_OFF_HELP
                      : v == GEN_FSR3 ? MD_GEN_F4_FSR3_HELP[s.f4s_gen >= 0 && s.f4s_gen < F4S_MS_COUNT ? s.f4s_gen : 0]
                      : v == GEN_LSFG ? MD_GEN_F4_LSFG_HELP
                                      : MD_GEN_F4_MOTION_HELP;
        }
        /* F6f (owner 12-12): DYNAMIC / X3 / X4 are FSR3's, so every value reads X2, greyed, while the Generator row is
         * on MOTION - a pick for the next launch too */
        else if (id == IT_FGMULT && s.v[IT_GEN] != GEN_FSR3)
        {
            it.greyed = true;
            for (int j = 0; j < it.nvals && j < MD_MAX_VALS; j++)
                it.vals[j] = "X2";
            it.help = MD_FGMULT_X2_HELP;
        }
#else
        else if (id == IT_GEN)
            it.help = MD_GEN_HELP[v >= 0 && v <= GEN_FSR3 ? v : 0];
#endif
        else if (id == IT_HUD)
            it.help = MD_HUD_HELP[v >= 0 && v <= HUD_OTHER ? v : 0];
        else if (id == IT_SAVE)
            it.help = s.save_help ? s.save_help : "";
        else if (id == IT_OUTPUT)
        {
            const int o = v == OUT_4K ? OUT_4K : OUT_1440;
            it.help = MD_OUT_HELP[o][s.out_now >= 0 && s.out_now != o];
            if (s.f5_x3 && s.out_off_help != MD_OUT_PSSR_HELP) /* F5 / F5d: x3 / x4 run with Output 1440P only */
                it.greyed = true, it.help = MD_OUT_X34_HELP;
            else if (s.out_off)
                it.greyed = true, it.help = s.out_off_help ? s.out_off_help : MD_OUT_OFF_HELP;
            else if (o == OUT_4K && (s.out_gate == 2 || s.out_yield == 4)) /* F4q: waits for the kernel */
                it.help = MD_OUT_YIELD_HELP[2];
            else if (o == OUT_4K && s.out_gate == 1) /* F4q: the staged route's render step */
                it.help = MD_OUT_YIELD_HELP[3];
            else if (o == OUT_1440 && s.out_step_fail)
                it.help = MD_OUT_YIELD_HELP[4];
            else if (s.out_yield == 1 && o == OUT_1440) /* F4n: MOTION runs and would give way */
                it.help = MD_OUT_YIELD_HELP[0];
            else if ((s.out_yield == 1 || s.out_yield == 2) && o == OUT_4K)
                it.help = MD_OUT_YIELD_HELP[1];
        }
        else if (id == IT_RENDER)
        {
            const int top = s.render_top > 0 && s.render_top < 3 ? s.render_top : 0;
            it.nvals = 3 - top;
            for (int j = 0; j < MD_MAX_VALS; j++)
                it.vals[j] = j < it.nvals ? MD_RENDER_VALS[top + j] : nullptr;
            if (s.render_off)
                it.greyed = true, it.help = s.pro && s.v[IT_UPSCALER] == UPS_PSSR ? MD_RENDER_PSSR_PRO_HELP : MD_RENDER_OFF_HELP;
            else if (s.render_help)
                it.help = s.render_help;
        }
        else if (id == IT_UPSCALER) /* the ones past MD_UPS_PICK: shown only */
        {
            for (int j = 0; j < MD_MAX_VALS; j++)
                it.vals[j] = j < UPS_COUNT ? MD_UPS_NAMES[j] : nullptr;
            it.help = s.ups_help                  ? s.ups_help
                      : v == UPS_OFF && s.ups_stuck ? MD_UPS_STUCK_HELP
                                                    : MD_UPS_HELP[v >= 0 && v < UPS_COUNT ? v : UPS_OFF];
            if (s.ups_greyed)
                it.greyed = true;
            if (v == UPS_PSSR) /* PSSR kept by hand: shown, not changeable here */
                it.greyed = true;
        }
        else if (id == IT_TAAMODE) /* a Pro's Upscaler row: what runs now, or what the next launch runs */
        {
            const int now = s.pro_taa ? 1 : 0, pick = v == 1 ? 1 : 0;
            if (pick != now)
                it.help = MD_UPS_PRO_NEXT_HELP[pick];
            else if (pick == 1 && s.ups_help)
                it.help = s.ups_help; /* GAME TAA: the sizes it runs at now */
        }
        g_md_rows[page][i] = it;
        g_md_rowid[page][i] = id;
    }
    g_md_rcount[page] = n < MD_MAX_ITEMS ? n : MD_MAX_ITEMS;
}
/* the four pages from the values: rows that do not apply now are left out (the character guard runs with MOTION and
 * LSFG in SDR, LSFG's rows show with LSFG, "LSFG in HDR" in HDR only) */
static void md_build_pages(const md_state &s)
{
#if G6_FSR4_F4
    /* F4i: an FSR4 build's Frame gen row (MOTION beside FSR4, next launch); F4s step 4: the Generator row under it -
     * MOTION / FSR3, live */
    /* F5g: the Multiplier row under Frame gen - ten rows (MD_MAX_ITEMS) */
    static const int MAIN[] = {IT_PRESET, IT_MODE,   IT_F4FG,    IT_FGMULT, IT_GEN,
                               IT_RCAS,   IT_COLOR,  IT_TUNING,  IT_UPSCALE, IT_PATCHES};
    /* F4 builds keep the Launch resolution row and its launch upscale (F4g) under it - v0.9's main dropped the row
     * (below); FSR4's launch pairs need it until a live render switch is known clean (F4r). Ten rows (MD_MAX_ITEMS) */
    static const int PATCHES[] = {IT_RES,     IT_F4LUP,  IT_OVERLAY, IT_BLUR, IT_SKIPINTRO,
                                  IT_WEATHER, IT_WSTORY, IT_FOV,     IT_AUTO, IT_XML};
#else
    static const int MAIN[] = {IT_PRESET, IT_MODE, IT_GEN, IT_RCAS, IT_COLOR, IT_TUNING, IT_UPSCALE, IT_PATCHES};
    /* no Launch resolution row (2026-12-04): the game launches at its own size and RENDER RESOLUTION (Upscaling)
     * picks the render live - live changes only go down from the launch size, so a lower launch only took sizes
     * away. /data/ps5-fg-profile-balanced / -fast / -perf set by hand still work (patches.inc); the menu clears them
     * when it writes the settings. */
    static const int PATCHES[] = {IT_OVERLAY, IT_BLUR, IT_SKIPINTRO, IT_WEATHER, IT_WSTORY, IT_FOV, IT_AUTO, IT_XML};
#endif
    const int npatches = (int)(sizeof(PATCHES) / sizeof(PATCHES[0]));
    /* F4s step 4: an FSR4 build has no LSFG - LSFG set by hand runs MOTION there, and its rows stay away */
    const int gen = G6_FSR4_F4 && s.v[IT_GEN] == GEN_LSFG ? GEN_MOTION : s.v[IT_GEN];
    int tuning[MD_MAX_ITEMS], n = 0;
    tuning[n++] = IT_HUD;
    if (gen != GEN_LSFG || s.hdr) /* MOTION, FSR3 and LSFG in HDR read the exact UI masks */
        tuning[n++] = IT_UIMASK;
    tuning[n++] = IT_SCENE;
    if (gen == GEN_LSFG || (gen == GEN_MOTION && !s.hdr))
        tuning[n++] = IT_GUARD;
    if (gen == GEN_LSFG)
        tuning[n++] = IT_FLOW;
    if (gen == GEN_LSFG && s.hdr)
        tuning[n++] = IT_LSFGHDR;
    tuning[n++] = IT_ANTILAG;
    tuning[n++] = IT_FAN; /* F5f: at most 9 rows here (LSFG in HDR: 8 before it) */
    tuning[n++] = IT_SAVE;
    md_page_set(0, MAIN, (int)(sizeof(MAIN) / sizeof(MAIN[0])), s);
    md_page_set(1, tuning, n, s);
    md_page_set(2, PATCHES, npatches, s);
    /* no Render resolution row without the live render resolution in this session (another upscaler, or the hook
     * could not go in) */
    /* the Upscaling page: one Upscaler row. A Pro running PSSR 35% or the TAA mode: PSSR 35% / GAME TAA, next launch
     * (IT_TAAMODE); otherwise the main's OFF / GAME TAA, live. Every row is shown; one that cannot change now is
     * greyed with the reason (md_page_set) */
    int up[MD_MAX_ITEMS], m = 0;
    up[m++] = s.pro && (s.pro_taa || s.v[IT_UPSCALER] == UPS_PSSR) ? IT_TAAMODE : IT_UPSCALER;
    up[m++] = IT_OUTPUT;
    if (s.render_top >= 0)
        up[m++] = IT_RENDER, up[m++] = IT_LODBIAS; /* #195: texture detail, with the live render only */
    up[m++] = IT_ULKEEP;
    up[m++] = IT_GFXTAB; /* F4z: the game's Graphics page in its Settings menu (next launch) */
    up[m++] = IT_GAMEGFX; /* F4z2 part B: -> the Game graphics page (7 + 3 = 10 rows at most here) */
    /* F4k: the comparison capture's action rows. The F4c / F4e test rows (FSR4 jitter, FSR4 exposure) left the page at
     * the merge of v0.9 to make room for Texture detail and Keep after restart: their defaults stay, and their switches
     * (/data/ps5-fg-fsr4-jit-*, -exp-step) work. F5e (owner, 2026-12-11): Game TAA under FSR4 (F4f, RUN / SKIP,
     * /data/ps5-fg-fsr4-skip-taa) is back on the page so its state shows; it takes the place of F4r's render-switch
     * test row (IT_F4R_KIT, a three-minute developer capture: the page holds MD_MAX_ITEMS rows) */
    if (G6_FSR4_F4 && m + 3 <= MD_MAX_ITEMS)
        up[m++] = IT_F4TAA, up[m++] = IT_F4K_CMP, up[m++] = IT_F4K_FG;
    md_page_set(4, up, m, s);
}
/* the row an item is on (-1: not on that page now) */
static inline int md_row_of(int page, int id)
{
    for (int i = 0; page >= 0 && page < MD_PAGES && page != 3 && i < g_md_rcount[page]; i++)
        if (g_md_rowid[page][i] == id)
            return i;
    return -1;
}

/* ---- F4z2 part B: the Game graphics pages (ps5-fsr4-lite THIET-KE-F4Z2-SERIES-S.md v2 B5; critique 2 M1, M5, M6,
 * n8-n12). Page 5: Game graphics OFF / ON (/data/ps5-fg-patch-gamegfx), Graphics preset GAME / SERIES S / SERIES S LOW
 * (patch-seriess / patch-seriess-low), the four pages, Reset own choices. Pages 6-9: a row for each member of
 * seriess_rows.h on that page; its choices are PRESET (no own line: the preset's value, or the game's with no preset),
 * GAME (an own line at the game's own value: kept whatever the preset) and the row's values below the game's - lower
 * only (owner decision 6; the sun shadow's one choice is MEDIUM, the cheapest: C1). Nothing here reads the console:
 * menu.inc fills md_gg (the switches, the piece's words, the game's values from gfxset.inc's ss_game, the current values
 * from the settings manager) and keeps the own choices; menu_test.cpp drives every state. Help: two lines, each within
 * MD_W - 2 * MD_L = 848 px of MF_HELP (the help draws two). ---- */
static float md_text_w(int font, const char *s, float sp); /* below */
#define MD_GG 5
#define MD_GG_NPAGES 7 /* F4z3 (THIET-KE-F4Z3 7.1): page 5 and its six pages (10, 11: the full list) */
#define MD_GG_NSUB 6
#define MD_GG_NSUB_V2 4 /* the pages without the full list */
static const char *const MD_GG_TITLES[MD_GG_NPAGES] = {"GAME GRAPHICS", "SHADOWS",  "LIGHTING",     "DRAW DISTANCE",
                                                       "EFFECTS AND WATER", "TEXTURES", "POST AND MORE"};
static const char *const MD_GG_SUBS[MD_GG_NSUB] = {"Shadows", "Lighting", "Draw distance", "Effects and water",
                                                   "Textures", "Post and more"};
static const char *const MD_GG_ICONS[MD_GG_NPAGES] = {"▦", "☀", "✦", "⇥", "≈", "▦", "≈"};
#define MD_GG_NPRESETS 4
static const char *const MD_GG_PRESETS[MD_GG_NPRESETS] = {"GAME", "SERIES X", "SERIES S", "SERIES S LOW"};
/* the preset row's index -> seriess.inc's level and SERIES X (the files: patch-seriesx / -seriess / -seriess-low) */
static inline int md_gg_level(int preset)
{
    return preset == 2 ? 1 : preset == 3 ? 2 : 0;
}
enum
{
    MD_GG_ID_ON = 1000, /* page 5's rows in g_md_rowid */
    MD_GG_ID_PRESET,
    MD_GG_ID_SUB, /* + 0..5: opens page 6 + k */
    MD_GG_ID_RESET = MD_GG_ID_SUB + MD_GG_NSUB, /* 1008 (F4z3: SUB + 4 would be the Textures row) */
    MD_GG_ID_BIT = 1100, /* + bit: a member's row on pages 6-11 */
};
/* what the page knows, by priority (md_gg_state) */
enum
{
    MD_GG_S_OFF,     /* /data/ps5-fg-patch-seriess-off */
    MD_GG_S_GGOFF,   /* Game graphics OFF */
    MD_GG_S_PRO,     /* a PS5 Pro (or a console not known) without patch-seriess-pro: nothing is written */
    MD_GG_S_BIG,     /* the file is over GG_MAX_BYTES: not used, not written */
    MD_GG_S_SKIPPED, /* a switch was on as this launch started, but the piece is not in (critique 2 M6.3) */
    MD_GG_S_NEXT,    /* turned on in this session: the piece goes in at the next launch */
    MD_GG_S_RUNS0,   /* in, but the game's start-up has not passed it: nothing read */
    MD_GG_S_NORMAL,
};
/* read twice a second by the worker (menu.inc mgg_poll), compared whole: zero it before filling */
struct md_gg_live
{
    bool off;   /* /data/ps5-fg-patch-seriess-off */
    bool allow; /* a base PS5, or /data/ps5-fg-patch-seriess-pro (seriess.inc ss_wanted) */
    bool installed; /* [SS_SLOT_ROWS] == SS_ROWS_MAGIC or SS3_ROWS_MAGIC */
    int ver;        /* F4z3: 2 the 45-row piece, 3 the 99-row one (the full list) */
    bool tab_ok;    /* [SS_SLOT_TAB] in the data padding and readable (M11): tab_kind / tab_val are this launch's */
    uint32_t runs;  /* [SS_SLOT_RUNS] */
    ss_bits mask;   /* [SS_SLOT_MASK] / F4z3 [SS3_MASK]: the bits written */
    ss_bits game_known, now_known;
    uint8_t tab_kind[SS3_NROWS]; /* by bit: this launch's row (kind = op * 2 + bool) */
    uint32_t tab_val[SS3_NROWS];
    uint32_t game[SS3_NROWS]; /* the game's own value (ss_game: the first pass's OLD; M1) */
    uint32_t now[SS3_NROWS];  /* [SS_SLOT_MGR] + gfx_off: what runs now (L13) */
};
struct md_gg
{
    bool on;    /* the menu's Game graphics row (patch-gamegfx) */
    int preset; /* the menu's Graphics preset row: 0 GAME, 1 SERIES X, 2 SERIES S, 3 SERIES S LOW */
    ss_bits pick_set; /* the own choices, as the menu writes the file */
    uint32_t pick[SS3_NROWS];
    /* F4z3, as this launch started: the full list (patch-gamegfx + patch-gamegfx-full), its tier B rows
     * (test-gamegfx-untested), the fuse's leave (no tripped file, a baseline), Motion blur / lens flares off */
    bool full, untested, up_ok, noblur, nolensflare;
    /* as this launch started (menu.inc, before the menu writes anything) */
    bool on_start;  /* gamegfx */
    bool any_start; /* gamegfx, seriess or seriess-low, without -off: the piece should be in */
    bool lightgfx;  /* Lighter shadows at this launch (patches.inc's rule): two rows held */
    bool gfxtab;    /* the game's Graphics Settings tab at this launch (patch-gfxtab) */
    bool keytest;   /* /data/ps5-fg-test-preset-key-s: every row only notes (seriess.inc n4) */
    ss_bits skip;   /* /data/ps5-fg-seriess-skip.txt's bits */
    bool file_big;  /* /data/ps5-fg-game-graphics.txt over GG_MAX_BYTES */
    md_gg_live live;
};
/* what the pad needs of a row of pages 5-9 (menu.inc gg_pad) */
struct md_gg_row
{
    int bit;                   /* pages 6-9: the member's bit; -1 on page 5 */
    int nopt;                  /* the choices a press steps through */
    uint32_t opt[MD_MAX_VALS]; /* choice k's value; k = 0 is PRESET (no own line) */
};
static md_gg_row g_md_ggr[MD_GG_NPAGES][MD_MAX_ITEMS];
static int g_md_gg_val[MD_PAGES][MD_MAX_ITEMS]; /* the value each row of pages 5-11 shows (menu.inc's md_view.vals) */
static char g_md_gg_vtxt[SS3_NROWS][SS_MAX_CHOICES][16]; /* the choices in capitals ("LOW", "0.5") */
static char g_md_gg_help[2][MD_GG_NPAGES * MD_MAX_ITEMS][224]; /* two sets: the menu thread may still draw the last one */
static int g_md_gg_hset = 0;

static const char *const MD_GG_OFF_HELP = "OFF (/data/ps5-fg-patch-seriess-off).\nRemove that file to use this page (next launch).";
static const char *const MD_GG_GGOFF_HELP = "Turn Game graphics ON and start the game again:\nthe game’s values are read as it starts.";
static const char *const MD_GG_RUNS0_HELP =
    "The game’s start-up did not pass the hook this launch:\nnothing read, nothing changed (ps5-gfxset.txt).";
static const char *const MD_GG_PRO_LINE = "A Pro keeps the game’s values (patch-seriess-pro).";
static const char *const MD_GG_BIG_LINE = "Over 32 KiB: /data/ps5-fg-game-graphics.txt not used.";
static const char *const MD_GG_SKIPPED_LINE = "Not installed at this launch: see ps5-fg-loader.txt";
static const char *const MD_GG_NEXT_LINE = "ON from the next launch.";
static const char *const MD_GG_ON_HELP[8] = {
    "", /* MD_GG_S_OFF: MD_GG_OFF_HELP */
    "OFF: the game keeps its own values. ON: they are read\nas it starts; the four pages below lower them. Next launch.",
    "ON, but a PS5 Pro keeps the game’s values:\n/data/ps5-fg-patch-seriess-pro allows changes.",
    "ON, but /data/ps5-fg-game-graphics.txt is over\n32 KiB: not used, not written. Make it shorter.",
    "Not installed at this launch: see ps5-fg-loader.txt\n(/data/ps5-framegen-logs). Tried again next launch.",
    "ON from the next launch: the game’s values are read\nas it starts; the four pages below lower them.",
    "", /* MD_GG_S_RUNS0: MD_GG_RUNS0_HELP */
    "ON: the game’s values were read as it started (Game:\non each row). Your choices: /data/ps5-fg-game-graphics.txt."};
/* F4z3 (6): with the full list the two "four pages" sentences say "the pages" */
static const char *const MD_GG_ON_HELP_FULL1 =
    "OFF: the game keeps its own values. ON: they are read\nas it starts; the pages below lower them. Next launch.";
static const char *const MD_GG_ON_HELP_FULL5 =
    "ON from the next launch: the game’s values are read\nas it starts; the pages below lower them.";
static const char *const MD_GG_PRESET_HELP[MD_GG_NPRESETS] = {
    "GAME: the game’s own PS5 values. SERIES X / S: its Xbox\nvalues where this console’s are higher. Next launch.",
    "The game’s own Xbox Series X values: 10 rows lower,\n2 raised (with the fuse). Applies at the next launch.",
    "The game’s own Xbox Series S values wherever this\nconsole’s are higher. Applies at the next launch.",
    "One step under Series S: shorter draw distance, simpler\nshadows and effects. Applies at the next launch."};
static const char *const MD_GG_PRESET_X_OFF_HELP =
    "SERIES X: its 2 raised rows are off (the fuse tripped\nor no baseline yet): only its 10 lower rows apply.";
static const char *const MD_GG_PRESET_PRO_HELP = "A PS5 Pro keeps the game’s values:\n/data/ps5-fg-patch-seriess-pro allows changes.";
/* a row's second line */
static const char *const MD_GG_L2_NEXT = "Applies at the next launch.";
static const char *const MD_GG_L2_CHILD = "Applies at the next launch. Not proven on this console.";
static const char *const MD_GG_L2_TAB = "Next launch here; at once in the game’s Graphics tab.";
static const char *const MD_GG_L2_SUN = "MEDIUM is the cheapest (1280); LOW is 1536.";
static const char *const MD_GG_L2_KEPT = "Kept: the game’s own value is already lower.";
static const char *const MD_GG_L2_BACK = "The game changed it back; again at the next launch.";
static const char *const MD_GG_L2_LOWEST = "The game’s own value is already the lowest.";
static const char *const MD_GG_L2_NOTYET = "Not offered yet: not measured on a PS5.";
static const char *const MD_GG_L2_HELD = "/data/ps5-fg-patch-lightgfx-off lets this row work.";
/* F4z3 (7.2 / 7.3) */
static const char *const MD_GG_L2_LOWER = "Lower only. From the next launch.";
static const char *const MD_GG_L2_LENS = "A higher number is a smaller lens flare buffer.";
static const char *const MD_GG_L2_UNTESTED = "Untested: no reader of this setting found in the PS5 game.";
static const char *const MD_GG_L2_LOWEST_UP = "The game’s own value is already the cheapest.";
static const char *const MD_GG_L2_KEPT_UP = "Kept: the game’s own value is already cheaper.";
static const char *const MD_GG_L2_V2 = "The full list starts at the next launch.";
static const char *const MD_GG_L2_NOBLUR = "Motion blur is OFF (its patch): this row does nothing.";
static const char *const MD_GG_L2_NOLENS = "Lens flares are OFF (their patch): this row does nothing.";
/* the flags of the next launch's plan (seriess.inc: the same files) */
static inline unsigned md_gg_flags(const md_gg &g)
{
    return (g.full ? SS_F_FULL : 0u) | (g.full && g.untested ? SS_F_UNTESTED : 0u) | (g.up_ok ? SS_F_UP_OK : 0u);
}
/* a row the pages show and the menu writes: manual, its tier on (the full list's pages only with it) */
static inline bool md_gg_row_shown(const md_gg &g, const ss_row *r)
{
    return r->page >= 1 && r->page <= MD_GG_NSUB && (r->page <= MD_GG_NSUB_V2 || g.full) &&
           (r->bit < SS_NROWS ? true : ss_row_offered(r, md_gg_flags(g) & (SS_F_FULL | SS_F_UNTESTED)) != 0);
}

static int md_gg_state(const md_gg &g)
{
    if (g.live.off)
        return MD_GG_S_OFF;
    if (!g.on)
        return MD_GG_S_GGOFF;
    if (!g.live.allow)
        return MD_GG_S_PRO;
    if (g.file_big)
        return MD_GG_S_BIG;
    if (!g.live.installed)
        return g.any_start ? MD_GG_S_SKIPPED : MD_GG_S_NEXT;
    if (!g.live.runs)
        return MD_GG_S_RUNS0;
    return MD_GG_S_NORMAL;
}
static int md_gg_bit_of(const char *name)
{
    for (int i = 0; i < SS3_NROWS; i++)
        if (strcmp(k_ss_rows[i].name, name) == 0)
            return k_ss_rows[i].bit;
    return -1;
}
/* the rows the game's Graphics Settings tab does not have (gfxtab.inc: gfxrows.json's titled rows are every page row but these) */
static bool md_gg_in_tab(int bit) /* F4z3: the full list's rows are not in the tab either */
{
    if (bit < 0 || bit >= SS_NROWS)
        return false;
    return bit != md_gg_bit_of("SsroSampleCount") && bit != md_gg_bit_of("SmallCullThreshold") &&
           bit != md_gg_bit_of("ImposterQuality");
}
static bool md_gg_known(const ss_bits &known, int bit)
{
    return bit >= 0 && bit < 128 && ss_bit_get(&known, (unsigned)bit);
}
/* a value as the help says it: LOW..ULTRA, OFF / ON, a choice of the row, else the number */
static void md_gg_vname(char *b, size_t n, const ss_row *r, uint32_t v)
{
    static const char *const Q[4] = {"LOW", "MEDIUM", "HIGH", "ULTRA"};
    const char *c = gg_choice_text(r, v);
    if (r->type == SS_T_QUALITY && v <= 3)
        snprintf(b, n, "%s", Q[v]);
    else if (r->type == SS_T_BOOL && v <= 1)
        snprintf(b, n, "%s", v ? "ON" : "OFF");
    else if (c)
    {
        size_t k = 0;
        for (; c[k] && k + 1 < n; k++)
            b[k] = c[k] >= 'a' && c[k] <= 'z' ? (char)(c[k] - 32) : c[k];
        b[k] = 0;
    }
    else if (r->type == SS_T_FLOAT)
    {
        float f;
        memcpy(&f, &v, 4);
        snprintf(b, n, "%g", (double)f);
    }
    else
        snprintf(b, n, "%u", v);
}
/* the choices a row offers (names[] / vals[], [0] = PRESET): GAME when the game's value is one of the row's, then
 * each value below it (lower only; non-negative floats compare as their bits); the sun shadow: MEDIUM unless the
 * game's is MEDIUM. The game's value not known: every choice (M1); outside the row's range: none. *lower: a value
 * below the game's is offered. */
static int md_gg_options(const md_gg &g, const ss_row *r, const char **names, uint32_t *vals, bool *lower)
{
    int n = 0;
    names[n] = "PRESET", vals[n++] = 0;
    *lower = false;
    if (!r->manual)
        return n;
    const bool gk = md_gg_known(g.live.game_known, r->bit);
    const uint32_t gv = gk ? g.live.game[r->bit] : 0;
    if (gk && gv > r->max)
        return n;
    const bool sun = (r->kind >> 1) == SS_OP_SET; /* its own line sets MEDIUM: GAME cannot be written (C1) */
    if (gk && !sun && gg_choice_text(r, gv))
        names[n] = "GAME", vals[n++] = gv;
    for (int c = 0; c < r->nchoices && c < SS_MAX_CHOICES && n < MD_MAX_VALS - 1; c++)
    {
        const uint32_t cv = r->choice_val[c];
        /* F4z3 (7.2): a "dir up" row (a higher number is cheaper) offers the values above the game's */
        const bool take = !gk ? true : sun ? cv != gv : r->dir_up ? cv > gv : cv < gv;
        if (!take)
            continue;
        names[n] = g_md_gg_vtxt[r->bit][c], vals[n++] = cv;
        *lower = *lower || gk;
    }
    return n;
}
/* the plan of the next launch for a row (the switches and own choices as the menu has them now) */
static uint8_t md_gg_plan(const md_gg &g, const ss_row *r, uint32_t *v)
{
    ss_own own[SS3_NROWS];
    int n = 0;
    for (int b = 0; g.on && b < SS3_NROWS; b++)
        if (ss_bit_get(&g.pick_set, (unsigned)b))
            own[n].bit = (uint8_t)b, own[n].value = g.pick[b], n++;
    return ss_row_plan_ex(r, md_gg_level(g.preset), g.preset == 1, md_gg_flags(g), own, n, &g.skip,
                          g.live.allow && !g.keytest, v);
}
/* a member's row: its item, the pad's data, the value shown, and its help into h */
static void md_gg_member(const md_gg &g, int state, const ss_row *r, md_item &it, md_gg_row &gr, int &val, char *h,
                         size_t hn)
{
    const char *names[MD_MAX_VALS];
    uint32_t vals[MD_MAX_VALS];
    bool lower = false;
    const int n = md_gg_options(g, r, names, vals, &lower);
    it = md_item{};
    it.icon = MD_GG_ICONS[r->page];
    it.label = r->label;
    it.nvals = n;
    for (int j = 0; j < MD_MAX_VALS; j++)
        it.vals[j] = j < n ? names[j] : "";
    gr.bit = r->bit, gr.nopt = n;
    for (int j = 0; j < MD_MAX_VALS; j++)
        gr.opt[j] = j < n ? vals[j] : 0;
    val = 0;
    if (ss_bit_get(&g.pick_set, r->bit))
    {
        val = n; /* shown only: a value the row does not offer now (the file's, at or above the game's) */
        for (int j = 1; j < n; j++)
            if (vals[j] == g.pick[r->bit])
                val = j;
        if (val == n)
        {
            const char *c = nullptr;
            for (int k = 0; k < r->nchoices && k < SS_MAX_CHOICES; k++)
                if (r->choice_val[k] == g.pick[r->bit])
                    c = g_md_gg_vtxt[r->bit][k];
            it.vals[n] = c ? c : "?";
        }
    }
    /* line 1: the game's value and the current one - the first form that fits 848 px (a value far outside its
     * range prints as a long number) */
    const bool gk = md_gg_known(g.live.game_known, r->bit), nk = md_gg_known(g.live.now_known, r->bit);
    char gv[24] = "", nv[24] = "", l1[112] = "", held[48] = "";
    if (gk)
        md_gg_vname(gv, sizeof(gv), r, g.live.game[r->bit]);
    if (nk)
        md_gg_vname(nv, sizeof(nv), r, g.live.now[r->bit]);
    const int held_medium = md_gg_bit_of("DirectionalShadowQuality"), held_low = md_gg_bit_of("VolumetricsLightingQuality");
    const bool is_held = g.lightgfx && (r->bit == held_medium || r->bit == held_low); /* L11 */
    if (is_held)
        snprintf(held, sizeof(held), " Held at %s by Lighter shadows.", r->bit == held_medium ? "MEDIUM" : "LOW");
    for (int form = 0; form < 3; form++)
    {
        if (form == 0 && nk)
            snprintf(l1, sizeof(l1), "Game: %s. Now: %s.%s", gk ? gv : "not known yet", nv, held);
        else if (form <= 1)
            snprintf(l1, sizeof(l1), "Game: %s.%s", gk ? gv : "not known yet", held);
        else
            snprintf(l1, sizeof(l1), "%s", is_held ? held + 1 : "Game: ?");
        if (md_text_w(MF_HELP, l1, 0.f) <= (float)(MD_W - 2 * MD_L))
            break;
    }
    const char *full = nullptr, *l2 = nullptr;
    char l2b[96];
    if (state == MD_GG_S_OFF)
        it.greyed = true, full = MD_GG_OFF_HELP;
    else if (state == MD_GG_S_GGOFF)
        it.greyed = true, full = MD_GG_GGOFF_HELP;
    else if (state == MD_GG_S_PRO)
        it.greyed = true, l2 = MD_GG_PRO_LINE;
    else if (state == MD_GG_S_BIG)
        it.greyed = true, l2 = MD_GG_BIG_LINE;
    else if (!r->manual) /* small_cull_threshold (N12) */
        it.greyed = true, l2 = MD_GG_L2_NOTYET;
    else if (r->bit >= SS_NROWS && g.live.installed && g.live.ver == 2) /* F4z3 (7.2): the 45-row piece runs */
        it.greyed = true, l2 = MD_GG_L2_V2;
    else if (g.noblur && (r->bit == (uint8_t)md_gg_bit_of("MotionBlurLimit") || r->bit == (uint8_t)md_gg_bit_of("MotionBlurScale")))
        it.greyed = true, l2 = MD_GG_L2_NOBLUR;
    else if (g.nolensflare && r->bit == (uint8_t)md_gg_bit_of("LensFlaresScreenResDivExponent"))
        it.greyed = true, l2 = MD_GG_L2_NOLENS;
    else if (is_held) /* L11: the renderer reads the constants */
        it.greyed = true, l2 = MD_GG_L2_HELD;
    else if (state == MD_GG_S_SKIPPED)
        l2 = MD_GG_SKIPPED_LINE;
    else if (state == MD_GG_S_NEXT)
        l2 = MD_GG_NEXT_LINE;
    else if (state == MD_GG_S_RUNS0)
        full = MD_GG_RUNS0_HELP;
    else if (gk && g.live.game[r->bit] > r->max) /* n10: the piece leaves it alone */
    {
        it.greyed = true;
        snprintf(l2b, sizeof(l2b), "The game’s value %u is outside %s: left alone.", g.live.game[r->bit],
                 r->type == SS_T_QUALITY ? "0..3" : r->type == SS_T_BOOL ? "0..1" : "its range");
        l2 = l2b;
    }
    else if (gk && !lower)
        it.greyed = true, l2 = r->dir_up ? MD_GG_L2_LOWEST_UP : MD_GG_L2_LOWEST;
    else
    {
        /* M6.2: this launch's row against the next launch's; then what the piece did with it */
        uint32_t wv;
        const uint8_t wk = md_gg_plan(g, r, &wv), wop = (uint8_t)(wk >> 1);
        const uint8_t lop = (uint8_t)(g.live.tab_kind[r->bit] >> 1);
        const uint32_t lv = g.live.tab_val[r->bit];
        const bool written = ss_bit_get(&g.live.mask, r->bit);
        const bool lrow = !g.live.tab_ok || r->bit < (g.live.ver == 3 ? SS3_NROWS : SS_NROWS); /* in this launch's table */
        if (g.live.tab_ok && lrow && (lop != (wop ? wop : SS_OP_NOTE) || (wop > SS_OP_NOTE && lv != wv)))
            l2 = MD_GG_L2_NEXT;
        else if (wop == SS_OP_RAISE && !written && gk && wv < g.live.game[r->bit])
            l2 = MD_GG_L2_KEPT_UP; /* a "dir up" choice at or below the game's own: nothing to raise */
        else if (wop > SS_OP_NOTE && wop != SS_OP_RAISE && !written && gk && wv > g.live.game[r->bit])
            l2 = MD_GG_L2_KEPT; /* a choice at or above the game's own: nothing to lower */
        else if (wop > SS_OP_NOTE && written && nk &&
                 !(wop == SS_OP_LOWER ? g.live.now[r->bit] <= wv : wop == SS_OP_RAISE ? g.live.now[r->bit] >= wv
                   : wop == SS_OP_SET ? g.live.now[r->bit] == wv : true))
            l2 = MD_GG_L2_BACK;
    }
    if (!full && !l2) /* nothing to say about this row: what a change does */
    {
        const ss_row *pr = r->parent != SS_NO_BIT ? ss_row_by_bit(r->parent) : nullptr;
        if ((r->kind >> 1) == SS_OP_SET)
            l2 = MD_GG_L2_SUN;
        else if (r->tier == SS_TIER_B) /* F4z3 (7.3) */
            l2 = MD_GG_L2_UNTESTED;
        else if (r->bit == (uint8_t)md_gg_bit_of("LensFlaresScreenResDivExponent"))
            l2 = MD_GG_L2_LENS;
        else if (r->page > MD_GG_NSUB_V2)
            l2 = MD_GG_L2_LOWER;
        else if (g.gfxtab && md_gg_in_tab(r->bit))
            l2 = MD_GG_L2_TAB;
        else if (pr && md_gg_known(g.live.game_known, pr->bit) && g.live.game[pr->bit] != 4u) /* M5 */
            l2 = MD_GG_L2_CHILD;
        else
            l2 = MD_GG_L2_NEXT;
    }
    if (full)
        snprintf(h, hn, "%s", full);
    else
        snprintf(h, hn, "%s\n%s", l1, l2);
}
/* pages 5-9 from what the page knows (menu.inc: under the pad lock, like md_build_pages) */
static void md_build_gg_pages(const md_gg &g)
{
    static bool texts = false;
    if (!texts) /* the choices in capitals, once */
    {
        for (int i = 0; i < SS3_NROWS; i++)
            for (int c = 0; c < k_ss_rows[i].nchoices && c < SS_MAX_CHOICES; c++)
            {
                const char *s = k_ss_rows[i].choice[c];
                char *d = g_md_gg_vtxt[k_ss_rows[i].bit][c];
                size_t k = 0;
                for (; s && s[k] && k + 1 < sizeof(g_md_gg_vtxt[0][0]); k++)
                    d[k] = s[k] >= 'a' && s[k] <= 'z' ? (char)(s[k] - 32) : s[k];
                d[k] = 0;
            }
        texts = true;
    }
    g_md_gg_hset ^= 1;
    char(*const hb)[224] = g_md_gg_help[g_md_gg_hset];
    const int state = md_gg_state(g);
    const size_t HN = sizeof(g_md_gg_help[0][0]);
    /* pages 6-11 first: page 5's rows count their own choices */
    int own_on[MD_GG_NSUB] = {}, rows_on[MD_GG_NSUB] = {}, written_on[MD_GG_NSUB] = {};
    for (int sp = 1; sp <= MD_GG_NSUB; sp++)
    {
        const int page = MD_GG + sp;
        int n = 0;
        for (int i = 0; i < SS3_NROWS && n < MD_MAX_ITEMS; i++)
        {
            const ss_row *r = &k_ss_rows[i];
            if (r->page != sp || !md_gg_row_shown(g, r))
                continue;
            md_gg_member(g, state, r, g_md_rows[page][n], g_md_ggr[sp][n], g_md_gg_val[page][n],
                         hb[sp * MD_MAX_ITEMS + n], HN);
            g_md_rows[page][n].help = hb[sp * MD_MAX_ITEMS + n];
            g_md_rowid[page][n] = MD_GG_ID_BIT + r->bit;
            own_on[sp - 1] += ss_bit_get(&g.pick_set, r->bit);
            written_on[sp - 1] += ss_bit_get(&g.live.mask, r->bit);
            rows_on[sp - 1]++;
            n++;
        }
        g_md_rcount[page] = n;
    }
    /* page 5 */
    int n = 0, nown = 0;
    for (int i = 0; i < SS3_NROWS; i++) /* the rows shown (Reset takes only theirs) */
        nown += md_gg_row_shown(g, &k_ss_rows[i]) && ss_bit_get(&g.pick_set, k_ss_rows[i].bit);
    auto add = [&](int id, const char *icon, const char *label, int nv, const char *const *vals, int val) -> md_item & {
        md_item &it = g_md_rows[MD_GG][n];
        it = md_item{};
        it.icon = icon, it.label = label, it.nvals = nv;
        for (int j = 0; j < MD_MAX_VALS; j++)
            it.vals[j] = j < nv ? vals[j] : "";
        it.help = hb[n];
        g_md_ggr[0][n].bit = -1, g_md_ggr[0][n].nopt = nv;
        g_md_gg_val[MD_GG][n] = val;
        g_md_rowid[MD_GG][n] = id;
        n++;
        return it;
    };
    static const char *const ONOFF[2] = {"OFF", "ON"};
    {
        md_item &it = add(MD_GG_ID_ON, MD_GG_ICONS[0], "Game graphics", 2, ONOFF, g.on ? 1 : 0);
        it.greyed = state == MD_GG_S_OFF;
        snprintf(hb[n - 1], HN, "%s",
                 state == MD_GG_S_OFF     ? MD_GG_OFF_HELP
                 : state == MD_GG_S_RUNS0 ? MD_GG_RUNS0_HELP
                 : g.full && state == 1   ? MD_GG_ON_HELP_FULL1
                 : g.full && state == 5   ? MD_GG_ON_HELP_FULL5
                                          : MD_GG_ON_HELP[state]);
    }
    {
        const int p = g.preset >= 0 && g.preset < MD_GG_NPRESETS ? g.preset : 0;
        md_item &it = add(MD_GG_ID_PRESET, "★", "Graphics preset", MD_GG_NPRESETS, MD_GG_PRESETS, p);
        it.greyed = g.live.off || !g.live.allow; /* n10: not greyed with Game graphics OFF - the preset is its own */
        snprintf(hb[n - 1], HN, "%s",
                 g.live.off      ? MD_GG_OFF_HELP
                 : !g.live.allow ? MD_GG_PRESET_PRO_HELP
                 : p == 1 && !g.up_ok ? MD_GG_PRESET_X_OFF_HELP
                                      : MD_GG_PRESET_HELP[p]);
    }
    static const char *const SHORT[8] = {
        "OFF (/data/ps5-fg-patch-seriess-off).", "Game graphics is OFF: every row greyed.", MD_GG_PRO_LINE,
        MD_GG_BIG_LINE, MD_GG_SKIPPED_LINE, MD_GG_NEXT_LINE, "The game’s start-up did not pass the hook this launch.",
        ""};
    for (int k = 0; k < (g.full ? MD_GG_NSUB : MD_GG_NSUB_V2); k++)
    {
        md_item &it = add(MD_GG_ID_SUB + k, MD_GG_ICONS[1 + k], MD_GG_SUBS[k], 0, nullptr, 0);
        if (k >= MD_GG_NSUB_V2) /* F4z3 (7.3): the full list's two pages */
        {
            it.greyed = g.live.installed && g.live.ver == 2;
            snprintf(hb[n - 1], HN, "%s\n%s",
                     k == MD_GG_NSUB_V2 ? "Texture limits and streaming." : "Motion blur shape, lens flares and test rows.",
                     it.greyed ? MD_GG_L2_V2 : MD_GG_L2_LOWER);
            continue;
        }
        char l2[96];
        if (state == MD_GG_S_NORMAL)
            snprintf(l2, sizeof(l2), "Written at this launch: %d of %d rows.", written_on[k], rows_on[k]);
        else
            snprintf(l2, sizeof(l2), "%s", SHORT[state]);
        snprintf(hb[n - 1], HN, "Own choices here: %d of %d rows.\n%s", own_on[k], rows_on[k], l2);
    }
    {
        md_item &it = add(MD_GG_ID_RESET, "↻", "Reset own choices", 0, nullptr, 0);
        it.greyed = g.live.off || g.file_big || !nown;
        if (g.live.off)
            snprintf(hb[n - 1], HN, "%s", MD_GG_OFF_HELP);
        else if (g.file_big)
            snprintf(hb[n - 1], HN, "/data/ps5-fg-game-graphics.txt is over 32 KiB:\nnot used, not written. Make it shorter.");
        else if (!nown)
            snprintf(hb[n - 1], HN, "%s", g.full ? "No own choices in /data/ps5-fg-game-graphics.txt.\nPick values on the pages above."
                                                 : "No own choices in /data/ps5-fg-game-graphics.txt.\nPick values on the four pages above.");
        else
            snprintf(hb[n - 1], HN, "Takes the %d own choice%s out of the file; its other\nlines stay. Applies at the next launch.",
                     nown, nown == 1 ? "" : "s");
    }
    g_md_rcount[MD_GG] = n;
}
/* Circle on pages 5-9: the page it goes back to, and the row there (*row; -1: the first). Page 5 -> Upscaling's Game
 * graphics row, 6-9 -> the page 5 row that opened them. -1: not a Game graphics page. */
static int md_gg_back(int page, int *row)
{
    if (page == MD_GG)
        return *row = md_row_of(4, IT_GAMEGFX), 4;
    if (page > MD_GG && page < MD_GG + MD_GG_NPAGES)
        return *row = md_row_of(MD_GG, MD_GG_ID_SUB + page - MD_GG - 1), MD_GG;
    return -1;
}
/* left / right (d -1 / +1) on a value row of pages 5-9, in memory (menu.inc's pad; the worker writes the switches, the
 * menu thread the file): 0 nothing, 1 a switch row changed (Game graphics, Graphics preset), 2 an own choice changed.
 * A greyed row or one with a single value changes nothing; from a value shown only, an end of the list. */
static int md_gg_pick(md_gg &g, int page, int row, int d)
{
    if (page < MD_GG || page >= MD_GG + MD_GG_NPAGES || row < 0 || row >= g_md_rcount[page] || !d)
        return 0;
    const md_item &it = g_md_rows[page][row];
    const int n = it.nvals, cur = g_md_gg_val[page][row], id = g_md_rowid[page][row];
    if (n < 2 || it.greyed)
        return 0;
    const int next = cur < 0 || cur >= n ? (d > 0 ? 0 : n - 1) : (cur + n + d) % n;
    if (id == MD_GG_ID_ON)
        return g.on = next == 1, 1;
    if (id == MD_GG_ID_PRESET)
        return g.preset = next, 1;
    const int bit = id - MD_GG_ID_BIT;
    if (bit < 0 || bit >= SS3_NROWS)
        return 0;
    if (next == 0) /* PRESET: no own line */
        ss_bit_clr(&g.pick_set, (unsigned)bit);
    else
        ss_bit_set(&g.pick_set, (unsigned)bit), g.pick[bit] = g_md_ggr[page - MD_GG][row].opt[next];
    return 2;
}
/* Cross (or right) on an action row of page 5: 2 Reset own choices done (in memory), 3 go to page *to (a page row);
 * 0 nothing */
static int md_gg_action(md_gg &g, int page, int row, bool cross, int *to)
{
    if (page != MD_GG || row < 0 || row >= g_md_rcount[page] || g_md_rows[page][row].nvals)
        return 0;
    const int id = g_md_rowid[page][row];
    if (id >= MD_GG_ID_SUB && id < MD_GG_ID_SUB + MD_GG_NSUB)
        return *to = MD_GG + 1 + id - MD_GG_ID_SUB, 3;
    if (id == MD_GG_ID_RESET && cross && !g_md_rows[page][row].greyed)
    {
        ss_bits keep = {}; /* the rows shown lose their choices (B5; F4z3 6: a tier switched off keeps its own) */
        for (int b = 0; b < SS3_NROWS; b++)
            if (!md_gg_row_shown(g, &k_ss_rows[b]) && ss_bit_get(&g.pick_set, k_ss_rows[b].bit))
                ss_bit_set(&keep, k_ss_rows[b].bit);
        g.pick_set = keep;
        return 2;
    }
    return 0;
}
struct md_view
{
    int page; /* 0 the main page, 1 tuning, 2 game patches, 3 your XML patches, 4 upscaling, 5..11 Game graphics */
    int sel;
    int vals[MD_MAX_ITEMS]; /* the page's values, a row each */
    int real_fps, gen_fps;  /* < 0: still measuring */
    bool hdr;
};
static inline const md_item *md_page_items(int page, int *count)
{
    if (page == 3)
    {
        *count = g_md_xcount;
        return g_md_xitems;
    }
    const int p = page >= 0 && page < MD_PAGES ? page : 0;
    *count = g_md_rcount[p];
    return g_md_rows[p];
}

/* ---- small maths without libm ---- */
struct md_rgb
{
    float r, g, b;
};
static const md_rgb MD_MAG = {255, 47, 214}, MD_CYAN = {46, 230, 255}, MD_VIOLET = {150, 90, 255};
static const md_rgb MD_WHITE = {255, 255, 255};

static inline float md_clip01(float v)
{
    return v < 0.f ? 0.f : v > 1.f ? 1.f : v;
}
static inline float md_abs(float v)
{
    return v < 0.f ? -v : v;
}
static inline float md_max(float a, float b)
{
    return a > b ? a : b;
}
static inline float md_min(float a, float b)
{
    return a < b ? a : b;
}
static inline float md_sqrt(float v)
{
    return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(v)));
}
/* e^x for x <= 0 (0 below -30): 2^(x log2 e), a degree-5 polynomial for the fraction */
static inline float md_exp(float x)
{
    if (x < -30.f)
        return 0.f;
    const float t = x * 1.44269504f;
    int i = (int)t;
    if ((float)i > t)
        i--;
    const float f = t - (float)i;
    const float p =
        1.f + f * (0.69314718f + f * (0.24022651f + f * (0.05550411f + f * (0.00961813f + f * 0.00133336f))));
    union
    {
        uint32_t u;
        float v;
    } s;
    s.u = (uint32_t)(i + 127) << 23;
    return p * s.v;
}
static inline md_rgb md_mix(md_rgb a, md_rgb b, float t)
{
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
/* the canvas being drawn: the menu's (MD_W x MD_H) or the stats overlay's (MS_W x MS_H); one drawing thread */
static int g_md_cw = MD_W, g_md_ch = MD_H;
/* signed distance to a rounded rectangle (centre, half extents, corner radius) */
static inline float md_sd_rrect(float px, float py, float cx, float cy, float hw, float hh, float r)
{
    const float qx = md_abs(px - cx) - (hw - r), qy = md_abs(py - cy) - (hh - r);
    const float ox = md_max(qx, 0.f), oy = md_max(qy, 0.f);
    return md_sqrt(ox * ox + oy * oy) + md_min(md_max(qx, qy), 0.f) - r;
}
/* the border gradient: magenta top-left -> violet -> cyan bottom-right */
static inline md_rgb md_grad(float px, float py)
{
    const float t = md_clip01(px / (float)g_md_cw * 0.55f + py / (float)g_md_ch * 0.45f);
    return t < 0.5f ? md_mix(MD_MAG, MD_VIOLET, t / 0.5f) : md_mix(MD_VIOLET, MD_CYAN, (t - 0.5f) / 0.5f);
}

/* ---- the canvas: MD_W x MD_H, premultiplied RGBA, 0..65535 = 0..1 ---- */
static inline void md_over(uint16_t *c, md_rgb k, float a)
{
    if (!(a > 0.0004f))
        return;
    if (a > 1.f)
        a = 1.f;
    const float s = a * (65535.f / 255.f), t = 1.f - a;
    c[0] = (uint16_t)(k.r * s + (float)c[0] * t + 0.5f);
    c[1] = (uint16_t)(k.g * s + (float)c[1] * t + 0.5f);
    c[2] = (uint16_t)(k.b * s + (float)c[2] * t + 0.5f);
    c[3] = (uint16_t)(a * 65535.f + (float)c[3] * t + 0.5f);
}
static inline uint16_t *md_px(uint16_t *cv, int x, int y)
{
    return cv + ((size_t)y * (size_t)g_md_cw + (size_t)x) * 4u;
}
static inline void md_box(int &x0, int &y0, int &x1, int &y1)
{
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > g_md_cw)
        x1 = g_md_cw;
    if (y1 > g_md_ch)
        y1 = g_md_ch;
}

/* ---- text ---- */
static uint32_t md_utf8(const char *&s)
{
    const uint8_t c = (uint8_t)*s++;
    if (c < 0x80)
        return c;
    int more = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : 0;
    uint32_t cp = more == 1 ? (c & 0x1Fu) : more == 2 ? (c & 0x0Fu) : (c & 0x07u);
    while (more-- > 0 && (*s & 0xC0) == 0x80)
        cp = (cp << 6) | ((uint8_t)*s++ & 0x3Fu);
    return cp;
}
static const mf_glyph *md_glyph(int font, uint32_t cp)
{
    const mf_font &f = g_mf_fonts[font];
    for (uint32_t i = f.first; i < (uint32_t)f.first + f.count; i++)
        if (g_mf_glyphs[i].cp == cp)
            return &g_mf_glyphs[i];
    return nullptr;
}
/* a string's width: advances plus the letter spacing between them (one line) */
static float md_text_w(int font, const char *s, float sp)
{
    float w = 0.f;
    int n = 0;
    while (*s && *s != '\n')
    {
        const mf_glyph *g = md_glyph(font, md_utf8(s));
        if (g)
            w += g->adv, n++;
    }
    return w + (n > 1 ? sp * (float)(n - 1) : 0.f);
}
/* s if it fits w px (one line, no letter spacing), else its start with "..." in out (cut between characters) */
static const char *md_fit(int font, const char *s, float w, char *out, size_t cap)
{
    if (md_text_w(font, s, 0.f) <= w)
        return s;
    size_t n = strlen(s);
    while (n > 0)
    {
        do /* back to a character's first byte */
            n--;
        while (n > 0 && ((unsigned char)s[n] & 0xc0) == 0x80);
        if (n + 4 > cap)
            continue;
        memcpy(out, s, n);
        memcpy(out + n, "...", 4);
        if (md_text_w(font, out, 0.f) <= w)
            return out;
    }
    return "...";
}
/* a row's label in capitals, as the values and titles are (2026-12-03: every text of the menu but the two help lines
 * is in capitals). ASCII letters only: the bytes of a longer UTF-8 character are left as they are. Rows built at run
 * time (presets, the players' XML patches) come through here too. */
static const char *md_caps(const char *s, char *out, size_t cap)
{
    size_t i = 0;
    for (; s[i] && i + 1 < cap; i++)
        out[i] = s[i] >= 'a' && s[i] <= 'z' ? (char)(s[i] - 32) : s[i];
    out[i] = 0;
    return out;
}
enum
{
    MD_PLAIN,
    MD_TITLE_GRAD /* white -> pink downwards (the title) */
};
static float g_md_text_a = 1.f; /* text opacity (md_stext's shadow) */
static void md_glyph_blit(uint16_t *cv, const mf_glyph *g, int ox, int oy, md_rgb k, int style)
{
    for (int j = 0; j < g->h; j++)
    {
        const int y = oy + g->yoff + j;
        if (y < 0 || y >= g_md_ch)
            continue;
        md_rgb kk = k;
        if (style == MD_TITLE_GRAD)
            kk = md_mix(MD_WHITE, md_rgb{255, 170, 235}, md_clip01(((float)y + 0.5f - (MD_INSET + 50)) / 80.f));
        for (int i = 0; i < g->w; i++)
        {
            const int x = ox + g->xoff + i;
            if (x < 0 || x >= g_md_cw)
                continue;
            const uint32_t n = (uint32_t)(j * g->w + i);
            const uint32_t v = (g_mf_bits[g->off + (n >> 1)] >> ((n & 1u) * 4u)) & 15u;
            if (v)
                md_over(md_px(cv, x, y), kk, (float)v * (g_md_text_a / 15.f));
        }
    }
}
/* one line of text with its pen at (x, y) (left, ascender); returns the pen's end */
static float md_text(uint16_t *cv, int font, float x, float y, const char *s, md_rgb k, float sp, int style = MD_PLAIN)
{
    float pen = x;
    while (*s && *s != '\n')
    {
        const mf_glyph *g = md_glyph(font, md_utf8(s));
        if (!g)
            continue;
        if (g->w)
            md_glyph_blit(cv, g, (int)(pen + 0.5f), (int)(y + 0.5f), k, style);
        pen += g->adv + sp;
    }
    return pen;
}
static void md_image(uint16_t *cv, const mf_image &im, int x, int y, md_rgb k, float amul)
{
    for (int j = 0; j < im.h; j++)
    {
        const int py = y + im.yoff + j;
        if (py < 0 || py >= g_md_ch)
            continue;
        for (int i = 0; i < im.w; i++)
        {
            const int px = x + im.xoff + i;
            const uint8_t v = im.a[j * im.w + i];
            if (v && px >= 0 && px < g_md_cw)
                md_over(md_px(cv, px, py), k, (float)v * (amul / 255.f));
        }
    }
}

/* ---- shapes ---- */
static void md_dot(uint16_t *cv, float cx, float cy, md_rgb k, float r)
{
    int x0 = (int)(cx - r - 2), y0 = (int)(cy - r - 2), x1 = (int)(cx + r + 3), y1 = (int)(cy + r + 3);
    md_box(x0, y0, x1, y1);
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
        {
            const float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy;
            md_over(md_px(cv, x, y), k, md_clip01(r + 0.5f - md_sqrt(dx * dx + dy * dy)));
        }
}
/* a horizontal hairline at y (anti-aliased over w px), between x0 and x1 (exclusive, pixel centres) */
static void md_hline(uint16_t *cv, float yl, float w, float xa, float xb, md_rgb k, float amul, bool grad)
{
    int x0 = (int)xa, y0 = (int)(yl - w - 1), x1 = (int)xb + 1, y1 = (int)(yl + w + 2);
    md_box(x0, y0, x1, y1);
    for (int y = y0; y < y1; y++)
    {
        const float a = md_clip01(1.f - md_abs((float)y + 0.5f - yl) / w) * amul;
        if (a <= 0.f)
            continue;
        for (int x = x0; x < x1; x++)
        {
            const float px = (float)x + 0.5f;
            if (px > xa && px < xb)
                md_over(md_px(cv, x, y), grad ? md_grad(px, (float)y + 0.5f) : k, a);
        }
    }
}
/* a rounded "pill" shape: outer glow (glow_a * e^(-d / glow_r)), fill, stroke - each optional (0) */
static void md_capsule(uint16_t *cv, float cx, float cy, float hw, float hh, float r, md_rgb k, float glow_a,
                       float glow_r, float fill_a, float stroke_a, float stroke_w)
{
    const float m = glow_a > 0.f ? glow_r * 7.f : 3.f;
    int x0 = (int)(cx - hw - m), y0 = (int)(cy - hh - m), x1 = (int)(cx + hw + m + 1), y1 = (int)(cy + hh + m + 1);
    md_box(x0, y0, x1, y1);
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
        {
            const float d = md_sd_rrect((float)x + 0.5f, (float)y + 0.5f, cx, cy, hw, hh, r);
            uint16_t *c = md_px(cv, x, y);
            if (glow_a > 0.f && d > 0.f)
                md_over(c, k, glow_a * md_exp(-d / glow_r));
            if (fill_a > 0.f)
                md_over(c, k, md_clip01(0.5f - d) * fill_a);
            if (stroke_a > 0.f)
                md_over(c, k, md_clip01(1.f - md_abs(d + stroke_w) / stroke_w) * stroke_a);
        }
}

/* ---- the menu ---- */
static void md_render(uint16_t *cv, const md_view &v)
{
    /* the panel, in one pass from transparent: outer glow, translucent body, top sheen, gradient border */
    g_md_cw = MD_W, g_md_ch = MD_H;
    const float cx = MD_W / 2.f, cy = MD_H / 2.f, hw = MD_W / 2.f - MD_INSET, hh = MD_H / 2.f - MD_INSET;
    const md_rgb BODY0 = {27, 15, 51}, BODY1 = {10, 18, 34};
    for (int y = 0; y < MD_H; y++)
    {
        const float py = (float)y + 0.5f;
        const md_rgb body = md_mix(BODY0, BODY1, py / MD_H);
        const float sheen = md_clip01(1.f - (py - MD_INSET) / 220.f) * 0.05f;
        /* well inside the border (d < -3.5: no glow, no stroke) a row is one colour: worked out once */
        uint16_t in[4] = {0, 0, 0, 0};
        md_over(in, body, 0.88f);
        md_over(in, MD_WHITE, sheen);
        uint16_t *const row = md_px(cv, 0, y);
        /* the pixel at x, unless it is well inside the border (d < -3.5): then false and nothing written */
        auto edge = [&](int x) {
            const float px = (float)x + 0.5f;
            const float d = md_sd_rrect(px, py, cx, cy, hw, hh, MD_RAD);
            if (d < -3.5f)
                return false;
            uint16_t *c = row + 4 * x;
            c[0] = c[1] = c[2] = c[3] = 0;
            if (d > 100.f)
                return true;
            const md_rgb gr = md_grad(px, py);
            if (d > 0.f)
                md_over(c, gr, 0.55f * md_exp(-d / 11.f));
            const float inside = md_clip01(0.5f - d);
            if (inside > 0.f)
            {
                md_over(c, body, inside * 0.88f);
                md_over(c, MD_WHITE, inside * sheen);
            }
            md_over(c, gr, md_clip01(1.f - md_abs(d + 1.5f) / 1.5f));
            return true;
        };
        /* the panel is convex, so a row's inside is one run: the edge pixels from the left and from the right up to it,
         * then the run in one colour (V0.9 TEST 10: the distance was worked out for all 1.2 M pixels on every redraw,
         * about half of the menu's drawing time - the picture is the same) */
        int x0 = 0;
        while (x0 < MD_W && edge(x0))
            x0++;
        if (x0 == MD_W)
            continue;
        int x1 = MD_W - 1;
        while (x1 > x0 && edge(x1))
            x1--;
        for (int x = x0; x <= x1; x++)
            memcpy(row + 4 * x, in, 8);
    }

    /* header: title, subtitle, sparkle */
    const float L = MD_L;
    md_text(cv, MF_TITLE, L, MD_INSET + 34, "FRAME GEN", MD_WHITE, 3.f, MD_TITLE_GRAD);
    md_text(cv, MF_SUB, L + 2, MD_INSET + 136,
            v.page >= MD_GG && v.page < MD_GG + MD_GG_NPAGES ? MD_GG_TITLES[v.page - MD_GG]
            : v.page == 4                          ? "UPSCALING"
            : v.page == 3 ? "YOUR XML PATCHES"
            : v.page == 2 ? "GAME PATCHES"
            : v.page == 1 ? "TUNING"
                          : G6_FSR4_F4 ? "GITHUB.COM/WINDYSTRIFE" /* F4 builds (the owner's, 2026-12-04) */
                                       : "PS5-MVFG  ·  " MD_VERSION,
            MD_MAG, 7.f);
    const int sx = MD_W - MD_INSET - 150, sy = MD_INSET + 26;
    md_image(cv, g_mf_glow, sx, sy, MD_MAG, 0.9f);
    md_text(cv, MF_SPARK, (float)sx, (float)sy, "✦", md_rgb{255, 120, 230}, 0.f);

    /* status chips: real fps, generated fps, the output format */
    {
        const float y = MD_INSET + 196;
        char s[32];
        float x = L;
        md_dot(cv, x + 8, y + 15, MD_CYAN, 7);
        if (v.real_fps >= 0)
            snprintf(s, sizeof(s), "%d REAL", v.real_fps);
        else
            snprintf(s, sizeof(s), "-- REAL");
        x = md_text(cv, MF_STAT, x + 26, y, s, md_rgb{200, 230, 245}, 2.f) + 44.f;
        md_dot(cv, x + 8, y + 15, MD_MAG, 7);
        if (v.gen_fps >= 0)
            snprintf(s, sizeof(s), "%d GEN", v.gen_fps);
        else
            snprintf(s, sizeof(s), "-- GEN");
        x = md_text(cv, MF_STAT, x + 26, y, s, md_rgb{245, 205, 235}, 2.f) + 56.f;
        md_text(cv, MF_STAT, x, y, v.hdr ? "HDR 10-BIT" : "SDR 8-BIT", md_rgb{150, 158, 190}, 2.f);
    }
    md_hline(cv, MD_INSET + 252, 1.2f, L - 10, MD_W - L + 10, MD_WHITE, 0.7f, true);

    /* the rows (nine fit at 72 px a row, eight at 80, seven at 90, six at the mock-up's 98) */
    int count = 0;
    const md_item *items = md_page_items(v.page, &count);
    if (count > MD_MAX_ITEMS)
        count = MD_MAX_ITEMS;
    const float row_h = count > 9 ? 64.f : count > 8 ? 72.f : count > 7 ? 80.f : count > 6 ? 90.f : (float)MD_ROW_H;
    for (int i = 0; i < count; i++)
    {
        const md_item &it = items[i];
        const float ry = MD_Y0 + (float)i * row_h, rc = ry + row_h / 2.f;
        const bool sel = i == v.sel;
        if (sel) /* a glowing magenta capsule */
        {
            const float chw = MD_W / 2.f - MD_INSET - 22, chh = row_h / 2.f - 8, cr = (row_h - 16) / 2.f;
            md_capsule(cv, MD_W / 2.f, rc, chw, chh, cr, MD_MAG, 0.45f, 8.f, 0.f, 0.f, 1.f);
            md_capsule(cv, MD_W / 2.f, rc, chw, chh, cr, MD_MAG, 0.f, 1.f, 0.16f, 1.f, 1.f);
        }
        else if (i < count - 1) /* separators */
            md_hline(cv, ry + row_h, 0.8f, L, MD_W - L, MD_WHITE, 0.07f, false);
        const md_rgb ic = sel ? MD_MAG : (i % 2 == 0 ? md_rgb{120, 200, 255} : md_rgb{200, 140, 255});
        md_text(cv, MF_ICON, L + 4, rc - 30, it.icon, ic, 0.f);
        const int lf = sel ? MF_ROWB : MF_ROW;
        const md_rgb lc = it.greyed ? md_rgb{120, 126, 150} : sel ? MD_WHITE : md_rgb{226, 230, 242};
        const float rx_end = MD_W - L + 6, lx = L + 82;
        char cut[128], caps[128];
        const char *const label = md_caps(it.label, caps, sizeof(caps));
        if (!it.nvals)
        {
            const bool chev = !it.info && strcmp(it.icon, "←") != 0; /* "Back" and information rows have none */
            md_text(cv, lf, lx, rc - 26, md_fit(lf, label, rx_end - (chev ? 48.f : 0.f) - lx, cut, sizeof(cut)), lc,
                    0.f);
            if (chev)
                md_text(cv, MF_CHEV, rx_end - 28, rc - 34, "›", md_rgb{220, 226, 240}, 0.f);
            continue;
        }
        int vi = v.vals[i];
        const bool shown_only = vi == it.nvals && vi < MD_MAX_VALS && it.vals[vi] && it.vals[vi][0];
        if (vi < 0 || (vi >= it.nvals && !shown_only))
            vi = 0;
        const char *s = it.vals[vi] ? it.vals[vi] : "";
        const bool on = !shown_only && !it.greyed && strcmp(s, "OFF") != 0 && strcmp(s, "UNAVAILABLE") != 0;
        const md_rgb col = on ? MD_CYAN : md_rgb{138, 144, 168};
        const float tw = md_text_w(MF_PILL, s, 2.f);
        float pw = (float)(int)(tw + 70.f + (sel ? 36.f : 0.f));
        if (pw < 150.f)
            pw = 150.f;
        /* a long name stays whole on its selected row (V0.10 TEST 2: "Story Mode Weather Fix"): the regular face in place
         * of the bold one, and the selected pill only as wide as its knob and value need. Rows that fit are as before. */
        int lfw = lf;
        if (sel && md_text_w(lf, label, 0.f) > rx_end - pw - 20.f - lx)
        {
            lfw = MF_ROW;
            const float need = md_text_w(MF_ROW, label, 0.f);
            if (need > rx_end - pw - 20.f - lx)
                pw = (float)(int)md_max(tw + 82.f, rx_end - 20.f - lx - need);
        }
        const float pcx = rx_end - pw / 2.f;
        md_text(cv, lfw, lx, rc - 26, md_fit(lfw, label, rx_end - pw - 20.f - lx, cut, sizeof(cut)), lc, 0.f);
        md_capsule(cv, pcx, rc, pw / 2.f, 30.f, 30.f, col, on ? 0.35f : 0.f, 7.f, on ? 0.14f : 0.06f, 1.f, 1.f);
        float tx;
        if (sel) /* the knob */
        {
            md_capsule(cv, pcx, rc, pw / 2.f, 30.f, 30.f, MD_MAG, 0.f, 1.f, 0.22f, 0.f, 1.f);
            md_dot(cv, pcx - pw / 2.f + 30.f, rc, MD_MAG, 13.f);
            tx = pcx - pw / 2.f + 56.f;
        }
        else
            tx = pcx - tw / 2.f;
        md_text(cv, MF_PILL, tx, rc - 19, s, on ? md_rgb{235, 252, 255} : col, 2.f);
    }

    /* help (up to two lines), footer: credit with the X logo, what Circle does */
    {
        const char *h = (v.sel >= 0 && v.sel < count && items[v.sel].help) ? items[v.sel].help : "";
        float y = MD_Y0 + (float)count * row_h + (count > 8 ? 14.f : 26.f); /* F4r: nine rows - clear of the footer */
        for (int line = 0; line < 2 && *h; line++, y += 36.f)
        {
            md_text(cv, MF_HELP, L, y, h, md_rgb{154, 163, 192}, 0.f);
            while (*h && *h != '\n')
                h++;
            if (*h == '\n')
                h++;
        }
    }
    const float yf = MD_H - MD_INSET - 62;
    const md_rgb FOOT = {125, 132, 163};
    const float xl = L + md_text_w(MF_FOOT, "MENU BY", 4.f) + 18.f;
    md_text(cv, MF_FOOT, L, yf, "MENU BY", FOOT, 4.f);
#if G6_FSR4_F4 /* the owner's, 2026-12-05: only windystrife in the F4 builds' footer, as the GitHub address (every
                * page); ps5-mvfg's author (Swordpdf), who made this menu, is credited in README.md */
    md_text(cv, MF_FOOT, xl, yf, "GITHUB.COM/WINDYSTRIFE", md_rgb{190, 196, 220}, 3.f);
#else
    md_image(cv, g_mf_xlogo, (int)(xl + 0.5f), (int)yf + 3, md_rgb{200, 206, 225}, 1.f);
    md_text(cv, MF_FOOT, xl + MF_XLOGO_BOX + 14, yf, "@SWORD_PDF", md_rgb{190, 196, 220}, 3.f);
#endif
    const char *hint = v.page ? "○  BACK" : "○  CLOSE";
    const float hw_ = md_text_w(MF_FOOT, hint, 2.f) + 36.f;
    md_capsule(cv, MD_W - L - hw_ / 2.f + 6.f, yf + 14.f, hw_ / 2.f, 22.f, 22.f, FOOT, 0.f, 1.f, 0.f, 0.8f, 0.8f);
    md_text(cv, MF_FOOT, MD_W - L - hw_ + 24.f, yf, hint, md_rgb{160, 168, 196}, 2.f);
}

/* ---- the stats overlay (top left): small text only - real and total fps, CPU temperature and use, GPU temperature
 * and clock, fan, APU power. The sensors are read the way PrefBar (X1NONs/PrefBar, GPL-3.0) reads them (menu.inc);
 * the fps are our own counts: real = the game's frames shown, total = everything shown (real + generated). ---- */
#define MS_W 384
#define MS_H 256
#define MS_TX0 0u /* the region's first tile: the top-left corner */
#define MS_TY0 0u
#define MS_TW (MS_W / 128u)
#define MS_TH (MS_H / 128u)
#define MS_BTX0 (MD_BUF_TPR - MS_TW) /* the status banner's first tile: the top-right corner (owner, 2026-12-04: where
                                       * the console's own notifications show) */
struct md_stats_view
{
    int real_fps, total_fps; /* < 0: measuring */
    int cpu_c, gpu_c;        /* temperatures (C); < 0: not available */
    int cpu_pct;             /* CPU use over all 8 cores; < 0: not available */
    int gpu_mhz;             /* GPU clock; < 0: not available */
    int fan_pct;             /* fan duty; < 0: not available */
    int power_w;             /* APU (SoC) power, watts; < 0: not available */
    /* the status banner (2026-12-03): one or two lines above the readings, in capitals (MF_STAT has no small
     * letters) - "FRAME GEN STARTING", "APPLYING RESOLUTION"... nullptr: none. rows: the readings are drawn too. */
    const char *note1 = nullptr, *note2 = nullptr;
    bool rows = true;
    bool right = false; /* the banner's lines against the picture's right edge (the banner alone, top right) */
    /* F4z: the OnionHEN-look bar (md_render_bar) - the numbers F4's status thread writes to /data/ps5-fg-status.txt
     * (menu.inc menu_bar_f4), so this bar and OnionHEN Mod's say the same */
    bool f4 = false;                        /* the fields below are fresh (written in the last 3 s) */
    unsigned frame_x100 = 0, real_x100 = 0; /* fps x 100 as total= / real= (base= / out= without them); 0: unknown */
    bool fg_on = false;
    int ups = -1;                           /* 0 off, 1 TAA, 2 FSR4-SOLIZ (the small network), 3 FSR4 (full); -1 unknown */
    int ul = 0;                             /* 1 applying a resolution change, 2 not applied */
    unsigned rin_w = 0, rin_h = 0, rout_w = 0, rout_h = 0;
    int draws = -1, dapx = -1;              /* draw packets a frame; dapx: % of multi-draw packets (a floor then) */
    long long prims = -1;                   /* primitives sent a frame (prims=, before culling); -1: unknown */
    int papx = -1;                          /* % of the draws whose primitives were guessed (papx=) */
    int gpu_pct = -1;                       /* F5f: GPU busy % over ~1 s (rstat_gpu.h, an upper bound); < 0: unknown */
    bool f5h = false;                       /* F5h: x4's fallback runs - GEN reads "(X2/30)" after its number */
    int hdr = -1;                           /* OUT: 1 HDR 10-bit, 0 SDR 8-bit */
    bool bottom = false;                    /* the rows against the screen's bottom edge */
};
/* white, amber when warm, red when hot */
static md_rgb md_level_col(int v, int warn, int hot)
{
    return v >= hot ? md_rgb{255, 92, 110} : v >= warn ? md_rgb{255, 196, 96} : md_rgb{242, 244, 250};
}
static void md_num(char *s, size_t n, int v, const char *unit)
{
    if (v < 0)
        snprintf(s, n, "--");
    else
        snprintf(s, n, "%d%s", v, unit);
}
/* text with a soft dark shadow (readable over bright scenes); returns the pen's end */
static float md_stext(uint16_t *cv, float x, float y, const char *s, md_rgb k)
{
    g_md_text_a = 0.55f;
    md_text(cv, MF_STAT, x + 2.f, y + 2.f, s, md_rgb{0, 0, 0}, 1.f);
    g_md_text_a = 1.f;
    return md_text(cv, MF_STAT, x, y, s, k, 1.f);
}
static void md_render_stats(uint16_t *cv, const md_stats_view &v)
{
    g_md_cw = MS_W, g_md_ch = MS_H;
    memset(cv, 0, (size_t)MS_W * MS_H * 8u);
    const md_rgb LABEL = {176, 182, 204}, VAL = {242, 244, 250};
    const float x0 = 24.f, gap = 9.f, line = 34.f; /* a small margin from the screen's corner */
    char s[32];
    float y = 18.f;
    /* a banner line's pen: the margin from the left, or as far from the right edge (its shadow inside the picture) */
    const auto bx = [&](const char *s) { return v.right ? (float)MS_W - x0 - 2.f - md_text_w(MF_STAT, s, 1.f) : x0; };
    if (v.note1 && v.note1[0]) /* the status banner: pink like the menu's title line, its second line in the label grey */
    {
        md_stext(cv, bx(v.note1), y, v.note1, md_rgb{255, 120, 230});
        y += line;
        if (v.note2 && v.note2[0])
        {
            md_stext(cv, bx(v.note2), y, v.note2, LABEL);
            y += line;
        }
        y += 6.f;
    }
    if (!v.rows)
        return;
    /* 40 REAL   120 TOTAL */
    md_num(s, sizeof(s), v.real_fps, "");
    float x = md_stext(cv, x0, y, s, VAL) + gap;
    x = md_stext(cv, x, y, "REAL", LABEL) + 3.f * gap;
    md_num(s, sizeof(s), v.total_fps, "");
    x = md_stext(cv, x, y, s, VAL) + gap;
    md_stext(cv, x, y, "TOTAL", LABEL);
    /* the rows in three columns: label, temperature / duty, use / clock */
    const float c1 = x0 + 80.f, c2 = c1 + 96.f;
    /* CPU 63°C 47% */
    y += line;
    md_stext(cv, x0, y, "CPU", LABEL);
    md_num(s, sizeof(s), v.cpu_c, "°C");
    md_stext(cv, c1, y, s, v.cpu_c < 0 ? LABEL : md_level_col(v.cpu_c, 70, 85));
    md_num(s, sizeof(s), v.cpu_pct, "%");
    md_stext(cv, c2, y, s, VAL);
    /* GPU 71°C 2230 MHZ */
    y += line;
    md_stext(cv, x0, y, "GPU", LABEL);
    md_num(s, sizeof(s), v.gpu_c, "°C");
    md_stext(cv, c1, y, s, v.gpu_c < 0 ? LABEL : md_level_col(v.gpu_c, 70, 85));
    md_num(s, sizeof(s), v.gpu_mhz, " MHZ");
    md_stext(cv, c2, y, s, VAL);
    /* FAN 38% */
    y += line;
    md_stext(cv, x0, y, "FAN", LABEL);
    md_num(s, sizeof(s), v.fan_pct, "%");
    md_stext(cv, c1, y, s, v.fan_pct < 0 ? LABEL : md_level_col(v.fan_pct, 70, 90));
    /* APU 212 W (sceKernelGetSocPowerConsumption: its 8 lanes in mW, summed as PrefBar does, which calls it the SoC /
     * APU power) */
    y += line;
    md_stext(cv, x0, y, "APU", LABEL);
    md_num(s, sizeof(s), v.power_w, " W");
    md_stext(cv, c1, y, s, v.power_w < 0 ? LABEL : VAL);
}

/* ---- F4z: the stats bar in OnionHEN Mod's look (owner, 2026-12-09: the same bar, coloured, "lấy code từ onionhen cho
 * vào"). Ported from onionHEN-b3: the fields' labels, groups and cont flags from
 * libonion_settings/include/onion/overlay_fields.hpp (kFields, kGroupColors), the packing from
 * shellui/src/overlay_mod.cpp layout_bar(), the values as include/onion/fg_status.hpp and format_value() write them.
 * Three differences, the module not being the shell: the module's bitmap font (MF_STAT, DejaVu Sans Bold 26 px), a band
 * as wide as the longest row (the picture is 18 tiles, not the screen), the fields of the owner's bar in a fixed order.
 * Drawn top centre; bottom centre while OnionHEN Mod's own bar is on at the top (menu.inc menu_bar_kind). ---- */
#define MB_W 2304 /* 18 tiles: x 768..3071 */
#define MB_H 128  /* one tile row: up to three rows of 42 px */
#define MB_TW (MB_W / 128u)
#define MB_TX0 ((MD_BUF_TPR - MB_TW) / 2u)
#define MB_TY_TOP 0u
#define MB_TY_BOTTOM 16u    /* y 2048..2175 of the display buffer */
#define MB_VIS_BOTTOM 112.f /* ... whose last shown line is 2159 */
enum
{
    MB_PERF,
    MB_CPU,
    MB_GPU,
    MB_MEM,
    MB_PWR
};
static const md_rgb k_mb_group[5] = {{255, 230, 0}, {102, 255, 102}, {179, 102, 255}, {255, 179, 77}, {51, 224, 255}};
struct mb_field
{
    const char *label; /* kFields' bar_label */
    uint8_t group;
    bool cont; /* a second value under the label before it (CPU 66°C 26%) */
};
enum
{
    MBF_FRAME,
    MBF_REAL,
    MBF_GEN,
    MBF_CPU_C,
    MBF_CPU_PCT,
    MBF_GPU_C,
    MBF_GPU_MHZ,
    MBF_GPU_PCT, /* F5f: GPU busy %, a second cont value under GPU (CPU 66°C 26% | GPU 61°C 2230MHz 63%) */
    MBF_FAN,
    MBF_RENDER,
    MBF_DRAW,
    MBF_PRIM,
    MBF_UPS,
    MBF_APU,
    MBF_OUT,
    MBF_COUNT
};
static const mb_field k_mb_fields[MBF_COUNT] = {
    {"FRAME", MB_PERF, false}, {"REAL", MB_PERF, false},  {"GEN", MB_PERF, false},    {"CPU", MB_CPU, false},
    {"CPU", MB_CPU, true},     {"GPU", MB_GPU, false},    {"GPU", MB_GPU, true},      {"GPU", MB_GPU, true},
    {"FAN", MB_PWR, false},
    {"RENDER", MB_PERF, false}, {"DRAW", MB_GPU, false},  {"PRIM", MB_GPU, false},    {"UPS", MB_PERF, false},
    {"APU", MB_PWR, false},    {"OUT", MB_PERF, false}};
#define MB_ARROW "\xE2\x86\x92"
/* fg_status.hpp detail::fps_tenths / fmt_tenths / fmt_size */
static unsigned mb_tenths(unsigned x100)
{
    return (x100 + 5u) / 10u;
}
static int mb_size(char *b, size_t n, unsigned w, unsigned h)
{
    const unsigned wide = h * 16u / 9u;
    if (w + 2u >= wide && w <= wide + 2u)
        return snprintf(b, n, "%up", h);
    return snprintf(b, n, "%ux%u", w, h);
}
/* fg_status.hpp format_ups: "FSR4-SOLIZ 1080p → 1440p", "TAA 1440p", "OFF", + " (APPLYING)" / " (NOT APPLIED)" */
static bool mb_ups(char *b, size_t n, const md_stats_view &v)
{
    static const char *const names[4] = {"OFF", "TAA", "FSR4-SOLIZ", "FSR4"};
    b[0] = 0;
    const char *name = v.ups >= 0 && v.ups < 4 ? names[v.ups] : nullptr;
    const bool have_in = v.rin_w && v.rin_h, have_out = v.rout_w && v.rout_h;
    if (!name && !have_in && !have_out)
        return false;
    const char *ul = v.ul == 1 ? " (APPLYING)" : v.ul == 2 ? " (NOT APPLIED)" : "";
    if (v.ups == 0 && !have_in)
    {
        snprintf(b, n, "OFF%s", ul);
        return true;
    }
    size_t len = 0;
    auto put = [&](int k) {
        if (k > 0)
            len = len + (size_t)k >= n ? n - 1 : len + (size_t)k;
    };
    if (name)
        put(snprintf(b, n, "%s", name));
    char a[24] = "", c[24] = "";
    if (have_in)
        mb_size(a, sizeof(a), v.rin_w, v.rin_h);
    if (have_out)
        mb_size(c, sizeof(c), v.rout_w, v.rout_h);
    const char *sep = len ? " " : "";
    if (have_in && have_out && (v.rin_w != v.rout_w || v.rin_h != v.rout_h))
        put(snprintf(b + len, n - len, "%s%s " MB_ARROW " %s", sep, a, c));
    else if (have_out)
        put(snprintf(b + len, n - len, "%s%s", sep, c));
    else if (have_in)
        put(snprintf(b + len, n - len, "%s%s", sep, a));
    if (len > 0 && ul[0])
        put(snprintf(b + len, n - len, "%s", ul));
    return len > 0;
}
#define MB_BG_A (96.f / 255.f) /* the band's black: 38 % (it was 180/255 = 71 % until F5e) */
/* a piece of the bar's text over the lighter band: a soft black shadow 2 px down and right, then the text */
static void mb_text(uint16_t *cv, float x, float y, const char *s, md_rgb k)
{
    g_md_text_a = 0.6f;
    md_text(cv, MF_STAT, x + 2.f, y + 2.f, s, md_rgb{0, 0, 0}, 0.f);
    g_md_text_a = 1.f;
    md_text(cv, MF_STAT, x, y, s, k, 0.f);
}
/* the rows it took (0: nothing to show) */
static int md_render_bar(uint16_t *cv, const md_stats_view &v)
{
    g_md_cw = MB_W, g_md_ch = MB_H;
    memset(cv, 0, (size_t)MB_W * MB_H * 8u);
    /* 1. the values (a field without one is left out, as format_value returning false) */
    const md_rgb WHITE = {255, 255, 255};
    char val[MBF_COUNT][64];
    md_rgb vrgb[MBF_COUNT];
    bool have[MBF_COUNT] = {};
    auto put = [&](int f, md_rgb k) -> char * {
        have[f] = true, vrgb[f] = k;
        return val[f];
    };
    const unsigned rt = v.real_x100 ? mb_tenths(v.real_x100) : 0u, tt = v.frame_x100 ? mb_tenths(v.frame_x100) : 0u;
    if (tt)
        snprintf(put(MBF_FRAME, WHITE), 64, "%u.%u", tt / 10u, tt % 10u);
    else if (v.total_fps >= 0)
        snprintf(put(MBF_FRAME, WHITE), 64, "%d", v.total_fps);
    if (rt)
        snprintf(put(MBF_REAL, WHITE), 64, "%u.%u", rt / 10u, rt % 10u);
    else if (v.real_fps >= 0)
        snprintf(put(MBF_REAL, WHITE), 64, "%d", v.real_fps);
    /* GEN: FRAME - REAL as the two round (format_gen), "0.0" while frame generation is off */
    const unsigned gt = tt > rt ? tt - rt : 0u;
    /* F5h: the dynamic count's x4 fallback (30 real + 1 generated, 2 vblanks each) - MF_STAT has no '+' */
    const char *const gx = v.f5h && v.fg_on ? " (X2/30)" : "";
    if (v.f4 && !v.fg_on)
        snprintf(put(MBF_GEN, WHITE), 64, "0.0");
    else if (rt && tt)
        snprintf(put(MBF_GEN, WHITE), 64, "%u.%u%s", gt / 10u, gt % 10u, gx);
    else if (v.total_fps >= 0 && v.real_fps >= 0)
        snprintf(put(MBF_GEN, WHITE), 64, "%d%s", v.total_fps - v.real_fps, gx);
    if (v.cpu_c >= 0)
        snprintf(put(MBF_CPU_C, md_level_col(v.cpu_c, 70, 85)), 64, "%d°C", v.cpu_c);
    if (v.cpu_pct >= 0)
        snprintf(put(MBF_CPU_PCT, WHITE), 64, "%d%%", v.cpu_pct);
    if (v.gpu_c >= 0)
        snprintf(put(MBF_GPU_C, md_level_col(v.gpu_c, 70, 85)), 64, "%d°C", v.gpu_c);
    if (v.gpu_mhz > 0)
        snprintf(put(MBF_GPU_MHZ, WHITE), 64, "%dMHz", v.gpu_mhz);
    if (v.gpu_pct >= 0 && v.gpu_pct <= 100) /* F5f */
        snprintf(put(MBF_GPU_PCT, WHITE), 64, "%d%%", v.gpu_pct);
    if (v.fan_pct >= 0)
        snprintf(put(MBF_FAN, md_level_col(v.fan_pct, 70, 90)), 64, "%d%%", v.fan_pct);
    if (v.rin_w && v.rin_h)
        snprintf(put(MBF_RENDER, WHITE), 64, "%ux%u", v.rin_w, v.rin_h);
    if (v.draws >= 0)
        snprintf(put(MBF_DRAW, WHITE), 64, "%s%d", v.dapx >= 5 ? "~" : "", v.draws);
    if (v.prims > 0) /* fg_status.hpp format_prims: "845", "845K", "2.35M"; ~ when 5 % or more were guessed */
    {
        const char *apx = v.papx >= 5 ? "~" : "";
        const unsigned long long p = (unsigned long long)v.prims;
        if (p < 1000u)
            snprintf(put(MBF_PRIM, WHITE), 64, "%s%llu", apx, p);
        else if (p < 999500u)
            snprintf(put(MBF_PRIM, WHITE), 64, "%s%lluK", apx, (p + 500u) / 1000u);
        else
        {
            const unsigned long long h = (p + 5000u) / 10000u; /* hundredths of a million */
            snprintf(put(MBF_PRIM, WHITE), 64, "%s%llu.%02lluM", apx, h / 100u, h % 100u);
        }
    }
    {
        char u[64];
        if (mb_ups(u, sizeof(u), v))
            memcpy(put(MBF_UPS, WHITE), u, sizeof(u));
    }
    if (v.power_w > 0)
        snprintf(put(MBF_APU, WHITE), 64, "%dW", v.power_w);
    if (v.hdr == 0 || v.hdr == 1)
        snprintf(put(MBF_OUT, WHITE), 64, "%s", v.hdr ? "HDR 10-BIT" : "SDR 8-BIT");

    /* 2. layout_bar: cells by group, a cont field under the same label merged, OnionHEN's gaps x (26 px / kRefFontSize
     * 18) */
    const float scale = 26.f / 18.f;
    const float pair_gap = 8.f * scale, val_gap = 10.f * scale, sep_gap = 10.f * scale, after_sep = 16.f * scale;
    const float inset = 24.f; /* overlay_layout.hpp kEdgeInset */
    const float max_w = (float)MB_W - 2.f * inset, row_h = 42.f, margin_top = 7.f;
    struct piece
    {
        const char *text;
        float w;
        md_rgb k;
    };
    /* A field puts one or two pieces in its cell (label + value), and a field without a value is left out, so the fields
     * of one group around it join one cell: up to every field in one cell. 8 was too few: with no sensor readings
     * and no DRAW / PRIM yet (the bar's first second), FRAME REAL GEN RENDER UPS OUT made 12 pieces and the 10th wrote
     * over n (2026-12-10, F4z: SIGSEGV in menu_thread the moment STATS went on; tests/statbar_test.cpp). */
    struct cell
    {
        piece p[2 * MBF_COUNT];
        float gap[2 * MBF_COUNT];
        int n;
        float w;
    };
    cell cells[MBF_COUNT];
    int nc = 0, last_group = -1;
    const char *last_label = nullptr;
    for (int f = 0; f < MBF_COUNT; f++)
    {
        if (!have[f])
            continue;
        const mb_field &info = k_mb_fields[f];
        if (info.group != last_group)
        {
            cells[nc++] = cell{};
            last_group = info.group;
            last_label = nullptr;
        }
        cell &c = cells[nc - 1];
        const bool merge = info.cont && last_label && strcmp(last_label, info.label) == 0;
        if (!merge)
        {
            if (c.n)
                c.gap[c.n - 1] = val_gap;
            c.p[c.n] = piece{info.label, md_text_w(MF_STAT, info.label, 0.f), k_mb_group[info.group]};
            c.gap[c.n++] = pair_gap;
        }
        else if (c.n)
            c.gap[c.n - 1] = val_gap;
        c.p[c.n] = piece{val[f], md_text_w(MF_STAT, val[f], 0.f), vrgb[f]};
        c.gap[c.n++] = 0.f;
        last_label = info.label;
    }
    if (!nc)
        return 0;
    for (int i = 0; i < nc; i++)
    {
        cells[i].w = 0.f;
        for (int k = 0; k < cells[i].n; k++)
            cells[i].w += cells[i].p[k].w + cells[i].gap[k];
    }
    /* 3. greedy rows */
    const float sep_w = md_text_w(MF_STAT, "|", 0.f), sep_span = sep_gap + sep_w + after_sep;
    int row_first[MBF_COUNT + 1], nrows = 0;
    float row_w[MBF_COUNT];
    for (int i = 0; i < nc; i++)
        if (nrows == 0 || row_w[nrows - 1] + sep_span + cells[i].w > max_w) /* a new row (never an empty one) */
            row_first[nrows] = i, row_w[nrows++] = cells[i].w;
        else
            row_w[nrows - 1] += sep_span + cells[i].w;
    row_first[nrows] = nc;
    /* 4. the band behind the rows, as wide as the longest row: black at MB_BG_A (F5e, owner 2026-12-11: lighter than
     * overlay_mod.cpp's kBgAlpha 180/255, so the game shows through; the text gets md_stext's shadow in step 5 to stay
     * readable over a bright picture) */
    float wmax = 0.f;
    for (int r = 0; r < nrows; r++)
        wmax = md_max(wmax, row_w[r]);
    float top = v.bottom ? MB_VIS_BOTTOM - (float)nrows * row_h : 0.f;
    if (top < 0.f)
        top = 0.f;
    {
        int x0 = (int)(((float)MB_W - wmax) / 2.f - inset), x1 = (int)(((float)MB_W + wmax) / 2.f + inset + 1.f);
        int y0 = (int)top, y1 = (int)(top + (float)nrows * row_h);
        md_box(x0, y0, x1, y1);
        uint16_t bg[4] = {0, 0, 0, 0};
        md_over(bg, md_rgb{0, 0, 0}, MB_BG_A);
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++)
                memcpy(md_px(cv, x, y), bg, 8);
    }
    /* 5. the text: labels in their group's colour, values white (temperatures and fan amber / red as OnionHEN's
     * level_rgb), the separators light grey (0xBFBFBF), each row centred */
    for (int r = 0; r < nrows; r++)
    {
        float x = ((float)MB_W - row_w[r]) / 2.f;
        if (x < inset)
            x = inset;
        const float y = top + (float)r * row_h + margin_top;
        for (int i = row_first[r]; i < row_first[r + 1]; i++)
        {
            if (i > row_first[r])
            {
                x += sep_gap;
                mb_text(cv, x, y, "|", md_rgb{191, 191, 191});
                x += sep_w + after_sep;
            }
            const cell &c = cells[i];
            for (int k = 0; k < c.n; k++)
            {
                mb_text(cv, x, y, c.p[k].text, c.p[k].k);
                x += c.p[k].w + c.gap[k];
            }
        }
    }
    return nrows;
}

/* ---- the display layout ---- */
static uint32_t g_md_dx[128], g_md_dy[128];
static void md_init_tiling(void)
{
    for (uint32_t i = 0; i < 128; i++)
    {
        g_md_dx[i] = ((i << 2) & 0x0Cu) ^ ((i << 5) & 0x380u) ^ ((i << 4) & 0x400u) ^ ((i << 6) & 0x800u) ^
                     ((i << 9) & 0xA000u);
        g_md_dy[i] = ((i << 4) & 0x70u) ^ ((i << 5) & 0xF00u) ^ ((i << 9) & 0x1000u) ^ ((i << 8) & 0x4000u);
    }
}
/* a region texel's index in tile-ordered picture arrays (tw tiles a row, MD_TILE_TEXELS each) */
static inline uint32_t md_tile_index(uint32_t x, uint32_t y, uint32_t tw)
{
    return ((y >> 7) * tw + (x >> 7)) * MD_TILE_TEXELS + ((g_md_dx[x & 127] ^ g_md_dy[y & 127]) >> 2);
}
/* a picture blended into the display buffers: its tiles, and its arrays in the display format (md_convert) */
struct md_layer
{
    uint32_t tx0, ty0, tw, th; /* its first tile and tile counts in the display buffer (30 tiles a row) */
    const uint32_t *col;
    const uint8_t *alpha;
    bool hdr;
};

/* the canvas -> the menu arrays in the display format. col: MD_TILES * MD_TILE_TEXELS texels; alpha: as many bytes
 * (HDR only; SDR keeps alpha in the texel's top byte) */
static void md_convert(const uint16_t *cv, uint32_t *col, uint8_t *alpha, bool hdr, uint32_t w = MD_W,
                       uint32_t h = MD_H)
{
    const uint32_t tw = w / 128u;
    for (uint32_t y = 0; y < h; y++)
    {
        const uint16_t *c = cv + (size_t)y * w * 4u;
        uint64_t last_key = ~0ull; /* the previous texel of the row: most of the panel repeats along a row */
        uint32_t last_col = 0;
        uint8_t last_a = 0;
        for (uint32_t x = 0; x < w; x++, c += 4)
        {
            const uint32_t idx = md_tile_index(x, y, tw);
            if (hdr)
            {
                uint64_t key;
                memcpy(&key, c, 8);
                if (key == last_key)
                {
                    col[idx] = last_col;
                    alpha[idx] = last_a;
                    continue;
                }
                last_key = key;
            }
            const uint32_t a8 = ((uint32_t)c[3] * 255u + 32767u) / 65535u;
            if (!hdr)
            {
                uint32_t r = ((uint32_t)c[0] * 255u + 32767u) / 65535u, g = ((uint32_t)c[1] * 255u + 32767u) / 65535u,
                         b = ((uint32_t)c[2] * 255u + 32767u) / 65535u;
                col[idx] = r | (g << 8) | (b << 16) | (a8 << 24);
                continue;
            }
            if (!a8)
            {
                col[idx] = last_col = 0;
                alpha[idx] = last_a = 0;
                continue;
            }
            /* unpremultiply -> sRGB code -> linear -> BT.2020 -> PQ code, premultiplied again */
            const float inv = 255.f / (float)c[3];
            float lin[3];
            for (int k = 0; k < 3; k++)
            {
                int code = (int)((float)c[k] * inv + 0.5f);
                lin[k] = g_mf_srgb_lin[code < 0 ? 0 : code > 255 ? 255 : code];
            }
            const float l2020[3] = {0.6274f * lin[0] + 0.3293f * lin[1] + 0.0433f * lin[2],
                                    0.0691f * lin[0] + 0.9195f * lin[1] + 0.0114f * lin[2],
                                    0.0164f * lin[0] + 0.0880f * lin[1] + 0.8956f * lin[2]};
            uint32_t pq[3];
            for (int k = 0; k < 3; k++)
            {
                const int i = (int)(md_sqrt(md_clip01(l2020[k])) * 4095.f + 0.5f);
                pq[k] = (uint32_t)g_mf_pq[i > 4095 ? 4095 : i] * a8 / 255u;
            }
            col[idx] = last_col = pq[0] | (pq[1] << 10) | (pq[2] << 20);
            alpha[idx] = last_a = (uint8_t)a8;
        }
    }
}

/* one tile: dst = menu + src * (1 - alpha), 8 texels at a time, streaming stores */
__attribute__((target("avx2"))) static void md_blend_tile_sdr(uint8_t *dst, const uint8_t *src, const uint32_t *col)
{
    const __m256i z = _mm256_setzero_si256(), k256 = _mm256_set1_epi16(256);
    for (uint32_t i = 0; i < MD_TILE_TEXELS; i += 8)
    {
        const __m256i d = _mm256_load_si256((const __m256i *)(src + i * 4u));
        const __m256i s = _mm256_load_si256((const __m256i *)(col + i));
        if (_mm256_testz_si256(s, s)) /* nothing of the menu here */
        {
            _mm256_stream_si256((__m256i *)(dst + i * 4u), d);
            continue;
        }
        const __m256i slo = _mm256_unpacklo_epi8(s, z), shi = _mm256_unpackhi_epi8(s, z);
        __m256i alo = _mm256_shufflehi_epi16(_mm256_shufflelo_epi16(slo, 0xFF), 0xFF);
        __m256i ahi = _mm256_shufflehi_epi16(_mm256_shufflelo_epi16(shi, 0xFF), 0xFF);
        alo = _mm256_sub_epi16(_mm256_sub_epi16(k256, alo), _mm256_srli_epi16(alo, 7)); /* 256 - a - a/128 */
        ahi = _mm256_sub_epi16(_mm256_sub_epi16(k256, ahi), _mm256_srli_epi16(ahi, 7));
        const __m256i dlo = _mm256_srli_epi16(_mm256_mullo_epi16(_mm256_unpacklo_epi8(d, z), alo), 8);
        const __m256i dhi = _mm256_srli_epi16(_mm256_mullo_epi16(_mm256_unpackhi_epi8(d, z), ahi), 8);
        _mm256_stream_si256((__m256i *)(dst + i * 4u), _mm256_adds_epu8(_mm256_packus_epi16(dlo, dhi), s));
    }
}
__attribute__((target("avx2"))) static void md_blend_tile_hdr(uint8_t *dst, const uint8_t *src, const uint32_t *col,
                                                               const uint8_t *alpha)
{
    const __m256i m10 = _mm256_set1_epi32(0x3ff), k256 = _mm256_set1_epi32(256),
                  top = _mm256_set1_epi32((int)0xC0000000u);
    for (uint32_t i = 0; i < MD_TILE_TEXELS; i += 8)
    {
        const __m256i d = _mm256_load_si256((const __m256i *)(src + i * 4u));
        const __m256i a = _mm256_cvtepu8_epi32(_mm_loadl_epi64((const __m128i *)(alpha + i)));
        if (_mm256_testz_si256(a, a))
        {
            _mm256_stream_si256((__m256i *)(dst + i * 4u), d);
            continue;
        }
        const __m256i s = _mm256_load_si256((const __m256i *)(col + i));
        const __m256i ia = _mm256_sub_epi32(_mm256_sub_epi32(k256, a), _mm256_srli_epi32(a, 7));
        __m256i out = _mm256_and_si256(d, top);
        for (int sh = 0; sh < 30; sh += 10)
        {
            const __m256i dc = _mm256_and_si256(_mm256_srli_epi32(d, sh), m10);
            const __m256i sc = _mm256_and_si256(_mm256_srli_epi32(s, sh), m10);
            const __m256i c =
                _mm256_min_epu32(_mm256_add_epi32(_mm256_srli_epi32(_mm256_mullo_epi32(dc, ia), 8), sc), m10);
            out = _mm256_or_si256(out, _mm256_slli_epi32(c, sh));
        }
        _mm256_stream_si256((__m256i *)(dst + i * 4u), out);
    }
}
__attribute__((target("avx2"))) static void md_copy_tile(uint8_t *dst, const uint8_t *src)
{
    for (uint32_t o = 0; o < 65536u; o += 128)
    {
        const __m256i a = _mm256_load_si256((const __m256i *)(src + o));
        const __m256i b = _mm256_load_si256((const __m256i *)(src + o + 32));
        const __m256i c = _mm256_load_si256((const __m256i *)(src + o + 64));
        const __m256i e = _mm256_load_si256((const __m256i *)(src + o + 96));
        _mm256_stream_si256((__m256i *)(dst + o), a);
        _mm256_stream_si256((__m256i *)(dst + o + 32), b);
        _mm256_stream_si256((__m256i *)(dst + o + 64), c);
        _mm256_stream_si256((__m256i *)(dst + o + 96), e);
    }
}
/* a whole frame (bytes: whole tiles, 30 to a row) into a display buffer, each layer blended into its tiles on the way
 * (layers do not overlap) */
static void md_copy_frame(void *dst, const void *src, size_t bytes, const md_layer *ly, int nly)
{
    const size_t tiles = bytes / 65536u;
    for (size_t t = 0; t < tiles; t++)
    {
        uint8_t *d = (uint8_t *)dst + t * 65536u;
        const uint8_t *s = (const uint8_t *)src + t * 65536u;
        const uint32_t tx = (uint32_t)(t % MD_BUF_TPR), ty = (uint32_t)(t / MD_BUF_TPR);
        const md_layer *l = nullptr;
        for (int i = 0; i < nly && !l; i++)
            if (ly[i].col && tx >= ly[i].tx0 && tx < ly[i].tx0 + ly[i].tw && ty >= ly[i].ty0 &&
                ty < ly[i].ty0 + ly[i].th)
                l = &ly[i];
        if (l)
        {
            const size_t k = (size_t)(ty - l->ty0) * l->tw + (tx - l->tx0);
            if (l->hdr)
                md_blend_tile_hdr(d, s, l->col + k * MD_TILE_TEXELS, l->alpha + k * MD_TILE_TEXELS);
            else
                md_blend_tile_sdr(d, s, l->col + k * MD_TILE_TEXELS);
        }
        else
            md_copy_tile(d, s);
    }
    if (tiles * 65536u < bytes)
        memcpy((uint8_t *)dst + tiles * 65536u, (const uint8_t *)src + tiles * 65536u, bytes - tiles * 65536u);
    _mm_sfence();
}
