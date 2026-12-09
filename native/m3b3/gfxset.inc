/* gfxset.inc (included by loop_label_inline.inc after fsr4_f4v.inc, F4 builds) - F4z: the game's graphics settings as
 * they run, and what a change does to the frame rate (ps5-fsr4-lite THIET-KE-F4Z-GFXTAB-STATBAR.md 11.1-11.3).
 *
 * The payload's probe (native/one/gfxprobe.inc, switch /data/ps5-fg-patch-gfxprobe) notes, in two free words of the
 * image's bss, the settings object the renderer reads its graphics settings from and how many times it did. Once a
 * second, on F4's status thread, this reads the two words and the object's 108 members (gfxset_rows.h, from the game's
 * own definitions) and writes /data/ps5-framegen-logs/ps5-gfxset.txt:
 *   - the object, its first word (a vtable in the image: the settings manager) and that table's first 12 slots, then
 *     every member with its definition's default - once;
 *   - every change of a member (the owner changes rows in the MVFG Settings tab);
 *   - the reader's calls in 10 s (about the frame count: it runs every frame; 0 but at a change: on events);
 *   - P3: one A/B record per change, or per group of changes less than 10 s apart: the 5 s before the first against
 *     seconds 3..6 after the last - real fps and frame ms, GPU ms and busy %, draws, the bound guessed from them, and
 *     whether the camera stood still (draws within 3 %). /data/ps5-fg-gfxset-shots: an F4v screenshot after each.
 * Reads only: nothing of the game's memory is written. */
#include "gfxset_rows.h"

#define GS_LOG "/data/ps5-framegen-logs/ps5-gfxset.txt"
#define GS_RING 32u
#define GS_IMAGE_END 0xe7c8000ull /* the image with its bss (ps5fg.c VA_EBOOT_END) */

struct gs_smp
{
    unsigned real_x100, gpu_x100; /* 0: unknown */
    int gb, draws;                /* -1: unknown */
};
struct gs_avg
{
    double real_x100, gpu_x100, gb, draws; /* < 0: no sample had it */
    unsigned n;
};
static struct
{
    bool said_off, said_zero, said_unreadable, shots;
    int shots_said;
    uint64_t obj;               /* the object being read (0: none yet) */
    uint32_t objs;              /* objects seen (said up to 8) */
    uint64_t calls_last, calls_win;
    uint32_t win_sec, sec, zero_sec, last_change_sec, obj_sec;
    uint32_t val[GS_NROWS];     /* the members' last bytes */
    gs_smp ring[GS_RING];
    uint32_t n;                 /* the samples taken (one a second) */
    /* the A/B group open */
    bool open;
    uint32_t last;              /* the sample of its last change */
    gs_avg before;
    char names[520];
    size_t nl;
    int nchanges;
} g_gs = {};

static void gs_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void gs_log(const char *fmt, ...)
{
    char b[960];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    flog(GS_LOG, "%s", b);
}
static bool gs_readable(uint64_t p, uint64_t n)
{
    if (!sceKernelQueryMemoryProtection || p < 0x10000ull || p >= 0x0000800000000000ull)
        return false;
    void *start = nullptr, *end = nullptr;
    uint32_t prot = 0;
    if (sceKernelQueryMemoryProtection((void *)(uintptr_t)p, &start, &end, &prot) != 0)
        return false;
    return (prot & 1u) != 0 && (uint64_t)(uintptr_t)start <= p && p + n <= (uint64_t)(uintptr_t)end;
}
static int gs_key(const char *keys, const char *k) /* " gpu=2140" -> 2140; "-" or missing -> -1 */
{
    const char *at = strstr(keys, k);
    if (!at)
        return -1;
    at += strlen(k);
    return *at >= '0' && *at <= '9' ? (int)strtol(at, nullptr, 10) : -1;
}
static uint32_t gs_raw(uint64_t obj, const gs_row &r)
{
    const volatile uint8_t *p = (const volatile uint8_t *)(uintptr_t)(obj + r.off);
    if (r.kind == GS_BOOL)
        return p[0];
    uint32_t v;
    memcpy(&v, (const void *)p, 4);
    return v;
}
static void gs_fmt(char *b, size_t n, const gs_row &r, uint32_t v)
{
    if (r.kind == GS_FLOAT)
    {
        float f;
        memcpy(&f, &v, 4);
        snprintf(b, n, "%g", (double)f);
    }
    else if (r.kind == GS_INT)
        snprintf(b, n, "%d", (int)v);
    else
        snprintf(b, n, "%u", v);
}
static void gs_where(char *b, size_t n, uint64_t p) /* eboot+0x... for an address in the image */
{
    if (p >= GAME_BASE && p < GAME_BASE + GS_IMAGE_END)
        snprintf(b, n, "eboot+%#llx", (unsigned long long)(p - GAME_BASE));
    else
        snprintf(b, n, "%#llx", (unsigned long long)p);
}
/* the samples [a, b) of the ring, averaged per number over the samples that had it */
static gs_avg gs_average(uint32_t a, uint32_t b)
{
    gs_avg r = {0, 0, 0, 0, 0};
    unsigned nr = 0, ng = 0, nb = 0, nd = 0;
    for (uint32_t i = a; i < b; i++)
    {
        const gs_smp &s = g_gs.ring[i % GS_RING];
        if (s.real_x100)
            r.real_x100 += s.real_x100, nr++;
        if (s.gpu_x100)
            r.gpu_x100 += s.gpu_x100, ng++;
        if (s.gb >= 0)
            r.gb += s.gb, nb++;
        if (s.draws >= 0)
            r.draws += s.draws, nd++;
    }
    r.real_x100 = nr ? r.real_x100 / nr : -1.0;
    r.gpu_x100 = ng ? r.gpu_x100 / ng : -1.0;
    r.gb = nb ? r.gb / nb : -1.0;
    r.draws = nd ? r.draws / nd : -1.0;
    r.n = b - a;
    return r;
}
/* "real 34.6 fps (28.9 ms), gpu 27.9 ms, gb 96%, draws 2572, GPU-bound" (THIET-KE-F4Z 11.3: the module does not time
 * the CPU; frame - gpu is what is not the GPU's, said as that) */
static void gs_part(char *b, size_t n, const gs_avg &a)
{
    size_t l = 0;
    auto put = [&](int k) {
        if (k > 0)
            l = l + (size_t)k >= n ? n - 1 : l + (size_t)k;
    };
    b[0] = 0;
    const double frame_ms = a.real_x100 > 0 ? 100000.0 / a.real_x100 : -1.0, gpu_ms = a.gpu_x100 > 0 ? a.gpu_x100 / 100.0 : -1.0;
    if (frame_ms > 0)
        put(snprintf(b + l, n - l, "real %.1f fps (%.1f ms)", a.real_x100 / 100.0, frame_ms));
    else
        put(snprintf(b + l, n - l, "real unknown"));
    if (gpu_ms > 0)
        put(snprintf(b + l, n - l, ", gpu %.1f ms", gpu_ms));
    if (a.gb >= 0)
        put(snprintf(b + l, n - l, ", gb %.0f%%", a.gb));
    if (a.draws >= 0)
        put(snprintf(b + l, n - l, ", draws %.0f", a.draws));
    if (frame_ms > 0 && (gpu_ms > 0 || a.gb >= 0))
    {
        if ((gpu_ms > 0 && gpu_ms >= 0.93 * frame_ms) || a.gb >= 95.0)
            put(snprintf(b + l, n - l, ", GPU-bound"));
        else if (gpu_ms > 0)
            put(snprintf(b + l, n - l, ", CPU/other-bound (frame - gpu %.1f ms)", frame_ms - gpu_ms));
        else
            put(snprintf(b + l, n - l, ", CPU/other-bound"));
    }
}
static void gs_close_group(void)
{
    const gs_avg after = gs_average(g_gs.last + 3u, g_gs.last + 7u);
    char pb[200], pa[200];
    gs_part(pb, sizeof(pb), g_gs.before);
    gs_part(pa, sizeof(pa), after);
    const char *still = "unknown";
    if (g_gs.before.draws > 0 && after.draws >= 0)
        still = (after.draws > g_gs.before.draws ? after.draws - g_gs.before.draws : g_gs.before.draws - after.draws) <
                        0.03 * g_gs.before.draws
                    ? "yes"
                    : "no";
    gs_log("gfxset: A/B %s%s | before %u s: %s | after %u s: %s | camera still: %s\n",
           g_gs.nchanges > 1 ? "group: " : "", g_gs.names, g_gs.before.n, pb, after.n, pa, still);
    g_gs.open = false;
    if (g_gs.shots)
    {
        if (f4v_busy())
            gs_log("gfxset: no screenshot after it (F4v is busy with another)\n");
        else
        {
            sw_set(F4V_SW_ANY, true); /* F4v takes the next frame shown; its folder: ps5-shot-last.txt */
            gs_log("gfxset: screenshot asked (F4v: /data/ps5-fg-compare/<stamp>-shot, the stamp in ps5-shot-last.txt)\n");
        }
    }
}

/* F4's status thread, once a second: rkeys = rstat_tick's keys, real_x100 = the real= (or base=) it wrote */
static void gfxset_tick(const char *rkeys, unsigned real_x100)
{
    const gs_smp smp = {real_x100, (unsigned)(gs_key(rkeys, " gpu=") > 0 ? gs_key(rkeys, " gpu=") : 0),
                        gs_key(rkeys, " gb="), gs_key(rkeys, " draws=")};
    g_gs.ring[g_gs.n % GS_RING] = smp;
    const uint32_t now = g_gs.n++; /* this second's sample */
    g_gs.sec++;
    const bool shots = flag_on("gfxset-shots");
    if ((int)shots != g_gs.shots_said) /* said when it changes (OFF at the start: not said) */
    {
        gs_log("gfxset: a screenshot after each change %s (/data/ps5-fg-gfxset-shots)\n", shots ? "ON" : "OFF");
        g_gs.shots_said = shots ? 1 : 0;
    }
    g_gs.shots = shots;
    if (g_gs.open && now - g_gs.last >= 10u) /* 10 s without a change: the group's record */
        gs_close_group();

    if (!flag_on("patch-gfxprobe"))
    {
        if (!g_gs.said_off)
            gs_log("gfxset: no probe (patch-gfxprobe off: /data/ps5-fg-patch-gfxprobe, next launch)\n"), g_gs.said_off = true;
        return;
    }
    const uint64_t obj = *(const volatile uint64_t *)(uintptr_t)(GAME_BASE + GS_SLOT_PTR);
    const uint64_t calls = *(const volatile uint64_t *)(uintptr_t)(GAME_BASE + GS_SLOT_CNT);
    if (!obj)
    {
        if (++g_gs.zero_sec == 60u && !g_gs.said_zero)
            gs_log("gfxset: the probe's words are still 0 after 60 s - not applied (see the autoloader's log: \"graphics "
                   "settings probe\"), or the renderer has not read its settings yet\n"),
                g_gs.said_zero = true;
        return;
    }
    if (!gs_readable(obj + GS_OFF_MIN, GS_OFF_END - GS_OFF_MIN))
    {
        if (!g_gs.said_unreadable)
            gs_log("gfxset: the object %#llx is not readable (%u..%u) - nothing read\n", (unsigned long long)obj,
                   GS_OFF_MIN, GS_OFF_END),
                g_gs.said_unreadable = true;
        return;
    }
    if (obj != g_gs.obj) /* the first object, or another one */
    {
        const bool first = !g_gs.obj;
        if (g_gs.objs++ < 8u)
        {
            gs_log("gfxset: object %#llx%s, apply calls %llu\n", (unsigned long long)obj, first ? "" : " (another one)",
                   (unsigned long long)calls);
            uint64_t q0 = 0;
            if (gs_readable(obj, 8))
                memcpy(&q0, (const void *)(uintptr_t)obj, 8);
            char w[40];
            gs_where(w, sizeof(w), q0);
            const bool vt = q0 >= GAME_BASE && q0 < GAME_BASE + GS_IMAGE_END && gs_readable(q0, 12 * 8);
            gs_log("gfxset: [object] = %s%s\n", w, vt ? " - a table in the image: a vtable, the object a settings manager"
                                                       : "");
            if (vt)
                for (int i = 0; i < 12; i++)
                {
                    uint64_t f = 0;
                    memcpy(&f, (const void *)(uintptr_t)(q0 + 8u * (uint64_t)i), 8);
                    gs_where(w, sizeof(w), f);
                    gs_log("gfxset: vtable +%#04x = %s%s\n", 8 * i, w,
                           i == 3 ? " (PC: update)" : i == 4 ? " (PC: needs_update)" : i == 8 ? " (PC: set)" : "");
                }
        }
        for (int i = 0; i < GS_NROWS; i++)
        {
            g_gs.val[i] = gs_raw(obj, k_gs_rows[i]);
            if (g_gs.objs <= 8u)
            {
                char v[24];
                gs_fmt(v, sizeof(v), k_gs_rows[i], g_gs.val[i]);
                gs_log("gfxset: %s = %s (definition default %s)\n", k_gs_rows[i].name, v, k_gs_rows[i].def);
            }
        }
        g_gs.obj = obj;
        g_gs.calls_last = g_gs.calls_win = calls;
        g_gs.win_sec = g_gs.obj_sec = g_gs.sec;
        return;
    }
    const uint64_t dcalls = calls - g_gs.calls_last;
    g_gs.calls_last = calls;
    for (int i = 0; i < GS_NROWS; i++)
    {
        const uint32_t v = gs_raw(obj, k_gs_rows[i]);
        if (v == g_gs.val[i])
            continue;
        char a[24], b[24];
        gs_fmt(a, sizeof(a), k_gs_rows[i], g_gs.val[i]);
        gs_fmt(b, sizeof(b), k_gs_rows[i], v);
        gs_log("gfxset: %s %s -> %s (apply calls +%llu in the last second)\n", k_gs_rows[i].name, a, b,
               (unsigned long long)dcalls);
        g_gs.val[i] = v;
        g_gs.last_change_sec = g_gs.sec;
        if (!g_gs.open) /* a new A/B group: the 5 s before this second */
        {
            g_gs.open = true;
            g_gs.before = gs_average(now >= 5u ? now - 5u : 0u, now);
            g_gs.names[0] = 0, g_gs.nl = 0, g_gs.nchanges = 0;
        }
        g_gs.last = now;
        g_gs.nchanges++;
        if (g_gs.nl + 1 < sizeof(g_gs.names))
        {
            const int k = snprintf(g_gs.names + g_gs.nl, sizeof(g_gs.names) - g_gs.nl, "%s%s %s->%s",
                                   g_gs.nchanges > 1 ? ", " : "", k_gs_rows[i].name, a, b);
            if (k > 0)
                g_gs.nl = g_gs.nl + (size_t)k >= sizeof(g_gs.names) ? sizeof(g_gs.names) - 1 : g_gs.nl + (size_t)k;
        }
    }
    /* the reader's rate: every 10 s for the first 2 minutes and the minute after a change, else every 60 s */
    const uint32_t span = g_gs.sec - g_gs.win_sec;
    const bool busy = g_gs.sec - g_gs.obj_sec < 120u || (g_gs.last_change_sec && g_gs.sec - g_gs.last_change_sec < 60u);
    if (span >= (busy ? 10u : 60u))
    {
        gs_log("gfxset: apply calls +%llu / %u s\n", (unsigned long long)(calls - g_gs.calls_win), span);
        g_gs.calls_win = calls;
        g_gs.win_sec = g_gs.sec;
    }
}
