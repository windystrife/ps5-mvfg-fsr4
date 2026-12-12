/* menu.inc - the in-game menu (loop_label_inline.inc). Idea after LPZ Framegen's menu (Lilpez, GPL-3.0); written for
 * this project. Its look and compositing are menu_draw.h (previewed on a PC with menu_preview.py).
 *
 * Open / close: hold L1 + R1 and click the touchpad. In the menu: Up / Down select, Left / Right / Cross change,
 * Circle goes back a page (closes the menu on the main page). While it is open (and while the shortcut's buttons stay
 * held) the game gets a neutral pad.
 *
 * Input: the game's scePadReadState GOT slot (eboot+0xa3ea780, libScePad NID YndgXqQVV7c) points to menu_pad_hook,
 * which calls the original and runs the menu on the buttons - on the game's input thread, memory only. The menu only
 * opens while our loop is putting frames on screen (a frame in the last 0.3 s), so it can never be open unseen.
 * Settings: every row is one or more of the /data/ps5-fg-* switches the module already reads; the worker writes them
 * (menu_poll, from poll_live_switches), so they apply live and stay for the next launch. A row whose switches were set
 * by hand to a mix no value stands for shows OTHER / MIXED and leaves them alone until it is changed.
 * Presets: the Preset row sets the frame-generation and picture rows together (Mode, Generator, Sharpness, Color, Motion
 * blur, HUD, Scene changes, Character guard, LSFG flow scale) - never the overlay, skip intro or the XML patches. Four
 * are built in and worked out for this console and screen (AUTO, SHARP, CLEAN UI, LIGHT); the players' own are .txt
 * files of key=value lines in /data/ps5-fg-presets/ (listed by the payload at launch in /data/ps5-fg-preset-list.txt -
 * the module cannot list a folder), and "Save as preset" writes one. The row shows the preset the rows match: CUSTOM
 * when they match none, STOCK at the shipped defaults.
 * Drawing: a low-priority thread renders the menu when something on it changes (md_render, ~20-40 ms) and converts it
 * into the display format (md_convert) in one of two buffers; the present thread blends the finished one into every
 * frame it shows, during the copy show() makes anyway (md_copy_frame: the region's 72 tiles blended, the rest copied).
 * The stats overlay (top left, small text: real / total fps, CPU and GPU temperature, CPU use, GPU clock, fan) is a
 * second picture the same way, drawn into every shown frame while /data/ps5-fg-stats is on (Game patches: Overlay).
 * Memory: ~22 MiB of CPU-mapped memory from the driver's pool, taken at bring-up (menu_alloc_vma, lsfg_test.cpp) - the
 * module's own direct-memory heap gets no chunks late in the game (2026-11-30: 79 tries, 0 chunks); direct memory at the
 * first opening is only the fallback. */
#include "menu_draw.h"
#define G6_HAS_MENU 1 /* lsfg_test.cpp: give the menu its memory at bring-up */

#define MENU_PAD_GOT (GAME_BASE + 0xa3ea780ull) /* scePadReadState */
#define MB_OPTIONS 0x8u
#define MB_UP 0x10u
#define MB_RIGHT 0x20u
#define MB_DOWN 0x40u
#define MB_LEFT 0x80u
#define MB_L1 0x400u
#define MB_R1 0x800u
#define MB_CIRCLE 0x2000u
#define MB_CROSS 0x4000u
#define MB_TOUCHPAD 0x100000u
#define MENU_COMBO (MB_L1 | MB_R1 | MB_TOUCHPAD)
#define MENU_FRAME_BYTES (3840ull * 2176ull * 4ull) /* the layout menu_draw.h places its region in */

static volatile int g_ival[IT_COUNT] = {}; /* every row's value (menu_draw.h IT_*) */
static volatile bool g_menu_open = false;
static volatile int g_menu_page = 0;
static volatile int g_menu_sel = 0;
static volatile uint32_t g_menu_change = 1; /* bumped on every visible change (the menu is drawn again) */
static volatile uint32_t g_menu_values = 0; /* bumped on every value change (the worker writes the switches) */
static uint32_t g_menu_values_applied = 0;
#if G6_FSR4_F4
/* F4k (fsr4/fsr4_f4k.inc): the action rows' presses, and each row's last result as its help ("Last: ...") */
static volatile uint32_t g_f4k_req = 0, g_f4k_req_fg = 0, g_f4k_last_seq = 0;
static volatile uint32_t g_f4r_kit_req = 0; /* F4r: the render-switch test's presses */
static char g_f4k_last[3][160] = {"", "", ""}; /* the rows' last results: comparison, frame gen set, render-switch test */
/* F6g: the Frame gen row's layout before a press turned it OFF (1 ON, 2 ON X3, 3 ON X4): ON comes back at it */
static int g_f4fg_last_on = 1;
static uint32_t f5_gens_cap(void); /* fsr4/fsr4_f4s.inc (F5): the generated frames a real one may carry */
#endif
static bool g_menu_was_open = false;
static uint64_t g_menu_orig_pad = 0;
static int g_menu_hook_rc = -1; /* 0 = hooked */
static volatile uint64_t g_menu_pad_calls = 0, g_menu_masked = 0, g_menu_opens = 0;
static volatile uint64_t g_menu_last_show = 0; /* tsc of the last frame show() put on screen that could carry it */
static uint64_t g_menu_install_t = 0;
static bool g_menu_pad_logged = false;

/* input state (game thread). The game reads more than one pad handle a frame (2026-11-30: ~77 reads a second at
 * 40 fps): presses taken read-to-read across handles fired on nearly every read (the selection raced, the shortcut
 * toggled the menu on and off while held). So each handle keeps its last buttons and the menu works on all of them
 * together (a handle not read for 0.1 s drops out). */
#define MPAD_MAX 8
struct mpad_slot
{
    int32_t handle;
    uint32_t b;
    uint64_t t, reads;
};
static mpad_slot g_mpads[MPAD_MAX];
static int g_mnpads = 0;
static volatile int g_mpad_lock = 0; /* the pad hook's; the worker takes it too while it rebuilds the pages */
static uint32_t g_mpad_prev = 0;     /* the handles' buttons together, at the previous read */
static uint64_t g_mpad_repeat_t = 0;
static bool g_mpad_hold = false; /* the shortcut toggled: the game gets nothing until its buttons are released */

static void mpad_lock(void)
{
    while (__atomic_exchange_n(&g_mpad_lock, 1, __ATOMIC_ACQUIRE))
        __asm__ volatile("pause");
}
static void mpad_unlock(void)
{
    __atomic_store_n(&g_mpad_lock, 0, __ATOMIC_RELEASE);
}

static bool flag_on(const char *name)
{
    char p[64];
    snprintf(p, sizeof(p), "/data/ps5-fg-%s", name);
    return sw_on(p); /* loop_label_inline.inc's switch cache: the worker never waits on /data */
}
static void flag_set(const char *name, bool on)
{
    char p[64];
    snprintf(p, sizeof(p), "/data/ps5-fg-%s", name);
    sw_set(p, on); /* at once in the cache; the housekeeping thread writes it */
}
static bool menu_stats_on(void)
{
    return (g_ival[IT_OVERLAY] & OVL_STATS) != 0;
}
/* THE STATUS BANNER (2026-12-03): one or two short lines in the top-right corner (top left until 2026-12-04), in a picture the stats overlay's size,
 * shown whether the overlay is on or not. It says what frame generation is doing when the player has to wait:
 * starting (it takes a while after the game's world is reached), on, and a render / output change that waits for
 * the game's reset (a short hitch). Before the module is in the game nothing of ours can draw: that part is the
 * payload's notification (native/one/ps5fg.c). The menu thread sets it and draws it; the present thread only reads
 * "until". Capitals only (the overlay's font). */
static char g_note[2][40];
static volatile uint64_t g_note_t0 = 0, g_note_ns = 0; /* shown from t0 (tsc) for ns; 0: none */
static volatile uint32_t g_note_seq = 0;
static bool menu_note_on(void)
{
    const uint64_t t0 = __atomic_load_n(&g_note_t0, __ATOMIC_ACQUIRE);
    return t0 != 0 && TSC_NS(t0, tsc()) < __atomic_load_n(&g_note_ns, __ATOMIC_ACQUIRE);
}
static void menu_note(const char *l1, const char *l2, unsigned ms)
{
    snprintf(g_note[0], sizeof(g_note[0]), "%s", l1 ? l1 : "");
    snprintf(g_note[1], sizeof(g_note[1]), "%s", l2 ? l2 : "");
    __atomic_store_n(&g_note_ns, (uint64_t)ms * 1000000ull, __ATOMIC_RELEASE);
    __atomic_store_n(&g_note_t0, tsc(), __ATOMIC_RELEASE);
    g_note_seq++;
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "banner: %s%s%s (%u ms)\n", g_note[0], g_note[1][0] ? " / " : "", g_note[1], ms);
}
static bool menu_hdr_now(void)
{
#if G6_MVFG
    return g_fg_hdr;
#else
    return false;
#endif
}

/* ---- the console and the screen, for the presets: the console by its direct memory (as the payload tells them
 * apart, native/one/patches.inc), the screen by sceVideoOutIsOutputSupported(15) at bring-up or the measured
 * refresh ---- */
extern "C" int64_t sceKernelGetDirectMemorySize(void);
static int g_menu_model = 0; /* 0 not known, 1 base PS5, 2 PS5 Pro */
static int64_t g_menu_dms_mib = 0;
static volatile int g_hz_offered = -1; /* 120 Hz output offered: 1 yes, 0 no, -1 not asked yet */
static bool menu_screen_120(void)
{
    if (g_hz_offered > 0)
        return true;
    return g_vblank_ticks && (double)g_tsc_hz / (double)g_vblank_ticks >= 100.0;
}

/* ---- page 3, the players' own XML patches. The payload lists every entry it found at launch in
 * /data/ps5-fg-xml-list.txt (native/one/user_patches.inc: id, state, file, name, note, detail, tab-separated); an entry
 * is switched on by /data/ps5-fg-xml-<id> and applied at the next launch. The worker reads the list once
 * (menu_read_switches); the pad hook only moves pointers (mx_build_rows, mx_pad). ---- */
#define MX_LIST "/data/ps5-framegen-logs/ps5-fg-xml-list.txt"
#define MX_MAX 64
#define MX_FIT 7 /* entries on one screen; more than that: MX_PER a screen and "More patches" */
#define MX_PER 6
struct mx_entry
{
    char id[9];
    char label[96];
    char help[2][200]; /* switched [off, on] */
    bool usable;
};
static mx_entry g_mx[MX_MAX];
static int g_mx_n = 0;
static volatile int g_mx_on[MX_MAX] = {};
static volatile int g_mx_off = 0; /* the first entry on the screen */
static const char *const MX_ONOFF[4] = {"OFF", "ON", "", ""};
static const char *const MX_NA[4] = {"UNAVAILABLE", "", "", ""};
static const char *const MX_NONE[4] = {"", "", "", ""};

static int mx_shown(void)
{
    if (g_mx_n <= MX_FIT)
        return g_mx_n;
    return g_mx_n - g_mx_off < MX_PER ? g_mx_n - g_mx_off : MX_PER;
}
static void mx_row(int r, const char *icon, const char *label, int nvals, const char *const *vals, const char *help,
                   bool info)
{
    md_item &it = g_md_xitems[r];
    it.icon = icon, it.label = label, it.nvals = nvals, it.help = help, it.info = info;
    for (int j = 0; j < MD_MAX_VALS; j++)
        it.vals[j] = j < 4 ? vals[j] : "";
}
static void mx_build_rows(void)
{
    int r = 0;
    if (!g_mx_n)
        mx_row(r++, "◈", "No XML patches found", 0, MX_NONE,
               "Put .xml files in /data/ps5-fg-patches/ (or use the PS\nPatch System's file), then launch the game again.",
               true);
    const int shown = mx_shown();
    for (int i = 0; i < shown; i++)
    {
        const int k = g_mx_off + i;
        const mx_entry &e = g_mx[k];
        mx_row(r++, "◈", e.label, e.usable ? 2 : 1, e.usable ? MX_ONOFF : MX_NA, e.help[e.usable && g_mx_on[k] ? 1 : 0],
               false);
    }
    if (g_mx_n > MX_FIT)
        mx_row(r++, "↻", "More patches", 0, MX_NONE, "The next patches in the list.\nCircle goes back.", false);
    g_md_xcount = r;
}
/* the value page 3's row i shows */
static int mx_row_val(int i)
{
    const int k = g_mx_off + i;
    return g_mx_n && i < mx_shown() && g_mx[k].usable ? g_mx_on[k] : 0;
}
static int mx_count_on(void)
{
    int n = 0;
    for (int k = 0; k < g_mx_n; k++)
        n += g_mx[k].usable && g_mx_on[k];
    return n;
}
/* the help's second line for an entry: what the last launch did with it, and what the switch now means */
static void mx_state_line(char *s, size_t n, const char *state, const char *detail, bool on)
{
    if (strcmp(state, "na") == 0)
        snprintf(s, n, "Cannot be used: %s", detail[0] ? detail : "see ps5-fg-loader.txt");
    else if (strcmp(state, "applied") == 0 || strcmp(state, "already") == 0)
        snprintf(s, n, on ? "Applied at this launch." : "Switched off: gone at the next launch.");
    else if (strcmp(state, "skipped") == 0)
        snprintf(s, n, on ? "Not applied at this launch: %s" : "Switched off (it was not applied: %s)", detail);
    else
        snprintf(s, n, on ? "Switched on: applies at the next launch." : "Off. ON applies it at the next launch.");
}
/* a small file, whole (the worker); its length, -1 when it cannot be opened */
static ssize_t menu_read_file(const char *path, char *buf, size_t cap)
{
    ssize_t n = 0;
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
    {
        buf[0] = 0;
        return -1;
    }
    ssize_t r;
    while (n < (ssize_t)cap - 1 && (r = read(fd, buf + n, cap - 1 - (size_t)n)) > 0)
        n += r;
    close(fd);
    buf[n > 0 ? n : 0] = 0;
    return n;
}
/* the payload's list -> g_mx (the worker, once) */
static void mx_load(void)
{
    static char buf[48 * 1024];
    g_mx_n = 0;
    const ssize_t got = menu_read_file(MX_LIST, buf, sizeof(buf));
    const float hw = (float)(MD_W - 2 * MD_L);
    char *next = nullptr;
    for (char *line = buf; line && *line && g_mx_n < MX_MAX; line = next)
    {
        next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        if (line[0] == '#')
            continue;
        const char *f[6] = {"", "", "", "", "", ""};
        int nf = 0;
        for (char *p = line; p && nf < 6;)
        {
            f[nf++] = p;
            p = strchr(p, '\t');
            if (p)
                *p++ = 0;
        }
        if (nf < 4 || strlen(f[0]) != 8)
            continue;
        mx_entry &e = g_mx[g_mx_n];
        memcpy(e.id, f[0], 9);
        e.usable = strcmp(f[1], "na") != 0;
        snprintf(e.label, sizeof(e.label), "%s", f[3]);
        char l1[256], l2[256], c1[256], c2[256];
        if (f[4][0])
            snprintf(l1, sizeof(l1), "%s", f[4]);
        else
            snprintf(l1, sizeof(l1), "From %s.", f[2]);
        const char *a = md_fit(MF_HELP, l1, hw, c1, sizeof(c1));
        for (int v = 0; v < 2; v++)
        {
            mx_state_line(l2, sizeof(l2), f[1], f[5], v == 1);
            snprintf(e.help[v], sizeof(e.help[v]), "%s\n%s", a, md_fit(MF_HELP, l2, hw, c2, sizeof(c2)));
        }
        g_mx_n++;
    }
    for (int k = 0; k < g_mx_n; k++)
    {
        char name[24];
        snprintf(name, sizeof(name), "xml-%s", g_mx[k].id);
        g_mx_on[k] = g_mx[k].usable && flag_on(name);
    }
    g_mx_off = 0;
    mx_build_rows();
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "menu: %d XML patch entr%s from %s\n", g_mx_n, g_mx_n == 1 ? "y" : "ies",
         got >= 0 ? MX_LIST : "nowhere (no list: the payload writes it at launch)");
}
/* the pad on page 3 (the game's input thread: memory only) */
static void mx_pad(int s, uint32_t pressed)
{
    const int shown = mx_shown();
    if (s < shown)
    {
        const int k = g_mx_off + s;
        if (g_mx[k].usable && (pressed & (MB_LEFT | MB_RIGHT | MB_CROSS)))
        {
            g_mx_on[k] = !g_mx_on[k];
            g_md_xitems[s].help = g_mx[k].help[g_mx_on[k] ? 1 : 0];
            g_menu_values++, g_menu_change++;
        }
        return;
    }
    if (g_mx_n > MX_FIT && s == shown && (pressed & (MB_CROSS | MB_RIGHT)))
    {
        g_mx_off = g_mx_off + MX_PER < g_mx_n ? g_mx_off + MX_PER : 0;
        mx_build_rows();
        g_menu_sel = mx_shown(); /* still on "More patches" */
        g_menu_change++;
    }
}

/* ---- presets ---- */
#define MP_BUILTIN 3
#define MP_USER_MAX 10
#define MP_AUTO_VAL -2 /* a player's "key=auto": what AUTO picks on this console */
#define MP_DIR "/data/ps5-fg-presets"
#define MP_LIST "/data/ps5-framegen-logs/ps5-fg-preset-list.txt"
struct mp_preset
{
    char name[16];      /* as the row shows it: capitals, digits, spaces, - . % */
    char file[48];      /* a player's: its file in MP_DIR */
    int8_t v[IT_COUNT]; /* -1: the row is left as it is */
};
static mp_preset g_mp[MP_BUILTIN + MP_USER_MAX];
static volatile int g_mp_n = MP_BUILTIN;
static volatile int g_mp_pick = -1; /* the preset picked last: shown while the rows match it (presets can be alike) */
static volatile uint32_t g_mp_save_req = 0;
static uint32_t g_mp_save_done = 0;
static char g_mp_help[2][400];
static int g_mp_help_i = 0;
static char g_mp_save_help[240] =
    "Saves these settings as a .txt file in /data/ps5-fg-\npresets/: it joins the Preset row. Share it with others.";
/* the keys of a preset file, and the values each one takes (in the row's order) */
struct mp_key
{
    const char *key;
    int id;
    const char *names[5];
};
static const mp_key MP_KEYS[] = {
    {"mode", IT_MODE, {"40-120", "60-120", "30-60", "unlocked", "off"}},
    {"generator", IT_GEN, {"motion", "lsfg", "fsr3", nullptr, nullptr}},
    {"sharpness", IT_RCAS, {"off", "low", "med", "high", nullptr}},
    {"color", IT_COLOR, {"off", "subtle", "vivid", "cinema", nullptr}},
    {"blur", IT_BLUR, {"on", "off", nullptr, nullptr, nullptr}},
    {"hud", IT_HUD, {"detect", "always", "soft", nullptr, nullptr}},
    {"uimask", IT_UIMASK, {"on", "off", "show", nullptr, nullptr}},
    {"scenes", IT_SCENE, {"real", "blend", nullptr, nullptr, nullptr}},
    {"guard", IT_GUARD, {"on", "off", nullptr, nullptr, nullptr}},
    {"flow", IT_FLOW, {"auto", "50", "75", "100", nullptr}},
    {"antilag", IT_ANTILAG, {"off", "on", nullptr, nullptr, nullptr}},
};
#define MP_NKEYS ((int)(sizeof(MP_KEYS) / sizeof(MP_KEYS[0])))

/* the built-in presets, worked out for this console, screen and output (memory only) */
static void mp_builtin(int k, mp_preset &p)
{
    static const char *const NAMES[MP_BUILTIN] = {"AUTO", "QUALITY", "PERFORMANCE"};
    const bool pro = g_menu_model == 2, hdr = menu_hdr_now();
    snprintf(p.name, sizeof(p.name), "%s", NAMES[k]);
    p.file[0] = 0;
    memset(p.v, -1, sizeof(p.v));
    p.v[IT_MODE] = pro && menu_screen_120() ? MODE_40_120 : MODE_30_60; /* 60 -> 120 dips in busy places */
    p.v[IT_GEN] = GEN_MOTION;
    p.v[IT_RCAS] = pro ? 1 : 0; /* LOW on a Pro; a base PS5 keeps its GPU time */
    p.v[IT_COLOR] = 0;
    p.v[IT_BLUR] = BLUR_OFF;
    p.v[IT_HUD] = hdr ? HUD_ALWAYS : HUD_DETECT; /* in HDR the HUD is harder to see: always from the real frame */
    p.v[IT_UIMASK] = UIM_ON; /* the HUD rows are the fallback while the masks are not on */
    p.v[IT_SCENE] = SCENE_REAL;
    p.v[IT_GUARD] = GUARD_ON;
    p.v[IT_FLOW] = 0;
    /* 2026-12-03 (owner): by intent, now that MOTION (bsk's tuning, the UI masks) and FSR3 (#153) beat LSFG - LSFG
     * stays in the Generator row, not in a preset. None of them touches PSSR or the render resolution (launch patches). */
    if (k == 1) /* QUALITY: the best picture - sharper, and the cinema grade on a Pro (free with the sharpening) */
        p.v[IT_RCAS] = pro ? 2 : 1, p.v[IT_COLOR] = pro ? 3 : 0;
    else if (k == 2) /* PERFORMANCE: the most GPU headroom - FSR3 is the lightest generator, no sharpening pass */
        p.v[IT_GEN] = G6_FSR3 ? GEN_FSR3 : GEN_MOTION, p.v[IT_RCAS] = 0;
}
static void mp_builtins(void)
{
    for (int k = 0; k < MP_BUILTIN; k++)
        mp_builtin(k, g_mp[k]);
}
/* the shipped defaults (no switches): shown as STOCK, never picked */
static void mp_stock(mp_preset &p)
{
    memset(p.v, -1, sizeof(p.v));
    p.v[IT_MODE] = MODE_30_60, p.v[IT_GEN] = GEN_MOTION, p.v[IT_RCAS] = 0, p.v[IT_COLOR] = 0, p.v[IT_BLUR] = BLUR_OFF;
    p.v[IT_HUD] = HUD_DETECT, p.v[IT_UIMASK] = UIM_ON, p.v[IT_SCENE] = SCENE_REAL, p.v[IT_GUARD] = GUARD_ON;
    p.v[IT_FLOW] = 0, p.v[IT_ANTILAG] = 0;
}
static int mp_val(const mp_preset &p, int id)
{
    return p.v[id] == MP_AUTO_VAL ? g_mp[0].v[id] : p.v[id];
}
static bool mp_matches(const mp_preset &p)
{
    for (int id = 0; id < IT_COUNT; id++)
        if (p.v[id] != -1 && g_ival[id] != mp_val(p, id))
            return false;
    return true;
}
/* a preset picked (the pad: memory only) */
static void mp_apply(int k)
{
    mp_builtins();
    const mp_preset &p = g_mp[k];
    for (int id = 0; id < IT_COUNT; id++)
        if (p.v[id] != -1)
            g_ival[id] = mp_val(p, id);
    g_mp_pick = k;
}
static const char *mp_vname(int id, int v)
{
    return v >= 0 && v < MD_MAX_VALS && MD_IT[id].vals[v] ? MD_IT[id].vals[v] : "?";
}
/* "40→120 · MOTION · sharp LOW · blur OFF": what a preset sets, short */
static void mp_summary(char *s, size_t n, const mp_preset &p)
{
    size_t o = 0;
    auto add = [&](const char *a, const char *b) {
        if (o < n)
            o += (size_t)snprintf(s + o, n - o, "%s%s%s", o ? " · " : "", a, b);
    };
    int v;
    if ((v = mp_val(p, IT_MODE)) >= 0)
        add("", mp_vname(IT_MODE, v));
    if ((v = mp_val(p, IT_GEN)) >= 0)
        add("", mp_vname(IT_GEN, v));
    if ((v = mp_val(p, IT_RCAS)) >= 0)
        add("sharp ", mp_vname(IT_RCAS, v));
    if ((v = mp_val(p, IT_COLOR)) > 0)
        add("color ", mp_vname(IT_COLOR, v));
    if ((v = mp_val(p, IT_FLOW)) > 0)
        add("flow ", mp_vname(IT_FLOW, v));
    if ((v = mp_val(p, IT_BLUR)) >= 0)
        add("blur ", mp_vname(IT_BLUR, v));
}
/* the Preset row's help for what it shows (two buffers: the menu thread may be drawing the other) */
static const char *mp_make_help(int shown, bool stock)
{
    char l1[200], l2[200], c1[200], c2[200], sum[160];
    if (shown >= 0)
        mp_summary(sum, sizeof(sum), g_mp[shown]);
    if (shown == 0)
        snprintf(l1, sizeof(l1), "Recommended for this %s and %s:",
                 g_menu_model == 2 ? "PS5 Pro" : g_menu_model == 1 ? "base PS5" : "console",
                 menu_screen_120() ? "its 120 Hz screen" : "a 60 Hz screen");
    else if (shown == 1)
        snprintf(l1, sizeof(l1), g_menu_model == 2 ? "The best picture: MOTION, sharper, the cinema grade:"
                                                   : "The best picture: MOTION, sharpened:");
    else if (shown == 2)
        snprintf(l1, sizeof(l1), g_menu_model == 2 ? "The most GPU headroom: FSR3, no sharpening:"
                                                   : "Most headroom: FSR3 (more: Game patches > resolution):");
    else if (shown > 2)
        snprintf(l1, sizeof(l1), "Yours, from /data/ps5-fg-presets/%s:", g_mp[shown].file);
    else if (stock)
        snprintf(l1, sizeof(l1), "The shipped defaults: nothing set yet. AUTO is the");
    else
        snprintf(l1, sizeof(l1), "Your own mix. Left / right picks a preset (presets");
    if (shown >= 0)
        snprintf(l2, sizeof(l2), "Sets %s", sum);
    else if (stock)
        snprintf(l2, sizeof(l2), "recommended setup for this console and screen.");
    else
        snprintf(l2, sizeof(l2), "leave the overlay, skip intro and XML patches alone).");
    const float hw = (float)(MD_W - 2 * MD_L);
    g_mp_help_i ^= 1;
    char *h = g_mp_help[g_mp_help_i];
    snprintf(h, sizeof(g_mp_help[0]), "%s\n%s", md_fit(MF_HELP, l1, hw, c1, sizeof(c1)),
             md_fit(MF_HELP, l2, hw, c2, sizeof(c2)));
    return h;
}
/* the Preset row's value and the pages, from the values as they are now (the pad thread on a change; the worker,
 * holding the pad lock, when the output or the presets change) */
static int menu_out_now(void); /* the output the game runs at (below) */
static bool menu_out_live(void); /* the Output row can switch (below) */
static int menu_render_top(void); /* the Render resolution row (below) */
static int menu_render_launch_top(void);
/* the Upscaling page's picks, as picked (2026-12-03: the rows' values are only what is shown - the Render row's place
 * moves with the Output, and greyed rows show what runs). Written to the switches by the worker (menu_write_switches),
 * never read back from them while the game runs: a press is never lost to a switch read in between. */
/* this launch runs the Pro's TAA mode (/data/ps5-fg-patch-ps5-preset-taa at the module's start: the payload switched
 * PSSR off and applied the preset). The row's own value is the choice for the NEXT launch and may differ. */
static bool g_taa_launched = false;
static int g_render_size = 0;       /* the Render resolution picked: MD_RENDER_VALS' index (0 1440P, 1 1080P, 2 720P) */
static int g_render_top_shown = -1; /* the Render row's first value (MD_RENDER_VALS) when its row was last built */
static int g_out_pick = OUT_1440;   /* the Output picked (OUT_1440 / OUT_4K) */
/* the Upscaler row: OFF / GAME TAA from /data/ps5-fg-upscaler-taa (upscale_live.inc puts its slot-10 hook in or
 * out); PSSR, when the game runs it (mvview.inc hooked its apply), is shown only */
/* GAME TAA's machinery runs (the live render / output rows apply): GAME TAA itself, or FSR4 on top of it (F4) */
#define MENU_UPS_LIVE(v) ((v) == UPS_TAA || (v) == UPS_FSR4 || (v) == UPS_FSR4FULL)
#if G6_FSR4_F4
/* fsr4/fsr4_f4.inc (below in this file's unit): the chains there are, from its table */
static bool f4_has_pair(int family, uint32_t lw, uint32_t lh, uint32_t ow, uint32_t oh);
static const char *f4_pairs_text(int family, uint32_t out_h);
#if G6_FSR4_FG
static int f4s_menu_state(void); /* fsr4/fsr4_f4s.inc: FSR3's state for the Generator row (F4S_MS_*) */
#else
static int f4s_menu_state(void)
{
    return F4S_MS_OFF;
}
#endif
#endif
static bool menu_ups_sizes(uint32_t sz[4]);
static int menu_upscaler_now(void)
{
#if G6_MVVIEW
    if (g_mv_pssr)
        return UPS_PSSR;
#endif
    return MENU_UPS_LIVE(g_ival[IT_UPSCALER]) ? g_ival[IT_UPSCALER] : UPS_OFF;
}
/* OFF picked, but the hook stays in until the next launch (the launch render did not come back) */
static bool menu_upscaler_stuck(void)
{
#if G6_MVVIEW
    return __atomic_load_n(&g_ul_stuck, __ATOMIC_ACQUIRE);
#else
    return false;
#endif
}
/* the live upscaler can go in this session (upscale_live.inc checked it at bring-up) */
static bool menu_ul_ready(void)
{
#if G6_MVVIEW
    return __atomic_load_n(&g_ul_ready, __ATOMIC_ACQUIRE);
#else
    return false;
#endif
}
/* 0 nothing waits, 1 a change waits for the game's reset (switching), 2 the resets did not take it (upscale_live.inc) */
static int menu_ups_state(void)
{
#if G6_MVVIEW
    return ul_menu_state();
#else
    return 0;
#endif
}
/* the Upscaler row can change nothing in this session: the game's upscaler is not hooked (yet), or the game launched
 * at another render (Launch resolution): no Render row, no 4K output. Never while GAME TAA is picked (OFF stays a pick) */
static bool menu_upscaler_greyed(void)
{
#if G6_MVVIEW
    if (g_mv_pssr || MENU_UPS_LIVE(g_ival[IT_UPSCALER]))
        return false;
    if (!menu_ul_ready())
        return true;
#if G6_FSR4_F4
    /* F4d: a launch render profile FSR4 has a chain for (BALANCED / FAST / PERF into 1440p): the Upscaler row is open
     * - GAME TAA only puts the hook in (it passes through: nothing to switch live), FSR4 / FSR4 FULL run on top */
    {
        uint32_t sz[4];
        if (menu_ups_sizes(sz) && f4_has_pair(-1, sz[0], sz[1], sz[2], sz[3]))
            return false;
    }
#endif
    return menu_render_launch_top() < 0 && !menu_out_live();
#else
    return true;
#endif
}
/* the sizes the game's upscaler runs at this moment: render w, h (+0x44, +0x48) and its output, the post chain w, h
 * (+0x4c, +0x50) - the fallback upscaler's, read as data; false: not known (PSSR runs, or not sized yet) */
static bool menu_ups_sizes(uint32_t sz[4])
{
#if G6_MVVIEW
    if (g_mv_pssr || !mv_plausible(MV_OBJ_FALLBACK))
        return false;
    for (int i = 0; i < 4; i++)
    {
        sz[i] = *(const volatile uint32_t *)(uintptr_t)(MV_OBJ_FALLBACK + 0x44ull + 4ull * (uint64_t)i);
        if (sz[i] < 180u || sz[i] > 7680u)
            return false;
    }
    return true;
#else
    (void)sz;
    return false;
#endif
}
/* the sizes as one number: the worker draws the page again when it changes */
static uint32_t menu_ups_sizes_key(void)
{
    uint32_t sz[4];
    if (!menu_ups_sizes(sz))
        return 0;
    return ((sz[0] * 8191u + sz[1]) * 8191u + sz[2]) * 8191u + sz[3];
}
/* the Upscaling rows' help with what runs now ("Now: 1920x1080 -> 2560x1440"), so a change that did not apply
 * shows: [the Upscaler row, the Render row][two of each: the menu thread may be drawing the other one] */
static char g_ups_help[2][2][200];
static int g_ups_help_i = 0;
static void menu_ups_helps(int ups, bool greyed, const char **ups_help, const char **render_help)
{
    *ups_help = *render_help = nullptr;
    if (ups == UPS_PSSR)
        return; /* the static help: PSSR is shown only */
    uint32_t sz[4];
    const bool known = menu_ups_sizes(sz);
    const int st = menu_ups_state();
    char now[96] = "";
    if (known && sz[0] == sz[2] && sz[1] == sz[3])
    {
#if G6_FSR4_F4
        /* F4m: FSR4-SOLIZ / FSR4 at render = output run as native AA when the table has the pair */
        const bool naa = (ups == UPS_FSR4 || ups == UPS_FSR4FULL) &&
                         f4_has_pair(ups == UPS_FSR4FULL ? 1 : 0, sz[0], sz[1], sz[2], sz[3]);
#else
        const bool naa = false;
#endif
        snprintf(now, sizeof(now), "Now: %ux%u, %s.%s", sz[0], sz[1], naa ? "native AA" : "no upscaling",
                 st == 1 ? " Switching..." : "");
    }
    else if (known)
        snprintf(now, sizeof(now), "Now: %ux%u → %ux%u.%s", sz[0], sz[1], sz[2], sz[3],
                 st == 1 ? " Switching..." : "");
    const char *l1, *l2_over = nullptr;
    char lock1[96];
    if (greyed && G6_FSR4_F4 && menu_ul_ready() && known)
    {
        /* F4g: why the row is locked in this session, from the sizes running (never a pair that is not running): the
         * launch render is the output too (no upscale step to replace), or there is no chain for the pair */
        if (sz[0] == sz[2] && sz[1] == sz[3])
            snprintf(lock1, sizeof(lock1), "Locked: launched at %ux%u, no upscale step.", sz[0], sz[1]);
        else
            snprintf(lock1, sizeof(lock1), "Locked: no FSR4 chain for %ux%u → %ux%u.", sz[0], sz[1], sz[2], sz[3]);
        l1 = lock1;
        l2_over = "Game patches: Launch upscale TO 1440P, or QUALITY.";
    }
    else if (greyed) /* F4 builds keep the Launch resolution row (v0.9 dropped it: the game launches at its own size) */
        l1 = menu_ul_ready() ? (G6_FSR4_F4 ? "Needs Launch resolution QUALITY 1440P (Game patches)."
                                           : "Needs the game's own 1440p launch: restart the game.")
                             : "Not available yet: the game’s upscaler is not hooked.";
    else if (st == 2)
        l1 = MENU_UPS_LIVE(ups) ? "Applies at the game’s next reset, or a restart."
                                : "OFF applies at the game’s next reset, or a restart.";
    else if (ups == UPS_FSR4 || ups == UPS_FSR4FULL)
    {
        /* fsr4/fsr4_f4.inc's chains, from its table; any other pair shows GAME TAA's picture */
#if G6_FSR4_F4
        const int fam = ups == UPS_FSR4FULL ? 1 : 0;
        const bool pair = known && f4_has_pair(fam, sz[0], sz[1], sz[2], sz[3]);
        /* a pair without a chain: say so, and the pairs there are in place of the "Now:" line */
        if (pair || !known)
            l1 = f4_pairs_text(fam, known ? sz[3] : 1440u);
        else
        {
            /* F4g: the sizes running are named, so the family's list below reads as what there is, not what runs */
            snprintf(lock1, sizeof(lock1), "No chain for %ux%u → %ux%u: GAME TAA shows.", sz[0], sz[1], sz[2], sz[3]);
            l1 = lock1;
            l2_over = f4_pairs_text(fam, known ? sz[3] : 1440u);
        }
#else
        l1 = "FSR4: not in this build.";
#endif
    }
    else
        l1 = ups == UPS_TAA ? "The game’s own TAA upscales from the render below."
                            : "The game’s upscaler as shipped, nothing changed in it.";
    const char *l2 = l2_over ? l2_over : known ? now : MENU_UPS_LIVE(ups) ? "OFF: native at once." : "Every launch starts here (native 1440p).";
    g_ups_help_i ^= 1;
    char *u = g_ups_help[0][g_ups_help_i], *r = g_ups_help[1][g_ups_help_i];
    snprintf(u, sizeof(g_ups_help[0][0]), "%s\n%s", l1, l2);
    *ups_help = u;
    if (known)
    {
        snprintf(r, sizeof(g_ups_help[0][0]), "Below the output: more fps, a softer picture.\n%s", now);
        *render_help = r;
    }
}
/* ---- F4z2 part B: what the Game graphics pages know (menu_draw.h md_gg, md_build_gg_pages) ----
 * The switches the menu writes (Game graphics, Graphics preset) are rows' values like any other; the own choices live
 * here and go to /data/ps5-fg-game-graphics.txt (gamegfx_file.h) from the menu's own thread, off the frame path. The
 * worker reads, twice a second: the payload's words in the image's page tail (seriess_build.h: [SS_SLOT_ROWS] first,
 * the table only inside the data padding and readable - critique 2 M11), the game's own values from gfxset.inc's
 * ss_game (the first pass's OLD, latched: M1 - SS_OLD itself is written again at a second pass) and the current ones
 * from the settings manager ([SS_SLOT_MGR] + gfx_off, as gfxset.inc's ss_say_effect). The game's memory is only read. */
#if G6_FSR4_F4
static bool ss_game(unsigned bit, uint32_t *v); /* gfxset.inc, included after this file */
#else
static bool ss_game(unsigned bit, uint32_t *v) /* no gfxset.inc in this build: the game's values are never known */
{
    (void)bit, (void)v;
    return false;
}
#endif
extern "C" int sceKernelQueryMemoryProtection(void *addr, void **start, void **end, uint32_t *prot)
    __attribute__((weak)); /* as dcbprobe.inc (not in every build) */
#define MGG_FILE "/data/ps5-fg-game-graphics.txt"
#define MGG_SKIP_FILE "/data/ps5-fg-seriess-skip.txt"
static md_gg g_gg = {};                   /* the pad, the worker and the writer: under the pad lock */
static volatile uint32_t g_gg_picks = 0;  /* bumped at every own-choice change (the pad) */
static volatile uint32_t g_gg_done = 0;   /* the change last written (the writer) */
static volatile uint64_t g_gg_pick_t = 0; /* tsc of the last change: the file is written 0.7 s after it */
static volatile int g_gg_writing = 0;     /* one writer at a time (the menu thread; the worker without it) */

static bool mgg_readable(uint64_t p, uint64_t n)
{
    if (!sceKernelQueryMemoryProtection || p < 0x10000ull || p >= 0x0000800000000000ull)
        return false;
    void *start = nullptr, *end = nullptr;
    uint32_t prot = 0;
    if (sceKernelQueryMemoryProtection((void *)(uintptr_t)p, &start, &end, &prot) != 0)
        return false;
    return (prot & 1u) != 0 && (uint64_t)(uintptr_t)start <= p && p + n <= (uint64_t)(uintptr_t)end;
}
/* the page tail after the image's bss: mapped while the game runs */
static uint32_t mgg_word(uint32_t va)
{
    return *(const volatile uint32_t *)(uintptr_t)(GAME_BASE + va);
}
static uint64_t mgg_qword(uint32_t va)
{
    return *(const volatile uint64_t *)(uintptr_t)(GAME_BASE + va);
}
/* /data/ps5-fg-seriess-skip.txt as seriess.inc reads it: one member name a line (the next launch's plan uses it) */
static ss_bits mgg_skip_read(void)
{
    static char buf[4096];
    const ssize_t n = menu_read_file(MGG_SKIP_FILE, buf, sizeof(buf));
    ss_bits skip = {};
    size_t pos = 0;
    const char *b, *e;
    while (n > 0 && gg_next_line(buf, (size_t)n, &pos, &b, &e))
    {
        while (b < e && gg_space(*b))
            b++;
        while (e > b && gg_space(e[-1]))
            e--;
        for (int i = 0; b < e && *b != '#' && *b != ';' && i < SS3_NROWS; i++)
            if (gg_eq(b, (size_t)(e - b), k_ss_rows[i].name))
                ss_bit_set(&skip, k_ss_rows[i].bit);
    }
    return skip;
}
/* the own choices as the file has them (once, at start) */
static void mgg_file_read(void)
{
    static char buf[GG_MAX_BYTES + 2];
    const ssize_t n = menu_read_file(MGG_FILE, buf, sizeof(buf)); /* GG_MAX_BYTES + 1: over the limit */
    g_gg.pick_set = ss_bits{}, g_gg.file_big = false;
    if (n < 0)
        return;
    ss_own own[SS3_NROWS];
    static char rep[GG_REPORT_FULL];
    rep[0] = 0;
    const unsigned gf = md_gg_flags(g_gg) & (GG_FULL | GG_UNTESTED); /* F4z3: the full list's keys with its switch */
    const int k = gg_parse_ex(buf, (size_t)n, own, SS3_NROWS, rep, gf ? sizeof(rep) : (size_t)GG_REPORT_V2, gf);
    g_gg.file_big = k < 0;
    for (int i = 0; i < k; i++)
        ss_bit_set(&g_gg.pick_set, own[i].bit), g_gg.pick[own[i].bit] = own[i].value;
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "menu: game graphics: " MGG_FILE ": %s\n", rep);
}
/* the module's start (menu_install, before the menu writes anything): what this launch was started with (M6.3) */
static void mgg_start(void)
{
    g_gg.on_start = flag_on("patch-gamegfx");
    g_gg.any_start = !flag_on("patch-seriess-off") && (g_gg.on_start || flag_on("patch-seriess") ||
                                                       flag_on("patch-seriess-low") || flag_on("patch-seriesx"));
    /* F4z3: the full list and its tier B rows (files only, D9a), the fuse's leave, the patches that make rows idle */
    g_gg.full = g_gg.on_start && flag_on("patch-gamegfx-full");
    g_gg.untested = g_gg.full && flag_on("test-gamegfx-untested");
    g_gg.up_ok = !flag_on("gfx-up-tripped.txt") && flag_on("gfx-kbase.txt");
    g_gg.noblur = !flag_on("patch-noblur-off"); /* native/one/patches.inc: noblur is on unless -off */
    g_gg.nolensflare = !flag_on("patch-nolensflare-off");
    /* Lighter shadows, by native/one/patches.inc's rule (its sites are in the execute-only code: not readable here) */
    g_gg.lightgfx = !flag_on("patch-lightgfx-off") && (flag_on("patch-lightgfx") || g_menu_model == 1);
    g_gg.gfxtab = flag_on("patch-gfxtab");
    g_gg.keytest = flag_on("test-preset-key-s");
    g_gg.skip = mgg_skip_read();
    (void)flag_on("patch-seriess-pro"); /* looked up here once: later reads come from the switch cache */
    mgg_file_read();
}
/* the worker: everything the pages show that is not the menu's own */
static void mgg_read_live(md_gg_live &l)
{
    memset(&l, 0, sizeof(l));
    l.off = flag_on("patch-seriess-off");
    l.allow = g_menu_model == 1 || flag_on("patch-seriess-pro");
    const uint32_t magic = mgg_word(SS_SLOT_ROWS);
    if (magic != SS_ROWS_MAGIC && magic != SS3_ROWS_MAGIC)
        return;
    l.installed = true;
    l.ver = magic == SS3_ROWS_MAGIC ? 3 : 2;
    const uint32_t nrows = l.ver == 3 ? SS3_NROWS : SS_NROWS, tlen = l.ver == 3 ? SS3_TAB_LEN : SS_TAB_LEN;
    l.runs = mgg_word(SS_SLOT_RUNS);
    if (l.ver == 3)
        l.mask.w[0] = mgg_qword(SS3_MASK), l.mask.w[1] = mgg_qword(SS3_MASK + 8u);
    else
        l.mask = ss_bits_from_u64(mgg_qword(SS_SLOT_MASK));
    const uint32_t tva = mgg_word(SS_SLOT_TAB);
    if (tva >= SS_TAB_LO && (uint64_t)tva + tlen <= SS_TAB_HI && mgg_readable(GAME_BASE + tva, tlen))
    {
        l.tab_ok = true;
        for (uint32_t i = 0; i < nrows; i++)
        {
            const volatile uint8_t *p = (const volatile uint8_t *)(uintptr_t)(GAME_BASE + tva + i * SS_ROW_LEN);
            const uint8_t bit = p[3];
            if (bit < nrows)
                l.tab_kind[bit] = p[2],
                l.tab_val[bit] = (uint32_t)p[4] | (uint32_t)p[5] << 8 | (uint32_t)p[6] << 16 | (uint32_t)p[7] << 24;
        }
    }
    for (uint32_t i = 0; i < nrows; i++)
    {
        uint32_t v;
        if (ss_game(k_ss_rows[i].bit, &v))
            ss_bit_set(&l.game_known, k_ss_rows[i].bit), l.game[k_ss_rows[i].bit] = v;
    }
    const uint64_t mgr = mgg_qword(SS_SLOT_MGR);
    if (mgr && mgg_readable(mgr + 0x808u + SS_OFF_LO, SS_OFF_HI + 1u - SS_OFF_LO))
        for (int i = 0; i < SS3_NROWS; i++) /* every member: the current values need no table */
        {
            const ss_row *r = &k_ss_rows[i];
            l.now[r->bit] = r->type == SS_T_BOOL ? *(const volatile uint8_t *)(uintptr_t)(mgr + r->gfx_off)
                                                 : *(const volatile uint32_t *)(uintptr_t)(mgr + r->gfx_off);
            ss_bit_set(&l.now_known, r->bit);
        }
}
static void menu_refresh(void);
/* the worker, twice a second: the pages drawn again when what they know changed */
static void mgg_poll(void)
{
    static md_gg_live l;
    mgg_read_live(l);
    if (memcmp(&l, &g_gg.live, sizeof(l)) == 0) /* only the worker writes .live */
        return;
    mpad_lock();
    memcpy(&g_gg.live, &l, sizeof(l));
    menu_refresh();
    mpad_unlock();
}
/* the own choices -> the file, 0.7 s after the last change (a row stepped through writes once): the old file is read
 * again so another key's line added over FTP is kept (gg_write_text); tmp + rename, its result checked, in place when
 * the rename fails (critique 2 n11). The menu's thread (it never holds up a frame); the worker only without it. */
static void mgg_write_pending(void)
{
    const uint32_t want = __atomic_load_n(&g_gg_picks, __ATOMIC_ACQUIRE);
    if (want == g_gg_done)
        return;
    const uint64_t t = g_gg_pick_t, now = tsc();
    if (t && now >= t && TSC_NS(t, now) < 700000000ull)
        return;
    if (__atomic_exchange_n(&g_gg_writing, 1, __ATOMIC_ACQUIRE))
        return;
    ss_own own[SS3_NROWS];
    int n = 0;
    mpad_lock();
    const unsigned gf = md_gg_flags(g_gg) & (GG_FULL | GG_UNTESTED);
    for (int b = 0; b < SS3_NROWS; b++)
        if (ss_bit_get(&g_gg.pick_set, (unsigned)b))
            own[n].bit = (uint8_t)b, own[n].value = g_gg.pick[b], n++;
    const bool big = g_gg.file_big;
    mpad_unlock();
    static char old[GG_MAX_BYTES + 2], text[GG_MAX_BYTES + 2048];
    const ssize_t on = menu_read_file(MGG_FILE, old, sizeof(old));
    static char rep[GG_REPORT_FULL];
    rep[0] = 0;
    if (big || on > (ssize_t)GG_MAX_BYTES)
        flog("/data/ps5-framegen-logs/ps5-worker.txt",
             "menu: game graphics: " MGG_FILE " is over %u KiB - not written (your %d own choices are not saved)\n",
             GG_MAX_BYTES >> 10, n);
    else
    {
        long len = gg_write_text_ex(own, n, on > 0 ? old : nullptr, on > 0 ? (size_t)on : 0, text, sizeof(text), gf);
        if (len > (long)GG_MAX_BYTES) /* the next launch would not use it */
            len = -1;
        const int rc = len < 0 ? -1 : gg_write_file(MGG_FILE, text, (size_t)len);
        ss_own back[SS3_NROWS];
        if (len >= 0)
            (void)gg_parse_ex(text, (size_t)len, back, SS3_NROWS, rep, gf ? sizeof(rep) : (size_t)GG_REPORT_V2, gf);
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "menu: game graphics: " MGG_FILE " %s: %s\n",
             rc == 0   ? "written"
             : rc == 1 ? "written in place (the rename to it failed: a cut write could leave half a file)"
                       : "NOT written (it or its .tmp could not be written)",
             len < 0 ? "the new text would be over 32 KiB" : rep);
    }
    g_gg_done = want;
    __atomic_store_n(&g_gg_writing, 0, __ATOMIC_RELEASE);
}

#if G6_FSR4_F4
/* F6g: what the Frame gen row shows while ON - the status line's gens (fsr4_f4.inc) + 1; 0 with none generated now.
 * It changes on its own (DYNAMIC, the Mode's hold): the worker's menu poll redraws the rows when it does */
static int menu_f4fg_mult(void)
{
    if (!__atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE))
        return 0;
    const uint32_t c = f5_gens_cap(), cap = c > 1u ? c : 1u, g = __atomic_load_n(&g_gens, __ATOMIC_RELAXED);
    const uint32_t gn = g > cap ? cap : g;
    return gn >= 1u ? (int)gn + 1 : 0;
}
#endif
static void menu_refresh(void)
{
    mp_builtins();
    const int n = g_mp_n;
    int shown = -1;
    const int pick = g_mp_pick;
    if (pick >= 0 && pick < n && mp_matches(g_mp[pick]))
        shown = pick;
    for (int k = 0; shown < 0 && k < n; k++)
        if (mp_matches(g_mp[k]))
            shown = k;
    mp_preset stock;
    mp_stock(stock);
    const bool is_stock = shown < 0 && mp_matches(stock);
    g_ival[IT_PRESET] = shown >= 0 ? shown : n;
    g_ival[IT_UPSCALER] = menu_upscaler_now(); /* PSSR: shows what runs */
    /* the Upscaling rows show the picks while they can change; greyed, what runs (the Output) or the launch render */
    const int out_now = menu_out_now();
    /* F5 / F5d: the x3 / x4 layout runs - FSR4 left its 4K pairs out at module start, Output is held at 1440P (it is
     * never live then anyway: f4n_after_fg's F4N_Y_NO) */
    const bool x34 = __atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE) && g_f5_x3;
    const bool taa = MENU_UPS_LIVE(g_ival[IT_UPSCALER]), out_off = !taa || !menu_out_live() || x34;
    g_ival[IT_OUTPUT] = !out_off ? g_out_pick : out_now == OUT_4K ? OUT_4K : OUT_1440;
    const int top = menu_render_top();
    g_render_top_shown = top;
    g_ival[IT_RENDER] = taa && top >= 0 && g_render_size > top ? g_render_size - top : 0; /* OFF: as launched */
    md_state s = {};
    for (int id = 0; id < IT_COUNT; id++)
        s.v[id] = g_ival[id];
    s.hdr = menu_hdr_now();
    s.npresets = n;
    for (int k = 0; k < n && k < MD_MAX_VALS - 1; k++)
        s.preset_names[k] = g_mp[k].name;
    s.preset_names[n < MD_MAX_VALS - 1 ? n : MD_MAX_VALS - 1] = is_stock ? "STOCK" : "CUSTOM";
    s.preset_help = mp_make_help(shown, is_stock);
    s.save_help = g_mp_save_help;
    s.out_now = out_now;
    s.render_top = top;
    s.render_off = !taa;
    s.pro = g_menu_model == 2;
    s.pro_taa = g_taa_launched;
    s.out_off = out_off;
    s.ups_stuck = menu_upscaler_stuck();
    s.ups_greyed = menu_upscaler_greyed();
    menu_ups_helps(g_ival[IT_UPSCALER], s.ups_greyed, &s.ups_help, &s.render_help);
    s.out_off_help = !out_off                                 ? nullptr
                     : g_ival[IT_UPSCALER] == UPS_PSSR        ? MD_OUT_PSSR_HELP
                     : menu_ul_ready() && !menu_out_live() ? MD_OUT_NOLIVE_HELP
                                                              : MD_OUT_OFF_HELP;
    s.f4fg_now = __atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE); /* F4i */
    s.f5_x3 = s.f4fg_now && g_f5_x3;                            /* F5: on the x3 layout */
    s.f5_x4 = s.f4fg_now && g_f5_x4;                            /* F5d: on the x4 layout */
    s.f5_x4_short = g_f5_x4_asked && !g_f5_x4; /* F5d: ON X4 at this launch, the x4 layout did not fit */
#if G6_FSR4_F4
    s.f4fg_mult = menu_f4fg_mult(); /* F6g */
#endif
    {
        const int y = __atomic_load_n(&g_f4n_yield, __ATOMIC_ACQUIRE); /* F4n */
        s.out_yield = y;
        s.f4fg_yield = __atomic_load_n(&g_f4n_gave, __ATOMIC_ACQUIRE) && g_ival[IT_F4FG] >= 1;
        s.out_gate = __atomic_load_n(&g_f4q_gate, __ATOMIC_ACQUIRE); /* F4q */
        s.out_step_fail = __atomic_load_n(&g_f4q_step_fail, __ATOMIC_ACQUIRE);
    }
#if G6_FSR4_F4
    s.f4k_help = g_f4k_last[0][0] ? g_f4k_last[0] : nullptr; /* F4k */
    s.f4k_fg_help = g_f4k_last[1][0] ? g_f4k_last[1] : nullptr;
    s.f4r_help = g_f4k_last[2][0] ? g_f4k_last[2] : nullptr; /* F4r */
    s.rcas_f4 = g_ival[IT_UPSCALER] == UPS_FSR4 || g_ival[IT_UPSCALER] == UPS_FSR4FULL; /* F4l */
    s.f4s_gen = f4s_menu_state(); /* F4s step 4 */
#endif
    md_build_pages(s);
    md_build_gg_pages(g_gg); /* F4z2 part B: pages 5-9 */
    g_menu_change++;
}

/* a preset's name as the row can show it: capitals, digits, spaces, - . % (the pill's letters) */
static void mp_set_name(mp_preset &p, const char *src, size_t len)
{
    size_t o = 0;
    bool space = true;
    for (size_t i = 0; i < len && src[i] && o < sizeof(p.name) - 1; i++)
    {
        char c = src[i];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 32);
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '%'))
            c = ' ';
        if (c == ' ' && space)
            continue;
        space = c == ' ';
        p.name[o++] = c;
    }
    while (o && p.name[o - 1] == ' ')
        o--;
    p.name[o] = 0;
}
static char *mp_trim(char *s)
{
    while (*s == ' ' || *s == '\t' || *s == '\r')
        s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
        s[--n] = 0;
    return s;
}
/* one of the players' presets (the worker): true when it sets anything */
static bool mp_parse(const char *file, mp_preset &p)
{
    char path[112], buf[4096];
    snprintf(path, sizeof(path), MP_DIR "/%s", file);
    if (menu_read_file(path, buf, sizeof(buf)) < 0)
    {
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "presets: %s cannot be opened\n", path);
        return false;
    }
    memset(p.v, -1, sizeof(p.v));
    snprintf(p.file, sizeof(p.file), "%s", file);
    const char *dot = strrchr(file, '.');
    mp_set_name(p, file, dot ? (size_t)(dot - file) : strlen(file));
    int set = 0, line_no = 0;
    char *next = nullptr;
    for (char *line = buf; line && *line; line = next)
    {
        next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        line_no++;
        char *t = mp_trim(line);
        char *eq = strchr(t, '=');
        if (!*t || *t == '#' || !eq)
            continue;
        *eq = 0;
        char *hash = strchr(eq + 1, '#'); /* a comment after the value */
        if (hash)
            *hash = 0;
        char *key = mp_trim(t), *val = mp_trim(eq + 1);
        for (char *c = key; *c; c++)
            *c = (char)(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
        if (strcmp(key, "name") == 0)
        {
            mp_set_name(p, val, strlen(val));
            continue;
        }
        char lv[32];
        size_t o = 0;
        for (const char *c = val; *c && o < sizeof(lv) - 1; c++)
        {
            if ((uint8_t)c[0] == 0xe2 && (uint8_t)c[1] == 0x86 && (uint8_t)c[2] == 0x92) /* "→" */
            {
                lv[o++] = '-', c += 2;
                continue;
            }
            if (*c != '%' && *c != ' ')
                lv[o++] = (char)(*c >= 'A' && *c <= 'Z' ? *c + 32 : *c);
        }
        lv[o] = 0;
        int ki = -1, vi = -1;
        for (int k = 0; k < MP_NKEYS && ki < 0; k++)
            if (strcmp(key, MP_KEYS[k].key) == 0 || (strcmp(key, "colour") == 0 && MP_KEYS[k].id == IT_COLOR))
                ki = k;
        if (ki >= 0)
        {
            for (int j = 0; j < 5 && vi < 0; j++)
                if (MP_KEYS[ki].names[j] && strcmp(lv, MP_KEYS[ki].names[j]) == 0)
                    vi = j;
            if (vi < 0 && strcmp(lv, "auto") == 0)
                vi = MP_AUTO_VAL;
            if (vi < 0 && MP_KEYS[ki].id == IT_GEN && strcmp(lv, "hybrid") == 0)
                vi = GEN_FSR3; /* the hybrid is gone (2026-12-03): its presets run FSR3 */
        }
        const int id = ki >= 0 ? MP_KEYS[ki].id : -1;
        if (id >= 0 && vi >= MD_IT[id].nvals) /* FSR3 / HYBRID in a build without FSR3 */
            vi = -1;
        if (id < 0 || vi == -1)
        {
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "presets: %s line %d: \"%s=%s\" not known - left out\n", file, line_no, key,
                 val);
            continue;
        }
        p.v[id] = (int8_t)vi;
        set++;
    }
    if (!p.name[0])
        snprintf(p.name, sizeof(p.name), "PRESET");
    return set > 0;
}
/* the players' presets, from the list the payload wrote at launch (the worker) */
static void mp_load_user(void)
{
    char buf[2048];
    int n = MP_BUILTIN;
    const ssize_t got = menu_read_file(MP_LIST, buf, sizeof(buf));
    char *next = nullptr;
    for (char *line = buf; got > 0 && line && *line && n < MP_BUILTIN + MP_USER_MAX; line = next)
    {
        next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        char *f = mp_trim(line);
        if (*f && *f != '#' && !strchr(f, '/') && mp_parse(f, g_mp[n]))
            n++;
    }
    g_mp_n = n;
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "presets: %d of yours from %s\n", n - MP_BUILTIN,
         got >= 0 ? MP_LIST : "nowhere (no list: the payload writes it at launch)");
}
/* "Save as preset" (the worker): the rows a preset sets, to MP_DIR/my-preset-<n>.txt, and into the list at once */
static void mp_save(void)
{
    if (g_mp_n >= MP_BUILTIN + MP_USER_MAX)
    {
        snprintf(g_mp_save_help, sizeof(g_mp_save_help),
                 "The Preset row is full (%d of yours): take one out of\n/data/ps5-fg-presets/ first.", MP_USER_MAX);
        return;
    }
    (void)mkdir(MP_DIR, 0777);
    int num = 0;
    char file[48], path[112];
    for (int k = 1; k < 100 && !num; k++)
    {
        snprintf(path, sizeof(path), MP_DIR "/my-preset-%d.txt", k);
        struct stat st;
        if (stat(path, &st) != 0)
            num = k;
    }
    snprintf(file, sizeof(file), "my-preset-%d.txt", num);
    snprintf(path, sizeof(path), MP_DIR "/%s", file);
    char text[1024];
    int o = snprintf(text, sizeof(text),
                     "# A preset for the frame generation menu (Tuning: Save as preset). The menu lists the .txt files\n"
                     "# in /data/ps5-fg-presets/ at launch; \"key=auto\" takes what AUTO picks on the console.\n"
                     "name=My preset %d\n",
                     num);
    mp_preset &p = g_mp[g_mp_n];
    memset(p.v, -1, sizeof(p.v));
    for (int k = 0; k < MP_NKEYS && o < (int)sizeof(text); k++)
    {
        const int id = MP_KEYS[k].id, v = g_ival[id];
        if (v < 0 || v >= MD_IT[id].nvals || v >= 5 || !MP_KEYS[k].names[v]) /* OTHER / MIXED: left out */
            continue;
        o += snprintf(text + o, sizeof(text) - (size_t)o, "%s=%s\n", MP_KEYS[k].key, MP_KEYS[k].names[v]);
        p.v[id] = (int8_t)v;
    }
    const int fd = num ? open(path, O_WRONLY | O_CREAT | O_TRUNC, 0777) : -1;
    const bool ok = fd >= 0 && write(fd, text, (size_t)o) == (ssize_t)o;
    if (fd >= 0)
        close(fd);
    if (!ok)
    {
        snprintf(g_mp_save_help, sizeof(g_mp_save_help), "Could not write %s.\nIs /data writable?", path);
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "presets: could not write %s\n", path);
        return;
    }
    snprintf(p.file, sizeof(p.file), "%s", file);
    char name[24];
    snprintf(name, sizeof(name), "MY PRESET %d", num);
    mp_set_name(p, name, strlen(name));
    g_mp_pick = g_mp_n;
    g_mp_n = g_mp_n + 1;
    snprintf(g_mp_save_help, sizeof(g_mp_save_help), "Saved as /data/ps5-fg-presets/%s: the\nPreset row has it as %s.",
             file, p.name);
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "presets: saved %s (%s)\n", path, p.name);
}

/* ---- the output the game runs at: the fallback upscaler's post-chain scale (+0x94; 2/3 as shipped = 1440p, 1.0 =
 * 4K). Our slot-10 hook (upscale_live.inc) sets 1.0 inside the game's reset when GAME TAA and Output 4K are picked.
 * Read from the upscaler object (data) at every refresh, never from the game's code (execute-only). ---- */
static int menu_out_now(void)
{
#if G6_MVVIEW
    if (!mv_plausible(MV_OBJ_FALLBACK))
        return -1;
    const uint32_t post = *(const volatile uint32_t *)(uintptr_t)(MV_OBJ_FALLBACK + 0x94ull);
    if (post == 0x3f800000u) /* 1.0 */
        return OUT_4K;
    if (post >= 0x3e000000u && post < 0x3f800000u) /* 0.125 .. <1.0: the shipped 2/3 */
        return OUT_1440;
    return -1; /* 0 (not sized yet) or anything else: not known yet */
#else
    return -1;
#endif
}
/* can the Output row switch (the hook can go in, the game launched at its own 1440p)? */
static bool menu_out_live(void)
{
#if G6_MVVIEW
    if (__atomic_load_n(&g_ul_out_ok, __ATOMIC_ACQUIRE))
        return true;
    /* F4n: Frame gen asked at launch and runs - picking 4K is allowed: MOTION gives its store first (fsr4_f4.inc
     * f4n_yield_poll), and only then does upscale_live.inc ask the game for the reset (it looks at g_ul_out_ok) */
    const int y = __atomic_load_n(&g_f4n_yield, __ATOMIC_ACQUIRE);
    return __atomic_load_n(&g_ul_out_can, __ATOMIC_ACQUIRE) &&
           (y == F4N_Y_CAN || y == F4N_Y_STOPPING || y == F4N_Y_WAITK); /* F4q: WAITK picks back and forth */
#else
    return false;
#endif
}

/* ---- the Render resolution row (upscale_live.inc): from the render the game launched with down, only when the
 * slot-10 hook can go in (the fallback upscaler); greyed while the Upscaler is OFF (the pick is kept for GAME TAA).
 * Its value is the place in the row (the row starts at 1080P at 4K output); g_render_size is the size picked. ---- */
/* the launch render's place in MD_RENDER_VALS (0 1440P, 1 1080P); -1: no Render row (another launch render, or no
 * live upscaler) */
static int menu_render_launch_top(void)
{
#if G6_MVVIEW
    if (!__atomic_load_n(&g_ul_ready, __ATOMIC_ACQUIRE))
        return -1;
    return g_ul_boot_rh == 1440u ? 0 : g_ul_boot_rh == 1080u ? 1 : -1;
#else
    return -1;
#endif
}
/* the row's first value: the launch render, or 1080P at 4K output (upscale_live.inc: 1440 into 4K is not offered) */
static int menu_render_top(void)
{
    const int top = menu_render_launch_top();
    if (G6_FSR4_F4) /* F4: 1440 into 4K is offered too (upscale_live.inc, UL_4K_KEEP_IS_1080) */
        return top;
    return top == 0 && MENU_UPS_LIVE(g_ival[IT_UPSCALER]) && menu_out_live() && g_out_pick == OUT_4K ? 1 : top;
}
/* the render and output picks -> the switches (upscale_live.inc applies them only with GAME TAA; kept while OFF, so
 * GAME TAA again brings them back) */
static void menu_render_write(void)
{
    const int launch_top = menu_render_launch_top();
    if (launch_top >= 0)
    {
        flag_set("render-1080", g_render_size == 1 && launch_top == 0); /* the launch render itself: no switch */
        flag_set("render-720", g_render_size == 2);
    }
    if (menu_out_live())
        flag_set("output-4k", g_out_pick == OUT_4K);
}

/* ---- the rows <-> the switches ---- */
/* Mode from the frame-generation, frame-rate and 120 Hz switches */
static int menu_mode_from_switches(void)
{
    const int g = flag_on("gens0") ? 2 : flag_on("gens1") ? 1 : 0;
    const int fps = flag_on("patch-fps-unlock") ? 1 : flag_on("patch-fps-40") ? 2 : flag_on("patch-fps-full") ? 3 : 0;
    const bool hz = flag_on("patch-120hz");
    if (g == 0 && hz && (fps == 0 || fps == 2)) /* no frame-rate patch with 120 Hz: the payload's 40 LOCK */
        return MODE_40_120;
    if (g == 1 && hz && fps == 3)
        return MODE_60_120;
    if (g == 0 && !hz && fps == 0)
        return MODE_30_60;
    if (g == 2 && !hz && fps == 1)
        return MODE_UNLOCKED;
    if (g == 2 && !hz && fps == 0)
        return MODE_OFF;
    return MODE_OTHER;
}
/* 120 Hz output wanted by the menu (OTHER: the switch as it is) */
static bool menu_hz_wanted(void)
{
    const int m = g_ival[IT_MODE];
    return m == MODE_OTHER ? flag_on("patch-120hz") : m == MODE_40_120 || m == MODE_60_120;
}
/* the rows' values from the switches as they are (at launch, and each time the menu opens: menu_poll) */
static void menu_read_values(void)
{
    g_ival[IT_MODE] = menu_mode_from_switches();
#if G6_FSR3
    g_ival[IT_GEN] = flag_on("fsr3") ? GEN_FSR3 : flag_on("lsfg") ? GEN_LSFG : GEN_MOTION;
#else
    g_ival[IT_GEN] = flag_on("lsfg") ? GEN_LSFG : GEN_MOTION; /* MOTION unless /data/ps5-fg-lsfg (mvfg.inc) */
#endif
    g_ival[IT_RCAS] = flag_on("rcas-high") ? 3 : flag_on("rcas-med") ? 2 : flag_on("rcas-low") ? 1 : 0;
    g_ival[IT_COLOR] = flag_on("color-cinema") ? 3 : flag_on("color-vivid") ? 2 : flag_on("color-subtle") ? 1 : 0;
    const bool always = flag_on("hudalways"), soft = flag_on("nohudmask"); /* DETECT unless hudalways (mvfg.inc) */
    g_ival[IT_HUD] = always ? (soft ? HUD_OTHER : HUD_ALWAYS) : soft ? HUD_SOFT : HUD_DETECT;
    const bool stale = flag_on("nostale"), cut = flag_on("nocut");
    g_ival[IT_SCENE] = stale != cut ? SCENE_MIXED : stale ? SCENE_BLEND : SCENE_REAL;
    g_ival[IT_GUARD] = flag_on("noguard") ? GUARD_OFF : GUARD_ON;
    g_ival[IT_UIMASK] = flag_on("nouimask") ? UIM_OFF : flag_on("uimaskdebug") ? UIM_SHOW : UIM_ON;
    g_ival[IT_FLOW] = flag_on("flow100") ? 3 : flag_on("flow75") ? 2 : flag_on("flow50") ? 1 : 0;
    g_ival[IT_LSFGHDR] = flag_on("lsfg-hdr") ? 1 : 0;
    g_ival[IT_ANTILAG] = flag_on("antilag") ? 1 : 0;
    /* F5f: the custom fan (fan_switch.h: the lowest threshold there wins; none = AUTO) */
    g_ival[IT_FAN] = fan_from_switches([](const char *name, void *) { return flag_on(name) ? 1 : 0; }, nullptr);
#if G6_FSR4_F4
    /* F5g: the Multiplier row (x4 wins over x3, as f5_pin_n; X2 is F5c's /data/ps5-fg-f5-nodyn) */
    g_ival[IT_FGMULT] = flag_on("f5-pin4") ? 3 : flag_on("f5-pin3") ? 2 : flag_on("f5-nodyn") ? 1 : 0;
#endif
    g_ival[IT_ULKEEP] = flag_on("upscale-keep") ? 1 : 0;
    g_ival[IT_OVERLAY] = (flag_on("stats") ? OVL_STATS : 0) | (flag_on("patch-fpscounter") ? OVL_GAME : 0);
    /* blur: off by default since F4z (upstream's TEST 5X, native/one/patches.inc); ON = /data/ps5-fg-patch-noblur-off */
    g_ival[IT_BLUR] = flag_on("patch-noblur-off") ? BLUR_ON : BLUR_OFF;
    g_ival[IT_SKIPINTRO] = flag_on("patch-skipintro") ? 1 : 0;
    g_ival[IT_WEATHER] = flag_on("patch-weather") ? 1 : 0;
    g_ival[IT_WSTORY] = flag_on("patch-weather-story") ? 1 : 0;
    g_ival[IT_GFXTAB] = flag_on("patch-gfxtab") ? 1 : 0; /* F4z: gfxtab.inc, next launch */
    g_gg.on = flag_on("patch-gamegfx"); /* F4z2 part B: page 5's switch rows (native/one/seriess.inc, next launch) */
    /* F4z3: GAME / SERIES X / SERIES S / SERIES S LOW (seriess.inc: -low > seriess > seriesx) */
    g_gg.preset = flag_on("patch-seriess-low") ? 3 : flag_on("patch-seriess") ? 2 : flag_on("patch-seriesx") ? 1 : 0;
    g_ival[IT_FOV] = flag_on("patch-fov-140")   ? 4
                     : flag_on("patch-fov-130") ? 3
                     : flag_on("patch-fov-120") ? 2
                     : flag_on("patch-fov-110") ? 1
                                                : 0;
    g_ival[IT_TAAMODE] = flag_on("patch-ps5-preset-taa") ? 1 : 0;
    g_ival[IT_RES] = flag_on("profile-perf") ? 3 : flag_on("profile-fast") ? 2 : flag_on("profile-balanced") ? 1 : 0;
#if G6_FSR4_F4
    /* F4g: the two render-only values, in the loader's order (patches.inc gp_res_profile_want: the three above first) */
    if (g_ival[IT_RES] == 0)
        g_ival[IT_RES] = flag_on("profile-1080") ? 4 : flag_on("profile-720") ? 5 : 0;
    g_ival[IT_F4LUP] = flag_on("launch-upscale") ? 1 : 0;
    /* F4i: MOTION beside FSR4 at the next launch; F5: ON X3 = that with the x3 layout asked (f4-x3 alone asks nothing);
     * F5d: ON X4 = that with the x4 layout asked (it falls to x3, then x2, when it does not fit) */
    g_ival[IT_F4FG] = flag_on("f4-fg") ? (flag_on("f4-x4") ? 3 : flag_on("f4-x3") ? 2 : 1) : 0;
#endif
    g_ival[IT_AUTO] = flag_on("noauto") ? 1 : 0; /* ON unless /data/ps5-fg-noauto (native/auto) */
    /* the output: 4K only with GAME TAA and /data/ps5-fg-output-4k (upscale_live.inc switches it through the game's
     * reset); otherwise the game's own 1440p */
    g_ival[IT_UPSCALER] = flag_on("upscaler-taa") ? UPS_TAA : UPS_OFF; /* OFF unless picked */
#if G6_FSR4_F4
    if (g_ival[IT_UPSCALER] == UPS_TAA && flag_on("upscaler-fsr4full")) /* F4c: the teacher (it wins over FSR4's) */
        g_ival[IT_UPSCALER] = UPS_FSR4FULL;
    else if (g_ival[IT_UPSCALER] == UPS_TAA && flag_on("upscaler-fsr4")) /* F4: FSR4 = GAME TAA's switch + its own */
        g_ival[IT_UPSCALER] = UPS_FSR4;
    /* F4d: both negated unless a switch says otherwise; F4c's fsr4-jitflip is not read any more */
    g_ival[IT_F4JIT] = flag_on("fsr4-jit-game") ? 1 : flag_on("fsr4-jit-x") ? 2 : flag_on("fsr4-jit-y") ? 3 : 0;
    g_ival[IT_F4EXP] = flag_on("fsr4-exp-step") ? 1 : 0; /* F4e: smooth unless the switch is there */
    g_ival[IT_F4TAA] = flag_on("fsr4-skip-taa") ? 1 : 0; /* F4f: the game's TAA runs unless the switch is there */
#endif
    g_out_pick = flag_on("output-4k") ? OUT_4K : OUT_1440;
    g_render_size = flag_on("render-720") ? 2 : flag_on("render-1080") ? 1 : 0; /* MD_RENDER_VALS */
    g_ival[IT_LODBIAS] = flag_on("lodbias-auto") ? 1 : 0; /* lod_bias.inc reads it live */
}
/* at launch: the XML patch list, the rows' values, the player's own presets */
static void menu_read_switches(void)
{
    mx_load();
    menu_read_values();
    mp_load_user();
}
/* the worker: the switches from the rows' values (a row showing OTHER / MIXED leaves its switches alone) */
static void menu_write_switches(void)
{
    const int mode = g_ival[IT_MODE];
    if (mode != MODE_OTHER)
    {
        /* 40 -> 120: no frame-rate patch - with 120 Hz the payload switches 40 LOCK on by itself, unless a frame-rate
         * patch of the player's own XML is on (native/one/patches.inc) */
        flag_set("gens0", mode == MODE_UNLOCKED || mode == MODE_OFF);
        flag_set("gens1", mode == MODE_60_120);
        flag_set("patch-fps-unlock", mode == MODE_UNLOCKED);
        flag_set("patch-fps-40", false);
        flag_set("patch-fps-full", mode == MODE_60_120);
        flag_set("patch-120hz", mode == MODE_40_120 || mode == MODE_60_120);
    }
    const int gen = g_ival[IT_GEN];
#if G6_FSR3
    flag_set("fsr3", gen == GEN_FSR3);
    flag_set("hybrid", false); /* the hybrid is gone (2026-12-03): an old switch is cleared */
#endif
    flag_set("lsfg", gen == GEN_LSFG);
    flag_set("mvfg", gen == GEN_MOTION); /* the old opt-in flag, kept in step for older builds */
    flag_set("rcas-low", g_ival[IT_RCAS] == 1);
    flag_set("rcas-med", g_ival[IT_RCAS] == 2);
    flag_set("rcas-high", g_ival[IT_RCAS] == 3);
    flag_set("color-subtle", g_ival[IT_COLOR] == 1);
    flag_set("color-vivid", g_ival[IT_COLOR] == 2);
    flag_set("color-cinema", g_ival[IT_COLOR] == 3);
    const int hud = g_ival[IT_HUD];
    if (hud != HUD_OTHER)
    {
        flag_set("hudalways", hud == HUD_ALWAYS);
        flag_set("huddetect", hud != HUD_ALWAYS); /* the old opt-in, kept in step for older builds */
        flag_set("nohudmask", hud == HUD_SOFT);
    }
    const int scene = g_ival[IT_SCENE];
    if (scene != SCENE_MIXED)
    {
        flag_set("nostale", scene == SCENE_BLEND);
        flag_set("nocut", scene == SCENE_BLEND);
    }
    flag_set("noguard", g_ival[IT_GUARD] == GUARD_OFF);
    flag_set("nouimask", g_ival[IT_UIMASK] == UIM_OFF); /* mvfg_poll reads both live */
    flag_set("uimaskdebug", g_ival[IT_UIMASK] == UIM_SHOW);
    flag_set("flow50", g_ival[IT_FLOW] == 1);
    flag_set("flow75", g_ival[IT_FLOW] == 2);
    flag_set("flow100", g_ival[IT_FLOW] == 3);
    flag_set("lsfg-hdr", g_ival[IT_LSFGHDR] == 1);
    flag_set("antilag", g_ival[IT_ANTILAG] == 1); /* live: antilag_poll reads /data/ps5-fg-antilag */
    for (int i = 1; i < FAN_NVALS; i++) /* F5f: one at a time; the payload / launcher reads them every 2 s */
    {
        char fsw[16];
        flag_set(fan_switch(fsw, sizeof(fsw), i), g_ival[IT_FAN] == i);
    }
#if G6_FSR4_F4
    flag_set("f5-nodyn", g_ival[IT_FGMULT] == 1); /* F5g: live - poll_live_switches reads them where the dynamic count runs */
    flag_set("f5-pin3", g_ival[IT_FGMULT] == 2);
    flag_set("f5-pin4", g_ival[IT_FGMULT] == 3);
#endif
    flag_set("upscale-keep", g_ival[IT_ULKEEP] == 1); /* read at the next launch (ul_start_native) */
    flag_set("stats", (g_ival[IT_OVERLAY] & OVL_STATS) != 0); /* at once (the menu thread follows the value) */
    /* the game patches: the one payload applies them at the next launch (native/one/patches.inc). GPU memory and the
     * close game fix are no menu rows any more: GPU memory goes on by itself where it is needed, the close fix is on
     * unless /data/ps5-fg-patch-closefix-off - the menu leaves both switches alone, and PSSR's */
    flag_set("patch-fpscounter", (g_ival[IT_OVERLAY] & OVL_GAME) != 0);
    flag_set("patch-noblur-off", g_ival[IT_BLUR] == BLUR_ON);
    flag_set("patch-noblur", g_ival[IT_BLUR] == BLUR_OFF); /* what builds before F4z read */
    flag_set("patch-skipintro", g_ival[IT_SKIPINTRO] == 1);
    flag_set("patch-weather", g_ival[IT_WEATHER] == 1);
    flag_set("patch-weather-story", g_ival[IT_WSTORY] == 1);
    flag_set("patch-gfxtab", g_ival[IT_GFXTAB] == 1);
    /* F4z2 part B: Game graphics and its Graphics preset (native/one/seriess.inc ss_wanted: -low wins; next launch).
     * -off and -pro are the player's by hand: never written here */
    flag_set("patch-gamegfx", g_gg.on);
    if (g_gg.preset == 1 && !flag_on("patch-seriesx")) /* F4z3 (4.3): picking SERIES X gives the fuse a new start */
    {
        flag_set("gfx-up-tripped.txt", false);
        flag_set("gfx-up-armed.txt", false);
        g_gg.up_ok = flag_on("gfx-kbase.txt");
    }
    flag_set("patch-seriesx", g_gg.preset == 1); /* one file at a time */
    flag_set("patch-seriess", g_gg.preset == 2);
    flag_set("patch-seriess-low", g_gg.preset == 3);
    flag_set("patch-fov-110", g_ival[IT_FOV] == 1); /* one at a time (native/one/patches.inc gp_is_fov) */
    flag_set("patch-fov-120", g_ival[IT_FOV] == 2);
    flag_set("patch-fov-130", g_ival[IT_FOV] == 3);
    flag_set("patch-fov-140", g_ival[IT_FOV] == 4);
    flag_set("patch-ps5-preset-taa", g_ival[IT_TAAMODE] == 1); /* TAA mode on a Pro (native/one/patches.inc) */
    /* the launch render resolution (QUALITY: the game's own 1440p): written into the game at the next launch */
#if G6_FSR4_F4
    /* F4 builds keep the Launch resolution row (v0.9 dropped it in main: the game launches at its own size and RENDER
     * RESOLUTION picks the render live). FSR4's launch pairs and a picture with no render switch need it until the
     * render-switch test (F4r) says a live switch is clean */
    flag_set("profile-balanced", g_ival[IT_RES] == 1);
    flag_set("profile-fast", g_ival[IT_RES] == 2);
    flag_set("profile-perf", g_ival[IT_RES] == 3);
    flag_set("profile-1080", g_ival[IT_RES] == 4); /* F4g */
    flag_set("profile-720", g_ival[IT_RES] == 5);
    flag_set("launch-upscale", g_ival[IT_F4LUP] == 1);
    /* F6f (owner 12-12: Frame gen ON X3 and Multiplier X3 were two rows for one wish): Multiplier X3 / X4 with Frame
     * gen ON asks for the x3 / x4 layout itself - the Frame gen row raised to ON X3 / ON X4, at the next launch as
     * that row always was. FSR3 only (the Multiplier row is greyed at X2 on MOTION). F6g (the row reads OFF / ON
     * now, so nothing else takes the layout down): X2 asks for the x2 layout, unless Mode 40->120 (x3); DYNAMIC leaves
     * it - md_f4fg_layout (menu_draw.h, host-tested) */
    g_ival[IT_F4FG] = md_f4fg_layout(g_ival[IT_F4FG], g_ival[IT_GEN] == GEN_FSR3, g_ival[IT_FGMULT],
                                     g_ival[IT_MODE] == MODE_40_120);
    flag_set("f4-fg", g_ival[IT_F4FG] >= 1); /* F4i: read at module start (fsr4/fsr4_f4.inc f4_defer) */
    flag_set("f4-x3", g_ival[IT_F4FG] == 2); /* F5: the x3 layout, read there too (f4q_diet_decide) */
    flag_set("f4-x4", g_ival[IT_F4FG] == 3); /* F5d: the x4 layout (ON X4 clears f4-x3, ON X3 clears f4-x4) */
#else
    /* no Launch resolution row any more: the game launches at its own size, RENDER RESOLUTION picks the render live */
    g_ival[IT_RES] = 0;
    flag_set("profile-balanced", false);
    flag_set("profile-fast", false);
    flag_set("profile-perf", false);
#endif
    flag_set("noauto", g_ival[IT_AUTO] == 1);
    if (g_ival[IT_UPSCALER] != UPS_PSSR) /* live: upscale_live.inc puts its hook in / out */
    {
        flag_set("upscaler-taa", MENU_UPS_LIVE(g_ival[IT_UPSCALER]));
#if G6_FSR4_F4
        flag_set("upscaler-fsr4", g_ival[IT_UPSCALER] == UPS_FSR4); /* fsr4/fsr4_f4.inc: live, no reset */
        flag_set("upscaler-fsr4full", g_ival[IT_UPSCALER] == UPS_FSR4FULL);
        flag_set("fsr4-jit-game", g_ival[IT_F4JIT] == 1); /* F4d test: read twice a second (f4_poll) */
        flag_set("fsr4-jit-x", g_ival[IT_F4JIT] == 2);
        flag_set("fsr4-jit-y", g_ival[IT_F4JIT] == 3);
        flag_set("fsr4-exp-step", g_ival[IT_F4EXP] == 1); /* F4e test: read twice a second (f4_poll) */
        flag_set("fsr4-skip-taa", g_ival[IT_F4TAA] == 1); /* F4f test: read twice a second (f4_poll) */
#endif
    }
    menu_render_write(); /* live: upscale_live.inc asks for the game's reset */
    flag_set("lodbias-auto", g_ival[IT_LODBIAS] == 1); /* live: lod_bias.inc */
    /* the players' own XML patches (page 3): applied at the next launch (native/one/user_patches.inc) */
    for (int k = 0; k < g_mx_n; k++)
        if (g_mx[k].usable)
        {
            char name[24];
            snprintf(name, sizeof(name), "xml-%s", g_mx[k].id);
            flag_set(name, g_mx_on[k] != 0);
        }
}

/* ---- 120 Hz output without the PS Patch System: the call its "120 Hz forced" makes (ps-patch-system,
 * host/shellcode/user_videoout_120hz.cpp: IsOutputSupported(handle, 15) > 0, then ConfigureOutput(handle, 15), after
 * the game's sceVideoOutOpen and before each RegisterBuffers). Ours comes later: at bring-up, right before the refresh
 * is measured, and from the menu at once - whether that late call takes is what the logs say. Its error text suggests
 * the PS Patch System may also patch ShellCore for it; IsOutputSupported's answer shows that. ---- */
extern "C" int32_t sceVideoOutIsOutputSupported(int32_t handle, uint32_t request, const void *, const void *,
                                                const void *);
extern "C" int32_t sceVideoOutConfigureOutput(int32_t handle, uint32_t request, const void *, const void *, const void *);
#define MENU_OUT_120HZ 15u
static int32_t g_hz_handle = -1;
static uint64_t g_hz_remeasure_t = 0;
static int g_hz_applied = 0; /* the menu value it was last applied for */
static void measure_refresh(int32_t handle); /* loop_label_inline.inc */
/* query, and configure when asked; true when the output was configured */
static bool menu_hz_apply(int32_t handle, bool configure, const char *when)
{
    const int32_t sup = sceVideoOutIsOutputSupported(handle, MENU_OUT_120HZ, nullptr, nullptr, nullptr);
    g_hz_offered = sup > 0 ? 1 : 0; /* the presets: is this a 120 Hz screen */
    if (!configure)
    {
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "120 Hz output (%s): IsOutputSupported(%d, 15) = %#x (AUTO: not configured)\n",
             when, (int)handle, (unsigned)sup);
        return false;
    }
    if (sup <= 0)
    {
        flog("/data/ps5-framegen-logs/ps5-worker.txt",
             "120 Hz output (%s): IsOutputSupported(%d, 15) = %#x -> not offered (the screen, or ShellCore refuses)\n",
             when, (int)handle, (unsigned)sup);
        return false;
    }
    const int32_t cfg = sceVideoOutConfigureOutput(handle, MENU_OUT_120HZ, nullptr, nullptr, nullptr);
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "120 Hz output (%s): IsOutputSupported(%d, 15) = %#x -> ConfigureOutput = %#x%s\n",
         when, (int)handle, (unsigned)sup, (unsigned)cfg, cfg == 0 ? " (ok)" : "");
    return cfg == 0;
}
/* bring-up (lsfg_test.cpp), before measure_refresh: always the query (the probe), the call when switched on */
static void menu_hz_bringup(int32_t handle)
{
    g_hz_handle = handle;
    const bool want = flag_on("patch-120hz");
    g_hz_applied = want ? 1 : 0;
    if (menu_hz_apply(handle, want, "bring-up"))
    {
        usleep(1500000); /* let the output settle before the refresh is measured */
        g_hz_remeasure_t = tsc() + NS_TO_TSC(5000000000ull); /* and once more later, in case it took longer */
    }
}

/* ---- the game's scePadReadState, through us ---- */
typedef int32_t (*pad_read_fn)(int32_t, void *);
/* each button's state as the menu sees it: down from the first read it is down at; up again once it has read up at two
 * reads in a row from two different game frames (MBTN_UP_NS apart: the game's handles are read at the same instant) */
#define MBTN_UP_NS 15000000ull
static bool g_mbtn_down[31];
static uint64_t g_mbtn_up_t[31]; /* the first read it was up at, since it was down (0: none) */
static uint8_t g_mbtn_up_n[31];  /* up reads in a row since it was down */
/* a pick that goes through the game's reset (Render, Output, Upscaler OFF) takes our loop off the screen for 0.5 to
 * 1.1 s, and the menu closed itself on every one (2026-12-03, TEST 3 on the Pro: 7 of 7). It stays open through such
 * a gap: within 4 s of the last frame it was on, while a pick of the last 4 s or an Upscaling change still waits for
 * its reset. The game still gets no buttons and presses still count; the menu is drawn again when our loop is back.
 * A longer gap (the loop stopped, a layout the menu does not fit) closes it as before. */
static volatile uint64_t g_menu_pick_t = 0; /* tsc of the last value change (menu_input) */
static bool menu_gap_kept(uint64_t last, uint64_t now)
{
    if (!g_menu_open || !last || now < last || TSC_NS(last, now) >= 4000000000ull)
        return false;
    const uint64_t pick = g_menu_pick_t;
    return (pick && pick <= now && TSC_NS(pick, now) < 4000000000ull) || menu_ups_state() == 1;
}
static void menu_input(uint32_t b, uint64_t now)
{
    /* a press: down now while the button was up. The game reads the pad once a game frame, and in the city it delivers
     * its frames ~50 ms apart every other frame (2026-12-02, base PS5, 2,932 gaps of 46..58 ms in one session): a
     * button held across such a gap was down at the read before it, so it stays one press however long the gap. An
     * empty read in between is not a release either: up needs up reads in two different frames. (Until V0.9 TEST 10 a
     * press needed 150 ms with no down read before it: quick taps in a row were lost and the menu looked hung - owner,
     * 2026-12-04. A simulation of the game's read timing: 60-90 ms taps, 1 of 5 counted at 40 fps; now 5 of 5, and 4-5
     * of 5 with the city's 25 / 50 ms frames; TEST 10a's 40 ms still lost 2-3 of 5 there.) */
    uint32_t pressed = 0, recent = 0;
    for (int i = 0; i < 31; i++)
    {
        const uint32_t bit = 1u << i;
        if (b & bit)
        {
            if (!g_mbtn_down[i])
                pressed |= bit;
            g_mbtn_down[i] = true;
            g_mbtn_up_t[i] = 0, g_mbtn_up_n[i] = 0;
        }
        else if (g_mbtn_down[i])
        {
            if (!g_mbtn_up_t[i] || now < g_mbtn_up_t[i])
                g_mbtn_up_t[i] = now;
            if (g_mbtn_up_n[i] < 255)
                g_mbtn_up_n[i]++;
            if (g_mbtn_up_n[i] >= 2 && TSC_NS(g_mbtn_up_t[i], now) >= MBTN_UP_NS)
                g_mbtn_down[i] = false;
        }
        if (g_mbtn_down[i])
            recent |= bit;
    }
    g_mpad_prev = b;
    const uint64_t last = g_menu_last_show;
    const bool live = last && (now < last || TSC_NS(last, now) < 300000000ull);
    if (!live && !menu_gap_kept(last, now)) /* our loop is not on screen (stopped, or not a layout the menu fits) */
    {
        if (g_menu_open)
            g_menu_open = false, g_menu_change++;
        g_mpad_hold = false;
        return;
    }
    /* the shortcut: the press that completes L1 + R1 + touchpad toggles the menu */
    if ((b & MENU_COMBO) == MENU_COMBO && (pressed & MENU_COMBO))
    {
        g_menu_open = !g_menu_open;
        if (g_menu_open)
        {
            g_menu_page = 0, g_menu_sel = 0;
            g_menu_opens++;
        }
        g_menu_change++;
        g_mpad_hold = true;
        return;
    }
    if (g_mpad_hold && !(recent & MENU_COMBO))
        g_mpad_hold = false;
    if (!g_menu_open || g_mpad_hold)
        return;
    uint32_t nav = pressed;
    if (recent & (MB_UP | MB_DOWN)) /* held up / down repeats: after 250 ms, then every 70 ms (was 350 / 120) */
    {
        if (pressed & (MB_UP | MB_DOWN))
            g_mpad_repeat_t = now + NS_TO_TSC(250000000ull);
        else if ((b & (MB_UP | MB_DOWN)) && now >= g_mpad_repeat_t)
        {
            nav |= b & (MB_UP | MB_DOWN);
            g_mpad_repeat_t = now + NS_TO_TSC(70000000ull);
        }
    }
    const int page = g_menu_page >= 0 && g_menu_page < MD_PAGES ? g_menu_page : 0;
    int count = 0;
    const md_item *items = md_page_items(page, &count);
    if (count < 1)
        return;
    if (g_menu_sel >= count) /* the rows of a page can change (the generator, HDR, page 3's list) */
        g_menu_sel = count - 1;
    if (nav & MB_UP)
        g_menu_sel = (g_menu_sel + count - 1) % count, g_menu_change++;
    if (nav & MB_DOWN)
        g_menu_sel = (g_menu_sel + 1) % count, g_menu_change++;
    const int s = g_menu_sel;
    auto go_to = [](int p, int row) {
        g_menu_page = p, g_menu_sel = row > 0 ? row : 0;
        g_menu_change++;
    };
    if (pressed & MB_CIRCLE) /* back a page, or close */
    {
        int back_row = -1;
        const int back = md_gg_back(page, &back_row); /* F4z2: 5 -> Upscaling, 6..9 -> 5 */
        if (back >= 0)
            go_to(back, back_row);
        else if (page == 3)
            go_to(2, md_row_of(2, IT_XML));
        else if (page == 4)
            go_to(0, md_row_of(0, IT_UPSCALE));
        else if (page == 2)
            go_to(0, md_row_of(0, IT_PATCHES));
        else if (page == 1)
            go_to(0, md_row_of(0, IT_TUNING));
        else
            g_menu_open = false, g_menu_change++;
        return;
    }
    if (page == 3) /* your XML patches */
    {
        mx_pad(s, pressed);
        return;
    }
    if (page >= MD_GG) /* F4z2: the Game graphics pages (in memory; the worker writes the switches, the menu thread the
                        * file) */
    {
        int to = -1;
        const int d = (pressed & (MB_RIGHT | MB_CROSS)) ? 1 : (pressed & MB_LEFT) ? -1 : 0;
        const int a = items[s].nvals ? md_gg_pick(g_gg, page, s, d)
                      : (pressed & (MB_CROSS | MB_RIGHT)) ? md_gg_action(g_gg, page, s, (pressed & MB_CROSS) != 0, &to)
                                                           : 0;
        if (a == 3)
            go_to(to, 0);
        else if (a)
        {
            if (a == 1)
                g_menu_values++; /* a switch row: menu_write_switches */
            else
                g_gg_pick_t = now, __atomic_add_fetch(&g_gg_picks, 1u, __ATOMIC_RELEASE); /* the file */
            g_menu_pick_t = now;
            menu_refresh();
        }
        return;
    }
    const int id = g_md_rowid[page][s];
    if (!items[s].nvals) /* the action rows */
    {
        const bool go = (pressed & (MB_CROSS | MB_RIGHT)) != 0;
        if (id == IT_TUNING && go)
            go_to(1, 0);
        else if (id == IT_PATCHES && go)
            go_to(2, 0);
        else if (id == IT_UPSCALE && go)
            go_to(4, 0);
        else if (id == IT_GAMEGFX && go) /* F4z2 part B */
            go_to(MD_GG, 0);
        else if (id == IT_XML && go)
        {
            g_mx_off = 0;
            mx_build_rows();
            go_to(3, 0);
        }
        else if (id == IT_SAVE && (pressed & MB_CROSS))
            g_mp_save_req++; /* the worker writes the file (menu_poll) */
#if G6_FSR4_F4
        else if (id == IT_F4K_CMP && (pressed & MB_CROSS))
            __atomic_add_fetch(&g_f4k_req, 1u, __ATOMIC_RELEASE); /* the worker shoots (fsr4/fsr4_f4k.inc) */
        else if (id == IT_F4K_FG && (pressed & MB_CROSS) && !items[s].greyed)
            __atomic_add_fetch(&g_f4k_req_fg, 1u, __ATOMIC_RELEASE);
        else if (id == IT_F4R_KIT && (pressed & MB_CROSS) && !items[s].greyed) /* F4r */
            __atomic_add_fetch(&g_f4r_kit_req, 1u, __ATOMIC_RELEASE);
#endif
        return;
    }
    const int d = (pressed & (MB_RIGHT | MB_CROSS)) ? 1 : (pressed & MB_LEFT) ? -1 : 0;
    if (!d || id < 0 || id >= IT_COUNT || items[s].nvals < 2 || items[s].greyed) /* nothing to pick now */
        return;
    if (id == IT_UPSCALER && g_ival[id] == UPS_PSSR) /* PSSR kept: shown only */
        return;
    const int n = items[s].nvals, cur = g_ival[id];
    int next = cur < 0 || cur >= n ? (d > 0 ? 0 : n - 1) : (cur + n + d) % n; /* from OTHER / CUSTOM: an end */
    if (G6_FSR4_F4 && id == IT_GEN && next == GEN_LSFG) /* F4s step 4: no LSFG beside FSR4 - MOTION <-> FSR3 */
        next = (next + n + d) % n;
#if G6_FSR4_F4
    if (id == IT_F4FG) /* F6g (owner 12-12): OFF / ON only - ON comes back at the layout it had */
    {
        if (cur >= 1)
            g_f4fg_last_on = cur;
        next = md_f4fg_press(cur, g_f4fg_last_on);
    }
#endif
    if (id == IT_PRESET)
        mp_apply(next);
    else
        g_ival[id] = next;
    /* one weather patch at a time (native/one/patches.inc applies only the story fix when both are on): Dynamic weather
     * picks from every cycle with no forecast, the Story Mode Weather Fix sets the chapter's season */
    if (id == IT_WEATHER && next == 1)
        g_ival[IT_WSTORY] = 0;
    else if (id == IT_WSTORY && next == 1)
        g_ival[IT_WEATHER] = 0;
    if (id == IT_RENDER && g_render_top_shown >= 0) /* the size picked, from the row as it was shown */
        g_render_size = g_render_top_shown + next < 3 ? g_render_top_shown + next : 2;
    else if (id == IT_OUTPUT)
        g_out_pick = next == OUT_4K ? OUT_4K : OUT_1440;
    g_menu_values++;
    g_menu_pick_t = now; /* the menu stays open through the gap this pick may cause (menu_gap_kept) */
    menu_refresh();
}
/* this handle's buttons in, all handles' buttons out (those read in the last 0.1 s) */
static uint32_t menu_pad_merge(int32_t handle, uint32_t b, uint64_t now)
{
    mpad_slot *s = nullptr;
    for (int i = 0; i < g_mnpads && !s; i++)
        if (g_mpads[i].handle == handle)
            s = &g_mpads[i];
    if (!s)
    {
        s = &g_mpads[g_mnpads < MPAD_MAX ? g_mnpads++ : MPAD_MAX - 1];
        s->handle = handle, s->reads = 0;
    }
    s->b = b, s->t = now, s->reads++;
    uint32_t all = 0;
    for (int i = 0; i < g_mnpads; i++)
        if (g_mpads[i].t <= now && TSC_NS(g_mpads[i].t, now) < 100000000ull)
            all |= g_mpads[i].b;
    return all;
}
static int32_t menu_pad_hook(int32_t handle, void *data)
{
    antilag_on_pad_pre(handle, g_menu_open);
    const int32_t rc = ((pad_read_fn)(uintptr_t)g_menu_orig_pad)(handle, data);
    g_menu_pad_calls++;
    if (rc != 0 || !data)
        return rc;
    uint8_t *d = (uint8_t *)data;
    if (g_pad_on)
        pad_apply(d); /* padhook.inc: a test tool, off unless /data/ps5-fg-testpad */
    const uint32_t own = *(const uint32_t *)d;
    while (__atomic_exchange_n(&g_mpad_lock, 1, __ATOMIC_ACQUIRE)) /* in case the game reads from two threads */
        __asm__ volatile("pause");
    const uint64_t now = tsc();
    const uint32_t b = menu_pad_merge(handle, own & 0x7fffffffu, now);
    menu_input(b, now);
    const bool mask = g_menu_open || g_mpad_hold || (b & MENU_COMBO) == MENU_COMBO;
    __atomic_store_n(&g_mpad_lock, 0, __ATOMIC_RELEASE);
    if (mask)
    {
        *(uint32_t *)d = own & 0x80000000u; /* no buttons (the top bit is not a button) */
        d[4] = d[5] = d[6] = d[7] = 0x80; /* sticks centred */
        d[8] = d[9] = 0;                  /* triggers released */
        d[52] = 0;                        /* ScePadData.touchData.touchNum: no touches */
        g_menu_masked++;
    }
    return rc;
}

/* ---- the pictures: rendered on the menu thread, blended by the present thread. Two of them, each double-buffered:
 * the menu (while open) and the stats overlay (while switched on). The present thread claims a picture (reading) for
 * the length of one frame copy; the menu thread converts into the other one and then swaps (front). ---- */
struct menu_pic
{
    uint16_t *cv;          /* the canvas (md_render / md_render_stats) */
    uint32_t *col[2];      /* two finished pictures in the display format (md_convert) */
    uint8_t *alpha[2];
    volatile bool hdr[2];  /* the format each was converted to */
    volatile int front;    /* the picture to show (-1: none yet) */
    volatile int reading;  /* the picture the present thread is blending from */
    volatile int kind[2];  /* F4z, the stats picture: what each was drawn as (menu_bar_kind: 0 corner, 1 / 2 the bar) */
};
static menu_pic g_mpic = {nullptr, {}, {}, {}, -1, -1, {}}; /* the menu */
static menu_pic g_spic = {nullptr, {}, {}, {}, -1, -1, {}}; /* the stats overlay: F4z's bar, or the corner one */
static menu_pic g_bpic = {nullptr, {}, {}, {}, -1, -1, {}}; /* the status banner (its own picture, the corner overlay's size) */
static volatile int g_mstat_real = -1, g_mstat_gen = -1; /* fps for the status chips and the overlay; -1 measuring */
static volatile uint32_t g_mstat_seq = 0;
static uint64_t g_mstat_t = 0, g_mstat_real0 = 0, g_mstat_gen0 = 0;
static int g_mthread_rc = -99;
static bool g_malloc_failed = false;
static volatile bool g_mmem_ready = false;
static uint64_t g_mrenders = 0, g_mblends = 0, g_srenders = 0;

/* the present thread: claim the picture on show, then make sure it still is (the menu thread may have swapped) */
static int pic_claim(menu_pic &p)
{
    int f = __atomic_load_n(&p.front, __ATOMIC_SEQ_CST);
    for (;;)
    {
        __atomic_store_n(&p.reading, f, __ATOMIC_SEQ_CST);
        const int f2 = __atomic_load_n(&p.front, __ATOMIC_SEQ_CST);
        if (f2 == f)
            return f;
        f = f2;
    }
}
static void pic_release(menu_pic &p)
{
    __atomic_store_n(&p.reading, -1, __ATOMIC_SEQ_CST);
}
/* the menu thread: the picture that is not on screen, once the present thread is not blending from it */
static int pic_back(menu_pic &p)
{
    const int back = __atomic_load_n(&p.front, __ATOMIC_SEQ_CST) == 0 ? 1 : 0;
    while (__atomic_load_n(&p.reading, __ATOMIC_SEQ_CST) == back)
        usleep(200);
    return back;
}
static void pic_publish(menu_pic &p, int i, bool hdr, int kind = 0)
{
    p.hdr[i] = hdr;
    p.kind[i] = kind;
    __atomic_store_n(&p.front, i, __ATOMIC_SEQ_CST);
}
static void pic_hide(menu_pic &p)
{
    if (__atomic_load_n(&p.front, __ATOMIC_SEQ_CST) >= 0)
        __atomic_store_n(&p.front, -1, __ATOMIC_SEQ_CST); /* the next showing starts from a fresh picture */
}

#define MENU_CV_BYTES ((size_t)MD_W * MD_H * 8u)
#define MENU_COL_BYTES ((size_t)MD_TILES * MD_TILE_TEXELS * 4u)
#define MENU_ALPHA_BYTES ((size_t)MD_TILES * MD_TILE_TEXELS)
/* F4z: the stats pictures hold the bar's 18 tiles (MB_W x MB_H; the corner overlay of statbar-old takes their first
 * 6), the banner keeps the corner size. ONE canvas for all three: each picture is drawn and converted in one go on the
 * menu thread (menu_thread), so no two need it at the same time - 24 576 KiB in all (F4y: 24 192). */
#define STATS_COL_BYTES ((size_t)MB_TW * MD_TILE_TEXELS * 4u)
#define STATS_ALPHA_BYTES ((size_t)MB_TW * MD_TILE_TEXELS)
#define BANNER_COL_BYTES ((size_t)MS_TW * MS_TH * MD_TILE_TEXELS * 4u)
#define BANNER_ALPHA_BYTES ((size_t)MS_TW * MS_TH * MD_TILE_TEXELS)
static_assert(MENU_CV_BYTES >= (size_t)MB_W * MB_H * 8u && MENU_CV_BYTES >= (size_t)MS_W * MS_H * 8u,
              "the shared canvas holds the bar and the corner overlay");
static_assert(MB_TW >= MS_TW * MS_TH && MB_H == 128, "the corner overlay's tiles fit the bar's pictures");
#define MENU_MEM_BYTES                                                                                                 \
    (MENU_CV_BYTES + 2u * MENU_COL_BYTES + 2u * MENU_ALPHA_BYTES + 2u * STATS_COL_BYTES + 2u * STATS_ALPHA_BYTES +     \
     2u * BANNER_COL_BYTES + 2u * BANNER_ALPHA_BYTES + 64u)
static_assert(MENU_MEM_BYTES == 25165888u, "24576 KiB (THIET-KE-F4Z 7.5)");
/* the canvas and all six pictures out of one block (every part a multiple of 64 bytes) */
static void menu_carve(void *mem)
{
    uint8_t *p = (uint8_t *)(((uintptr_t)mem + 63u) & ~(uintptr_t)63u);
    g_mpic.cv = (uint16_t *)p, p += MENU_CV_BYTES;
    g_mpic.col[0] = (uint32_t *)p, p += MENU_COL_BYTES;
    g_mpic.col[1] = (uint32_t *)p, p += MENU_COL_BYTES;
    g_mpic.alpha[0] = p, p += MENU_ALPHA_BYTES;
    g_mpic.alpha[1] = p, p += MENU_ALPHA_BYTES;
    g_spic.cv = g_bpic.cv = g_mpic.cv; /* F4z: the one canvas */
    g_spic.col[0] = (uint32_t *)p, p += STATS_COL_BYTES;
    g_spic.col[1] = (uint32_t *)p, p += STATS_COL_BYTES;
    g_spic.alpha[0] = p, p += STATS_ALPHA_BYTES;
    g_spic.alpha[1] = p, p += STATS_ALPHA_BYTES;
    g_bpic.col[0] = (uint32_t *)p, p += BANNER_COL_BYTES;
    g_bpic.col[1] = (uint32_t *)p, p += BANNER_COL_BYTES;
    g_bpic.alpha[0] = p, p += BANNER_ALPHA_BYTES;
    g_bpic.alpha[1] = p;
    __atomic_store_n(&g_mmem_ready, true, __ATOMIC_RELEASE); /* last: the menu thread starts from it */
}
/* bring-up (lsfg_test.cpp, its own thread, right after mvfg_init - the allocator is externally synchronized): the
 * memory from the driver's pool, CPU-mapped like LSFG's frame images (which show() reads at full speed) */
static void menu_alloc_vma(VmaAllocator allocator)
{
    VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = MENU_MEM_BYTES;
    bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    VmaAllocationCreateInfo aci = {};
    aci.usage = VMA_MEMORY_USAGE_CPU_TO_GPU;
    aci.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation alloc = VK_NULL_HANDLE;
    VmaAllocationInfo info = {};
    const VkResult r = allocator ? vmaCreateBuffer(allocator, &bci, &aci, &buffer, &alloc, &info) : VK_ERROR_UNKNOWN;
    if (r == VK_SUCCESS && info.pMappedData)
        menu_carve(info.pMappedData);
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "menu: %llu KiB from the driver's pool -> %d (mapped %p)\n",
         (unsigned long long)(MENU_MEM_BYTES >> 10), (int)r, info.pMappedData);
}
/* the menu thread, only if bring-up had no memory for it: direct memory */
static bool menu_alloc(void)
{
    void *mem = aligned_alloc(64, MENU_MEM_BYTES);
    if (!mem)
        return false;
    menu_carve(mem);
    return true;
}

/* ---- the stats overlay's sensors: the functions the loader resolved in the game's libkernel (alloc_shared), used
 * the way PrefBar (X1NONs/PrefBar, GPL-3.0) uses them. CPU use = 100 % minus the share of each core's idle thread
 * (SceIdleCpu0..7) in the time between two samples. ---- */
static const alloc_shared *g_menu_ash = nullptr; /* lsfg_test.cpp: the loader's struct */
struct ms_ts
{
    int64_t sec, nsec;
};
struct ms_proc_stats
{
    int32_t lo_data;
    uint32_t td_tid;
    ms_ts user, sys;
};
static_assert(sizeof(ms_proc_stats) == 0x28, "sceKernelGetCpuUsage's entry is 0x28 bytes");
#define MS_MAX_THREADS 3072
static ms_proc_stats g_ms_threads[MS_MAX_THREADS];
static uint32_t g_ms_idle_tid[8];
static unsigned g_ms_idle_mask = 0;
static double g_ms_prev_idle[8];
static uint64_t g_ms_prev_t = 0;
static int g_ms_cpu_pct = -1;
static uint64_t g_ms_samples = 0;

static void stats_cpu_use(const alloc_shared *a, int32_t *rc_out, int32_t *n_out)
{
    int32_t n = MS_MAX_THREADS;
    const int32_t rc = ((int32_t(*)(ms_proc_stats *, int32_t *))a->fn_cpu_usage)(g_ms_threads, &n);
    *rc_out = rc, *n_out = n;
    if (rc != 0 || n <= 0)
        return;
    if (n > MS_MAX_THREADS)
        n = MS_MAX_THREADS;
    if (g_ms_idle_mask != 0xffu && a->fn_thread_name) /* find each core's idle thread (until all 8 are known) */
        for (int i = 0; i < n; i++)
        {
            char name[0x40] = {};
            if (((int32_t(*)(uint32_t, char *))a->fn_thread_name)(g_ms_threads[i].td_tid, name) != 0 ||
                strncmp(name, "SceIdleCpu", 10) != 0 || name[10] < '0' || name[10] > '7' || name[11])
                continue;
            const int core = name[10] - '0';
            if (!(g_ms_idle_mask & (1u << core)))
                g_ms_idle_tid[core] = g_ms_threads[i].td_tid, g_ms_idle_mask |= 1u << core;
        }
    if (!g_ms_idle_mask)
        return;
    const uint64_t now = tsc();
    double idle[8] = {};
    unsigned seen = 0;
    for (int core = 0; core < 8; core++)
        if (g_ms_idle_mask & (1u << core))
            for (int i = 0; i < n; i++)
                if (g_ms_threads[i].td_tid == g_ms_idle_tid[core])
                {
                    const ms_proc_stats &t = g_ms_threads[i];
                    idle[core] = (double)(t.user.sec + t.sys.sec) + (double)(t.user.nsec + t.sys.nsec) / 1e9;
                    seen |= 1u << core;
                    break;
                }
    g_ms_idle_mask = seen; /* a core whose idle thread vanished is looked for again */
    if (g_ms_prev_t)
    {
        const double dt = (double)TSC_NS(g_ms_prev_t, now) / 1e9;
        double busy = 0;
        int cores = 0;
        for (int core = 0; core < 8 && dt > 0.1; core++)
            if (seen & (1u << core))
            {
                double f = (idle[core] - g_ms_prev_idle[core]) / dt;
                f = f < 0 ? 0 : f > 1 ? 1 : f;
                busy += 1.0 - f, cores++;
            }
        if (cores)
            g_ms_cpu_pct = (int)(busy * 100.0 / cores + 0.5);
    }
    for (int core = 0; core < 8; core++)
        g_ms_prev_idle[core] = idle[core];
    g_ms_prev_t = now;
}

/* the readings the auto-launcher writes once a second (native/auto/ps5fg_auto.c): the sensor calls are refused inside
 * the game process (2026-11-30, 13.00: temperatures, clock and power 0x80020002, CPU use 0x8002004e, the fan duty not
 * exported there), and work from a payload process - where PrefBar calls them too */
#define SENSORS_PATH "/data/ps5-framegen-logs/ps5-fg-sensors.txt"
static bool g_ms_inproc_dead = false; /* the in-game calls were all refused: only the launcher's file */
static bool stats_from_file(md_stats_view &v)
{
    const int fd = open(SENSORS_PATH, O_RDONLY);
    if (fd < 0)
        return false;
    char b[256];
    const ssize_t n = read(fd, b, sizeof(b) - 1);
    close(fd);
    if (n <= 0)
        return false;
    b[n] = 0;
    long t = 0;
    int cc = -1, gc = -1, cp = -1, gm = -1, fp = -1, pw = -1;
    if (sscanf(b, "t=%ld cpu_c=%d gpu_c=%d cpu_pct=%d gpu_mhz=%d fan_pct=%d power_w=%d", &t, &cc, &gc, &cp, &gm, &fp,
               &pw) != 7)
        return false;
    const long now = (long)time(nullptr);
    if (now - t > 3 || t - now > 3)
        return false; /* stale: no launcher sampling (sent without it, or stopped) */
    v.cpu_c = cc, v.gpu_c = gc, v.cpu_pct = cp, v.gpu_mhz = gm, v.fan_pct = fp, v.power_w = pw;
    return true;
}

/* the same calls inside the game (other firmwares may allow them) */
static void stats_inproc(md_stats_view &v, char *why, size_t why_n)
{
    const alloc_shared *a = g_menu_ash;
    int32_t rc_ct = -1, rc_st = -1, rc_fan = -1, rc_use = -1, n_use = 0, rc_clk = -1, rc_pw = -1;
    if (a && a->fn_cpu_temp)
    {
        int t = 0;
        rc_ct = ((int32_t(*)(int *))a->fn_cpu_temp)(&t);
        if (rc_ct == 0 && t > 0 && t < 150)
            v.cpu_c = t;
    }
    if (a && a->fn_soc_temp)
    {
        int t = 0;
        rc_st = ((int32_t(*)(int, int *))a->fn_soc_temp)(0, &t);
        if (rc_st == 0 && t > 0 && t < 150)
            v.gpu_c = t;
    }
    if (a && a->fn_fan_duty)
    {
        uint16_t duty = 0;
        uint64_t chassis = 0;
        rc_fan = ((int32_t(*)(uint16_t *, uint64_t *))a->fn_fan_duty)(&duty, &chassis);
        if (rc_fan == 0 && duty <= 1024u)
            v.fan_pct = (int)(((uint32_t)duty * 100u + 512u) / 1024u); /* Q10 duty, not RPM */
    }
    if (a && a->fn_soc_clock)
    {
        uint32_t dom[32] = {};
        rc_clk = ((int32_t(*)(uint32_t *))a->fn_soc_clock)(dom);
        if (rc_clk == 0 && dom[20] >= 100u && dom[20] <= 5000u)
            v.gpu_mhz = (int)dom[20];
    }
    if (a && a->fn_soc_power)
    {
        uint32_t raw[28] = {};
        rc_pw = ((int32_t(*)(uint32_t *))a->fn_soc_power)(raw);
        uint64_t mw = 0;
        for (int lane = 0; lane < 8; lane++)
            mw += raw[lane * 3];
        if (rc_pw == 0 && mw > 0 && mw < 1000000u)
            v.power_w = (int)(mw / 1000u);
    }
    if (a && a->fn_cpu_usage)
        stats_cpu_use(a, &rc_use, &n_use);
    v.cpu_pct = g_ms_cpu_pct;
    if (rc_ct != 0 && rc_st != 0 && rc_fan != 0 && rc_use != 0 && rc_clk != 0 && rc_pw != 0)
        g_ms_inproc_dead = true;
    snprintf(why, why_n,
             "in the game: cpu temp rc %#x | soc temp rc %#x | fan rc %#x | cpu usage rc %#x n %d idle cores %#x | soc "
             "clock rc %#x | power rc %#x",
             (unsigned)rc_ct, (unsigned)rc_st, (unsigned)rc_fan, (unsigned)rc_use, n_use, g_ms_idle_mask,
             (unsigned)rc_clk, (unsigned)rc_pw);
}

static void stats_sample(md_stats_view &v)
{
    v.real_fps = g_mstat_real;
    v.total_fps = g_mstat_real >= 0 && g_mstat_gen >= 0 ? g_mstat_real + g_mstat_gen : -1;
    v.cpu_c = v.gpu_c = v.cpu_pct = v.gpu_mhz = v.fan_pct = v.power_w = -1;
    char why[256] = "from the auto-launcher's readings";
    if (!stats_from_file(v))
    {
        if (!g_ms_inproc_dead)
            stats_inproc(v, why, sizeof(why));
        else
            snprintf(why, sizeof(why), "no readings: the game process may not read the sensors, and no auto-launcher "
                                       "is writing %s", SENSORS_PATH);
    }
    if (++g_ms_samples == 3 || g_ms_samples % 600 == 0) /* at the start, then every ~10 min */
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "stats: cpu %d C %d %% | gpu %d C %d MHz | fan %d %% | power %d W (%s)\n", v.cpu_c,
             v.cpu_pct, v.gpu_c, v.gpu_mhz, v.fan_pct, v.power_w, why);
}

/* ---- F4z: the numbers of /data/ps5-fg-status.txt for the stats bar. F4's status thread (fsr4_f4.inc) puts the values
 * it has just written there, once a second; the menu thread takes them while fresh (3 s, as OnionHEN Mod calls the
 * file stale). Two slots: the writer fills the one the reader is not on. ---- */
struct menu_bar_f4
{
    uint64_t t;                       /* tsc() when put */
    unsigned real_x100, total_x100;   /* real= / total= (base= / out= while frame generation does not present) */
    bool fg;                          /* fg=1 */
    int ups;                          /* ups=: 0 off, 1 taa, 2 fsr4, 3 fsr4full */
    int ul;                           /* ul=: 1 applying, 2 not applied */
    unsigned rin_w, rin_h, rout_w, rout_h;
    int draws, dapx;                  /* draws= / dapx= (-1: -) */
    long long prims;                  /* prims= (-1: -) */
    int papx;                         /* papx= (-1: -) */
    int gpu_pct;                      /* F5f: GPU busy % (fsr4_rstat.inc; -1: not known) - not in the status line */
    bool f5h;                         /* F5h: x4's fallback runs (the status line's dyn=x2-30) */
};
static menu_bar_f4 g_bar_f4[2];
static volatile uint32_t g_bar_f4_seq = 0; /* the slot last written: seq & 1 (0: none yet) */
static void menu_bar_f4_put(const menu_bar_f4 &v)
{
    const uint32_t s = __atomic_load_n(&g_bar_f4_seq, __ATOMIC_RELAXED) + 1u;
    g_bar_f4[s & 1u] = v;
    g_bar_f4[s & 1u].t = tsc();
    __atomic_store_n(&g_bar_f4_seq, s, __ATOMIC_RELEASE);
}
static bool menu_bar_f4_get(menu_bar_f4 &v)
{
    const uint32_t s = __atomic_load_n(&g_bar_f4_seq, __ATOMIC_ACQUIRE);
    if (!s)
        return false;
    v = g_bar_f4[s & 1u];
    if (__atomic_load_n(&g_bar_f4_seq, __ATOMIC_ACQUIRE) - s > 1u) /* written over while copied (once a second: no) */
        return false;
    return TSC_NS(v.t, tsc()) < 3000000000ull;
}
static void menu_bar_fill(md_stats_view &v)
{
    menu_bar_f4 b;
    if (menu_bar_f4_get(b))
    {
        v.f4 = true;
        v.real_x100 = b.real_x100, v.frame_x100 = b.total_x100, v.fg_on = b.fg;
        v.ups = b.ups, v.ul = b.ul;
        v.rin_w = b.rin_w, v.rin_h = b.rin_h, v.rout_w = b.rout_w, v.rout_h = b.rout_h;
        v.draws = b.draws, v.dapx = b.dapx;
        v.prims = b.prims, v.papx = b.papx;
        v.gpu_pct = b.gpu_pct;
        v.f5h = b.f5h;
    }
    v.hdr = menu_hdr_now() ? 1 : 0;
}
static bool menu_ci_eq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++)
        if ((*a | 0x20) != (*b | 0x20))
            return false;
    return *a == *b;
}
static char *menu_trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
        s[--n] = 0;
    return s;
}
/* OnionHEN Mod's game monitor bar is on at the top: /data/OnionHEN/config.ini [overlay] enabled / edge, with its
 * defaults (settings.hpp: enabled true, top) for keys it does not hold. The file says the setting, not that the bar
 * shows now. */
static bool menu_onion_bar_top(void)
{
    static char b[16384]; /* the menu thread's alone */
    const int fd = open("/data/OnionHEN/config.ini", O_RDONLY);
    if (fd < 0)
        return false;
    const ssize_t n = read(fd, b, sizeof(b) - 1);
    close(fd);
    if (n <= 0)
        return false;
    b[n] = 0;
    bool in = false, enabled = true, top = true;
    for (char *l = b; l && *l;)
    {
        char *e = strchr(l, '\n');
        if (e)
            *e = 0;
        char *t = menu_trim(l);
        if (*t == '[')
            in = menu_ci_eq(t, "[overlay]");
        else if (in && *t != '#' && *t != ';')
        {
            char *eq = strchr(t, '=');
            if (eq)
            {
                *eq = 0;
                const char *k = menu_trim(t), *v = menu_trim(eq + 1);
                if (menu_ci_eq(k, "enabled"))
                    enabled = menu_ci_eq(v, "true") || menu_ci_eq(v, "yes") || menu_ci_eq(v, "on") || !strcmp(v, "1")
                                  ? true
                              : menu_ci_eq(v, "false") || menu_ci_eq(v, "no") || menu_ci_eq(v, "off") || !strcmp(v, "0")
                                  ? false
                                  : enabled;
                else if (menu_ci_eq(k, "edge"))
                    top = menu_ci_eq(v, "top") ? true : menu_ci_eq(v, "bottom") ? false : top;
            }
        }
        l = e ? e + 1 : nullptr;
    }
    return enabled && top;
}
/* where the stats picture goes: 0 the corner overlay (F4y's), 1 the bar at the top centre, 2 at the bottom centre;
 * looked at every 5 s at most, said in the log when it changes */
static int menu_bar_kind(void)
{
    static int kind = -1, said = -1;
    static uint64_t t = 0;
    const uint64_t now = tsc();
    if (kind >= 0 && TSC_NS(t, now) < 5000000000ull)
        return kind;
    t = now;
    int k, why;
    if (flag_on("statbar-old"))
        k = 0, why = 0;
    else if (flag_on("statbar-top"))
        k = 1, why = 1;
    else if (flag_on("statbar-bottom"))
        k = 2, why = 2;
    else if (menu_onion_bar_top())
        k = 2, why = 3;
    else
        k = 1, why = 4;
    if (why != said)
    {
        static const char *const say[5] = {
            "OFF - the corner overlay (/data/ps5-fg-statbar-old)",
            "OnionHEN look, 2304x128, top centre (/data/ps5-fg-statbar-top)",
            "OnionHEN look, 2304x128, bottom centre (/data/ps5-fg-statbar-bottom)",
            "OnionHEN look, 2304x128, bottom centre (OnionHEN Mod's bar is on at the top)",
            "OnionHEN look, 2304x128, top centre"};
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "stats bar: %s\n", say[why]);
        said = why;
    }
    kind = k;
    return k;
}

static void *menu_thread(void *arg)
{
    (void)arg;
    uint32_t drawn_change = 0, drawn_stat = 0, s_drawn_stat = 0;
    int drawn_hdr = -1, s_drawn_hdr = -1;
    uint64_t s_drawn_t = 0;
    for (;;)
    {
        mgg_write_pending(); /* F4z2 part B: the Game graphics own choices -> their file (here: off the frame path) */
        /* the status banner: what to say now */
        {
            static int said_on = 0, ul_was = 0;
            static uint64_t t_start = 0;
            if (!t_start)
            {
                t_start = tsc();
                menu_note("FRAME GEN STARTING", "PLEASE WAIT", 45000);
            }
            /* the second reading with generated frames: the first one covers part of the start (35 / 101 at 40 / 120) */
            static uint32_t on_seq = 0;
            if (!said_on && g_mstat_gen > 0 && !on_seq)
                on_seq = g_mstat_seq;
            if (!said_on && g_mstat_gen > 0 && on_seq && g_mstat_seq != on_seq)
            {
                char l2[40];
                snprintf(l2, sizeof(l2), "%d REAL  %d TOTAL", (int)g_mstat_real, (int)g_mstat_real + (int)g_mstat_gen);
                menu_note("FRAME GEN ON", l2, 10000);
                said_on = 1;
            }
            const int ul = menu_ups_state();
            if (ul == 1 && ul_was != 1)
                menu_note("APPLYING CHANGES", "A SHORT HITCH", 60000);
            else if (ul == 0 && ul_was == 1)
                menu_note("RESOLUTION APPLIED", "", 3000);
            else if (ul == 2 && ul_was == 1)
                menu_note("CHANGE NOT APPLIED", "RESTART THE GAME", 6000);
            ul_was = ul;
        }
        const bool note = menu_note_on();
        const bool open = g_menu_open, stats = menu_stats_on();
        static uint32_t b_drawn_seq = 0;
        static int b_drawn_hdr = -1;
        if (!open)
            pic_hide(g_mpic), drawn_hdr = -1;
        if (!stats)
            pic_hide(g_spic), s_drawn_hdr = -1;
        if (!note)
            pic_hide(g_bpic), b_drawn_hdr = -1;
        if (!open && !stats && !note)
        {
            usleep(20000);
            continue;
        }
        if (!__atomic_load_n(&g_mmem_ready, __ATOMIC_ACQUIRE))
        {
            const bool first = !g_malloc_failed;
            const bool ok = first && menu_alloc();
            if (first) /* one line, not one per opening */
                flog("/data/ps5-framegen-logs/ps5-worker.txt", "menu: picture buffers %s\n",
                     ok ? "from direct memory" : "NOT allocated (no pool memory at bring-up, no direct memory): menu off");
            if (!ok)
            {
                g_malloc_failed = true;
                if (g_menu_open)
                    g_menu_open = false, g_menu_change++;
                usleep(20000);
                continue;
            }
        }
        const bool hdr = menu_hdr_now();
        /* the stats overlay: once a second (new fps, new readings), or when the format changes */
        const uint32_t st = g_mstat_seq;
        const uint64_t now = tsc();
        /* the status banner: only when its text changes (it has no numbers of its own to refresh) */
        if (note && (__atomic_load_n(&g_bpic.front, __ATOMIC_SEQ_CST) < 0 || g_note_seq != b_drawn_seq ||
                     (int)hdr != b_drawn_hdr))
        {
            md_stats_view bv = {};
            bv.rows = false, bv.right = true, bv.note1 = g_note[0], bv.note2 = g_note[1];
            md_render_stats(g_bpic.cv, bv);
            const int back = pic_back(g_bpic);
            md_convert(g_bpic.cv, g_bpic.col[back], g_bpic.alpha[back], hdr, MS_W, MS_H);
            pic_publish(g_bpic, back, hdr);
            b_drawn_seq = g_note_seq, b_drawn_hdr = hdr;
        }
        static int s_drawn_kind = -1;
        const int kind = stats ? menu_bar_kind() : s_drawn_kind; /* F4z: the bar (1 top, 2 bottom) or the corner (0) */
        if (stats && (__atomic_load_n(&g_spic.front, __ATOMIC_SEQ_CST) < 0 || st != s_drawn_stat ||
                      (int)hdr != s_drawn_hdr || TSC_NS(s_drawn_t, now) >= 1000000000ull || kind != s_drawn_kind))
        {
            md_stats_view sv = {};
            stats_sample(sv);
            uint32_t w = MS_W, h = MS_H;
            if (kind)
            {
                menu_bar_fill(sv);
                sv.bottom = kind == 2;
                (void)md_render_bar(g_spic.cv, sv);
                w = MB_W, h = MB_H;
            }
            else
                md_render_stats(g_spic.cv, sv);
            const int back = pic_back(g_spic);
            md_convert(g_spic.cv, g_spic.col[back], g_spic.alpha[back], hdr, w, h);
            pic_publish(g_spic, back, hdr, kind);
            s_drawn_stat = st, s_drawn_hdr = hdr, s_drawn_t = now, s_drawn_kind = kind;
            g_srenders++;
        }
        /* the menu: when something on it changed */
        const uint32_t ch = g_menu_change;
        if (open && (__atomic_load_n(&g_mpic.front, __ATOMIC_SEQ_CST) < 0 || ch != drawn_change || st != drawn_stat ||
                     (int)hdr != drawn_hdr))
        {
            md_view v = {};
            v.page = g_menu_page >= 0 && g_menu_page < MD_PAGES ? g_menu_page : 0;
            v.sel = g_menu_sel;
            int count = 0;
            (void)md_page_items(v.page, &count);
            for (int i = 0; i < count && i < MD_MAX_ITEMS; i++)
            {
                const int id = v.page != 3 ? g_md_rowid[v.page][i] : -1;
                v.vals[i] = v.page == 3        ? mx_row_val(i)
                            : v.page >= MD_GG ? g_md_gg_val[v.page][i] /* F4z2: md_build_gg_pages */
                            : id >= 0 && id < IT_COUNT ? g_ival[id]
                                                       : 0;
            }
            v.real_fps = g_mstat_real, v.gen_fps = g_mstat_gen;
            v.hdr = hdr;
            const uint64_t t0 = tsc();
            md_render(g_mpic.cv, v);
            const uint64_t t1 = tsc();
            const int back = pic_back(g_mpic);
            md_convert(g_mpic.cv, g_mpic.col[back], g_mpic.alpha[back], hdr);
            pic_publish(g_mpic, back, hdr);
            const uint64_t t2 = tsc();
            drawn_change = ch, drawn_stat = st, drawn_hdr = hdr;
            if (g_mrenders++ < 3)
                flog("/data/ps5-framegen-logs/ps5-worker.txt", "menu: picture %llu (%s): render %llu ms, convert %llu ms\n",
                     (unsigned long long)g_mrenders, hdr ? "HDR" : "SDR",
                     (unsigned long long)(TSC_NS(t0, t1) / 1000000ull), (unsigned long long)(TSC_NS(t1, t2) / 1000000ull));
        }
        usleep(4000);
    }
    return nullptr;
}

/* the layers blended into the frame menu_frame_copy last copied: bit 0 the menu, bit 1 the stats overlay, bit 2 the
 * banner (F4v's manifest: what its screenshot really holds - none on a frame whose picture was not ready yet) */
static uint32_t g_menu_last_layers = 0;
/* the present thread (show()): the frame into our display buffer - with the menu and / or the stats overlay
 * blended in */
static void menu_frame_copy(void *dst, const void *src, size_t bytes, bool gpu_src)
{
    if (bytes != MENU_FRAME_BYTES)
    {
        g_menu_last_layers = 0;
        frame_copy(dst, src, bytes, gpu_src);
        return;
    }
    g_menu_last_show = tsc();
    const bool hdr = menu_hdr_now();
    md_layer ly[3];
    int n = 0;
    uint32_t layers = 0;
    bool menu_claimed = false, stats_claimed = false, banner_claimed = false;
    if (g_menu_open)
    {
        const int f = pic_claim(g_mpic);
        menu_claimed = true;
        if (f >= 0 && g_mpic.hdr[f] == hdr)
        {
            ly[n++] = md_layer{MD_TX0, MD_TY0, MD_TW, MD_TH, g_mpic.col[f], g_mpic.alpha[f], hdr};
            layers |= 1u;
        }
    }
    const bool stats_on = menu_stats_on();
    if (stats_on)
    {
        const int f = pic_claim(g_spic);
        stats_claimed = true;
        if (f >= 0 && g_spic.hdr[f] == hdr)
        {
            const int k = g_spic.kind[f]; /* F4z: the bar's one tile row (top or bottom centre), or the corner */
            ly[n++] = k ? md_layer{MB_TX0, k == 2 ? MB_TY_BOTTOM : MB_TY_TOP, MB_TW, 1u, g_spic.col[f], g_spic.alpha[f], hdr}
                        : md_layer{MS_TX0, MS_TY0, MS_TW, MS_TH, g_spic.col[f], g_spic.alpha[f], hdr};
            layers |= 2u;
        }
    }
    if (menu_note_on()) /* the banner: top right (the stats overlay keeps the top left) */
    {
        const int f = pic_claim(g_bpic);
        banner_claimed = true;
        if (f >= 0 && g_bpic.hdr[f] == hdr)
        {
            ly[n++] = md_layer{MS_BTX0, MS_TY0, MS_TW, MS_TH, g_bpic.col[f], g_bpic.alpha[f], hdr};
            layers |= 4u;
        }
    }
    g_menu_last_layers = layers;
    if (!n)
        frame_copy(dst, src, bytes, gpu_src); /* nothing to blend (yet): the next frame has it */
    else
    {
        const uint64_t t0 = tsc();
        if (gpu_src) /* as frame_copy: drop the source's CPU-cached lines first */
        {
            ps5vk_flush_cpu_cache_nofence(src, bytes);
            _mm_mfence();
        }
        const uint64_t t1 = tsc();
        md_copy_frame(dst, src, bytes, ly, n);
        const uint64_t t2 = tsc();
        g_flush_ns += TSC_NS(t0, t1);
        g_ntcopy_ns += TSC_NS(t1, t2);
        g_copies++;
        g_mblends++;
    }
    if (menu_claimed)
        pic_release(g_mpic);
    if (stats_claimed)
        pic_release(g_spic);
    if (banner_claimed)
        pic_release(g_bpic);
}

/* the present thread, every shown frame: real and generated fps, once a second (while the menu, the overlay or the
 * banner shows them) */
static void menu_status(uint64_t real_flips, uint64_t gen_shown)
{
    if (!g_menu_open && !menu_stats_on() && !menu_note_on()) /* the banner needs them too: "FRAME GEN ON" waits for them */
    {
        g_mstat_t = 0;
        g_mstat_real = g_mstat_gen = -1;
        return;
    }
    const uint64_t now = tsc();
    if (!g_mstat_t)
    {
        g_mstat_t = now, g_mstat_real0 = real_flips, g_mstat_gen0 = gen_shown;
        return;
    }
    const uint64_t ns = TSC_NS(g_mstat_t, now);
    if (ns > 3000000000ull) /* not called for a while (Mode OFF's direct flips, #186; a pause): start a new second */
    {
        g_mstat_t = now, g_mstat_real0 = real_flips, g_mstat_gen0 = gen_shown;
        return;
    }
    if (ns < 1000000000ull)
        return;
    const double s = (double)ns / 1e9;
    g_mstat_real = (int)((double)(real_flips - g_mstat_real0) / s + 0.5);
    g_mstat_gen = (int)((double)(gen_shown - g_mstat_gen0) / s + 0.5);
    g_mstat_seq++;
    g_mstat_t = now, g_mstat_real0 = real_flips, g_mstat_gen0 = gen_shown;
}

/* the worker thread, once: hook the pad (the .got is RELRO: lifted for the store, as for SetFlip), start the menu
 * thread */
alignas(0x4000) static uint8_t g_menu_stack[256u * 1024u];
static bool g_menu_facts_hdr = false, g_menu_facts_120 = false;
static void menu_install(void)
{
    const int64_t dms = sceKernelGetDirectMemorySize();
    g_menu_dms_mib = dms >> 20;
    g_menu_model = dms < (INT64_C(8) << 30) ? 0 : dms < (INT64_C(13056) << 20) ? 1 : 2; /* as native/one/patches.inc */
#if G6_MVVIEW
    ul_start_native(); /* upscale_live.inc: the Upscaling rows start native each launch unless Keep after restart (before they are read) */
#endif
    /* the Pro's TAA mode: live control of the game's TAA and the 720p render go on by themselves - the mode is made for
     * that size (about PSSR 35%'s cost; at the launch size it does not hold 40), and it took three steps on two pages.
     * One change from the launch size, which is the clean one. The Render resolution row changes it from there. */
    g_taa_launched = g_menu_model == 2 && flag_on("patch-ps5-preset-taa");
#if G6_MVVIEW
    if (g_taa_launched && sw_on(UL_FLAG_KEEP))
    {
        /* Keep after restart: the render (and output) picked last time stay - only GAME TAA is the mode's own */
        sw_set(UL_FLAG_TAA, true);
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "menu: the Pro's TAA mode - GAME TAA switched on; render %s kept (Keep "
                                                       "after restart)\n",
             sw_on(UL_FLAG_720) ? "720p" : sw_on(UL_FLAG_1080) ? "1080p" : "as launched");
    }
    else if (g_taa_launched)
    {
        sw_set(UL_FLAG_TAA, true);
        sw_set(UL_FLAG_720, true);
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "menu: the Pro's TAA mode - GAME TAA and the 720p render switched on\n");
    }
#endif
    mgg_start(); /* F4z2 part B: this launch's switches, before the menu writes any, and the own choices' file */
    menu_read_switches();
    mgg_read_live(g_gg.live);
    flog("/data/ps5-framegen-logs/ps5-worker.txt",
         "menu: game graphics: %s (at this launch %s), preset %d, the piece %s (passes %u, %d of %d game values known, "
         "table %s), Lighter shadows %s, Graphics tab %s, own choices %d%s\n",
         g_gg.on ? "ON" : "OFF", g_gg.on_start ? "ON" : "OFF", g_gg.preset,
         g_gg.live.off ? "off (-off)" : g_gg.live.installed ? "in" : g_gg.any_start ? "NOT in (see ps5-fg-loader.txt)" : "not wanted",
         g_gg.live.runs, __builtin_popcountll(g_gg.live.game_known.w[0]) + __builtin_popcountll(g_gg.live.game_known.w[1]),
         g_gg.live.ver == 3 ? SS3_NROWS : SS_NROWS, g_gg.live.tab_ok ? "read" : "not read", g_gg.lightgfx ? "on" : "off",
         g_gg.gfxtab ? "on" : "off", __builtin_popcountll(g_gg.pick_set.w[0]) + __builtin_popcountll(g_gg.pick_set.w[1]),
         g_gg.file_big ? " (the file is over 32 KiB: not used)" : "");
    g_menu_facts_hdr = menu_hdr_now(), g_menu_facts_120 = menu_screen_120();
    /* a new install (2026-12-03): the payload found no settings on this console and asks for the AUTO preset - what
     * this menu recommends for this console and screen (a Pro on a 120 Hz screen: 40 -> 120) - once
     * (native/one/profiles.inc). Applied as if picked on the Preset row; the request is removed. */
    if (flag_on("preset-auto"))
    {
        mp_apply(0);
        menu_write_switches();
        flag_set("preset-auto", false);
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "menu: a new install - the AUTO preset applied (mode %d, generator %d)\n",
             g_ival[IT_MODE], g_ival[IT_GEN]);
    }
    mpad_lock();
    menu_refresh();
    mpad_unlock();
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "menu: presets for a %s (direct memory %lld MiB), 120 Hz screen %s - shows %s\n",
         g_menu_model == 2 ? "PS5 Pro" : g_menu_model == 1 ? "base PS5" : "console not known",
         (long long)g_menu_dms_mib, g_hz_offered > 0 ? "yes" : g_hz_offered == 0 ? "no" : "not asked yet",
         g_ival[IT_PRESET] < g_mp_n ? g_mp[g_ival[IT_PRESET]].name : "CUSTOM / STOCK");
    md_init_tiling();
    g_menu_install_t = tsc();
    const uint64_t cur = *(volatile uint64_t *)(uintptr_t)MENU_PAD_GOT;
    if (!cur || (cur >= GAME_BASE && cur < GAME_BASE + 0xe7c8000ull))
    {
        g_menu_hook_rc = 1; /* not a library address: leave it */
    }
    else
    {
        g_menu_orig_pad = cur;
        const uint64_t page = MENU_PAD_GOT & ~0x3fffull;
        if (mprotect((void *)(uintptr_t)page, 0x4000, 0x3) != 0)
            g_menu_hook_rc = 2;
        else
        {
            *(volatile uint64_t *)(uintptr_t)MENU_PAD_GOT = (uint64_t)(uintptr_t)&menu_pad_hook;
            mprotect((void *)(uintptr_t)page, 0x4000, 0x1);
            g_menu_hook_rc = 0;
        }
    }
    if (g_menu_hook_rc == 0)
    {
        pthread_attr_t attr;
        pthread_t th = {};
        if (pthread_attr_init(&attr) == 0)
        {
            if (pthread_attr_setstack(&attr, g_menu_stack, sizeof(g_menu_stack)) == 0)
                g_mthread_rc = pthread_create(&th, &attr, menu_thread, nullptr);
            pthread_attr_destroy(&attr);
        }
    }
    flog("/data/ps5-framegen-logs/ps5-worker.txt",
         "menu: %s (scePadReadState %#llx, menu thread %d) - hold L1 + R1 and click the touchpad to open it\n",
         g_menu_hook_rc == 0   ? "ready"
         : g_menu_hook_rc == 1 ? "NOT hooked: the pad slot is not a library address"
                               : "NOT hooked: the .got page could not be lifted",
         (unsigned long long)g_menu_orig_pad, g_mthread_rc);
}

/* the worker (poll_live_switches, twice a second): write changed values to the switches; log opening / closing */
static void menu_poll(void)
{
    const bool open = g_menu_open;
    if (!g_menu_pad_logged && g_menu_install_t && TSC_NS(g_menu_install_t, tsc()) > 20000000000ull)
    {
        g_menu_pad_logged = true; /* one line after 20 s: is the game reading the pad through us? */
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "menu: %llu pad reads in the first 20 s\n", (unsigned long long)g_menu_pad_calls);
    }
    if (open != g_menu_was_open)
    {
        g_menu_was_open = open;
        char pads[160] = "";
        for (int i = 0, n = 0; i < g_mnpads && n < (int)sizeof(pads) - 40; i++)
            n += snprintf(pads + n, sizeof(pads) - (size_t)n, " %#x:%llu", (unsigned)g_mpads[i].handle,
                          (unsigned long long)g_mpads[i].reads);
        flog("/data/ps5-framegen-logs/ps5-worker.txt",
             "menu: %s (opens %llu, pad reads %llu, masked %llu, pictures %llu, frames %llu; handle:reads%s)\n",
             open ? "opened" : "closed", (unsigned long long)g_menu_opens, (unsigned long long)g_menu_pad_calls,
             (unsigned long long)g_menu_masked, (unsigned long long)g_mrenders, (unsigned long long)g_mblends, pads);
        /* F6e (upstream 8d4b78c, Swordpdf): opened - the rows from the switches as they are now. Before, the menu kept
         * what it read at launch, and its next save put that back over a switch changed from outside it (upstream,
         * 2026-12-07: FSR3 set over FTP, then a Sharpness change in the menu - its save wrote generator MOTION and turned
         * FSR3 off). Under the pad hook's lock, and not while a press is still on its way to the switches (that one
         * wins, as before). The XML patch list and the player's presets are still read once, at launch. */
        if (open)
        {
            mpad_lock();
            if (g_menu_values == g_menu_values_applied)
            {
                menu_read_values();
                menu_refresh();
            }
            mpad_unlock();
        }
    }
    /* 120 Hz output switched on from the menu: the call at once, the refresh measured again 2 s later (the generated
     * frames per real one follow it). Back to AUTO: the output stays as it is until the next launch. */
    if (g_hz_handle >= 0 && (int)menu_hz_wanted() != g_hz_applied)
    {
        g_hz_applied = menu_hz_wanted() ? 1 : 0;
        if (g_hz_applied && menu_hz_apply(g_hz_handle, true, "menu"))
            g_hz_remeasure_t = tsc() + NS_TO_TSC(2000000000ull);
        else if (!g_hz_applied)
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "120 Hz output: AUTO - the output stays as it is until the next launch\n");
    }
    if (g_hz_remeasure_t && tsc() >= g_hz_remeasure_t)
    {
        /* only when the output had not switched yet: a measurement taken while the game runs is noisy (2026-11-30:
         * 121.01 Hz on a 119.92 Hz screen -> a 40.34 fps limiter against a 39.97 fps cadence = recurring stutter) */
        g_hz_remeasure_t = 0;
        const double hz = g_vblank_ticks ? (double)g_tsc_hz / (double)g_vblank_ticks : 0.0;
        if (hz < 100.0)
            measure_refresh(g_hz_handle); /* logs "refresh: ..." */
        else
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "refresh: already %.2f Hz - kept, not measured again\n", hz);
    }
    mgg_poll(); /* F4z2 part B: the piece's words, the game's and the current values (drawn again when they change) */
    if (g_mthread_rc != 0)
        mgg_write_pending(); /* no menu thread: the own choices' file from here */
    /* the presets follow the output (HDR on / off, the screen's 120 Hz found), and a preset saved; the Render
     * resolution row appears once its hook is in (the upscaler is hooked after the worker started) */
    const bool hdr = menu_hdr_now(), s120 = menu_screen_120();
    const uint32_t save = g_mp_save_req;
    static int render_top_seen = -1, upscaler_seen = -1, state_seen = 0, out_seen = -2;
    static uint32_t sizes_seen = 0;
    const int render_top = menu_render_top(), upscaler = menu_upscaler_now(), state = menu_ups_state();
    const int out = menu_out_now() + (menu_out_live() ? 8 : 0) + 16 * g_f4n_yield + 128 * g_f4q_gate +
                    (g_f4q_step_fail ? 1024 : 0); /* the live output, as it switches; F4n: Frame gen giving way; F4q:
                                                   * the 4K gate's state */
    const uint32_t sizes = menu_ups_sizes_key(); /* the render / output running now (the rows' "Now:" help) */
#if G6_FSR4_F4
    static uint32_t f4k_seen = 0; /* F4k: a row's "Last: ..." changed; F4s step 4: FSR3's state (the Generator row) */
    const uint32_t f4k = __atomic_load_n(&g_f4k_last_seq, __ATOMIC_ACQUIRE) * 8u + (uint32_t)f4s_menu_state()
                         ^ ((uint32_t)menu_f4fg_mult() << 20) /* F6g: the Frame gen row's live ON X2 / X3 / X4 */
        ;
#else
    const uint32_t f4k = 0, f4k_seen = 0;
#endif
    const bool render_row = render_top != render_top_seen || upscaler != upscaler_seen || state != state_seen ||
                            out != out_seen || sizes != sizes_seen || f4k != f4k_seen;
    if (render_row) /* only drawn again: the values come from the picks (never from the switches, which a press made
                     * just now may not have reached yet) */
    {
        render_top_seen = render_top, upscaler_seen = upscaler, state_seen = state, out_seen = out, sizes_seen = sizes;
#if G6_FSR4_F4
        f4k_seen = f4k;
#endif
    }
    if (render_row || hdr != g_menu_facts_hdr || s120 != g_menu_facts_120 || save != g_mp_save_done)
    {
        if (save != g_mp_save_done)
            g_mp_save_done = save, mp_save();
        g_menu_facts_hdr = hdr, g_menu_facts_120 = s120;
        mpad_lock();
        menu_refresh();
        mpad_unlock();
    }
    const uint32_t v = g_menu_values;
    if (v == g_menu_values_applied)
        return;
    g_menu_values_applied = v;
    menu_write_switches();
    const int pr = g_ival[IT_PRESET];
    flog("/data/ps5-framegen-logs/ps5-worker.txt",
         "menu: switches written (preset %s | mode %d generator %d sharpness %d color %d | hud %d uimask %d scenes %d "
         "guard %d flow %d lsfghdr %d antilag %d | overlay %d noblur %d skipintro %d weather %d wstory %d fov %d resolution %d "
         "gfxtab %d | "
         "upscaler %d "
         "output %d render %d | your XML patches on %d of %d | game graphics %d preset %d)\n",
         pr >= 0 && pr < g_mp_n ? g_mp[pr].name : "CUSTOM / STOCK", g_ival[IT_MODE], g_ival[IT_GEN], g_ival[IT_RCAS],
         g_ival[IT_COLOR], g_ival[IT_HUD], g_ival[IT_UIMASK], g_ival[IT_SCENE], g_ival[IT_GUARD], g_ival[IT_FLOW],
         g_ival[IT_LSFGHDR], g_ival[IT_ANTILAG], g_ival[IT_OVERLAY], g_ival[IT_BLUR], g_ival[IT_SKIPINTRO], g_ival[IT_WEATHER],
         g_ival[IT_WSTORY], g_ival[IT_FOV], g_ival[IT_RES], g_ival[IT_GFXTAB],
         g_ival[IT_UPSCALER], g_out_pick, g_render_size, mx_count_on(), g_mx_n, g_gg.on ? 1 : 0, g_gg.preset);
}
