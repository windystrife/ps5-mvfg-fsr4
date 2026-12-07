/* rstat_gpu.h - the overlay's GPU TIME, from two GPU timestamps a frame in the flip's DCB (design
 * onionhen-mod/THIET-KE-STAT-UNIT-GTAVI.md section 3, steps F4 / F5). Plain functions over a second's frames, so a host
 * test runs them (fsr4/tests/rstat_walk_test.cpp).
 *
 * In the flip's DCB of frame N: flush -> E_N -> label N -> the FG block of frame N-1 -> X_N (X only when that block
 * went in; else X_N = E_N). E_N = the GPU finished frame N; X_N = it finished the FG block too.
 *   span_N = E_N - X_(N-1): the GPU's time for frame N (the game's frame with its TAA and the FSR4 block, the FG block
 *            not in it). Exact while the GPU is the limit; an upper bound otherwise (the GPU waits for the CPU inside).
 *   gfg_N  = X_N - E_N: the FG block's GPU time.
 * A timestamp counts only when both ends are there, in order, and less than RS_SPAN_MAX apart - a slot not written
 * this round holds a timestamp 64 frames old, which fails the order.
 * GPU bound (3.3): the label still short of N-1 at the flip hook's entry of frame N, or the worker waited >= 2 ms
 * after the hook returned before frame N's label landed (only when it had to wait at all); never a frame the module's
 * own limiter held. */
#pragma once
#include <stdint.h>
#include <stdio.h>

#define RS_TS_HZ 100000000ull           /* the GPU timestamp clock: 100 MHz (fsr4_f4s.inc) */
#define RS_SPAN_MAX (RS_TS_HZ / 5u)     /* 200 ms */
#define RS_BOUND_WAIT_NS 2000000ull     /* rule 2's 2 ms (assumption A5) */
#define RS_GPU_MIN 4u                   /* frames a second for a number */
#define RS_GPU_FRAMES 64u

struct rs_frame
{
    uint64_t n;         /* the frame (flip) number */
    uint64_t e, x;      /* the timestamps read back (0 = none) */
    uint8_t has_e;      /* E went into its DCB */
    uint8_t has_x;      /* X went in (the FG block did) */
    uint8_t lbl_late;   /* rule 1: the label short of n-1 at the hook's entry */
    uint8_t limited;    /* the module's limiter held this flip */
    uint8_t looked;     /* the worker had to wait for its label */
    uint8_t have_wait;  /* wait_ns known */
    uint64_t wait_ns;   /* label landed - hook returned */
};
struct rs_gpu_out
{
    uint32_t gpu_x100, gfg_x100, gb_pct; /* valid when the matching n_ >= RS_GPU_MIN (gb: n_cls) */
    uint32_t n_span, n_fg, n_cls, n_bound;
    uint32_t n_bad_order, n_too_long; /* spans refused */
    bool gpu_ok, gfg_ok, gb_ok;
};

static inline uint32_t rs_median_u32(uint32_t *v, uint32_t n)
{
    for (uint32_t i = 1; i < n; i++) /* at most RS_GPU_FRAMES values */
    {
        const uint32_t x = v[i];
        uint32_t j = i;
        for (; j > 0 && v[j - 1] > x; j--)
            v[j] = v[j - 1];
        v[j] = x;
    }
    return n ? v[n / 2u] : 0u;
}
static inline uint32_t rs_ticks_x100(uint64_t ticks) /* GPU ticks -> ms x 100 */
{
    if (ticks > RS_SPAN_MAX * 64u)
        ticks = RS_SPAN_MAX * 64u;
    return (uint32_t)((ticks * 100000ull + RS_TS_HZ / 2u) / RS_TS_HZ); /* ms x 100 (ticks / 1000 at 100 MHz) */
}
static inline bool rs_x_ok(const rs_frame *f)
{
    return f->has_x && f->x != 0 && f->has_e && f->e != 0 && f->x > f->e && f->x - f->e < RS_SPAN_MAX;
}
/* where frame f's GPU work ended for the next frame's span: X, or E when it had no FG block */
static inline uint64_t rs_end_of(const rs_frame *f)
{
    if (rs_x_ok(f))
        return f->x;
    return (f->has_e && !f->has_x) ? f->e : 0u; /* an X that went in but reads wrong: no end */
}
static inline bool rs_bound(const rs_frame *f)
{
    return !f->limited && (f->lbl_late || (f->looked && f->have_wait && f->wait_ns >= RS_BOUND_WAIT_NS));
}

/* f[0..nf): consecutive by n where possible, oldest first; f[0] is context only (the frame before the second's) */
static void rs_gpu_second(const rs_frame *f, uint32_t nf, rs_gpu_out *o)
{
    uint32_t span[RS_GPU_FRAMES], fg[RS_GPU_FRAMES];
    *o = rs_gpu_out{};
    for (uint32_t i = 1; i < nf && i <= RS_GPU_FRAMES; i++)
    {
        const rs_frame *const c = &f[i], *const p = &f[i - 1];
        if (p->n + 1u == c->n && c->has_e && c->e != 0)
        {
            const uint64_t start = rs_end_of(p);
            if (start != 0)
            {
                if (c->e <= start)
                    o->n_bad_order++;
                else if (c->e - start >= RS_SPAN_MAX)
                    o->n_too_long++;
                else
                    span[o->n_span++] = rs_ticks_x100(c->e - start);
            }
        }
        if (rs_x_ok(c))
            fg[o->n_fg++] = rs_ticks_x100(c->x - c->e);
        o->n_cls++;
        if (rs_bound(c))
            o->n_bound++;
    }
    o->gpu_ok = o->n_span >= RS_GPU_MIN;
    o->gfg_ok = o->n_fg >= RS_GPU_MIN;
    o->gb_ok = o->n_cls >= RS_GPU_MIN;
    o->gpu_x100 = o->gpu_ok ? rs_median_u32(span, o->n_span) : 0u;
    o->gfg_x100 = o->gfg_ok ? rs_median_u32(fg, o->n_fg) : 0u;
    o->gb_pct = o->gb_ok ? (o->n_bound * 100u + o->n_cls / 2u) / o->n_cls : 0u;
}

/* the status line's keys (design 6.1), with a leading space: "-" for every number not known. prims / papx: "-" when
 * prims_ok is false (no DRAWS sample, or more than half the draws' primitives guessed - the caller's rule). */
struct rs_keys
{
    bool draws_ok, gpu_ok, gfg_ok, gb_ok, prims_ok;
    uint32_t draws, dapx, gpu_x100, gfg_x100, gb_pct, prims, papx;
};
static inline int rs_format_keys(char *out, size_t cap, const rs_keys *k)
{
    char d[24] = "-", da[8] = "-", g[16] = "-", gb[8] = "-", gf[16] = "-", pr[24] = "-", pa[8] = "-";
    if (k->draws_ok)
    {
        snprintf(d, sizeof(d), "%u", k->draws);
        snprintf(da, sizeof(da), "%u", k->dapx > 100u ? 100u : k->dapx);
    }
    if (k->draws_ok && k->prims_ok)
    {
        snprintf(pr, sizeof(pr), "%u", k->prims > 4000000000u ? 4000000000u : k->prims);
        snprintf(pa, sizeof(pa), "%u", k->papx > 100u ? 100u : k->papx);
    }
    if (k->gpu_ok)
        snprintf(g, sizeof(g), "%u", k->gpu_x100);
    if (k->gb_ok)
        snprintf(gb, sizeof(gb), "%u", k->gb_pct > 100u ? 100u : k->gb_pct);
    if (k->gfg_ok)
        snprintf(gf, sizeof(gf), "%u", k->gfg_x100);
    return snprintf(out, cap, " draws=%s dapx=%s prims=%s papx=%s gpu=%s gb=%s gfg=%s", d, da, pr, pa, g, gb, gf);
}
