/* f5_pick.h - F5 (THIET-KE-F5-X3-FSR3.md): the pure decisions of Frame gen's memory layout beside FSR4 and of how many
 * generated frames a block may carry. No Vulkan, no globals: fsr4_f4.inc feeds it the console's numbers, the host test
 * (tests/f5_pick_test.cpp) the numbers of the 12-10 run.
 *
 * The layouts, decided once at module start, before FSR4's reservation:
 *   F5_TIER_F4N      FSR4 leaves its 4K pairs out, Frame gen takes the ring-3 store (F4n: 4K by giving the store)
 *   F5_TIER_BOTH     FSR4 with its 4K pairs + the diet store (F4q): x2 at 1440P and at 4K
 *   F5_TIER_BOTH_M8  the same, 8 MiB taken from FSR4's 16 MiB margin
 *   F5_TIER_X3       FSR4 with its 1440p pairs only + the diet store with two outputs and both pyramids: two generated
 *                    frames a real one (Mode 40->120, FSR3), Output held at 1440P
 *   F5_TIER_X4       F5d (THIET-KE-F5D-X4.md): the same with a third output (and a third pyramid, option B): up to three
 *                    generated frames a real one, Output held at 1440P - Output 4K is x2 only (the owner's rule, 12-11)
 * X3 is tried only when asked (/data/ps5-fg-f4-x3); short of memory it falls to what the launch would have had. X4 is
 * tried only when asked (/data/ps5-fg-f4-x4); short, it falls to X3, then to what the launch would have had. */
#pragma once
#include <stdint.h>

#include "f4v_pick.h" /* F5d S5: take_buffer's round robin (f4v_next_buf) */

enum
{
    F5_TIER_F4N = 0,
    F5_TIER_BOTH = 1,
    F5_TIER_BOTH_M8 = 2,
    F5_TIER_X3 = 3,
    F5_TIER_X4 = 4
};
#define F5_HEADROOM (80ull << 20) /* left free for the game after both pools (fsr4_f4.inc F4FG_HEADROOM) */
#define F5_M8 (8ull << 20)

/* X3 / X4: FSR4 with its 1440p pairs only (need_1440) beside `pool`, F5_HEADROOM left, the largest block holding each.
 * need_1440 0 (the table has no 1440p-output pair) or pool 0 (refused): never - the Output rule: x3 and x4 run with
 * Output 1440P only, so without a 1440p pair there is no such layout */
static inline bool f5_fits_1440(uint64_t sum, uint64_t big, uint64_t need_1440, uint64_t pool)
{
    if (pool == 0 || need_1440 == 0)
        return false;
    const int64_t keep = (int64_t)sum - (int64_t)need_1440 - (int64_t)pool;
    return keep >= (int64_t)F5_HEADROOM && big >= need_1440 && big >= pool;
}

/* sum / big: the kernel's free direct memory, summed and its largest block. need_all: FSR4's reservation with its 4K
 * pairs; need_1440: with its 1440p-output pairs only (0: the table has none). pool1: the diet store's pool (P + one
 * output, one pyramid; 0: the driver refused it, or it is switched off). pool2: the x3 pool (P + two outputs, two
 * pyramids; 0: refused). pool3 (F5d): the x4 pool (P + three outputs, f5_fg_layout's pyramids; 0: refused or not
 * asked). x4_asked tries X4, then X3 even without x3_asked (the menu's ON X4 falls back to x3). *take: what FSR4
 * reserves in a BOTH tier or in X3 / X4 (need_all in F4N: the caller sizes that layout itself, as before F5). */
static inline int f5_tier(uint64_t sum, uint64_t big, uint64_t need_all, uint64_t need_1440, uint64_t pool1,
                          uint64_t pool2, uint64_t pool3, bool x3_asked, bool x4_asked, uint64_t *take)
{
    *take = need_all;
    if (x4_asked && f5_fits_1440(sum, big, need_1440, pool3))
    {
        *take = need_1440;
        return F5_TIER_X4;
    }
    if ((x3_asked || x4_asked) && f5_fits_1440(sum, big, need_1440, pool2))
    {
        *take = need_1440;
        return F5_TIER_X3;
    }
    if (pool1 == 0)
        return F5_TIER_F4N;
    const int64_t keep = (int64_t)sum - (int64_t)need_all - (int64_t)pool1;
    if (keep >= (int64_t)F5_HEADROOM && big >= need_all && big >= pool1)
        return F5_TIER_BOTH;
    if (keep + (int64_t)F5_M8 >= (int64_t)F5_HEADROOM && need_all > F5_M8 && big >= need_all - F5_M8 && big >= pool1)
    {
        *take = need_all - F5_M8;
        return F5_TIER_BOTH_M8;
    }
    return F5_TIER_F4N;
}

/* ---- F5d S1: the Frame gen pool, placed as fsr4_f4.inc f4fg_build makes it ----
 * The store (the frame ring, or the diet store's P, then the outputs) and MOTION (mvfg.inc mvfg_init: snapshot, keys,
 * tags, masks, the dilated image, then the pyramids level by level, pyramid by pyramid within a level), each at the
 * next free byte its alignment (and the buffer-image granularity) allows, + margin, rounded up to 2 MiB. f4fg_size asks
 * the driver for each one's size and alignment (throw-away images and buffers) and hands them here; the host test hands
 * a table that gives the console's own numbers. share_l0: level 0 of every pyramid but the first is the first's image
 * (THIET-KE-F5D-X4.md 4: FSR3 never reads it, MOTION on the diet store carries one generated frame a block) */
struct f5_req
{
    uint64_t size, align;
};
#define F5_FG_LEVELS_MAX 16
struct f5_fg_reqs
{
    f5_req frame;                  /* a frame-ring image (the diet store: P) */
    f5_req out;                    /* an output image */
    f5_req snap, keys, tags, masks; /* MOTION's buffers */
    f5_req dil;                    /* its dilated image */
    f5_req lvl[F5_FG_LEVELS_MAX];  /* a pyramid's levels 0..nlvl-1 */
    uint32_t nlvl;
};
/* the layout: frames 3 = F4i's ring-3 store, 1 = the diet store (P) */
struct f5_layout
{
    uint32_t frames, outs, pyramids;
    bool share_l0;
};
/* the x4 store's pyramids, as mvfg.inc makes them on the x4 layout (F5d S3, option B of THIET-KE-F5D-X4.md 8): three,
 * the second's and third's level 0 being the first's image (FSR3 reads levels 1..9 only; MOTION on the diet store
 * carries one generated frame a block). f4fg_size and mvfg_init must agree, or MOTION does not fit its pool: mvfg.inc
 * checks these two at compile time */
#define F5_X4_PYRAMIDS 3u
#define F5_X4_SHARE_L0 true
static inline f5_layout f5_fg_layout(bool diet, bool x3, bool x4)
{
    if (!diet)
        return f5_layout{3u, 2u, 2u, false}; /* F4i: ring 3, outputs [0][0] + [1][0], two pyramids */
    if (x4)
        return f5_layout{1u, 3u, F5_X4_PYRAMIDS, F5_X4_SHARE_L0};
    if (x3)
        return f5_layout{1u, 2u, 2u, false};
    return f5_layout{1u, 1u, 1u, false}; /* F4q C0: P + one output, one pyramid */
}
static inline uint64_t f5_align(uint64_t v, uint64_t a)
{
    return a > 1u ? (v + a - 1u) / a * a : v;
}
static inline void f5_place(const f5_req &r, uint64_t gran, uint64_t *at)
{
    *at = f5_align(*at, r.align > gran ? r.align : gran) + r.size;
}
/* the pool's bytes; *store / *motion: the placed end of the store, the rest (MOTION) */
static inline uint64_t f5_fg_pool(const f5_fg_reqs *r, uint64_t gran, f5_layout lay, uint64_t margin, uint64_t *store,
                                  uint64_t *motion)
{
    uint64_t at = 0;
    for (uint32_t i = 0; i < lay.frames; i++)
        f5_place(r->frame, gran, &at);
    for (uint32_t i = 0; i < lay.outs; i++)
        f5_place(r->out, gran, &at);
    const uint64_t s = at;
    f5_place(r->snap, gran, &at);
    f5_place(r->keys, gran, &at);
    f5_place(r->tags, gran, &at);
    f5_place(r->masks, gran, &at);
    f5_place(r->dil, gran, &at);
    for (uint32_t l = 0; l < r->nlvl && l < F5_FG_LEVELS_MAX; l++)
        for (uint32_t h = 0; h < lay.pyramids; h++)
            if (!(l == 0 && h > 0 && lay.share_l0))
                f5_place(r->lvl[l], gran, &at);
    *store = s;
    *motion = at - s;
    return f5_align(at + margin, 2ull << 20);
}

/* How many generated frames a real frame may carry in an FSR4 build. fg_on: Frame gen was built this session.
 * x3_ready: the x3 layout is up and FSR3 has its second generation's sets. fsr3_live: the Generator row is FSR3 and it
 * is built. mode_40_120: the Mode row's first slot - two there (F5.1): the limiter then holds 3 vblanks a real frame,
 * real + 2 generated = 120 Hz; without x3 that slot has none (two do not fit). mode_unlock_120 (F5c): UNLOCK 120HZ on
 * the x3 layout with FSR3 may carry two as well - f5_dyn_step picks one or two by the game's frame rate. Every other
 * case one.
 * F5d (THIET-KE-F5D-X4.md S6): x4_ready - the x4 layout is up and FSR3 has its third generation's sets (it comes with
 * x3_ready): UNLOCK 120HZ may then carry three (f5_dyn_step with n_max 4 picks one, two or three); 40->120 stays two
 * (x3, fixed). x3cap: /data/ps5-fg-x3cap (live) - two at the most, x4 without a relaunch's way back. out_4k: FSR4's
 * chain outputs 3840x2160 now - x3 and x4 run with Output 1440P only (the owner's rule, 12-11), so one at the most
 * there (none in 40->120). The x3 / x4 layouts leave FSR4's 4K pairs out, so out_4k never meets x3_ready on the
 * console: with x4_ready false this is F5c's rule, whatever x3cap */
static inline uint32_t f5_gens_max(bool fg_on, bool x3_ready, bool x4_ready, bool fsr3_live, bool mode_40_120,
                                   bool mode_unlock_120, bool out_4k, bool x3cap)
{
    if (!fg_on)
        return 0u;
    const bool multi = x3_ready && fsr3_live && !out_4k;
    if (mode_40_120)
        return multi ? 2u : 0u;
    if (mode_unlock_120)
        return !multi ? 1u : x4_ready && !x3cap ? 3u : 2u;
    return 1u;
}

/* F5d S4: where generated frame g (0 = the first) of gens sits between the previous real frame (0) and the next (1):
 * (g + 1) / (gens + 1) - 1/2 with one; 1/3 and 2/3 with two (the constants FSR3 has always used, fsr3.inc and its
 * shaders' 2.0 / 3.0: x3 keeps its exact floats); 1/4, 2/4 and 3/4 with three (fsr3.inc fsr3_record; the passes built
 * with FSR3_X4 splat 2/4 and 3/4 themselves). gens 0 or above 3: 1/2, as for one (fsr3_record holds gens to 1..3) */
static inline float f5_gen_t(uint32_t g, uint32_t gens)
{
    if (gens == 2u)
        return g == 0u ? 1.0f / 3.0f : 2.0f / 3.0f;
    if (gens == 3u)
        return g == 0u ? 0.25f : g == 1u ? 0.5f : 0.75f;
    return 0.5f;
}

/* the block's own count: a block FSR3 does not record live (MOTION took it: the real frame is written through, or the
 * measure's window) carries one at the most - MOTION has no second generation's sets on the diet store.
 * fsr3_live_block: FSR3 records it live and has its second generation (g_f5_x3_ready). F5d S6: three only with the
 * third generation's sets too (x4_ready, g_f5_x4_ready) - else two, the outputs FSR3 writes then (fsr4_f4s.inc
 * f4s_fsr3_block): the present thread shows the block's count of outputs, and a third not written this block would be
 * an old picture. Up to two this is F5c's rule */
static inline uint32_t f5_block_gens(uint32_t gens, bool fsr3_live_block, bool x4_ready)
{
    if (gens > 1u && !fsr3_live_block)
        return 1u;
    if (gens > 2u && !x4_ready)
        return 2u;
    return gens;
}

/* ---- F5c: dynamic frame generation (the owner, 12-11: UNLOCK 120HZ picks its multiplier by itself) ----
 * n = the frames shown a real one (2 = x2: one generated; 3 = x3: two; 4 = x4: three, F5d). The display is 120 Hz,
 * so the count that fills it is the game's frame interval in vblanks: 2 at 60 fps, 3 at 40, 4 at 30 (n_max 4 on the
 * x4 layout with FSR3's third generation: f5_dyn_nmax). The limiter follows n (n vblanks a real frame), so a game a
 * little faster than 120 / n is held there and the screen gets all 120: at 45 real, x3 = 40 real + 80 generated
 * instead of x2 = 45 + 45 with a frame in four shown twice. The split is halfway, with a dead band:
 *   n -> n + 1  when the game's own interval is >= n + 0.60 vblanks (x2 -> x3 under 46.1 fps, x3 -> x4 under 33.3),
 *               2 windows running
 *   n -> n - 1  when it is <= (n - 1) + 0.40 vblanks (x3 -> x2 over 50.0 fps, x4 -> x3 over 35.3), 4 windows running
 * "its own interval": what it would run at unheld - the measured interval less what the limiter and Anti-Lag's
 * frame-rate sleep held it (loop_label_inline.inc f5d_poll feeds a window of about half a second). That is known for
 * the CPU side only: with the limiter off the GPU may turn out the slower one, so a step down that has to be taken
 * back within F5_DYN_FAIL_MS is a failed try, and the next one waits F5_DYN_BACKOFF_MS, doubling to F5_DYN_BACKOFF_MAX;
 * a step down that holds clears it. A window without a sample (a pause, a menu, too few frames) changes nothing.
 * F5e (run-f5d-1211a): a HELD window - the limiter and Anti-Lag's frame-rate sleep held the game for an eighth of it
 * or more - gives the CPU side only: at x4 the 30 fps limiter held a GPU-bound game ~28 ms of every 33 and the sample
 * read 0.45 .. 1.22 vblanks, so x4 fell to x3 and came back seven times in 219 s, a stutter each time. From a held
 * window a step down is a try that waits F5_DYN_HELD_WAIT_MS at the count first; one that fails waits
 * F5_DYN_HELD_BACKOFF_MS more, doubling to F5_DYN_HELD_BACKOFF_MAX. f5_dyn_step (never held) is F5c's and F5d's */
#define F5_DYN_HELD_WAIT_MS 60000ull
#define F5_DYN_HELD_BACKOFF_MS 120000ull
#define F5_DYN_HELD_BACKOFF_MAX 960000ull
#define F5_DYN_UP_X100 60u
#define F5_DYN_DOWN_X100 40u
#define F5_DYN_UP_WINDOWS 2u
#define F5_DYN_DOWN_WINDOWS 4u
#define F5_DYN_FAIL_MS 10000ull
#define F5_DYN_BACKOFF_MS 15000ull
#define F5_DYN_BACKOFF_MAX 240000ull

struct f5_dyn
{
    uint32_t n;              /* frames shown a real one now */
    uint32_t up, down;       /* windows in a row that asked for a step */
    uint64_t t_down_ms;      /* the last step down still on trial (0: none) */
    uint64_t block_until_ms; /* no step down before this */
    uint64_t backoff_ms;     /* the wait after the last failed try (0: none failed) */
    uint32_t ups, downs, fails;
    uint64_t t_change_ms;     /* F5e: the count's last change (the first window's time before any) */
    uint64_t held_backoff_ms; /* F5e: the wait after the last failed try from a held window (0: none failed) */
    bool held_try;            /* F5e: the step down on trial came from a held window */
};
static inline void f5_dyn_reset(f5_dyn *s, uint32_t n)
{
    *s = f5_dyn{};
    s->n = n;
}
/* one window. w_x100: the game's own frame interval in vblanks x 100 (0: no sample); held: the limiter / Anti-Lag held
 * the game for an eighth of the window or more (F5e; false: F5c's and F5d's rule to the letter). Returns the count to
 * run now */
static inline uint32_t f5_dyn_step_h(f5_dyn *s, uint32_t w_x100, bool held, uint32_t n_min, uint32_t n_max,
                                     uint64_t now_ms)
{
    if (s->n < n_min)
        s->n = n_min;
    if (s->n > n_max)
        s->n = n_max;
    if (s->t_change_ms == 0)
        s->t_change_ms = now_ms != 0 ? now_ms : 1u;
    if (s->t_down_ms != 0 && now_ms - s->t_down_ms >= F5_DYN_FAIL_MS)
    {
        s->t_down_ms = 0; /* the step down held */
        s->backoff_ms = 0;
        if (s->held_try)
            s->held_backoff_ms = 0;
        s->held_try = false;
    }
    if (w_x100 == 0u)
    {
        s->up = s->down = 0;
        return s->n;
    }
    if (s->n < n_max && w_x100 >= s->n * 100u + F5_DYN_UP_X100)
    {
        s->down = 0;
        if (++s->up >= F5_DYN_UP_WINDOWS)
        {
            s->up = 0;
            if (s->t_down_ms != 0)
            {
                /* the step down did not hold: the game is no faster without the limiter (the GPU was the limit) */
                if (s->held_try)
                    s->held_backoff_ms = s->held_backoff_ms == 0 ? F5_DYN_HELD_BACKOFF_MS
                                         : s->held_backoff_ms * 2u > F5_DYN_HELD_BACKOFF_MAX ? F5_DYN_HELD_BACKOFF_MAX
                                                                                             : s->held_backoff_ms * 2u;
                else
                {
                    s->backoff_ms = s->backoff_ms == 0 ? F5_DYN_BACKOFF_MS
                                    : s->backoff_ms * 2u > F5_DYN_BACKOFF_MAX ? F5_DYN_BACKOFF_MAX : s->backoff_ms * 2u;
                    s->block_until_ms = now_ms + s->backoff_ms;
                }
                s->held_try = false;
                s->t_down_ms = 0;
                s->fails++;
            }
            s->n++;
            s->ups++;
            s->t_change_ms = now_ms != 0 ? now_ms : 1u;
        }
    }
    else if (s->n > n_min && w_x100 <= (s->n - 1u) * 100u + F5_DYN_DOWN_X100)
    {
        s->up = 0;
        /* F5e: from a held window the game's own rate is not known - a try, and not before the count has stood
         * F5_DYN_HELD_WAIT_MS (the wait after a failed one, if that is longer) */
        const uint64_t held_wait = s->held_backoff_ms > F5_DYN_HELD_WAIT_MS ? s->held_backoff_ms : F5_DYN_HELD_WAIT_MS;
        if (now_ms < s->block_until_ms || (held && now_ms - s->t_change_ms < held_wait))
            s->down = 0;
        else if (++s->down >= F5_DYN_DOWN_WINDOWS)
        {
            s->down = 0;
            s->n--;
            s->t_down_ms = now_ms != 0 ? now_ms : 1u;
            s->downs++;
            s->held_try = held;
            s->t_change_ms = s->t_down_ms;
        }
    }
    else
        s->up = s->down = 0;
    return s->n;
}
static inline uint32_t f5_dyn_step(f5_dyn *s, uint32_t w_x100, uint32_t n_min, uint32_t n_max, uint64_t now_ms)
{
    return f5_dyn_step_h(s, w_x100, false, n_min, n_max, now_ms);
}
/* F5e: a window is HELD when the limiter and Anti-Lag's frame-rate sleep held the game an eighth of it or more */
static inline bool f5_dyn_held(uint64_t window_ns, uint64_t held_ns)
{
    return window_ns != 0 && held_ns >= window_ns / 8u;
}

/* F5d S6: the dynamic count's top - the most generated frames the session may carry now (f5_gens_cap: 2 on the x3
 * layout, 3 on the x4 layout with FSR3's third generation and no /data/ps5-fg-x3cap) plus the real one: 4 (x4) with
 * three, else 3 (x3) as F5c */
static inline uint32_t f5_dyn_nmax(uint32_t gens_cap)
{
    return gens_cap >= 3u ? 4u : 3u;
}
/* F5g (owner, 2026-12-11: "x3, x4 and dynamic as modes"): the Multiplier row's fixed counts in UNLOCK 120HZ on the
 * x3 / x4 layout - /data/ps5-fg-f5-pin3 holds x3 (40 real fps + 2 generated), /data/ps5-fg-f5-pin4 holds x4 (30 real +
 * 3 generated), whatever the game's frame rate; x4 wins when both are there. Returns the count to hold (real +
 * generated), held to the session's top n_max (f5_dyn_nmax: x4 asked on the x3 layout, or with /data/ps5-fg-x3cap, is
 * x3); 0: no pin - the dynamic count (f5_dyn_step_h) decides, as before F5g */
static inline uint32_t f5_pin_n(bool pin3, bool pin4, uint32_t n_max)
{
    const uint32_t p = pin4 ? 4u : pin3 ? 3u : 0u;
    return p == 0u ? 0u : p > n_max ? n_max : p;
}
/* ---- F5h (owner, 2026-12-11: "dynamic at 30 fps goes x4 and still stutters"): x4's fallback ----
 * run-f6b-1211a: at x4 the game's real interval was 34.06 ms (29.36 fps; 4.08 vblanks at 119.88 Hz) against the 33.37
 * the x4 cadence needs, and the minute line read gpu 27.15 gfg 6.09 ms - x4's block (7.2 ms in an all-x4 minute, x3's
 * 4.3) takes the time the game needs to hold 30. Below x4 the dynamic count then steps to 30 real + ONE generated
 * frame, each frame on screen 2 vblanks (60 even at 120 Hz: loop_label_inline.inc's 30 -> 60 hold, g_hold2), the
 * limiter still at 30 (4 vblanks a real frame) - x2's lighter block leaves the game the time x4's took.
 * The measure: the real frames' mean interval over a SPAN of F5H_SPAN_WINDOWS windows (f5d_poll's, about half a second
 * each), in vblanks x 100 - a span's ends are its only error, one real frame in ~120 (+-0.8 %, 3.3 at x100), where one
 * window alone (~15 frames) is +-7 %. Spans start over at a window without a sample (a pause, a menu, a load).
 *   enter: F5H_LATE_SPANS spans in a row (~8 s) at x4 with a mean of F5H_LATE_X100 (4.04 vblanks, 1 % late: a real
 *          frame in ~25 missed its 4 vblanks) or more. The log's 4.08 is twice that; a game that holds 30 reads
 *          4.00 +- 0.03, so a single span with a hitch in it (a 100 ms stall: +2.5 %) does not step alone.
 *   leave: a TRY back to x4 once the fallback has stood F5H_TRY_WAIT_MS (or the wait after a failed try, if longer) and
 *          its last span holds 30 (F5H_HOLDS_X100, 4.01 vblanks, or less). A try that ends in the fallback again
 *          within F5H_FAIL_MS failed: the next waits F5H_BACKOFF_MS, doubling to F5H_BACKOFF_MAX (F5e's held-try
 *          numbers: 60 s, 2 min .. 16 min); a try that holds F5H_FAIL_MS clears the wait.
 * Only at x4 (at_x4: the dynamic count at n 4, its top 4). The count's own steps go on as before (f5_dyn_step_h), the
 * fallback under them: a step to x3 ends it, and a step back to x4 within F5H_FAIL_MS (an x3 try the game could not
 * hold) takes the fallback up again at once - x4 had already failed there. Fixed X4 (f5_pin_n) never gets here */
#define F5H_SPAN_WINDOWS 8u
#define F5H_LATE_X100 404u
#define F5H_HOLDS_X100 401u
#define F5H_LATE_SPANS 2u
#define F5H_TRY_WAIT_MS 60000ull
#define F5H_FAIL_MS 20000ull
#define F5H_BACKOFF_MS 120000ull
#define F5H_BACKOFF_MAX 960000ull
struct f5_h30
{
    bool on;                       /* the fallback runs now: 30 real + 1 generated, 2 vblanks each */
    uint32_t wins;                 /* windows in the span so far */
    uint64_t span_ns, span_frames; /* the span's time and real frames */
    uint32_t late;                 /* spans in a row at F5H_LATE_X100 or more (at x4, the fallback off) */
    uint32_t last_x100;            /* the last full span's mean real interval, vblanks x 100 (0: none yet) */
    uint64_t t_on_ms;              /* the fallback's start */
    uint64_t t_try_ms;             /* a try back to x4 on trial (0: none) */
    uint64_t backoff_ms;           /* the wait after the last failed try (0: none failed) */
    uint64_t t_left_ms;            /* the count left x4 with the fallback on (0: not so): a quick return resumes it */
    uint32_t enters, tries, fails, resumes;
};
static inline void f5_h30_reset(f5_h30 *s)
{
    *s = f5_h30{};
}
/* the dynamic count switched on again (f5d_poll): its state from scratch (no try, wait or resume carried over), the
 * counts kept for the logs */
static inline void f5_h30_restart(f5_h30 *s)
{
    const uint32_t e = s->enters, t = s->tries, f = s->fails, r = s->resumes;
    f5_h30_reset(s);
    s->enters = e, s->tries = t, s->fails = f, s->resumes = r;
}
static inline void f5_h30_span_clear(f5_h30 *s)
{
    s->wins = 0;
    s->span_ns = s->span_frames = 0;
}
static inline uint64_t f5_h30_ms(uint64_t now_ms)
{
    return now_ms != 0 ? now_ms : 1u;
}
/* one window (f5d_poll). at_x4: the dynamic count runs x4 now (n 4 of n_max 4); false: the fallback is off and nothing
 * is counted. win_ns / frames: the window's length and its real frames (frames 0: no sample). vb_ns: a vblank. Returns
 * on: the fallback runs */
static inline bool f5_h30_step(f5_h30 *s, bool at_x4, uint64_t win_ns, uint64_t frames, uint64_t vb_ns, uint64_t now_ms)
{
    if (s->t_try_ms != 0 && now_ms - s->t_try_ms >= F5H_FAIL_MS)
    {
        s->t_try_ms = 0; /* the try held */
        s->backoff_ms = 0;
    }
    if (!at_x4)
    {
        if (s->on)
            s->t_left_ms = f5_h30_ms(now_ms);
        s->on = false;
        s->late = 0;
        s->t_try_ms = 0; /* a try the count's own step ended: not judged */
        f5_h30_span_clear(s);
        return false;
    }
    if (s->t_left_ms != 0)
    {
        const bool resume = now_ms - s->t_left_ms < F5H_FAIL_MS;
        s->t_left_ms = 0;
        if (resume)
        {
            s->on = true;
            s->t_on_ms = f5_h30_ms(now_ms);
            s->resumes++;
            f5_h30_span_clear(s);
            return true;
        }
    }
    if (frames == 0u || vb_ns == 0u || win_ns == 0u)
    {
        f5_h30_span_clear(s);
        s->late = 0;
        return s->on;
    }
    s->span_ns += win_ns;
    s->span_frames += frames;
    if (++s->wins < F5H_SPAN_WINDOWS)
        return s->on;
    const uint64_t x100 = s->span_ns * 100u / (s->span_frames * vb_ns);
    s->last_x100 = x100 > 99999u ? 99999u : (uint32_t)x100;
    f5_h30_span_clear(s);
    if (!s->on)
    {
        if (x100 < F5H_LATE_X100)
            s->late = 0;
        else if (++s->late >= F5H_LATE_SPANS)
        {
            s->late = 0;
            s->on = true;
            s->t_on_ms = f5_h30_ms(now_ms);
            s->enters++;
            if (s->t_try_ms != 0)
            {
                /* the try did not hold: x4 misses its 30 again */
                s->backoff_ms = s->backoff_ms == 0 ? F5H_BACKOFF_MS
                                : s->backoff_ms * 2u > F5H_BACKOFF_MAX ? F5H_BACKOFF_MAX
                                                                        : s->backoff_ms * 2u;
                s->fails++;
                s->t_try_ms = 0;
            }
        }
        return s->on;
    }
    const uint64_t wait = s->backoff_ms > F5H_TRY_WAIT_MS ? s->backoff_ms : F5H_TRY_WAIT_MS;
    if (x100 <= F5H_HOLDS_X100 && now_ms - s->t_on_ms >= wait)
    {
        s->on = false;
        s->late = 0;
        s->t_try_ms = f5_h30_ms(now_ms);
        s->tries++;
    }
    return s->on;
}
/* the generated frames a real one carries with the fallback on (one), else the count's (n - 1) */
static inline uint32_t f5_h30_gens(bool on, uint32_t n)
{
    return on ? 1u : n - 1u;
}

/* F5d S6: n_max came down while the count ran above it (the x3 cap switched on live, the third generation gone): held
 * to n_max at once - not a step down (no trial, no back-off), the runs toward a step start over. True when n moved */
static inline bool f5_dyn_cap(f5_dyn *s, uint32_t n_max)
{
    if (s->n <= n_max)
        return false;
    s->n = n_max;
    s->up = s->down = 0;
    return true;
}

/* ---- F5d S5 (THIET-KE-F5D-X4.md 6): copy first, flip after ----
 * On the diet store block n writes the outputs and P that present n - 1 reads, so block n's copy flag waits until
 * present n - 1 reads them no more. In F5c that is g_present_done, set after the job's LAST FLIP: with its images one
 * gap apart, an x4 job takes ~28.4 ms, longer than the game's ~24.4 ms of GPU for the next frame, and the GPU stands
 * waiting. Copy first: the job's images (its generated frames in order, then the real one) are copied into free display
 * buffers as early as VideoOut lets the buffers go - by a copier thread, one at a time, in flip order - g_present_copied
 * = n once the last of them is copied, and the present thread flips them at the same gaps as before. The copy flag
 * waits for g_present_copied (loop_label_inline.inc present_released).
 * A buffer is FREE as take_buffer has it: its last flip is older than the flip on screen - neither shown nor queued.
 * Copy first adds RESERVED: copied, or being copied, for an image of this job that is not flipped yet (a reserved
 * buffer's old flips are long gone, so take_buffer's test alone would hand it out again). The buffer asked for next
 * is always take_buffer's own (f4v_next_buf over the same round robin: a buffer a screenshot pins is skipped); one that
 * is not free yet is waited for, never passed over, so the buffers are filled in the order they are flipped. With a
 * pin the ring is 3 buffers and fewer images go ahead. */
#define F5P_BUFS 4u   /* our display buffers */
#define F5P_IMAGES 4u /* a job's images at the most: three generated frames and the real one */

/* copy first runs on the x4 layout by default and elsewhere only with /data/ps5-fg-f5-copyfirst (the A/B on x3);
 * /data/ps5-fg-f5-copyfirst-off turns it off everywhere (the way back, live) */
static inline bool f5p_on(bool x4_layout, bool sw_copyfirst, bool sw_off)
{
    return !sw_off && (x4_layout || sw_copyfirst);
}

/* this present job goes the copy-first way: on, the copier thread up, presented by the present thread (not the worker
 * showing frames itself), with 1..3 generated frames (a real-only job has nothing to copy ahead), and no capture of
 * the frame set or of the UI's real frames running (they read the job's images after each flip: the old path keeps
 * them) */
static inline bool f5p_job_ok(bool on, bool copier_ok, bool present_thread, uint32_t gens, bool capture)
{
    return on && copier_ok && present_thread && gens >= 1u && gens <= F5P_IMAGES - 1u && !capture;
}

/* take_buffer's test: with `pending` flips queued, the one on screen is flip vo_flips - pending - 1; buffer b is free
 * once its last flip (last_b) is older than that. pending < 0: VideoOut's status failed - not free */
static inline bool f5p_free(int64_t last_b, int64_t vo_flips, int64_t pending)
{
    return pending >= 0 && last_b < vo_flips - pending - 1;
}

/* the buffer for the next copy, or -1 (not now). The candidate is take_buffer's (f4v_next_buf over *rr: the pinned
 * buffer, pin 0..3, skipped); it is given only when free and not reserved (bit b of `reserved`). *rr and *skips move
 * only when a buffer is given, so a refused candidate stays the next one asked for */
static inline int f5p_take(uint32_t *rr, int pin, uint64_t *skips, uint32_t reserved, const int64_t last[F5P_BUFS],
                           int64_t vo_flips, int64_t pending)
{
    uint32_t r = *rr;
    uint64_t sk = 0;
    const uint32_t b = f4v_next_buf(&r, pin, &sk);
    if ((reserved >> b) & 1u)
        return -1;
    if (!f5p_free(last[b], vo_flips, pending))
        return -1;
    *rr = r;
    if (skips)
        *skips += sk;
    return (int)b;
}

/* the job's next step. n images; posted: handed to the copier (each into its own reserved buffer); copied: done by the
 * copier (in order: copied <= posted); flipped (flipped <= copied); buf: f5p_take gave a buffer just now */
enum
{
    F5P_POST = 0,  /* hand the next image to the copier, into that buffer */
    F5P_FLIP,      /* flip the next image once its time comes: the first of a block at once (show()'s pace: the even-
                    * pacing grid), each other one gap after the one before */
    F5P_WAIT_BUF,  /* nothing of the job in flight and no buffer free: take_buffer's own wait, a vblank at a time */
    F5P_WAIT_COPY, /* the copier is still on the next image to flip */
    F5P_DONE
};
static inline int f5p_next(uint32_t n, uint32_t posted, uint32_t flipped, uint32_t copied, bool buf)
{
    if (flipped >= n)
        return F5P_DONE;
    if (posted < n && buf)
        return F5P_POST;
    if (flipped < copied)
        return F5P_FLIP;
    if (posted == flipped)
        return F5P_WAIT_BUF;
    return F5P_WAIT_COPY;
}

/* F5P_FLIP's wait (the flip's time, as pace_before_flip has it: due = the previous flip + gap; a flip already late, or a
 * due more than a gap away - a clock step - goes at once). While an image still waits for a buffer (poll) the wait is
 * cut into slices of at most F5P_SLICE_US, so the buffer is taken soon after VideoOut lets it go; the last
 * F5P_TAIL_US are waited as pace_before_flip waits them. Returns the microseconds to sleep now, or 0: wait the rest
 * whole (pace_before_flip) and flip */
#define F5P_SLICE_US 500ull
#define F5P_TAIL_US 1500ull
static inline uint64_t f5p_slice_us(bool poll, bool first, uint64_t left_us, uint64_t gap_us)
{
    if (!poll || first || gap_us == 0u || left_us == 0u || left_us > gap_us || left_us <= F5P_TAIL_US)
        return 0u;
    const uint64_t us = left_us - 1000u; /* wake 1 ms before it is due at the latest (pace_before_flip's own margin) */
    return us < F5P_SLICE_US ? us : F5P_SLICE_US;
}

/* the present thread's wait for the copier (F5P_WAIT_COPY, and the job's start - F5d review): bounded. A copy takes
 * ~4.9 ms. A wait for one copy that has lasted F5P_LATE_US and F5P_LATE_POLLS polls is LATE: counted (the run file's
 * "early blocks:" line) and the first one logged. One that has lasted F5P_DEAD_US and F5P_DEAD_POLLS polls is DEAD: the
 * copier is taken as not running - the job stops waiting and copy first is off for the rest of the session (every job
 * then takes the old path). A time AND a count: a suspended console stops the present thread as well, and its one long
 * sleep is one poll, so a resume is never taken for a starved copier; and the present thread must have been running,
 * polling, while the copier did not copy */
#define F5P_LATE_US 50000ull
#define F5P_LATE_POLLS 200u
#define F5P_DEAD_US 2000000ull
#define F5P_DEAD_POLLS 4000u
enum
{
    F5P_COPY_WAIT = 0, /* keep waiting */
    F5P_COPY_LATE,     /* keep waiting; the wait is counted as late */
    F5P_COPY_DEAD      /* stop waiting: the copier is not running */
};
static inline int f5p_copy_wait(uint64_t waited_us, uint32_t polls)
{
    if (waited_us >= F5P_DEAD_US && polls >= F5P_DEAD_POLLS)
        return F5P_COPY_DEAD;
    if (waited_us >= F5P_LATE_US && polls >= F5P_LATE_POLLS)
        return F5P_COPY_LATE;
    return F5P_COPY_WAIT;
}
