/* fsr4_rstat.inc - the overlay's DRAWS, PRIMS and GPU TIME (OnionHEN Mod), measured inside the game (design
 * onionhen-mod/THIET-KE-STAT-UNIT-GTAVI.md, steps F1 to F5). New keys in /data/ps5-fg-status.txt: draws= dapx= prims=
 * papx= gpu= gb= gfg= ("-" = not known).
 *
 * DRAWS and PRIMS (rstat_pm4.h): the SubmitDcb hook (dcbprobe.inc, the flip thread) keeps each kick - its address, word
 * count, its words (<= 64) and the flip number - in a ring of 8: a few stores, no system call (the descriptor and its
 * words are the ones the driver reads next). Once a second the status thread walks the frame BEFORE the newest kick -
 * every kick of it (a frame's kicks share their flip number), their draws and primitives added - read only, every
 * buffer through sceKernelQueryMemoryProtection first (a mapping cache cleared each walk). F4u on the console answered
 * assumption A1 (a frame 3 flips back still whole): no - those walks ended after 60-90 links ("no CHAIN": the game had
 * written the newest frame over that memory) and counted 40-600 draws, where dcbprobe's UI-layer scan of the kick
 * before the newest saw the whole frame (433 links) in the same session. A newer kick while a frame is walked drops the
 * sample (its memory may be taken next). draws= / prims= are the medians of the last 3 samples kept, "-" after 5 s
 * without one; prims= "-" too when more than half the draws' primitives were guessed (papx > 50). Never walked while
 * the module's menu is open, within 5 s of a game reset (g_ul_resets_done), or more than once a second; 3 walks cut in
 * a row by the 8 ms budget -> once every 5 s.
 *
 * GPU TIME (rstat_gpu.h): two RELEASE_MEM timestamps (fsr4_f4.inc's k_f4_ts_packet, 8 words) in the flip's DCB, next
 * to the label the hook writes there each frame: E before the label, X after the FG block when one went in. A ring of
 * 64 x 16 bytes at label page + 0x1400 (nothing else uses 0x1400..0x17FF). Each frame's CPU side - the label at the
 * hook's entry, whether the limiter held it, which timestamps went in, when the hook returned, when the worker saw the
 * label and whether it had to wait - in a ring beside it. Only with room to spare (64 words) in the DCB; AGC refusing
 * the NOP turns the timestamps off for the session (the label goes on as before). No wait packet, nothing written to
 * the game's memory, nothing allocated on its threads.
 *
 * GPU BUSY % (F5f, rstat_gpu.h's header): the same frames with the CPU side's label-seen time and the first kick after
 * the hook's return -> the stats bar's GPU NN% (rstat_busy_pct; menu.inc menu_bar_f4). Not a status-line key: OnionHEN
 * Mod's reader of that line is not in this tree. No GPU command added for it.
 *
 * /data/ps5-fg-norstat at the start: no kick ring, no timestamps, no walk, every key "-". /data/ps5-fsr4-nots: no
 * timestamps (gpu= gb= gfg= "-"). Logs (ps5-fsr4-f4.txt): one "rstat:" line a minute (walks, drops by reason, links,
 * words, us, chain ends, multi-CHAIN links; GPU frames, spans, the label wait's spread, flip -> kick) and the first
 * kept walk's opcode histogram - the console run answers assumptions A1-A5 from them. */
#include "rstat_pm4.h"
#include "rstat_gpu.h"

#define RS_FLAG_OFF "/data/ps5-fg-norstat"
#define RS_KICKS 8u
#define RS_TS_OFF 0x1400u
#define RS_TS_ROOM 64u
#define RS_WALK_NS 8000000ull /* F4w on the console: a whole frame 2-5 ms with PRIMS (4 ms cut 10-20 % of the walks) */
#define RS_AGE 3u   /* GPU TIME: the frames up to 3 flips back (their timestamps are in) */
#define RS_FRESH 4u /* DRAWS: the frame walked is at most 4 flips old */

struct rs_kick
{
    volatile uint32_t seq; /* odd while written */
    uint32_t n;
    uint64_t addr, tag, tsc;
    uint32_t w[RS_KICK_MAX];
};
static rs_kick g_rs_kick[RS_KICKS];
static volatile uint32_t g_rs_kick_w = 0;
static volatile int g_rs_on = 0;     /* rstat_start: the switch not there */
static volatile int g_rs_ts_off = 0; /* AGC refused a timestamp's NOP once */
static uint64_t g_rs_kicks = 0, g_rs_kicks_big = 0; /* the flip thread's; read roughly by the status thread */
static volatile int g_rs_kicks_seen = 0;             /* a kick came (rstat_tick logs the hook in once) */
/* A4: the flip thread's time from the hook's return to the next kick */
static volatile uint64_t g_rs_flip_ret_tsc = 0;
static uint64_t g_rs_fk_sum_ns = 0, g_rs_fk_max_ns = 0, g_rs_fk_n = 0;

struct rs_shadow
{
    volatile uint64_t n; /* written last (release) */
    uint64_t t_ret;
    uint32_t lbl_entry;
    uint8_t lbl_known, limited, e_ok, x_ok;
    volatile uint64_t lbl_n; /* the worker's: written last */
    uint64_t t_lbl;
    uint8_t looked;
    uint64_t t_kick; /* F5f: the first kick after the hook's return (0: none yet) - GPU BUSY's submit time */
};
static rs_shadow g_rs_sh[RS_GPU_FRAMES];
static uint32_t g_rs_entry_lbl = 0; /* the flip thread's, between its entry and its return */
static uint8_t g_rs_entry_known = 0;
static uint64_t g_rs_entry_limited = 0;
static uint64_t g_rs_ts_e = 0, g_rs_ts_x = 0, g_rs_ts_refused = 0, g_rs_ts_noroom = 0; /* likewise */

static inline volatile uint64_t *rs_ts(uint64_t n, uint32_t which)
{
    return (volatile uint64_t *)((volatile uint8_t *)g_label + RS_TS_OFF + (uint32_t)(n % RS_GPU_FRAMES) * 16u + which * 8u);
}

/* dcbprobe.inc's dcbp_submit_hook, first thing: the kick kept */
static void rstat_on_kick(uint64_t a)
{
    if (!__atomic_load_n(&g_rs_on, __ATOMIC_ACQUIRE) || a == 0)
        return;
    const uint64_t now = tsc();
    {
        /* F5f: GPU BUSY - the first kick after flip n's hook returned (rstat_gpu.h rs_submit_tsc checks it) */
        const uint64_t fsq = __atomic_load_n(&g_flip_seq, __ATOMIC_ACQUIRE);
        rs_shadow *const sh = &g_rs_sh[fsq % RS_GPU_FRAMES];
        if (__atomic_load_n(&sh->n, __ATOMIC_ACQUIRE) == fsq && sh->t_kick == 0)
            sh->t_kick = now;
    }
    const dcbp_submit_desc *const s = (const dcbp_submit_desc *)(uintptr_t)a;
    const uint64_t wp = (uint64_t)(uintptr_t)s->words;
    const uint32_t wn = s->word_count;
    g_rs_kicks++;
    if (!g_rs_kicks_seen)
        __atomic_store_n(&g_rs_kicks_seen, 1, __ATOMIC_RELEASE);
    if (wp == 0 || wn < 4u || wn > RS_KICK_MAX)
    {
        g_rs_kicks_big++;
        return;
    }
    const uint64_t fr = g_rs_flip_ret_tsc;
    if (fr != 0 && now > fr)
    {
        const uint64_t ns = TSC_NS(fr, now);
        if (ns < 100000000ull)
        {
            g_rs_fk_sum_ns += ns;
            g_rs_fk_n++;
            if (ns > g_rs_fk_max_ns)
                g_rs_fk_max_ns = ns;
        }
    }
    rs_kick *const r = &g_rs_kick[__atomic_fetch_add(&g_rs_kick_w, 1u, __ATOMIC_RELAXED) % RS_KICKS];
    const uint32_t s0 = r->seq;
    __atomic_store_n(&r->seq, s0 | 1u, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    r->addr = wp;
    r->n = wn;
    r->tag = __atomic_load_n(&g_flip_seq, __ATOMIC_ACQUIRE);
    r->tsc = now;
    memcpy(r->w, (const void *)(uintptr_t)wp, (size_t)wn * 4u);
    __atomic_store_n(&r->seq, (s0 | 1u) + 1u, __ATOMIC_RELEASE);
}

/* the flip hook: at its entry (lbl = the label when Anti-Lag read it, else read here) */
static inline void rstat_flip_entry(bool have, uint32_t lbl)
{
    if (!__atomic_load_n(&g_rs_on, __ATOMIC_ACQUIRE))
        return;
    g_rs_entry_lbl = have ? lbl : al_read_label();
    g_rs_entry_known = g_label != nullptr;
    g_rs_entry_limited = g_limited;
}
/* what E must leave free behind it in the flip's DCB: the label (8 words), the FG block of the frame before (when
 * one is ready: its words), the game's flip packet when the GPU flips (~86 words) and the game's own tail - an
 * AGC refusal there would stop frame generation ("AGC refused the label") or turn inlining off */
static inline uint64_t rstat_e_reserve(void)
{
    const uint64_t prev = g_flip_seq;
    const chain_slot &s = g_slots[prev % 3];
    const uint64_t block = (s.seq == prev && __atomic_load_n(&s.state, __ATOMIC_ACQUIRE) == SLOT_READY) ? s.words + 1u : 0u;
    return 8u + block + 256u;
}
/* a timestamp into the flip's DCB (which: 0 = E, before the label; 1 = X, after the FG block); reserve = words that
 * must stay free after it */
static bool rstat_ts(uint64_t cb, uint64_t n, uint32_t which, uint64_t reserve)
{
    if (!__atomic_load_n(&g_rs_on, __ATOMIC_ACQUIRE) || __atomic_load_n(&g_rs_ts_off, __ATOMIC_ACQUIRE) ||
        __atomic_load_n(&g_f4_nots, __ATOMIC_ACQUIRE) || sceAgcCbNop == nullptr || g_label == nullptr || cb == 0)
        return false;
    agc_cb_head *const c = (agc_cb_head *)(uintptr_t)cb;
    if (!(c->bottom <= c->up && c->up <= c->down) || (uint64_t)(c->down - c->up) < RS_TS_ROOM + reserve)
    {
        g_rs_ts_noroom++;
        return false;
    }
    uint32_t *const p = sceAgcCbNop((void *)c, 8u);
    const int64_t delta = p ? (int64_t)(c->up - p) : -1;
    if (!p || (delta != 8 && delta != 9))
    {
        g_rs_ts_refused++;
        __atomic_store_n(&g_rs_ts_off, 1, __ATOMIC_RELEASE); /* its NOP (if any) stays: harmless */
        return false;
    }
    const uint64_t at = (uint64_t)(uintptr_t)rs_ts(n, which);
    p[0] = k_f4_ts_packet[0];
    p[1] = k_f4_ts_packet[1];
    p[2] = k_f4_ts_packet[2];
    p[3] = (uint32_t)at;
    p[4] = (uint32_t)(at >> 32);
    p[5] = p[6] = p[7] = 0u;
    if (delta == 9)
        p[8] = F4_NOP1;
    if (which == 0)
        g_rs_ts_e++;
    else
        g_rs_ts_x++;
    return true;
}
/* the flip hook, frame n's label in, before g_flip_seq moves to n */
static inline void rstat_flip_done(uint64_t n, bool e_ok, bool x_ok)
{
    if (!__atomic_load_n(&g_rs_on, __ATOMIC_ACQUIRE))
        return;
    rs_shadow *const s = &g_rs_sh[n % RS_GPU_FRAMES];
    const uint64_t now = tsc();
    __atomic_store_n(&s->n, 0ull, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    s->t_ret = now;
    s->lbl_entry = g_rs_entry_lbl;
    s->lbl_known = g_rs_entry_known;
    s->limited = g_limited != g_rs_entry_limited;
    s->e_ok = e_ok;
    s->x_ok = x_ok;
    s->t_kick = 0; /* F5f: rstat_on_kick sets it */
    __atomic_store_n(&s->n, n, __ATOMIC_RELEASE);
    __atomic_store_n(&g_rs_flip_ret_tsc, now, __ATOMIC_RELEASE);
}
/* wait_label: the worker saw frame seq's label (looked: it had to wait) */
static void rstat_on_label(uint64_t seq, uint64_t t, bool looked)
{
    if (!__atomic_load_n(&g_rs_on, __ATOMIC_ACQUIRE))
        return;
    rs_shadow *const s = &g_rs_sh[seq % RS_GPU_FRAMES];
    if (__atomic_load_n(&s->n, __ATOMIC_ACQUIRE) != seq)
        return;
    s->t_lbl = t;
    s->looked = looked ? 1u : 0u;
    __atomic_store_n(&s->lbl_n, seq, __ATOMIC_RELEASE);
}

/* ---- the status thread's side ---- */
static dcbp_map g_rs_maps[16];
static uint32_t g_rs_nmaps = 0, g_rs_queries = 0;
static uint64_t g_rs_walk_t0 = 0;
static const uint32_t *rs_read_live(void *, uint64_t p, uint64_t nwords)
{
    const uint64_t n = nwords * 4u;
    if (!sceKernelQueryMemoryProtection || p < 0x10000ull || p >= 0x0000800000000000ull || n == 0 ||
        n > (uint64_t)RS_BUF_MAX_WORDS * 4u || (p & 3u))
        return nullptr;
    for (uint32_t i = 0; i < g_rs_nmaps; i++)
        if (g_rs_maps[i].start <= p && p < g_rs_maps[i].end)
            return ((g_rs_maps[i].prot & 1u) != 0 && p + n <= g_rs_maps[i].end) ? (const uint32_t *)(uintptr_t)p : nullptr;
    void *start = nullptr, *end = nullptr;
    uint32_t prot = 0;
    g_rs_queries++;
    if (sceKernelQueryMemoryProtection((void *)(uintptr_t)p, &start, &end, &prot) != 0)
        return nullptr;
    const dcbp_map m = {(uint64_t)(uintptr_t)start, (uint64_t)(uintptr_t)end, prot};
    if (m.start <= p && p < m.end)
        g_rs_maps[g_rs_nmaps < 16 ? g_rs_nmaps++ : (g_rs_queries & 15u)] = m;
    return ((prot & 1u) != 0 && m.start <= p && p + n <= m.end) ? (const uint32_t *)(uintptr_t)p : nullptr;
}
/* memory the GPU may have written (indirect arguments, draw counts): the CPU's cached copy flushed first */
static const uint32_t *rs_read_gpu(void *ctx, uint64_t p, uint64_t nwords)
{
    const uint32_t *const m = rs_read_live(ctx, p, nwords);
    if (m)
        ps5vk_flush_cpu_cache((const void *)m, (size_t)nwords * 4u);
    return m;
}
static bool rs_walk_late(void *)
{
    return TSC_NS(g_rs_walk_t0, tsc()) > RS_WALK_NS;
}

static rs_walk g_rs_w; /* 64 KiB: not on the status thread's stack */
struct rs_state
{
    /* DRAWS, PRIMS */
    uint32_t samp_draws[3], samp_apx[3], samp_prims[3], samp_papx[3];
    uint64_t samp_t[3];
    uint32_t nsamp;
    uint64_t next_walk_t, quiet_until_t;
    uint32_t resets_seen, cuts_in_row;
    bool said_hist, said_hook, said_nokick;
    /* the minute's counters (m_walks .. m_links_max cleared together) */
    uint64_t m_t0;
    uint32_t m_walks, m_kept, m_drop[RS_DROP_COUNT], m_end[RS_END_COUNT], m_nokick, m_skipped;
    uint64_t m_links, m_words, m_us, m_us_max, m_multi, m_disp, m_calls;
    uint64_t m_age_sum, m_ptype_sets, m_args_reads, m_args_fails, m_tables, m_tables_fail, m_base, m_kicks_walked;
    uint32_t m_age_n, m_ptype_seen;
    uint32_t m_links_max;
    /* GPU */
    uint64_t last_n;
    rs_frame prev;
    bool have_prev;
    uint32_t m_frames, m_e, m_x, m_spans, m_bad, m_long, m_wait[5], m_bound, m_cls;
    uint32_t last_gpu, last_gfg, last_gb;
    bool last_gpu_ok, last_gfg_ok, last_gb_ok;
    /* F5f: GPU BUSY */
    uint32_t last_busy, m_busy_n, m_kick_used;
    bool last_busy_ok;
};
/* F5f: the stats bar's GPU NN% (the status thread writes it once a second; -1: not known) */
static volatile int g_rs_busy_pct = -1;
static int rstat_busy_pct(void)
{
    return __atomic_load_n(&g_rs_busy_pct, __ATOMIC_ACQUIRE);
}
static rs_state g_rs;

static void rstat_start(void)
{
    const bool off = sw_on(RS_FLAG_OFF);
    __atomic_store_n(&g_rs_on, off ? 0 : 1, __ATOMIC_RELEASE);
    /* the SubmitDcb hook goes in later, with the flip hook (lsfg_test.cpp write_setflip_got): rstat_tick says when */
    F4L("rstat: the overlay's DRAWS / PRIMS / GPU TIME %s (SubmitDcb hook %s, timestamps %s)\n",
        off ? "OFF (" RS_FLAG_OFF ")" : "on", g_orig_submitdcb ? "in" : "not in yet - it goes in with the flip hook",
        __atomic_load_n(&g_f4_nots, __ATOMIC_ACQUIRE) ? "off (" F4_FLAG_NOTS ")" : "on");
}

/* a kick's words, read stable from the ring (false: being written or empty) */
static bool rs_kick_read(uint32_t i, rs_kick *out)
{
    const rs_kick *const r = &g_rs_kick[i];
    for (int tries = 0; tries < 4; tries++)
    {
        const uint32_t s0 = __atomic_load_n(&r->seq, __ATOMIC_ACQUIRE);
        if (s0 == 0 || (s0 & 1u))
            continue;
        out->addr = r->addr;
        out->n = r->n;
        out->tag = r->tag;
        out->tsc = r->tsc;
        memcpy(out->w, r->w, sizeof(out->w));
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&r->seq, __ATOMIC_ACQUIRE) == s0)
            return out->n >= 4u && out->n <= RS_KICK_MAX;
    }
    return false;
}

static void rs_walk_once(uint64_t now_t)
{
    rs_state &S = g_rs;
    const uint64_t fs = __atomic_load_n(&g_flip_seq, __ATOMIC_ACQUIRE);
    if (fs < 16u)
        return;
    const uint32_t w0 = __atomic_load_n(&g_rs_kick_w, __ATOMIC_ACQUIRE);
    static rs_kick k[RS_KICKS];
    bool ok[RS_KICKS];
    for (uint32_t i = 0; i < RS_KICKS; i++)
        ok[i] = rs_kick_read(i, &k[i]);
    /* the frame before the newest kick's: the newest one is still being recorded, the ones before it are what the game
     * writes the newest over (A1, F4u) - dcbprobe's UI-layer scan walks the same one */
    uint64_t tags[RS_KICKS];
    for (uint32_t i = 0; i < RS_KICKS; i++)
        tags[i] = k[i].tag;
    const uint64_t want = rs_pick_frame(tags, ok, RS_KICKS, fs, RS_FRESH);
    if (want == 0)
    {
        S.m_nokick++;
        return;
    }
    uint64_t stop[RS_KICKS];
    uint32_t nstop = 0;
    for (uint32_t i = 0; i < RS_KICKS; i++)
        if (ok[i] && k[i].tag != want)
        {
            const uint64_t t = rs_kick_target(k[i].w, k[i].n);
            if (t)
                stop[nstop++] = t;
        }
    uint32_t draws = 0, packets = 0, apx = 0, papx_draws = 0, nk = 0, last_n = 0;
    uint64_t prims = 0, last_a = 0;
    bool kept_all = true, any = false;
    g_rs_walk_t0 = tsc();
    g_rs_nmaps = 0;
    for (uint32_t i = 0; i < RS_KICKS; i++)
    {
        if (!ok[i] || k[i].tag != want)
            continue;
        any = true;
        nk++;
        last_a = k[i].addr;
        last_n = k[i].n;
        g_rs_w.read = rs_read_live;
        g_rs_w.read_gpu = rs_read_gpu;
        g_rs_w.late = rs_walk_late;
        g_rs_w.ctx = nullptr;
        g_rs_w.stop = stop;
        g_rs_w.nstop = nstop;
        const bool kept = rs_walk_frame(&g_rs_w, k[i].addr, k[i].n, k[i].w);
        S.m_walks++;
        S.m_drop[g_rs_w.drop]++;
        S.m_end[g_rs_w.end < RS_END_COUNT ? g_rs_w.end : 0]++;
        S.m_links += g_rs_w.links;
        S.m_words += g_rs_w.words;
        S.m_multi += g_rs_w.multi_chain;
        S.m_disp += g_rs_w.dispatches;
        S.m_calls += g_rs_w.calls;
        S.m_ptype_sets += g_rs_w.ptype_sets;
        S.m_ptype_seen |= g_rs_w.ptype_seen;
        S.m_args_reads += g_rs_w.args_reads;
        S.m_args_fails += g_rs_w.args_fails;
        S.m_tables += g_rs_w.tables_uc;
        S.m_tables_fail += g_rs_w.tables_fail;
        S.m_base += g_rs_w.base_sets;
        if (g_rs_w.links > S.m_links_max)
            S.m_links_max = g_rs_w.links;
        if (!kept)
        {
            kept_all = false;
            break;
        }
        draws += g_rs_w.draws;
        packets += g_rs_w.packets;
        apx += g_rs_w.apx;
        papx_draws += g_rs_w.papx_draws;
        prims = prims + g_rs_w.prims > RS_PRIMS_CAP ? RS_PRIMS_CAP : prims + g_rs_w.prims;
    }
    /* a newer kick while walking: the frame walked is now two back - the game may have been writing over it */
    const bool raced = any && kept_all && __atomic_load_n(&g_rs_kick_w, __ATOMIC_ACQUIRE) != w0;
    if (raced)
    {
        S.m_drop[RS_DROP_RACED]++;
        S.m_drop[RS_KEPT] -= nk; /* counted as kept above */
        kept_all = false;
    }
    if (any && kept_all && !S.said_hist)
    {
        S.said_hist = true;
        char t[640];
        size_t tl = 0;
        t[0] = 0;
        for (int shown = 0; shown < 24; shown++) /* the 24 commonest opcodes, each taken out once shown */
        {
            uint32_t bo = 256, bc = 0;
            for (uint32_t op = 0; op < 256u; op++)
                if (g_rs_w.hist[op] > bc)
                    bo = op, bc = g_rs_w.hist[op];
            if (bo == 256 || bc == 0)
                break;
            const int m = snprintf(t + tl, sizeof(t) - tl, "%s%02x:%u", tl ? " " : "", bo, bc);
            if (m > 0 && (size_t)m < sizeof(t) - tl)
                tl += (size_t)m;
            g_rs_w.hist[bo] = 0; /* the next walk clears it anyway */
        }
        F4L("rstat: the first kept walk - frame %llu flips back (%u kick(s), the last %#llx x %u), %u links, %llu words, "
            "%u draws in %u draw packets (%u unsure), %llu primitives (%u of the draws guessed; VGT_PRIMITIVE_TYPE set %u "
            "times, types seen %#x; instances set %u times; SET_BASE 1: %u, other %u; indirect arguments read %u, not "
            "readable %u; uconfig tables %u, not readable %u), %u dispatches, %u calls, %u multi-CHAIN links, ends %s | "
            "opcodes (hex:count) %s\n",
            (unsigned long long)(fs - want), nk, (unsigned long long)last_a, last_n,
            g_rs_w.links, (unsigned long long)g_rs_w.words, draws, packets, apx, (unsigned long long)prims, papx_draws,
            g_rs_w.ptype_sets, g_rs_w.ptype_seen, g_rs_w.inst_sets, g_rs_w.base_sets, g_rs_w.base_other,
            g_rs_w.args_reads, g_rs_w.args_fails, g_rs_w.tables_uc, g_rs_w.tables_fail, g_rs_w.dispatches,
            g_rs_w.calls, g_rs_w.multi_chain,
            g_rs_w.end == RS_END_ZERO      ? "at a CHAIN to 0"
            : g_rs_w.end == RS_END_NOCHAIN ? "at a link without a CHAIN"
            : g_rs_w.end == RS_END_LOOP    ? "at a link seen before"
                                           : "at the next frame's first buffer",
            t);
    }
    const uint64_t us = TSC_NS(g_rs_walk_t0, tsc()) / 1000ull;
    S.m_us += us;
    if (us > S.m_us_max)
        S.m_us_max = us;
    if (!any)
        return;
    S.m_age_sum += fs - want;
    S.m_age_n++;
    S.m_kicks_walked += nk;
    if (kept_all)
    {
        S.m_kept++;
        S.cuts_in_row = 0;
        const uint32_t j = S.nsamp % 3u;
        S.samp_draws[j] = draws;
        S.samp_apx[j] = packets ? (apx * 100u + packets / 2u) / packets : 0u;
        S.samp_prims[j] = (uint32_t)prims;
        S.samp_papx[j] = rs_papx_pct(papx_draws, draws);
        S.samp_t[j] = now_t;
        S.nsamp++;
    }
    else if (!raced && g_rs_w.drop == RS_DROP_BUDGET)
    {
        if (++S.cuts_in_row >= 3)
            S.next_walk_t = now_t + 5ull * g_tsc_hz; /* three cuts in a row: once every 5 s */
    }
    else
        S.cuts_in_row = 0;
}

/* frames up to RS_AGE flips back: their timestamps and CPU side -> one second's GPU numbers */
static void rs_gpu_tick(void)
{
    rs_state &S = g_rs;
    const uint64_t fs = __atomic_load_n(&g_flip_seq, __ATOMIC_ACQUIRE);
    if (fs < RS_AGE + 2u || g_label == nullptr)
        return;
    const uint64_t last = fs - RS_AGE;
    uint64_t first = S.last_n + 1u;
    if (last + 1u > first + (RS_GPU_FRAMES - 4u))
    {
        first = last + 1u - (RS_GPU_FRAMES - 4u); /* lapped: the older frames' slots are written again */
        S.have_prev = false;
    }
    if (first > last)
        return;
    ps5vk_flush_cpu_cache((const void *)((volatile uint8_t *)g_label + RS_TS_OFF), RS_GPU_FRAMES * 16u);
    static rs_frame f[RS_GPU_FRAMES + 1];
    uint32_t nf = 0;
    if (S.have_prev && S.prev.n + 1u == first)
        f[nf++] = S.prev;
    else
        f[nf++] = rs_frame{}; /* no context: the first frame gets no span */
    for (uint64_t n = first; n <= last && nf <= RS_GPU_FRAMES; n++)
    {
        const rs_shadow *const s = &g_rs_sh[n % RS_GPU_FRAMES];
        if (__atomic_load_n(&s->n, __ATOMIC_ACQUIRE) != n)
            continue;
        rs_frame r = {};
        r.n = n;
        r.has_e = s->e_ok;
        r.has_x = s->x_ok;
        r.limited = s->limited;
        r.lbl_late = s->lbl_known && (int32_t)(s->lbl_entry - (uint32_t)(n - 1u)) < 0;
        const uint64_t t_ret = s->t_ret;
        if (__atomic_load_n(&s->lbl_n, __ATOMIC_ACQUIRE) == n)
        {
            r.looked = s->looked;
            if (s->t_lbl > t_ret)
            {
                r.have_wait = 1;
                r.wait_ns = TSC_NS(t_ret, s->t_lbl);
                /* F5f: GPU BUSY's latency - label seen minus the frame's submit (rstat_gpu.h) */
                const uint64_t t_sub = rs_submit_tsc(t_ret, s->t_kick, s->t_lbl);
                r.have_lat = 1;
                r.lat_ns = TSC_NS(t_sub, s->t_lbl);
                S.m_kick_used += t_sub != t_ret;
            }
        }
        r.e = r.has_e ? *rs_ts(n, 0) : 0u;
        r.x = r.has_x ? *rs_ts(n, 1) : 0u;
        if (__atomic_load_n(&s->n, __ATOMIC_ACQUIRE) != n) /* written again while read */
            continue;
        f[nf++] = r;
        S.m_frames++;
        S.m_e += r.has_e;
        S.m_x += r.has_x;
        if (r.looked && r.have_wait)
        {
            const uint64_t ms = r.wait_ns / 1000000ull;
            S.m_wait[ms < 1 ? 0 : ms < 2 ? 1 : ms < 4 ? 2 : ms < 8 ? 3 : 4]++;
        }
    }
    S.last_n = last;
    if (nf > 1)
    {
        S.prev = f[nf - 1];
        S.have_prev = true;
    }
    rs_gpu_out o;
    rs_gpu_second(f, nf, &o);
    S.m_spans += o.n_span;
    S.m_bad += o.n_bad_order;
    S.m_long += o.n_too_long;
    S.m_bound += o.n_bound;
    S.m_cls += o.n_cls;
    S.last_gpu_ok = o.gpu_ok;
    S.last_gfg_ok = o.gfg_ok;
    S.last_gb_ok = o.gb_ok;
    S.last_gpu = o.gpu_x100;
    S.last_gfg = o.gfg_x100;
    S.last_gb = o.gb_pct;
    S.last_busy_ok = o.busy_ok;
    S.last_busy = o.busy_pct;
    S.m_busy_n += o.n_busy;
}

static void rs_minute_log(uint64_t now_t)
{
    rs_state &S = g_rs;
    if (S.m_t0 == 0)
    {
        S.m_t0 = now_t;
        return;
    }
    if (now_t - S.m_t0 < 60ull * g_tsc_hz)
        return;
    const uint32_t w = S.m_walks ? S.m_walks : 1u;
    const uint64_t fk_n = g_rs_fk_n;
    const uint32_t an = S.m_age_n ? S.m_age_n : 1u;
    F4L("rstat: a minute - walks %u (frames %u, %llu kicks; the frame before the newest kick, %llu.%llu flips back "
        "avg), kept %u (dropped: kick used again %u, short %u, cut by a limit %u, packets past the end %u, not readable "
        "%u, a newer kick during the walk %u; no frame before the newest kick %u, held back %u) | links avg %llu max %u "
        "(the UI-layer scan's frame: %u), words avg %llu, us avg %llu max %llu, calls avg %llu, dispatches avg %llu, "
        "multi-CHAIN links %llu | ends: CHAIN to 0 %u, no CHAIN %u, loop %u, next frame %u | draws %s, prims %s | "
        "PRIMS state a walk: VGT_PRIMITIVE_TYPE set %llu (types seen %#x), SET_BASE 1 %llu, indirect arguments %llu "
        "(not readable %llu), uconfig tables %llu (not readable %llu) | kicks seen %llu (not kept: %llu too big or "
        "empty) | GPU: frames %u (E in %u, X in %u, refused %llu, no room %llu%s), spans %u (out of order %u, over 200 "
        "ms %u), gpu %s gfg %s ms, GPU-bound %u of %u | label after the hook's return, frames that waited: <1 ms %u, "
        "1-2 %u, 2-4 %u, 4-8 %u, >=8 %u | hook return -> next kick avg %llu us max %llu us (%llu) | GPU busy %s %% "
        "(the last second; frames with a latency %u, of them with a kick time %u)\n",
        S.m_walks, S.m_age_n, (unsigned long long)S.m_kicks_walked, (unsigned long long)(S.m_age_sum / an),
        (unsigned long long)(S.m_age_sum * 10u / an % 10u), S.m_kept, S.m_drop[RS_DROP_KICK], S.m_drop[RS_DROP_SHORT],
        S.m_drop[RS_DROP_BUDGET], S.m_drop[RS_DROP_TRUNC], S.m_drop[RS_DROP_UNREADABLE], S.m_drop[RS_DROP_RACED],
        S.m_nokick, S.m_skipped, (unsigned long long)(S.m_links / w), S.m_links_max, g_uiauto_links,
        (unsigned long long)(S.m_words / w),
        (unsigned long long)(S.m_us / w), (unsigned long long)S.m_us_max, (unsigned long long)(S.m_calls / w),
        (unsigned long long)(S.m_disp / w), (unsigned long long)S.m_multi, S.m_end[RS_END_ZERO], S.m_end[RS_END_NOCHAIN],
        S.m_end[RS_END_LOOP], S.m_end[RS_END_KICK],
        [&] {
            static char d[64];
            if (S.nsamp == 0)
                snprintf(d, sizeof(d), "none kept");
            else
                snprintf(d, sizeof(d), "last %u (unsure %u %%)", S.samp_draws[(S.nsamp - 1u) % 3u],
                         S.samp_apx[(S.nsamp - 1u) % 3u]);
            return (const char *)d;
        }(),
        [&] {
            static char d[64];
            if (S.nsamp == 0)
                snprintf(d, sizeof(d), "none kept");
            else
                snprintf(d, sizeof(d), "last %u (guessed %u %%)", S.samp_prims[(S.nsamp - 1u) % 3u],
                         S.samp_papx[(S.nsamp - 1u) % 3u]);
            return (const char *)d;
        }(),
        (unsigned long long)(S.m_ptype_sets / w), S.m_ptype_seen, (unsigned long long)(S.m_base / w),
        (unsigned long long)(S.m_args_reads / w), (unsigned long long)(S.m_args_fails / w),
        (unsigned long long)(S.m_tables / w), (unsigned long long)(S.m_tables_fail / w), (unsigned long long)g_rs_kicks,
        (unsigned long long)g_rs_kicks_big, S.m_frames, S.m_e, S.m_x,
        (unsigned long long)g_rs_ts_refused, (unsigned long long)g_rs_ts_noroom,
        __atomic_load_n(&g_rs_ts_off, __ATOMIC_ACQUIRE) ? ", timestamps OFF for the session" : "", S.m_spans, S.m_bad,
        S.m_long,
        [&] {
            static char g[16];
            if (S.last_gpu_ok)
                snprintf(g, sizeof(g), "%u.%02u", S.last_gpu / 100u, S.last_gpu % 100u);
            else
                snprintf(g, sizeof(g), "-");
            return (const char *)g;
        }(),
        [&] {
            static char g[16];
            if (S.last_gfg_ok)
                snprintf(g, sizeof(g), "%u.%02u", S.last_gfg / 100u, S.last_gfg % 100u);
            else
                snprintf(g, sizeof(g), "-");
            return (const char *)g;
        }(),
        S.m_bound, S.m_cls, S.m_wait[0], S.m_wait[1], S.m_wait[2], S.m_wait[3], S.m_wait[4],
        (unsigned long long)(fk_n ? g_rs_fk_sum_ns / fk_n / 1000ull : 0ull), (unsigned long long)(g_rs_fk_max_ns / 1000ull),
        (unsigned long long)fk_n,
        [&] {
            static char g[8];
            if (S.last_busy_ok)
                snprintf(g, sizeof(g), "%u", S.last_busy);
            else
                snprintf(g, sizeof(g), "-");
            return (const char *)g;
        }(),
        S.m_busy_n, S.m_kick_used);
    const uint64_t t0 = now_t;
    memset(&S.m_walks, 0, (size_t)((uint8_t *)&S.m_links_max - (uint8_t *)&S.m_walks) + sizeof(S.m_links_max));
    S.m_frames = S.m_e = S.m_x = S.m_spans = S.m_bad = S.m_long = S.m_bound = S.m_cls = 0;
    S.m_busy_n = S.m_kick_used = 0;
    memset(S.m_wait, 0, sizeof(S.m_wait));
    g_rs_fk_sum_ns = g_rs_fk_max_ns = g_rs_fk_n = 0;
    S.m_t0 = t0;
}

/* the status thread, once a second: the keys for the status line (with a leading space) */
static void rstat_tick(char *out, size_t cap)
{
    rs_keys K = {};
    if (!__atomic_load_n(&g_rs_on, __ATOMIC_ACQUIRE))
    {
        __atomic_store_n(&g_rs_busy_pct, -1, __ATOMIC_RELEASE);
        rs_format_keys(out, cap, &K);
        return;
    }
    rs_state &S = g_rs;
    const uint64_t now_t = tsc();
    /* DRAWS: not while the menu is open, nor within 5 s of a game reset */
    const uint32_t resets = __atomic_load_n(&g_ul_resets_done, __ATOMIC_ACQUIRE);
    if (resets != S.resets_seen)
    {
        S.resets_seen = resets;
        S.quiet_until_t = now_t + 5ull * g_tsc_hz;
    }
    if (g_orig_submitdcb != 0)
    {
        if (!S.said_hook && __atomic_load_n(&g_rs_kicks_seen, __ATOMIC_ACQUIRE))
        {
            S.said_hook = true;
            F4L("rstat: SubmitDcb hook in, kicks coming (%llu so far) - DRAWS / PRIMS walk the frame before the newest "
                "kick once a second\n",
                (unsigned long long)g_rs_kicks);
        }
        if (__atomic_load_n(&g_menu_open, __ATOMIC_ACQUIRE) || now_t < S.quiet_until_t || now_t < S.next_walk_t)
            S.m_skipped++;
        else
            rs_walk_once(now_t);
    }
    if (!S.said_hook && !S.said_nokick && S.m_t0 != 0 && now_t - S.m_t0 > 60ull * g_tsc_hz)
    {
        S.said_nokick = true;
        F4L("rstat: no kick in the first minute (SubmitDcb hook %s) - draws= prims= stay -\n",
            g_orig_submitdcb ? "in, nothing through it" : "NOT in: its slot did not match (worker log)");
    }
    uint32_t v[3], a[3], pv[3], pa[3], nv = 0;
    for (uint32_t i = 0; i < 3u && i < S.nsamp; i++)
        if (now_t - S.samp_t[i] < 5ull * g_tsc_hz)
        {
            v[nv] = S.samp_draws[i];
            a[nv] = S.samp_apx[i];
            pv[nv] = S.samp_prims[i];
            pa[nv] = S.samp_papx[i];
            nv++;
        }
    if (nv != 0)
    {
        K.draws_ok = true;
        K.draws = rs_median_u32(v, nv);
        K.dapx = rs_median_u32(a, nv);
        K.papx = rs_median_u32(pa, nv);
        K.prims = rs_median_u32(pv, nv);
        K.prims_ok = K.papx <= 50u; /* design 4.1: more than half guessed -> prims=- */
    }
    /* GPU TIME */
    rs_gpu_tick();
    K.gpu_ok = S.last_gpu_ok;
    K.gpu_x100 = S.last_gpu;
    K.gfg_ok = S.last_gfg_ok;
    K.gfg_x100 = S.last_gfg;
    K.gb_ok = S.last_gb_ok;
    K.gb_pct = S.last_gb;
    /* F5f: the stats bar's GPU NN% only (the status line's keys stay as they are: OnionHEN Mod's reader) */
    __atomic_store_n(&g_rs_busy_pct, S.last_busy_ok ? (int)S.last_busy : -1, __ATOMIC_RELEASE);
    rs_format_keys(out, cap, &K);
    rs_minute_log(now_t);
}
