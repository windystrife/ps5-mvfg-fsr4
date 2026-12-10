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
 * F4z2 (ss_tick, with or without the probe): what the payload's Series S piece did at the game's start-up (native/one/
 * seriess.inc; its six words at the end of the image's bss) and, every second, whether its values are still in effect.
 * Reads only: nothing of the game's memory is written. */
#include "gfxset_rows.h"
#if __has_include("../one/seriess_build.h") /* the tree (host tests); the module build stages a flat copy (setup.sh) */
#include "../one/seriess_build.h"
#else
#include "seriess_build.h"
#endif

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


/* ---- F4z2: the Series S settings (THIET-KE-F4Z2-SERIES-S.md v2 5.2 with critique 2 M1, M4, M5, M11) ---- */
#ifndef GS_SS_TAB_LO /* where [SS_SLOT_TAB] may point (the host test moves it) */
#define GS_SS_TAB_LO SS_TAB_LO
#define GS_SS_TAB_HI SS_TAB_HI
#endif
static struct
{
    bool said_state, said_zero, said_parents;
    uint32_t sec, runs_said;
    int eff_n, eff_d, eff_out; /* the last "in effect" said (-1: none yet) */
    uint64_t eff_bad;
    /* M1: the game's own values, kept from the first pass seen (SS_OLD is written again at every pass, and at a second
     * pass it can hold what the piece wrote at the first) */
    uint32_t game[64];
    uint64_t game_known; /* bits */
    bool latched;
} g_ss = {false, false, false, 0, 0, -1, -1, -1, 0, {}, 0, false};

static void ss_fmt(char *b, size_t n, const ss_row *r, uint32_t v)
{
    if (r->type == SS_T_FLOAT)
    {
        float f;
        memcpy(&f, &v, 4);
        snprintf(b, n, "%g", (double)f);
    }
    else if (r->type == SS_T_INT && v > 0x7fffffffu)
        snprintf(b, n, "%d", (int)(int32_t)v);
    else
        snprintf(b, n, "%u", v);
}
static const char *ss_range(const ss_row *r)
{
    return r->type == SS_T_QUALITY ? "0..3" : r->type == SS_T_BOOL ? "0..1" : r->type == SS_T_FLOAT ? "a number >= 0" : ">= 0";
}

/* a "series-s:" line of items, cut into several when long: head + ": " + items, ", " between */
struct ss_list
{
    char b[880];
    size_t n;
    const char *head;
    int items, lines;
};
static void ss_list_flush(ss_list &l)
{
    if (l.items)
        gs_log("series-s: %s%s: %s\n", l.head, l.lines ? " (more)" : "", l.b);
    l.n = 0, l.b[0] = 0, l.items = 0, l.lines++;
}
static void ss_list_add(ss_list &l, const char *item)
{
    const size_t k = strlen(item);
    if (l.items && l.n + 2 + k >= sizeof(l.b) - 1)
        ss_list_flush(l);
    if (l.n + 2 + k < sizeof(l.b))
    {
        if (l.items)
            memcpy(l.b + l.n, ", ", 2), l.n += 2;
        memcpy(l.b + l.n, item, k + 1), l.n += k;
    }
    l.items++;
}

/* the words: read only after SS_SLOT_ROWS says the payload installed this launch's piece */
static uint32_t ss_word(uint32_t va)
{
    return *(const volatile uint32_t *)(uintptr_t)(GAME_BASE + va);
}
static uint64_t ss_qword(uint32_t va)
{
    return *(const volatile uint64_t *)(uintptr_t)(GAME_BASE + va);
}
static uint32_t ss_old(unsigned bit)
{
    return ss_word(SS_OLD + 4u * (bit & 63u));
}
/* the table the payload wrote: NULL unless installed, its address in the data padding and readable (M11) */
static const uint8_t *ss_table(void)
{
    if (ss_word(SS_SLOT_ROWS) != SS_ROWS_MAGIC)
        return nullptr;
    const uint32_t tva = ss_word(SS_SLOT_TAB);
    if (tva < GS_SS_TAB_LO || (uint64_t)tva + SS_TAB_LEN > GS_SS_TAB_HI || !gs_readable(GAME_BASE + tva, SS_TAB_LEN))
        return nullptr;
    return (const uint8_t *)(uintptr_t)(GAME_BASE + tva);
}
static void ss_tab_row(const uint8_t *t, int i, uint8_t *kind, uint8_t *bit, uint32_t *value, uint32_t *max)
{
    const uint8_t *p = t + (uint32_t)i * SS_ROW_LEN;
    *kind = p[2], *bit = p[3] & 63u;
    memcpy(value, p + 4, 4);
    memcpy(max, p + 8, 4);
}
/* would the piece write a row whose value before the pass is o? (M4: per pass, from that pass's OLD; MASK only says
 * "written at some pass") */
static bool ss_would_write(uint8_t op, uint32_t o, uint32_t v, uint32_t mx, bool prev_wrote)
{
    if (o > mx)
        return false;
    return op == SS_OP_LOWER ? o > v : op == SS_OP_RAISE ? o < v : op == SS_OP_SET ? o != v
           : op == SS_OP_FOLLOW ? prev_wrote && o != v : false;
}

/* the game's own value of a member for the Game graphics page and the log: false = not known (not installed, no pass
 * yet, or first seen at a second pass with a value the piece may have written) */
static bool ss_game(unsigned bit, uint32_t *v)
{
    if (bit > 63u || !__atomic_load_n(&g_ss.latched, __ATOMIC_ACQUIRE) || !((g_ss.game_known >> bit) & 1u))
        return false;
    *v = g_ss.game[bit];
    return true;
}

/* M1: keep the first pass's values (status thread only) */
static void ss_latch(const uint8_t *t, uint32_t runs, uint64_t mask)
{
    uint64_t known = 0;
    char item[96], hd[96];
    ss_list l = {};
    snprintf(hd, sizeof(hd), "first seen at pass %u: the game's value not known (the piece may have written it)", runs);
    l.head = hd;
    for (int i = 0; i < SS_NROWS; i++)
    {
        uint8_t kind, bit;
        uint32_t v, mx;
        ss_tab_row(t, i, &kind, &bit, &v, &mx);
        const uint8_t op = kind >> 1;
        const uint32_t o = ss_old(bit);
        g_ss.game[bit] = o;
        /* at a second pass a written row reads back as already at its value */
        const bool maybe_ours = runs >= 2u && ((mask >> bit) & 1u) &&
                                (op == SS_OP_LOWER ? o <= v : op == SS_OP_RAISE ? o >= v : o == v);
        if (maybe_ours)
        {
            const ss_row *r = ss_row_by_bit(bit);
            snprintf(item, sizeof(item), "%s", r ? r->name : "?");
            ss_list_add(l, item);
        }
        else
            known |= 1ull << bit;
    }
    ss_list_flush(l);
    g_ss.game_known = known;
    __atomic_store_n(&g_ss.latched, true, __ATOMIC_RELEASE);
}

/* the "pass n" lines (M4) and, once, the parents' warning (M5) */
static void ss_say_pass(const uint8_t *t, uint32_t runs)
{
    char item[96], a[24], b[24], head[96];
    if (runs == 1u || g_ss.runs_said == 0u)
    {
        ss_list l = {};
        snprintf(head, sizeof(head), "pass %u: the game's own values", runs);
        l.head = head;
        for (int i = 0; i < SS_NROWS; i++)
        {
            ss_fmt(a, sizeof(a), &k_ss_rows[i], ss_old(k_ss_rows[i].bit));
            snprintf(item, sizeof(item), "%s %s", k_ss_rows[i].name, a);
            ss_list_add(l, item);
        }
        snprintf(item, sizeof(item), "(%d)", SS_NROWS);
        ss_list_add(l, item);
        ss_list_flush(l);
    }
    else
    {
        int m = 0;
        for (int i = 0; i < SS_NROWS; i++)
        {
            uint32_t g;
            m += ss_game(k_ss_rows[i].bit, &g) && g != ss_old(k_ss_rows[i].bit);
        }
        ss_list l = {};
        snprintf(head, sizeof(head), "pass %u: %d of %d game values differ from pass 1", runs, m, SS_NROWS);
        l.head = head;
        if (!m)
            gs_log("series-s: %s\n", head);
        for (int i = 0; i < SS_NROWS; i++)
        {
            uint32_t g;
            const uint32_t o = ss_old(k_ss_rows[i].bit);
            if (!ss_game(k_ss_rows[i].bit, &g) || g == o)
                continue;
            ss_fmt(a, sizeof(a), &k_ss_rows[i], g);
            ss_fmt(b, sizeof(b), &k_ss_rows[i], o);
            snprintf(item, sizeof(item), "%s %s -> %s", k_ss_rows[i].name, a, b);
            ss_list_add(l, item);
        }
        ss_list_flush(l);
    }

    int nwrite = 0, nwritten = 0, nkept = 0, nalone = 0;
    bool prev = false;
    for (int i = 0; i < SS_NROWS; i++) /* the counts first: they go in the heads */
    {
        uint8_t kind, bit;
        uint32_t v, mx;
        ss_tab_row(t, i, &kind, &bit, &v, &mx);
        const uint8_t op = kind >> 1;
        if (op <= SS_OP_NOTE || !ss_row_by_bit(bit))
        {
            prev = false;
            continue;
        }
        nwrite++;
        const uint32_t o = ss_old(bit);
        const bool w = ss_would_write(op, o, v, mx, prev);
        nwritten += w, nalone += o > mx, nkept += !w && o <= mx;
        prev = w;
    }
    char hw[64], hk[96], ha[64];
    snprintf(hw, sizeof(hw), "pass %u: %d of %d written", runs, nwritten, nwrite);
    snprintf(hk, sizeof(hk), nkept ? "pass %u: %d kept, the game's own value is already where wanted" : "pass %u: %d kept",
             runs, nkept);
    snprintf(ha, sizeof(ha), "pass %u: %d left alone, outside their range", runs, nalone);
    ss_list w = {}, k = {}, al = {};
    w.head = hw, k.head = hk, al.head = ha;
    if (!nwritten)
        gs_log("series-s: %s\n", hw);
    if (!nkept)
        gs_log("series-s: %s\n", hk);
    prev = false;
    for (int i = 0; i < SS_NROWS; i++)
    {
        uint8_t kind, bit;
        uint32_t v, mx;
        ss_tab_row(t, i, &kind, &bit, &v, &mx);
        const uint8_t op = kind >> 1;
        const ss_row *r = ss_row_by_bit(bit);
        if (op <= SS_OP_NOTE || !r) /* n3: notes are never "left alone" */
        {
            prev = false;
            continue;
        }
        const uint32_t o = ss_old(bit);
        const bool wr = ss_would_write(op, o, v, mx, prev);
        prev = wr;
        ss_fmt(a, sizeof(a), r, o);
        ss_fmt(b, sizeof(b), r, v);
        if (wr)
        {
            snprintf(item, sizeof(item), "%s %s -> %s%s", r->name, a, b,
                     op == SS_OP_SET ? " (set)" : op == SS_OP_RAISE ? " (raised)" : "");
            ss_list_add(w, item);
        }
        else if (o > mx)
        {
            snprintf(item, sizeof(item), "%s is %s (%s)", r->name, a, ss_range(r));
            ss_list_add(al, item);
        }
        else
        {
            snprintf(item, sizeof(item), "%s %s", r->name, a);
            ss_list_add(k, item);
        }
    }
    ss_list_flush(w);
    ss_list_flush(k);
    ss_list_flush(al);
    if (g_ss.said_parents)
        return;
    g_ss.said_parents = true;
    for (int i = 0; i < SS_NROWS; i++) /* a parent: a row other rows name; its children were measured only at 4 */
    {
        const ss_row *pr = &k_ss_rows[i];
        bool is_parent = false;
        for (int j = 0; j < SS_NROWS && !is_parent; j++)
            is_parent = k_ss_rows[j].parent == pr->bit;
        uint32_t po;
        if (!is_parent || !ss_game(pr->bit, &po) || po == 4u)
            continue;
        ss_list c = {};
        char hc[160];
        snprintf(hc, sizeof(hc), "%s is %u on this console (Series S: 4) - not proven on this console, an A/B decides",
                 pr->name, po);
        c.head = hc;
        for (int j = 0; j < SS_NROWS; j++)
            if (k_ss_rows[j].parent == pr->bit)
                ss_list_add(c, k_ss_rows[j].name);
        ss_list_flush(c);
    }
}

/* every writing row of the real table, against the manager's current block (L2) */
static void ss_say_effect(const uint8_t *t, uint64_t mgr)
{
    if (!mgr || !gs_readable(mgr + 0x808u + SS_OFF_LO, SS_OFF_HI + 1u - SS_OFF_LO))
        return;
    int n = 0, d = 0, out = 0;
    uint64_t bad = 0;
    bool prev_ok = false;
    char why[600] = "";
    size_t wl = 0;
    for (int i = 0; i < SS_NROWS; i++)
    {
        uint8_t kind, bit;
        uint32_t v, mx;
        ss_tab_row(t, i, &kind, &bit, &v, &mx);
        const uint8_t op = kind >> 1;
        const ss_row *r = ss_row_by_bit(bit);
        if (!r || op <= SS_OP_NOTE)
        {
            prev_ok = false;
            continue;
        }
        uint32_t cur = 0;
        if (r->type == SS_T_BOOL)
            cur = *(const volatile uint8_t *)(uintptr_t)(mgr + r->gfx_off);
        else
            cur = *(const volatile uint32_t *)(uintptr_t)(mgr + r->gfx_off); /* gfxrows off: from the manager (L13) */
        uint32_t o;
        if (!ss_game(bit, &o))
            o = ss_old(bit);
        if (o > mx || cur > mx)
        {
            out++;
            prev_ok = false;
            continue;
        }
        const bool ok = op == SS_OP_LOWER ? cur <= v : op == SS_OP_RAISE ? cur >= v : op == SS_OP_SET ? cur == v
                        : op == SS_OP_FOLLOW ? prev_ok : true;
        d++;
        if (ok)
            n++;
        else
        {
            bad |= 1ull << bit;
            char a[24], b[24];
            ss_fmt(a, sizeof(a), r, cur);
            ss_fmt(b, sizeof(b), r, v);
            const int k = snprintf(why + wl, sizeof(why) - wl, "%s%s is %s (wanted %s %s)", wl ? ", " : "", r->name, a,
                                   op == SS_OP_LOWER ? "at most" : op == SS_OP_RAISE ? "at least" : "exactly", b);
            if (k > 0)
                wl = wl + (size_t)k >= sizeof(why) ? sizeof(why) - 1 : wl + (size_t)k;
        }
        prev_ok = ok;
    }
    if (n == g_ss.eff_n && d == g_ss.eff_d && out == g_ss.eff_out && bad == g_ss.eff_bad)
        return;
    g_ss.eff_n = n, g_ss.eff_d = d, g_ss.eff_out = out, g_ss.eff_bad = bad;
    char o[64] = "";
    if (out)
        snprintf(o, sizeof(o), " (%d outside their range, not counted)", out);
    if (!bad)
        gs_log("series-s: in effect %d/%d%s\n", n, d, o);
    else
        gs_log("series-s: in effect %d/%d%s - no longer: %s. The game put its own value back (its settings were "
               "restored or changed); back at the next launch\n", n, d, o, why);
}

/* once a second from gfxset_tick, before the probe's part: with or without the probe */
static void ss_tick(void)
{
    g_ss.sec++;
    if (ss_word(SS_SLOT_ROWS) != SS_ROWS_MAGIC)
    {
        if (!g_ss.said_state)
            gs_log("series-s: not installed at this launch\n"), g_ss.said_state = true;
        return;
    }
    const uint8_t *t = ss_table();
    const uint32_t runs = ss_word(SS_SLOT_RUNS);
    const uint64_t mask = ss_qword(SS_SLOT_MASK);
    const uint64_t mgr = ss_qword(SS_SLOT_MGR);
    if (!g_ss.said_state)
    {
        g_ss.said_state = true;
        if (!t)
        {
            gs_log("series-s: installed, but its table at %#x is not readable or not in the data padding - nothing more "
                   "said\n",
                   ss_word(SS_SLOT_TAB));
            return;
        }
        int nw = 0;
        for (int i = 0; i < SS_NROWS; i++)
            nw += (t[(uint32_t)i * SS_ROW_LEN + 2] >> 1) > SS_OP_NOTE;
        char key[24] = "-";
        if (mgr && gs_readable(mgr + 0xea0u, 4))
            snprintf(key, sizeof(key), "%#x", *(const volatile uint32_t *)(uintptr_t)(mgr + 0xea0u));
        gs_log("series-s: installed, table at %#x (%d rows: %d to write, %d noted), preset key %s\n",
               ss_word(SS_SLOT_TAB), SS_NROWS, nw, SS_NROWS - nw, key);
    }
    if (!t)
        return;
    if (!runs)
    {
        if (g_ss.sec >= 60u && !g_ss.said_zero)
            gs_log("series-s: installed, but the game's start-up preset has not passed it (0 passes) - nothing changed "
                   "this launch\n"),
                g_ss.said_zero = true;
        return;
    }
    if (!g_ss.latched)
        ss_latch(t, runs, mask);
    if (runs != g_ss.runs_said)
    {
        ss_say_pass(t, runs);
        g_ss.runs_said = runs;
    }
    ss_say_effect(t, mgr);
}

/* ---- F4z2 critique 2 M7-M9: a 60 s measuring window, always on (reads only) ---- */
/* the game's real frames and those of 4 or more vblanks (a lock of 40 on 119.88 Hz is 3): the flip hook counts them,
 * in every mode (F4j's histogram counts only while UNLOCK FG adapts) */
static uint64_t g_gs_frames = 0, g_gs_long4 = 0;
static inline void gs_frame_interval(uint64_t dt, uint64_t vb) /* flip_hook, entry to entry */
{
    if (!vb || dt < vb / 2u || dt > 60u * vb) /* a double call, or a pause */
        return;
    __atomic_fetch_add(&g_gs_frames, 1u, __ATOMIC_RELAXED);
    if ((dt + vb / 2u) / vb >= 4u)
        __atomic_fetch_add(&g_gs_long4, 1u, __ATOMIC_RELAXED);
}
static struct
{
    uint32_t n, nreal, ngpu, ndraws, nprims;
    double real_x100, draws, prims;
    unsigned gpu[64];
    uint64_t frames0, long0; /* the counts at the window's start (the previous one's end) */
    bool started;
} g_gw = {};
static void gw_tick(unsigned real_x100, int gpu_x100, int gb, int draws, long long prims)
{
    if (!g_gw.started) /* the first tick only starts the count: every window is 60 whole seconds of frames */
    {
        g_gw.frames0 = __atomic_load_n(&g_gs_frames, __ATOMIC_RELAXED);
        g_gw.long0 = __atomic_load_n(&g_gs_long4, __ATOMIC_RELAXED);
        g_gw.started = true;
        return;
    }
    g_gw.n++;
    if (real_x100)
        g_gw.nreal++, g_gw.real_x100 += real_x100;
    if (gb >= 95 && gpu_x100 > 0 && g_gw.ngpu < 64u)
        g_gw.gpu[g_gw.ngpu++] = (unsigned)gpu_x100;
    if (draws >= 0)
        g_gw.ndraws++, g_gw.draws += draws;
    if (prims >= 0)
        g_gw.nprims++, g_gw.prims += (double)prims;
    if (g_gw.n < 60u)
        return;
    const uint64_t frames = __atomic_load_n(&g_gs_frames, __ATOMIC_RELAXED) - g_gw.frames0,
                   long4 = __atomic_load_n(&g_gs_long4, __ATOMIC_RELAXED) - g_gw.long0;
    if (g_gw.nreal >= 30u && frames) /* a world on screen most of the window (not loading, not a menu at 0) */
    {
        char gpu[96];
        if (g_gw.ngpu >= 20u)
        {
            unsigned *g = g_gw.gpu;
            for (uint32_t i = 1; i < g_gw.ngpu; i++) /* insertion sort: 60 values */
                for (uint32_t j = i; j > 0 && g[j - 1] > g[j]; j--)
                {
                    const unsigned x = g[j];
                    g[j] = g[j - 1], g[j - 1] = x;
                }
            const double med = g_gw.ngpu % 2u ? g[g_gw.ngpu / 2u] : (g[g_gw.ngpu / 2u - 1u] + g[g_gw.ngpu / 2u]) / 2.0;
            snprintf(gpu, sizeof(gpu), "gpu median %.1f ms over %u s with gb >= 95", med / 100.0, g_gw.ngpu);
        }
        else
            snprintf(gpu, sizeof(gpu), "gpu: n/a (%u s with gb >= 95)", g_gw.ngpu);
        char dr[32] = "-", pr[32] = "-";
        if (g_gw.ndraws)
            snprintf(dr, sizeof(dr), "%.0f", g_gw.draws / g_gw.ndraws);
        if (g_gw.nprims)
            snprintf(pr, sizeof(pr), "%.0f", g_gw.prims / g_gw.nprims);
        gs_log("gfxset: window 60 s: base %.1f fps, %.1f %% of %llu frames of 4+ vblanks, %s, draws %s, prims %s\n",
               g_gw.real_x100 / g_gw.nreal / 100.0, 100.0 * (double)long4 / (double)frames, (unsigned long long)frames,
               gpu, dr, pr);
    }
    const uint64_t f0 = g_gw.frames0 + frames, l0 = g_gw.long0 + long4;
    g_gw = {};
    g_gw.frames0 = f0, g_gw.long0 = l0, g_gw.started = true;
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
    ss_tick(); /* F4z2: the Series S settings, with or without the probe */
    {
        const char *pa = strstr(rkeys, " prims="); /* up to 4e9: not an int */
        pa = pa ? pa + 7 : nullptr;
        gw_tick(real_x100, (int)smp.gpu_x100, smp.gb, smp.draws,
                pa && *pa >= '0' && *pa <= '9' ? strtoll(pa, nullptr, 10) : -1); /* the 60 s window (M7-M9) */
    }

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
                           i == 4 ? " (PS5: update)" : i == 5 ? " (PS5: needs_update)" : i == 9 ? " (PS5: set)" : "");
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
