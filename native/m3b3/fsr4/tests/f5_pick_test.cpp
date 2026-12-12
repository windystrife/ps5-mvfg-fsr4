/* f5_pick_test.cpp - host test of f5_pick.h (F5, THIET-KE-F5-X3-FSR3.md S2 / S4 / S7; F5d, THIET-KE-F5D-X4.md S1 / S2):
 *   bash native/m3b3/fsr4/tests/run_f5_test.sh
 * (1) x3 not asked: f5_tier is F4q's rule to the byte (f4q_diet_decide as it stood at F4z2, copied below), on the
 *     12-10 run's numbers, at every edge and on 200 000 random kernels; (2) x3 asked: X3 exactly when the kernel keeps
 *     80 MiB after FSR4's 1440p reservation and the x3 pool and its largest block holds each - one byte short falls to
 *     the launch's own tier; (3) f5_gens_max / f5_block_gens, every case; (4) f5_dyn_step;
 * F5d: (5) the pool's placing (f5_fg_pool) is f4fg_size's of F5c to the byte for the diet, x3 and ring-3 stores, and a
 *     driver-like table gives the console's own pools (178.0, 232.0) and the note's x4 (254.0, option B); (6) x4 not
 *     asked: f5_tier is F5c's to the byte on 200 000 random kernels (with x3 asked and without); x4 asked: X4 exactly
 *     when it keeps 80 MiB, else what x3 asked would give; X3 / X4 always reserve FSR4's 1440p pairs only;
 *     (7) S4: the generated frames' times - one and two to the bit as F5c's fsr3_record, three 1/4, 2/4, 3/4;
 *     (8) S3: the x4 layout is option B (three pyramids, level 0 shared), its pool on the console table 254.0;
 *     (9) S5: copy first, flip after - f5p_on / f5p_job_ok / f5p_take / f5p_next / f5p_slice_us / f5p_copy_wait (the
 *     present thread's bounded wait for the copier), and a model of
 *     VideoOut (one queued flip shown a vblank), the copier thread and the present thread's loop (cf_present's, on the
 *     same helpers) against the old path (take_buffer, copy, pace, flip, image by image): no buffer is ever written
 *     while on screen, queued or pinned, every image is flipped in order after its copy, g_present_copied comes after
 *     the job's last copy and never after the old path's g_present_done, the flips keep their gaps and come no later
 *     than the old path's; x4 (vblank spacing) and x3 (even pacing) numbers;
 *     (3b) / (4b) S6: f5_gens_max over all 256 combinations (the note's rule; x4 not ready = F5c's; Output 4K one at
 *     the most; the x3 cap two), f5_block_gens, f5_dyn_nmax, f5_dyn_step with n_max 4 (3.60 / 3.40, the dead band,
 *     the trial and back-off), f5_dyn_cap (the x3 cap live);
 *     (10) F5h: x4's fallback (f5_h30_step) on a model of f5d_poll's windows - never for a game that holds 30, on
 *     after two late spans at the run's 34.06 ms, a stall or a gap in the samples is no run, the try back after 60 s,
 *     the back-off 2 .. 16 min, the resume after a failed x3 try. */
#include "../f5_pick.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <vector>

static int g_checks = 0, g_failed = 0;
#define CHECK(c, what)                                                                                                 \
    do                                                                                                                 \
    {                                                                                                                  \
        g_checks++;                                                                                                    \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            g_failed++;                                                                                                \
            printf("FAILED line %d: %s\n", __LINE__, what);                                                            \
        }                                                                                                              \
    } while (0)

static uint64_t g_seed = 0x9e3779b97f4a7c15ull;
static uint64_t rnd(void)
{
    g_seed ^= g_seed << 13;
    g_seed ^= g_seed >> 7;
    g_seed ^= g_seed << 17;
    return g_seed;
}

#define MIB(x) ((uint64_t)((x) * 1048576.0))

/* F4z2's f4q_diet_decide, its decision only (fsr4_f4.inc at 704f045): 0 F4n, 1 BOTH, 2 BOTH (margin 8); *take as there */
static int f4z2_rule(uint64_t sum, uint64_t big, uint64_t all, uint64_t pool, bool off, uint64_t *take)
{
    const uint64_t m8 = 8ull << 20;
    const int64_t keep = (int64_t)sum - (int64_t)all - (int64_t)pool;
    *take = all;
    if (off)
        return 0;
    else if (!pool)
        return 0;
    else if (keep >= (int64_t)(80ull << 20) && big >= all && big >= pool)
        return 1;
    else if (keep + (int64_t)m8 >= (int64_t)(80ull << 20) && all > m8 && big >= all - m8 && big >= pool)
    {
        *take = all - m8;
        return 2;
    }
    return 0;
}

/* F5c's f5_tier (f5_pick.h at 3df6b11), copied: x4 not asked must stay this to the byte */
static int f5c_tier(uint64_t sum, uint64_t big, uint64_t need_all, uint64_t need_1440, uint64_t pool1, uint64_t pool2,
                    bool x3_asked, uint64_t *take)
{
    *take = need_all;
    if (x3_asked && pool2 != 0 && need_1440 != 0)
    {
        const int64_t keep = (int64_t)sum - (int64_t)need_1440 - (int64_t)pool2;
        if (keep >= (int64_t)F5_HEADROOM && big >= need_1440 && big >= pool2)
        {
            *take = need_1440;
            return F5_TIER_X3;
        }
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

/* the F5 tests' calls (x4 not asked): a pool3 that would fit is handed too - it must change nothing */
static int f5_tier3(uint64_t sum, uint64_t big, uint64_t all, uint64_t n1440, uint64_t p1, uint64_t p2, bool x3,
                    uint64_t *take)
{
    return f5_tier(sum, big, all, n1440, p1, p2, p2 / 2u + 1u, x3, false, take);
}

/* F5c's f4fg_size (fsr4_f4.inc at 3df6b11), its placing copied over the same requirements: frames, outputs, MOTION's
 * buffers and dilated image, then the levels, pyramid by pyramid within a level */
static uint64_t f5c_size(const f5_fg_reqs &q, uint64_t gran, bool diet, bool x3, uint64_t *store, uint64_t *motion)
{
    auto align = [](uint64_t v, uint64_t a) { return a > 1u ? (v + a - 1u) / a * a : v; };
    auto place = [&](const f5_req &r, uint64_t *at) { *at = align(*at, r.align > gran ? r.align : gran) + r.size; };
    uint64_t at = 0;
    for (int i = 0; i < (diet ? 1 : 3); i++)
        place(q.frame, &at);
    for (int i = 0; i < (diet && !x3 ? 1 : 2); i++)
        place(q.out, &at);
    const uint64_t s = at;
    place(q.snap, &at);
    place(q.keys, &at);
    place(q.tags, &at);
    place(q.masks, &at);
    place(q.dil, &at);
    for (uint32_t l = 0; l < q.nlvl; l++)
        for (int h = 0; h < (diet && !x3 ? 1 : 2); h++)
            place(q.lvl[l], &at);
    *store = s;
    *motion = at - s;
    return align(at + (4ull << 20), 2ull << 20);
}

/* a driver-like table (64 KiB pages; the 4K images 32 MiB on 2 MiB; level 1 padded to 1024 x 576) that gives the
 * console's own numbers: store 64.0 / 96.0, MOTION 108.1 / 130.1, pool 178.0 (run-f4z2-1210b f4:4) / 232.0
 * (run-f5c-1211a f4:32) - a pyramid 22.0, levels 1..9 6.125 */
static f5_fg_reqs console_reqs(void)
{
    const uint64_t P = 65536u;
    auto pg = [&](uint64_t b) { return f5_req{(b + P - 1u) / P * P, P}; };
    f5_fg_reqs q = {};
    q.frame = f5_req{32ull << 20, 2ull << 20};
    q.out = f5_req{32ull << 20, 2ull << 20};
    const uint64_t rn = 1920ull * 1080ull;
    q.snap = pg(rn * 8u * 3u);
    q.keys = pg(rn * 4u * 2u);
    q.tags = pg(256u * 4u);
    q.masks = pg((size_t)(3840u / 32u) * 2160u * 4u * 2u * 3u + 4096u * 4u * 3u + 120u * 68u * (2u + 3u * 8u) * 4u);
    q.dil = pg(rn * 8u);
    q.nlvl = 10;
    q.lvl[0] = pg(rn * 8u);
    q.lvl[1] = pg(1024ull * 576u * 8u);
    uint32_t w = 960, h = 540;
    for (uint32_t l = 2; l < q.nlvl; l++)
    {
        w = (w + 1u) / 2u, h = (h + 1u) / 2u;
        q.lvl[l] = pg((uint64_t)w * h * 8u);
    }
    return q;
}

/* ---- (9) F5d S5: a model of VideoOut, the copier thread and the present thread ----
 * Time in microseconds. VideoOut: a vblank every vb; at each one the next queued flip goes on screen (flip rate 0, a
 * flip a vblank); pending = the flips queued - what take_buffer's test reads. The copier: one copy at a time, in the
 * order handed over, each its own duration. Our counters as loop_label_inline.inc keeps them (g_vo_flips, g_buf_last,
 * g_rr, the F4v pin). Every vblank checks that the buffer it puts on screen is not reserved (copied or being copied
 * for an image not flipped yet) and is not being written. */
struct p5_req
{
    int b;
    int64_t start, end;
};
struct p5_world
{
    int64_t vb = 8342, next_vb = 0;
    std::deque<int64_t> q;   /* the flips queued (flip numbers) */
    int64_t cur = -1;        /* the flip on screen (-1: none of ours) */
    std::vector<int> flip_buf;
    int64_t vo_flips = 0;
    int64_t last[4] = {-1000, -1000, -1000, -1000};
    uint32_t rr = 0;
    int pin = -1;
    int64_t pin_until = 0;
    uint64_t skips = 0;
    std::vector<p5_req> reqs; /* every copy, in the copier's order */
    size_t live = 0;          /* reqs before this one are over */
    int64_t copier_free = 0;
    uint32_t reserved = 0;
    uint64_t guard_timeouts = 0;
    bool bad = false;
    int on_screen(void) const
    {
        return cur >= 0 ? flip_buf[(size_t)cur] : -1;
    }
    bool queued(int b) const
    {
        for (const int64_t f : q)
            if (flip_buf[(size_t)f] == b)
                return true;
        return false;
    }
    bool writing(int b, int64_t t) const
    {
        for (size_t i = live; i < reqs.size(); i++)
            if (reqs[i].b == b && reqs[i].start <= t && t < reqs[i].end)
                return true;
        return false;
    }
    void advance(int64_t t)
    {
        while (next_vb <= t)
        {
            if (!q.empty())
            {
                cur = q.front();
                q.pop_front();
            }
            while (live < reqs.size() && reqs[live].end <= next_vb)
                live++;
            const int s = on_screen();
            if (s >= 0 && (((reserved >> s) & 1u) || writing(s, next_vb)))
                bad = true; /* scanned out while reserved or written */
            next_vb += vb;
        }
        if (pin >= 0 && pin_until <= t)
            pin = -1;
    }
};
/* take_buffer: the candidate (f4v_next_buf, the pin skipped), then a vblank at a time until it is free, 16 at the most */
static int p5_take_buffer(p5_world &w, int64_t *t)
{
    w.advance(*t);
    const int b = (int)f4v_next_buf(&w.rr, w.pin, &w.skips);
    for (int i = 0; i < 16; i++)
    {
        w.advance(*t);
        if (f5p_free(w.last[b], w.vo_flips, (int64_t)w.q.size()))
            return b;
        *t = w.next_vb; /* sceVideoOutWaitVblank */
    }
    w.advance(*t);
    w.guard_timeouts++;
    return b;
}
/* a copy into b handed over at t (the copier starts it when it is free); b must be off screen, unqueued, unpinned and
 * unreserved right now */
static void p5_post(p5_world &w, int b, int64_t t, int64_t dur)
{
    w.advance(t);
    if (w.on_screen() == b || w.queued(b) || w.pin == b || ((w.reserved >> b) & 1u) || w.writing(b, t))
        w.bad = true;
    const int64_t s = t > w.copier_free ? t : w.copier_free;
    w.reqs.push_back(p5_req{b, s, s + dur});
    w.copier_free = s + dur;
    w.reserved |= 1u << b;
}
static void p5_flip(p5_world &w, int b, int64_t t, bool pins)
{
    w.advance(t);
    w.reserved &= ~(1u << b);
    w.flip_buf.push_back(b);
    w.q.push_back(w.vo_flips);
    w.last[b] = w.vo_flips;
    w.vo_flips++;
    /* F4v: a shot pins the buffer just flipped, for a while (the writer thread lets it go) */
    if (pins && w.pin < 0 && rnd() % 3u == 0u)
    {
        if (((w.reserved >> b) & 1u) || w.writing(b, t))
            w.bad = true;
        w.pin = b;
        w.pin_until = t + 1000 + (int64_t)(rnd() % 40000u);
    }
}
struct p5_out
{
    int64_t end, pub;
    int64_t flip[F5P_IMAGES];
    int64_t copy_end[F5P_IMAGES];
    bool stuck;
};
/* cf_present's loop (loop_label_inline.inc), the same helpers; poll: its usleep(50) while the copier works */
static p5_out p5_cf(p5_world &w, int64_t t, uint32_t n, const int64_t *dur, int64_t gap, int64_t poll, bool pins)
{
    p5_out o = {};
    const size_t base = w.reqs.size();
    uint32_t bufs[F5P_IMAGES] = {}, posted = 0, flipped = 0;
    int64_t prev = -1;
    for (int it = 0; it < 200000; it++)
    {
        w.advance(t);
        int b = -1;
        if (posted < n)
            b = f5p_take(&w.rr, w.pin, &w.skips, w.reserved, w.last, w.vo_flips, (int64_t)w.q.size());
        uint32_t copied = 0;
        while (copied < posted && w.reqs[base + copied].end <= t)
            copied++;
        const int act = f5p_next(n, posted, flipped, copied, b >= 0);
        if (act == F5P_DONE)
        {
            o.end = t;
            return o;
        }
        if (act == F5P_WAIT_BUF)
            b = p5_take_buffer(w, &t);
        if (act == F5P_POST || act == F5P_WAIT_BUF)
        {
            p5_post(w, b, t, dur[posted]);
            o.copy_end[posted] = w.reqs.back().end;
            if (posted + 1u == n)
                o.pub = w.reqs.back().end; /* the copier publishes g_present_copied after this copy */
            bufs[posted++] = (uint32_t)b;
            continue;
        }
        if (act == F5P_WAIT_COPY)
        {
            t += poll;
            continue;
        }
        /* F5P_FLIP: the first at once (vblank spacing: no grid), the others one gap after the one before */
        if (prev >= 0 && gap > 0 && t < prev + gap)
        {
            const uint64_t us = f5p_slice_us(posted < n, false, (uint64_t)(prev + gap - t), (uint64_t)gap);
            if (us != 0u)
            {
                t += (int64_t)us;
                continue;
            }
            t = prev + gap; /* pace_before_flip */
        }
        const uint32_t k = flipped++;
        if (w.reqs[base + k].end > t)
            w.bad = true; /* flipped before its copy was done */
        p5_flip(w, (int)bufs[k], t, pins);
        o.flip[k] = t;
        prev = t;
    }
    o.stuck = true;
    return o;
}
/* the old path (present_now before S5): take_buffer, the copy on the present thread, pace, flip - image by image;
 * g_present_done after the last flip */
static p5_out p5_old(p5_world &w, int64_t t, uint32_t n, const int64_t *dur, int64_t gap, bool pins)
{
    p5_out o = {};
    int64_t prev = -1;
    for (uint32_t k = 0; k < n; k++)
    {
        const int b = p5_take_buffer(w, &t);
        p5_post(w, b, t, dur[k]);
        t = w.reqs.back().end;
        o.copy_end[k] = t;
        if (prev >= 0 && gap > 0 && t < prev + gap)
            t = prev + gap;
        p5_flip(w, b, t, pins);
        o.flip[k] = t;
        prev = t;
    }
    o.end = o.pub = t;
    return o;
}

/* one cadence: n images a job, the flip gap, the real-frame interval, a copy's time. Warmed up on the old path, then
 * the same world twice: one job copy first, one the old way, from the same moment. Returns the job's start ->
 * g_present_copied (copy first) and -> g_present_done (old), averaged, in us; *lateness: the most a copy-first flip
 * came after the old path's */
static void p5_compare(uint32_t n, int64_t gap, int64_t ivl, int64_t copy, int trials, double *cf_avg, double *old_avg,
                       int64_t *lateness, bool *ok)
{
    double cf_sum = 0, old_sum = 0;
    int64_t late = 0;
    bool good = true;
    for (int i = 0; i < trials; i++)
    {
        p5_world w;
        w.next_vb = (int64_t)(rnd() % (uint64_t)w.vb);
        int64_t dur[F5P_IMAGES];
        for (uint32_t k = 0; k < F5P_IMAGES; k++)
            dur[k] = copy + (int64_t)(rnd() % 61u) - 30; /* +-30 us */
        int64_t start = 0;
        const int warm = 3 + (int)(rnd() % 5u);
        for (int j = 0; j < warm; j++)
        {
            const p5_out o = p5_old(w, start, n, dur, gap, false);
            start = (start + ivl > o.end ? start + ivl : o.end);
        }
        p5_world a = w, b = w;
        const int64_t poll = 50 + (int64_t)(rnd() % 101u);
        const p5_out c = p5_cf(a, start, n, dur, gap, poll, false);
        const p5_out d = p5_old(b, start, n, dur, gap, false);
        if (c.stuck || a.bad || b.bad || a.guard_timeouts || b.guard_timeouts)
            good = false;
        if (c.pub > d.pub)
            good = false; /* copied never after the old path's done */
        for (uint32_t k = 0; k < n; k++)
        {
            if (c.copy_end[k] > c.pub)
                good = false; /* published only once every copy is over */
            if (c.flip[k] - d.flip[k] > late)
                late = c.flip[k] - d.flip[k];
            if (k > 0 && gap > 0 && c.flip[k] - c.flip[k - 1] < gap)
                good = false; /* the gaps kept */
        }
        if (c.pub > c.end)
            good = false;
        cf_sum += (double)(c.pub - start);
        old_sum += (double)(d.pub - start);
    }
    *cf_avg = cf_sum / trials;
    *old_avg = old_sum / trials;
    *lateness = late;
    *ok = good;
}

int main(void)
{
    /* the 12-10 run (run-f4z2-1210b): kernel 548.0 MiB free, FSR4 with its 4K pairs 286.0, with its 1440p pairs 168.0,
     * the diet pool 178.0; the x3 pool adds an output (31.7) and the second pyramid (21.1): ~231 */
    const uint64_t K = MIB(548.0), ALL = MIB(286.0), N1440 = MIB(168.0), P1 = MIB(178.0), P2 = MIB(232.0);
    uint64_t take = 0;

    /* (1) not asked: the launch of 12-10 is BOTH, the game keeps 84 */
    CHECK(f5_tier3(K, K, ALL, N1440, P1, P2, false, &take) == F5_TIER_BOTH && take == ALL, "12-10: BOTH");
    CHECK(f5_tier3(K, K, ALL, N1440, P1, 0, false, &take) == F5_TIER_BOTH && take == ALL, "12-10: BOTH without an x3 pool");
    /* 4 MiB + 1 byte less kernel: the margin-8 rung; 12 MiB + 1 less: F4n */
    CHECK(f5_tier3(K - MIB(4.0) - 1, K, ALL, N1440, P1, P2, false, &take) == F5_TIER_BOTH_M8 && take == ALL - F5_M8,
          "BOTH (margin 8)");
    CHECK(f5_tier3(K - MIB(12.0) - 1, K, ALL, N1440, P1, P2, false, &take) == F5_TIER_F4N && take == ALL, "F4n when short");
    CHECK(f5_tier3(K, K, ALL, N1440, 0, P2, false, &take) == F5_TIER_F4N && take == ALL, "F4n: no diet pool");
    CHECK(f5_tier3(K, ALL - 1, ALL, N1440, P1, P2, false, &take) == F5_TIER_BOTH_M8, "the largest block one byte short");
    for (int i = 0; i < 200000; i++)
    {
        const uint64_t sum = rnd() % MIB(700.0), big = rnd() % (sum + 1u);
        const uint64_t all = (rnd() % 4u == 0u) ? rnd() % MIB(20.0) : MIB(200.0) + rnd() % MIB(200.0);
        const uint64_t pool = (rnd() % 16u == 0u) ? 0u : MIB(100.0) + rnd() % MIB(200.0);
        const uint64_t n1440 = rnd() % (all + 1u), pool2 = pool + rnd() % MIB(80.0);
        uint64_t t0 = 0, t1 = 0;
        const int want = f4z2_rule(sum, big, all, pool, false, &t0);
        const int got = f5_tier3(sum, big, all, n1440, pool, pool2, false, &t1);
        if (want != got || t0 != t1)
        {
            CHECK(false, "x3 not asked: f5_tier differs from F4z2's rule");
            printf("  sum %llu big %llu all %llu pool %llu: F4z2 %d take %llu, f5_tier %d take %llu\n",
                   (unsigned long long)sum, (unsigned long long)big, (unsigned long long)all, (unsigned long long)pool,
                   want, (unsigned long long)t0, got, (unsigned long long)t1);
            break;
        }
        g_checks++;
        /* the ring-3 switch (off): the caller hands pool1 = 0 */
        const int want_off = f4z2_rule(sum, big, all, pool, true, &t0);
        const int got_off = f5_tier3(sum, big, all, n1440, 0, 0, false, &t1);
        if (want_off != got_off || t0 != t1)
        {
            CHECK(false, "x3 not asked, pool1 0: differs from F4z2's rule with the ring-3 switch");
            break;
        }
        g_checks++;
    }

    /* (2) asked: 548 - 168 - 232 = 148 kept */
    CHECK(f5_tier3(K, K, ALL, N1440, P1, P2, true, &take) == F5_TIER_X3 && take == N1440, "12-10 numbers: X3");
    CHECK((int64_t)K - (int64_t)N1440 - (int64_t)P2 >= (int64_t)F5_HEADROOM, "X3 keeps 80 MiB for the game");
    {
        /* the edge: the kernel keeps exactly 80 MiB -> X3; one byte less -> what the launch has without x3 */
        const uint64_t edge = N1440 + P2 + F5_HEADROOM;
        CHECK(f5_tier3(edge, edge, ALL, N1440, P1, P2, true, &take) == F5_TIER_X3 && take == N1440, "X3 at the edge");
        uint64_t t_no = 0;
        const int no = f5_tier3(edge - 1, edge - 1, ALL, N1440, P1, P2, false, &t_no);
        CHECK(f5_tier3(edge - 1, edge - 1, ALL, N1440, P1, P2, true, &take) == no && take == t_no,
              "one byte short: the launch's own tier");
        CHECK(no == F5_TIER_F4N, "at that kernel the launch is F4n");
    }
    CHECK(f5_tier3(K, P2 - 1, ALL, N1440, P1, P2, true, &take) != F5_TIER_X3, "the largest block does not hold the x3 pool");
    CHECK(f5_tier3(K, K, ALL, N1440, P1, 0, true, &take) == F5_TIER_BOTH && take == ALL, "the x3 pool refused: BOTH");
    CHECK(f5_tier3(K, K, ALL, 0, P1, P2, true, &take) == F5_TIER_BOTH && take == ALL, "no 1440p pair: BOTH");
    CHECK(f5_tier3(K, K, ALL, N1440, 0, P2, true, &take) == F5_TIER_X3 && take == N1440,
          "X3 does not need the diet pool's size");
    for (int i = 0; i < 200000; i++)
    {
        const uint64_t sum = rnd() % MIB(700.0), big = rnd() % (sum + 1u);
        const uint64_t all = MIB(200.0) + rnd() % MIB(200.0), n1440 = (rnd() % 8u == 0u) ? 0u : rnd() % (all + 1u);
        const uint64_t pool = (rnd() % 16u == 0u) ? 0u : MIB(100.0) + rnd() % MIB(200.0);
        const uint64_t pool2 = (rnd() % 16u == 0u) ? 0u : pool + rnd() % MIB(80.0);
        uint64_t t0 = 0, t1 = 0;
        const int got = f5_tier3(sum, big, all, n1440, pool, pool2, true, &t1);
        const bool fits = pool2 != 0 && n1440 != 0 && sum >= n1440 + pool2 + F5_HEADROOM && big >= n1440 && big >= pool2;
        const int want = fits ? (int)F5_TIER_X3 : f5_tier3(sum, big, all, n1440, pool, pool2, false, &t0);
        if (fits)
            t0 = n1440;
        if (want != got || t0 != t1)
        {
            CHECK(false, "x3 asked: not X3-when-it-fits-else-the-launch's-tier");
            break;
        }
        g_checks++;
        if (got == F5_TIER_X3 && sum - t1 - pool2 < F5_HEADROOM)
        {
            CHECK(false, "X3 with less than 80 MiB left");
            break;
        }
    }

    /* (3) the generated frames a real one may carry. Arguments: fg_on, x3_ready, x4_ready, fsr3_live, mode_40_120,
     * mode_unlock_120, out_4k, x3cap (F5d S6 added x4_ready, out_4k, x3cap: false here is F5c's case) */
    CHECK(f5_gens_max(false, true, false, true, true, false, false, false) == 0u, "no Frame gen: none");
    CHECK(f5_gens_max(false, false, false, false, false, true, false, false) == 0u, "no Frame gen: none (any mode)");
    CHECK(f5_gens_max(true, true, false, true, true, false, false, false) == 2u, "x3 + FSR3 in 40->120: two");
    CHECK(f5_gens_max(true, true, false, false, true, false, false, false) == 0u,
          "x3 + MOTION in 40->120: none (as before F5)");
    CHECK(f5_gens_max(true, false, false, true, true, false, false, false) == 0u, "no x3 in 40->120: none (as before F5)");
    CHECK(f5_gens_max(true, false, false, false, true, false, false, false) == 0u, "no x3, MOTION, 40->120: none");
    CHECK(f5_gens_max(true, true, false, true, false, false, false, false) == 1u, "x3 in another mode: one");
    CHECK(f5_gens_max(true, false, false, false, false, false, false, false) == 1u, "x2 in another mode: one");
    CHECK(f5_gens_max(true, true, false, true, false, true, false, false) == 2u,
          "F5c: x3 + FSR3 in UNLOCK 120HZ: up to two (dynamic)");
    CHECK(f5_gens_max(true, true, false, false, false, true, false, false) == 1u, "F5c: x3 + MOTION in UNLOCK 120HZ: one");
    CHECK(f5_gens_max(true, false, false, true, false, true, false, false) == 1u,
          "F5c: no x3 in UNLOCK 120HZ: one (as before)");
    CHECK(f5_block_gens(2u, true, false) == 2u, "FSR3's live block keeps two");
    CHECK(f5_block_gens(2u, false, false) == 1u, "MOTION's block: one");
    CHECK(f5_block_gens(1u, false, false) == 1u && f5_block_gens(1u, true, false) == 1u, "one stays one");
    CHECK(f5_block_gens(0u, false, false) == 0u && f5_block_gens(0u, true, false) == 0u, "none stays none");

    /* (3b) F5d S6: three generated frames - x4 in UNLOCK 120HZ only, Output 1440P only, the x3 cap */
    {
        CHECK(f5_gens_max(true, true, true, true, false, true, false, false) == 3u,
              "x4 + FSR3 in UNLOCK 120HZ: up to three (dynamic x2 / x3 / x4)");
        CHECK(f5_gens_max(true, true, true, true, false, true, false, true) == 2u,
              "x4 + FSR3 in UNLOCK 120HZ with /data/ps5-fg-x3cap: two");
        CHECK(f5_gens_max(true, true, true, true, true, false, false, false) == 2u, "x4 + FSR3 in 40->120: two (x3, fixed)");
        CHECK(f5_gens_max(true, true, true, false, false, true, false, false) == 1u, "x4 + MOTION in UNLOCK 120HZ: one");
        CHECK(f5_gens_max(true, true, true, false, true, false, false, false) == 0u, "x4 + MOTION in 40->120: none");
        CHECK(f5_gens_max(true, true, true, true, false, false, false, false) == 1u, "x4 in another mode: one");
        CHECK(f5_gens_max(true, true, true, true, false, true, true, false) == 1u, "Output 4K in UNLOCK 120HZ: x2 only");
        CHECK(f5_gens_max(true, true, true, true, true, false, true, false) == 0u, "Output 4K in 40->120: none");
        CHECK(f5_gens_max(false, true, true, true, false, true, false, false) == 0u, "x4 without Frame gen: none");
        /* F5c's f5_gens_max (f5_pick.h at 3df6b11), copied */
        auto f5c = [](bool fg_on, bool x3_ready, bool fsr3_live, bool mode_40_120, bool mode_unlock_120) -> uint32_t {
            if (!fg_on)
                return 0u;
            if (mode_40_120)
                return x3_ready && fsr3_live ? 2u : 0u;
            if (mode_unlock_120)
                return x3_ready && fsr3_live ? 2u : 1u;
            return 1u;
        };
        /* every combination of the eight */
        bool f5c_same = true, cap4k = true, capx3 = true, three = true, range = true, m40 = true, nmax = true;
        bool spec = true;
        int combos = 0;
        for (uint32_t m = 0; m < 256u; m++, combos++)
        {
            const bool fg = m & 1u, x3r = m & 2u, x4r = m & 4u, live = m & 8u, m40_ = m & 16u, mul = m & 32u,
                       o4k = m & 64u, cap = m & 128u;
            const uint32_t g = f5_gens_max(fg, x3r, x4r, live, m40_, mul, o4k, cap);
            /* the rule as the note writes it (THIET-KE-F5D-X4.md 2 and 7) */
            const uint32_t want = !fg                       ? 0u
                                  : m40_                    ? (x3r && live && !o4k ? 2u : 0u)
                                  : mul && x3r && live && !o4k ? (x4r && !cap ? 3u : 2u)
                                                            : 1u;
            if (g != want)
                spec = false;
            if (!x4r && !o4k && g != f5c(fg, x3r, live, m40_, mul))
                f5c_same = false; /* x4 not there: F5c's rule, whatever the x3 cap */
            if (o4k && g > 1u)
                cap4k = false;
            if (cap && g > 2u)
                capx3 = false;
            if (g == 3u && !(fg && x3r && x4r && live && !m40_ && mul && !o4k && !cap))
                three = false;
            if (g > 3u)
                range = false;
            if (m40_ && g == 3u)
                m40 = false;
            if (f5_dyn_nmax(g) != (g == 3u ? 4u : 3u))
                nmax = false;
        }
        CHECK(combos == 256, "f5_gens_max: 256 combinations");
        CHECK(spec, "f5_gens_max: every combination as the note's rule");
        CHECK(f5c_same, "f5_gens_max: x4 not ready (Output 1440P) = F5c's to the value, x3 cap or not");
        CHECK(cap4k, "f5_gens_max: Output 4K - one at the most, every combination");
        CHECK(capx3, "f5_gens_max: /data/ps5-fg-x3cap - two at the most, every combination");
        CHECK(three, "f5_gens_max: three only on x4 + FSR3 in UNLOCK 120HZ at 1440P without the cap");
        CHECK(range && m40, "f5_gens_max: never over three; 40->120 never three");
        CHECK(nmax, "f5_dyn_nmax: n_max 4 exactly when three may be carried, else 3");
        CHECK(f5_dyn_nmax(0u) == 3u && f5_dyn_nmax(1u) == 3u && f5_dyn_nmax(2u) == 3u && f5_dyn_nmax(3u) == 4u,
              "f5_dyn_nmax: 0 / 1 / 2 -> 3 (F5c), 3 -> 4");
        /* the block's count: three only with FSR3's third generation; up to two F5c's to the value */
        CHECK(f5_block_gens(3u, true, true) == 3u, "x4: FSR3's live block with its third generation keeps three");
        CHECK(f5_block_gens(3u, true, false) == 2u, "x4 store, no third generation: two (the outputs FSR3 writes)");
        CHECK(f5_block_gens(3u, false, true) == 1u && f5_block_gens(3u, false, false) == 1u, "MOTION's block: one");
        bool blk = true;
        for (uint32_t gens = 0; gens <= 2u; gens++)
            for (int k = 0; k < 4; k++)
            {
                const bool live = k & 1, x4r = k & 2;
                const uint32_t f5c_b = gens > 1u && !live ? 1u : gens; /* F5c's f5_block_gens, copied */
                if (f5_block_gens(gens, live, x4r) != f5c_b)
                    blk = false;
            }
        CHECK(blk, "f5_block_gens: 0..2 = F5c's to the value, x4 ready or not");
    }

    /* (4) F5c: the dynamic count. Windows of half a second: t advances 500 ms a step */
    {
        f5_dyn d;
        uint64_t t = 1000;
        auto run = [&](uint32_t w, int windows, uint32_t n_max) {
            uint32_t n = d.n;
            for (int i = 0; i < windows; i++, t += 500)
                n = f5_dyn_step(&d, w, 2u, n_max, t);
            return n;
        };
        f5_dyn_reset(&d, 2u);
        CHECK(run(200, 20, 3u) == 2u, "dyn: 60 fps stays x2");
        CHECK(run(259, 20, 3u) == 2u, "dyn: 2.59 vblanks (46.3 fps) stays x2");
        CHECK(run(260, 1, 3u) == 2u, "dyn: one window at 2.60 is not enough");
        CHECK(run(260, 1, 3u) == 3u, "dyn: the second window at 2.60 (46.1 fps) steps to x3");
        CHECK(d.ups == 1u && d.fails == 0u, "dyn: one step up, no failed try");
        CHECK(run(300, 20, 3u) == 3u, "dyn: held at 40 by the limiter, nothing to spare: x3");
        CHECK(run(360, 20, 3u) == 3u, "dyn: 33 fps with x3 the most: x3");
        CHECK(run(241, 20, 3u) == 3u, "dyn: 2.41 vblanks of its own (49.8 fps) stays x3 (the dead band)");
        CHECK(run(240, 3, 3u) == 3u, "dyn: three windows at 2.40 are not enough");
        CHECK(run(240, 1, 3u) == 2u, "dyn: the fourth window at 2.40 (50 fps) steps to x2");
        /* the step down holds: 10 s later it is no longer on trial */
        CHECK(run(230, 22, 3u) == 2u && d.t_down_ms == 0u && d.backoff_ms == 0u, "dyn: a step down that held");
        /* a pause, a menu: no sample, nothing moves, the runs start over */
        (void)run(270, 1, 3u);
        CHECK(run(0, 5, 3u) == 2u && d.up == 0u, "dyn: windows without a sample change nothing");
        CHECK(run(270, 1, 3u) == 2u, "dyn: ...and the run before them does not count");
        CHECK(run(270, 1, 3u) == 3u, "dyn: x3 again");
        /* a failed try: down on the CPU's slack, the GPU no faster -> back up within 10 s -> 15 s without a step down */
        CHECK(run(220, 4, 3u) == 2u, "dyn: down (the limiter held it 0.8 vblank)");
        CHECK(run(275, 2, 3u) == 3u && d.fails == 1u && d.backoff_ms == F5_DYN_BACKOFF_MS, "dyn: taken back: a failed try");
        CHECK(run(220, 26, 3u) == 3u, "dyn: no step down for 15 s after a failed try (13 s here)");
        CHECK(run(220, 8, 3u) == 2u, "dyn: then it may try again");
        CHECK(run(275, 2, 3u) == 3u && d.fails == 2u && d.backoff_ms == 2u * F5_DYN_BACKOFF_MS,
              "dyn: the second failure doubles the wait");
        for (int i = 0; i < 8; i++)
        {
            for (int g = 0; d.n == 3u && g < 2000; g++)
                (void)run(220, 1, 3u); /* until the wait is over and it steps down */
            (void)run(275, 2, 3u);     /* ...and fails again */
        }
        CHECK(d.backoff_ms == F5_DYN_BACKOFF_MAX && d.fails == 10u, "dyn: the wait doubles to its cap and stays there");
        /* never outside its range, whatever comes in; and n_max 4 (a third output) steps on at 3.60 */
        f5_dyn_reset(&d, 2u);
        CHECK(run(900, 50, 3u) == 3u, "dyn: a very slow game stops at n_max");
        CHECK(run(100, 50, 3u) == 2u, "dyn: a very fast one at n_min");
        f5_dyn_reset(&d, 2u);
        CHECK(run(400, 2, 4u) == 3u && run(400, 2, 4u) == 4u, "dyn: 30 fps with a third output: x2 -> x3 -> x4, a step at a time");
        CHECK(run(341, 20, 4u) == 4u && run(340, 4, 4u) == 3u, "dyn: x4 -> x3 at 3.40 vblanks (35.3 fps)");
        uint32_t r = 12345u;
        f5_dyn_reset(&d, 7u);
        bool in_range = true;
        for (int i = 0; i < 200000; i++, t += 500)
        {
            r = r * 1664525u + 1013904223u;
            const uint32_t before = d.n < 2u ? 2u : d.n > 3u ? 3u : d.n;
            const uint32_t n = f5_dyn_step(&d, (r >> 8) % 700u, 2u, 3u, t);
            if (n < 2u || n > 3u || (n > before ? n - before : before - n) > 1u)
                in_range = false;
        }
        CHECK(in_range, "dyn: 200000 random windows: always 2 or 3, a step at a time");
    }

    /* (4b) F5d S6: the dynamic count with n_max 4 (the x4 layout, FSR3's third generation): x3 -> x4 at 3.60 vblanks
     * (33.3 fps at 120 Hz), x4 -> x3 at 3.40 (35.3 fps), the dead band between, the same trial and back-off */
    {
        f5_dyn d;
        uint64_t t = 1000;
        auto run = [&](uint32_t w, int windows, uint32_t n_max) {
            uint32_t n = d.n;
            for (int i = 0; i < windows; i++, t += 500)
                n = f5_dyn_step(&d, w, 2u, n_max, t);
            return n;
        };
        f5_dyn_reset(&d, 3u);
        CHECK(run(359, 20, 4u) == 3u, "dyn4: 3.59 vblanks (33.4 fps) stays x3");
        CHECK(run(360, 1, 4u) == 3u, "dyn4: one window at 3.60 is not enough");
        CHECK(run(359, 1, 4u) == 3u && d.up == 0u, "dyn4: a window under 3.60 starts the run over");
        CHECK(run(360, 1, 4u) == 3u, "dyn4: ...so one more at 3.60 is again not enough");
        CHECK(run(360, 1, 4u) == 4u, "dyn4: the second window in a row at 3.60 (33.3 fps) steps to x4");
        CHECK(d.ups == 1u && d.downs == 0u && d.fails == 0u, "dyn4: one step up, no failed try");
        CHECK(run(400, 20, 4u) == 4u, "dyn4: held at 30 by the limiter: x4");
        CHECK(run(900, 20, 4u) == 4u && d.n == 4u, "dyn4: a very slow game stops at x4");
        CHECK(run(341, 20, 4u) == 4u, "dyn4: 3.41 vblanks (35.2 fps) stays x4 (the dead band)");
        CHECK(run(359, 20, 4u) == 4u, "dyn4: 3.59 stays x4 (the dead band)");
        CHECK(run(340, 3, 4u) == 4u, "dyn4: three windows at 3.40 are not enough");
        CHECK(run(345, 1, 4u) == 4u && d.down == 0u, "dyn4: a window in the dead band starts the run over");
        CHECK(run(340, 3, 4u) == 4u, "dyn4: ...three more at 3.40 are again not enough");
        CHECK(run(340, 1, 4u) == 3u, "dyn4: the fourth window in a row at 3.40 (35.3 fps) steps to x3");
        CHECK(d.downs == 1u && d.t_down_ms != 0u, "dyn4: the step down is on trial");
        /* the step down holds: 10 s later it is no longer on trial; x3 keeps F5c's band (2.40 .. 3.60) */
        CHECK(run(300, 22, 4u) == 3u && d.t_down_ms == 0u && d.backoff_ms == 0u, "dyn4: a step down that held");
        CHECK(run(241, 20, 4u) == 3u && run(359, 20, 4u) == 3u, "dyn4: x3 between 2.41 and 3.59");
        CHECK(run(240, 4, 4u) == 2u, "dyn4: x3 -> x2 at 2.40 as with n_max 3");
        CHECK(run(250, 22, 4u) == 2u && d.t_down_ms == 0u, "dyn4: x2 held (2.50) - off trial");
        CHECK(run(400, 2, 4u) == 3u && run(400, 2, 4u) == 4u && d.fails == 0u, "dyn4: x2 -> x3 -> x4, a step at a time");
        /* a failed try: down to x3, the GPU no faster -> back to x4 within 10 s -> 15 s without a step down, doubling */
        CHECK(run(330, 4, 4u) == 3u, "dyn4: down (3.30)");
        CHECK(run(370, 2, 4u) == 4u && d.fails == 1u && d.backoff_ms == F5_DYN_BACKOFF_MS,
              "dyn4: taken back within 10 s: a failed try, 15 s");
        CHECK(run(330, 26, 4u) == 4u, "dyn4: no step down for 15 s after a failed try (13 s here)");
        CHECK(run(330, 8, 4u) == 3u, "dyn4: then it may try again");
        CHECK(run(370, 2, 4u) == 4u && d.fails == 2u && d.backoff_ms == 2u * F5_DYN_BACKOFF_MS,
              "dyn4: the second failure doubles the wait (30 s)");
        for (int i = 0; i < 8; i++)
        {
            for (int g = 0; d.n == 4u && g < 2000; g++)
                (void)run(330, 1, 4u);
            (void)run(370, 2, 4u);
        }
        CHECK(d.backoff_ms == F5_DYN_BACKOFF_MAX && d.fails == 10u, "dyn4: the wait doubles to its cap (240 s) and stays");
        /* n_max 3 (the x3 layout, no third generation): never x4, whatever the game does */
        f5_dyn_reset(&d, 3u);
        CHECK(run(400, 50, 3u) == 3u && run(900, 50, 3u) == 3u && d.ups == 0u, "dyn: n_max 3 never steps to x4");
        /* the x3 cap switched on live while x4 runs: held to x3 at once (f5_dyn_cap) - not a step down: no trial, no
         * back-off, the counters as they were; the runs start over */
        f5_dyn_reset(&d, 2u);
        (void)run(400, 4, 4u);
        CHECK(d.n == 4u, "cap: x4 runs");
        (void)run(400, 1, 4u);
        const f5_dyn before = d;
        CHECK(f5_dyn_cap(&d, 3u) && d.n == 3u, "cap: x4 -> x3 at once");
        CHECK(d.up == 0u && d.down == 0u && d.downs == before.downs && d.fails == before.fails &&
                  d.t_down_ms == before.t_down_ms && d.block_until_ms == before.block_until_ms &&
                  d.backoff_ms == before.backoff_ms,
              "cap: not a step down - no trial, no back-off, the counts unchanged");
        CHECK(!f5_dyn_cap(&d, 3u) && d.n == 3u, "cap: at the top already: nothing moves");
        CHECK(run(400, 20, 3u) == 3u, "cap: x3 with the cap on, however slow");
        /* the cap off again: n_max 4, x4 after two windows at 3.60 or more - not a failed try (no step down on trial) */
        CHECK(run(400, 2, 4u) == 4u && d.fails == before.fails, "cap off: x4 again, no failure counted");
        CHECK(!f5_dyn_cap(&d, 4u), "cap: n_max 4 never moves x4");
        /* 200 000 random windows, n_max 4 and now and then 3 (the cap switched): always 2..n_max, a step at a time
         * (or the cap's own move down to 3) */
        uint32_t r = 777u;
        f5_dyn_reset(&d, 2u);
        bool ok = true;
        for (int i = 0; i < 200000; i++, t += 500)
        {
            r = r * 1664525u + 1013904223u;
            const uint32_t n_max = (r >> 28) == 0u ? 3u : 4u;
            const uint32_t was = d.n;
            const bool capped = f5_dyn_cap(&d, n_max);
            if (capped && (was != 4u || d.n != 3u))
                ok = false;
            const uint32_t before_step = d.n;
            const uint32_t n = f5_dyn_step(&d, (r >> 8) % 800u, 2u, n_max, t);
            if (n < 2u || n > n_max || (n > before_step ? n - before_step : before_step - n) > 1u)
                ok = false;
        }
        CHECK(ok, "dyn4: 200000 random windows: always 2..n_max, a step at a time");
    }

    /* (4c) F5e (run-f5d-1211a): held windows. Never held, f5_dyn_step_h is F5d's f5_dyn_step to the letter (a copy
     * of it below); a held window may only try a step down after the count stood F5_DYN_HELD_WAIT_MS, a failed try
     * waits 120 s, doubling to 960 s; an unheld window steps down as before */
    {
        struct old_dyn
        {
            uint32_t n, up, down;
            uint64_t t_down_ms, block_until_ms, backoff_ms;
            uint32_t ups, downs, fails;
        };
        auto old_step = [](old_dyn *s, uint32_t w_x100, uint32_t n_min, uint32_t n_max, uint64_t now_ms) -> uint32_t {
            if (s->n < n_min)
                s->n = n_min;
            if (s->n > n_max)
                s->n = n_max;
            if (s->t_down_ms != 0 && now_ms - s->t_down_ms >= F5_DYN_FAIL_MS)
            {
                s->t_down_ms = 0;
                s->backoff_ms = 0;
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
                        s->backoff_ms = s->backoff_ms == 0 ? F5_DYN_BACKOFF_MS
                                        : s->backoff_ms * 2u > F5_DYN_BACKOFF_MAX ? F5_DYN_BACKOFF_MAX : s->backoff_ms * 2u;
                        s->block_until_ms = now_ms + s->backoff_ms;
                        s->t_down_ms = 0;
                        s->fails++;
                    }
                    s->n++;
                    s->ups++;
                }
            }
            else if (s->n > n_min && w_x100 <= (s->n - 1u) * 100u + F5_DYN_DOWN_X100)
            {
                s->up = 0;
                if (now_ms < s->block_until_ms)
                    s->down = 0;
                else if (++s->down >= F5_DYN_DOWN_WINDOWS)
                {
                    s->down = 0;
                    s->n--;
                    s->t_down_ms = now_ms != 0 ? now_ms : 1u;
                    s->downs++;
                }
            }
            else
                s->up = s->down = 0;
            return s->n;
        };
        f5_dyn d;
        old_dyn o = {};
        f5_dyn_reset(&d, 2u);
        o.n = 2u;
        uint32_t r = 4242u;
        uint64_t t = 0; /* from 0: the first window's time is the count's "last change" */
        bool same = true;
        for (int i = 0; i < 200000; i++, t += 500)
        {
            r = r * 1664525u + 1013904223u;
            const uint32_t n_max = (r >> 28) < 3u ? 3u : 4u, w = (r >> 8) % 800u;
            const uint32_t a = f5_dyn_step_h(&d, w, false, 2u, n_max, t), b = old_step(&o, w, 2u, n_max, t);
            if (a != b || d.up != o.up || d.down != o.down || d.t_down_ms != o.t_down_ms ||
                d.block_until_ms != o.block_until_ms || d.backoff_ms != o.backoff_ms || d.ups != o.ups ||
                d.downs != o.downs || d.fails != o.fails || d.held_backoff_ms != 0 || d.held_try)
                same = false;
        }
        CHECK(same, "held: never held, 200000 random windows give F5d's f5_dyn_step, state and all");

        CHECK(f5_dyn_held(800000000ull, 100000000ull) && !f5_dyn_held(800000000ull, 99999999ull) &&
                  !f5_dyn_held(0, 0) && !f5_dyn_held(500000000ull, 0),
              "held: a window is held from an eighth of it on");

        /* the console's run: x3 -> x4 at 3.62 vblanks, then the 30 fps limiter holds the game and the sample reads
         * 0.89 vblanks, window after window */
        f5_dyn_reset(&d, 3u);
        t = 1000000;
        auto runh = [&](uint32_t w, bool held, int windows) {
            uint32_t n = d.n;
            for (int i = 0; i < windows; i++, t += 500)
                n = f5_dyn_step_h(&d, w, held, 2u, 4u, t);
            return n;
        };
        CHECK(runh(362, false, 2) == 4u, "held: x3 -> x4 at 3.62 vblanks, unheld, as before");
        const uint64_t t_up = t - 500;
        CHECK(runh(89, true, 118) == 4u && d.downs == 0u, "held: 59 s of held windows at x4: no step down");
        const uint32_t n_try = runh(89, true, 6);
        CHECK(n_try == 3u && d.downs == 1u && d.held_try && t - 500 - t_up >= F5_DYN_HELD_WAIT_MS &&
                  t - 500 - t_up < F5_DYN_HELD_WAIT_MS + 3000u,
              "held: the try comes once x4 stood 60 s (four windows running)");
        CHECK(runh(361, false, 2) == 4u && d.fails == 1u && d.held_backoff_ms == F5_DYN_HELD_BACKOFF_MS &&
                  d.backoff_ms == 0 && d.block_until_ms == 0,
              "held: the try failed (3.61 vblanks at x3): back to x4, 120 s before the next, F5c's back-off untouched");
        CHECK(runh(89, true, 238) == 4u && d.downs == 1u, "held: 119 s more of held windows: still x4");
        CHECK(runh(89, true, 6) == 3u && d.downs == 2u, "held: the second try after 120 s");
        for (int k = 0; k < 6; k++)
        {
            (void)runh(361, false, 2); /* fails again: x4 */
            for (int i = 0; i < 2200 && d.n == 4u; i++)
                (void)runh(89, true, 1); /* held at x4 until the next try (1100 s at the most) */
        }
        CHECK(d.n == 3u && d.held_try, "held: a try still comes at the longest wait");
        (void)runh(361, false, 2);
        CHECK(d.held_backoff_ms == F5_DYN_HELD_BACKOFF_MAX, "held: the wait doubles to 960 s and stays there");
        /* a try that holds: x3 stands 10 s in the dead band -> the wait is cleared */
        f5_dyn_reset(&d, 4u);
        d.held_backoff_ms = F5_DYN_HELD_BACKOFF_MS;
        (void)runh(89, true, 1);
        (void)runh(89, true, 250);
        CHECK(d.n == 3u && d.held_try, "held: a try after the 120 s wait");
        CHECK(runh(330, false, 22) == 3u && d.held_backoff_ms == 0 && !d.held_try && d.fails == 0u,
              "held: the try held 10 s at x3: the wait is cleared");
        /* an unheld window steps down as F5d did, at once */
        f5_dyn_reset(&d, 3u);
        (void)runh(362, false, 2);
        CHECK(runh(340, false, 4) == 3u && !d.held_try, "held: an unheld 3.40 vblanks at x4 steps down after four windows");
        /* held windows never step up, and one without a sample changes nothing */
        f5_dyn_reset(&d, 3u);
        (void)runh(362, false, 2);
        (void)runh(89, true, 130);
        const uint32_t dn = d.down;
        (void)f5_dyn_step_h(&d, 0u, true, 2u, 4u, t);
        CHECK(d.n == 3u || d.n == 4u, "held: in range");
        CHECK(d.down == 0u || dn == 0u, "held: a window without a sample starts the run over");
        r = 777u;
        f5_dyn_reset(&d, 2u);
        bool okr = true;
        for (int i = 0; i < 200000; i++, t += 500)
        {
            r = r * 1664525u + 1013904223u;
            const uint32_t before = d.n < 2u ? 2u : d.n > 4u ? 4u : d.n;
            const uint32_t n = f5_dyn_step_h(&d, (r >> 8) % 800u, (r >> 30) != 0u, 2u, 4u, t);
            if (n < 2u || n > 4u || (n > before ? n - before : before - n) > 1u)
                okr = false;
        }
        CHECK(okr, "held: 200000 random windows, held or not: always 2..4, a step at a time");
    }

    /* (4d) F5g: the Multiplier row's fixed counts (f5_pin_n) - no switch: 0 (the dynamic count decides, as before);
     * X3 / X4 held to the session's top; x4 wins over x3; never below 3 or above n_max where n_max is f5_dyn_nmax's */
    {
        CHECK(f5_pin_n(false, false, 3u) == 0u && f5_pin_n(false, false, 4u) == 0u, "F5g: no pin switch -> no pin");
        CHECK(f5_pin_n(true, false, 3u) == 3u && f5_pin_n(true, false, 4u) == 3u, "F5g: X3 is x3 on both layouts");
        CHECK(f5_pin_n(false, true, 4u) == 4u, "F5g: X4 is x4 on the x4 layout");
        CHECK(f5_pin_n(false, true, 3u) == 3u, "F5g: X4 on the x3 layout (or under the x3 cap) is x3");
        CHECK(f5_pin_n(true, true, 4u) == 4u && f5_pin_n(true, true, 3u) == 3u, "F5g: both switches: x4 wins");
        for (uint32_t cap = 2u; cap <= 3u; cap++)
            for (int p3 = 0; p3 < 2; p3++)
                for (int p4 = 0; p4 < 2; p4++)
                {
                    const uint32_t nm = f5_dyn_nmax(cap), n = f5_pin_n(p3 != 0, p4 != 0, nm);
                    CHECK(n == 0u ? (!p3 && !p4) : (n >= 3u && n <= nm && n - 1u <= cap),
                          "F5g: every cap / switch mix stays within the cap");
                }
    }
    /* (5) F5d S1: the pool's placing */
    {
        const f5_layout d = f5_fg_layout(true, false, false), x3 = f5_fg_layout(true, true, false);
        const f5_layout r3 = f5_fg_layout(false, false, false), x4 = f5_fg_layout(true, true, true);
        CHECK(d.frames == 1u && d.outs == 1u && d.pyramids == 1u && !d.share_l0, "layout: diet = P + 1 output, 1 pyramid");
        CHECK(x3.frames == 1u && x3.outs == 2u && x3.pyramids == 2u && !x3.share_l0, "layout: x3 = P + 2, 2 pyramids");
        CHECK(r3.frames == 3u && r3.outs == 2u && r3.pyramids == 2u && !r3.share_l0, "layout: F4i ring 3 + 2, 2 pyramids");
        CHECK(f5_fg_layout(false, true, true).frames == 3u && f5_fg_layout(false, true, true).outs == 2u,
              "layout: off the diet store x3 / x4 change nothing");
        CHECK(x4.frames == 1u && x4.outs == 3u && x4.pyramids == F5_X4_PYRAMIDS && x4.share_l0 == F5_X4_SHARE_L0,
              "layout: x4 = P + 3 outputs");
        const f5_fg_reqs q = console_reqs();
        uint64_t s = 0, m = 0;
        const uint64_t pd = f5_fg_pool(&q, 1u, d, 4ull << 20, &s, &m);
        CHECK(pd == MIB(178.0) && s == MIB(64.0) && m == MIB(108.125), "console table: diet pool 178.0 (store 64.0, MOTION 108.1)");
        const uint64_t p3 = f5_fg_pool(&q, 1u, x3, 4ull << 20, &s, &m);
        CHECK(p3 == MIB(232.0) && s == MIB(96.0) && m == MIB(130.125), "console table: x3 pool 232.0 (store 96.0, MOTION 130.1)");
        const uint64_t pB = f5_fg_pool(&q, 1u, f5_layout{1u, 3u, 3u, true}, 4ull << 20, &s, &m);
        CHECK(pB == MIB(254.0) && s == MIB(128.0) && m == MIB(120.375), "console table: x4 option B pool 254.0 (MOTION 120.4)");
        const uint64_t pA = f5_fg_pool(&q, 1u, f5_layout{1u, 3u, 3u, false}, 4ull << 20, &s, &m);
        CHECK(pA == MIB(286.0) && m == MIB(152.125), "console table: x4 option A pool 286.0 (MOTION 152.1)");
        const uint64_t p4 = f5_fg_pool(&q, 1u, f5_layout{1u, 3u, 2u, false}, 4ull << 20, &s, &m);
        CHECK(p4 == MIB(264.0), "console table: x4 store with the x3 pyramids (S2's MOTION, before S3) 264.0");
        /* every random table and granularity: the diet, x3 and ring-3 stores are F5c's to the byte */
        bool same = true;
        for (int i = 0; i < 200000 && same; i++)
        {
            f5_fg_reqs r = {};
            auto rq = [&](uint64_t max) {
                const uint64_t a = 1ull << (rnd() % 23u); /* 1 B .. 4 MiB */
                return f5_req{1u + rnd() % max, a};
            };
            r.frame = rq(MIB(40.0));
            r.out = rq(MIB(40.0));
            r.snap = rq(MIB(60.0));
            r.keys = rq(MIB(20.0));
            r.tags = rq(MIB(0.1));
            r.masks = rq(MIB(8.0));
            r.dil = rq(MIB(20.0));
            r.nlvl = 1u + (uint32_t)(rnd() % F5_FG_LEVELS_MAX);
            for (uint32_t l = 0; l < r.nlvl; l++)
                r.lvl[l] = rq(MIB(20.0));
            const uint64_t grans[3] = {1u, 1024u, 65536u};
            const uint64_t gran = grans[rnd() % 3u];
            const int k = (int)(rnd() % 3u);
            const bool diet = k != 2, x3b = k == 1;
            uint64_t s0 = 0, m0 = 0, s1 = 0, m1 = 0;
            const uint64_t want = f5c_size(r, gran, diet, x3b, &s0, &m0);
            const uint64_t got = f5_fg_pool(&r, gran, f5_fg_layout(diet, x3b, false), 4ull << 20, &s1, &m1);
            same = want == got && s0 == s1 && m0 == m1;
        }
        CHECK(same, "200000 random tables: diet / x3 / ring-3 pools are F5c's f4fg_size to the byte");
        /* sharing level 0 takes exactly (pyramids - 1) level-0 images away */
        const uint64_t a3 = f5_fg_pool(&q, 1u, f5_layout{1u, 3u, 3u, false}, 0u, &s, &m);
        const uint64_t mA = m;
        (void)a3;
        (void)f5_fg_pool(&q, 1u, f5_layout{1u, 3u, 3u, true}, 0u, &s, &m);
        CHECK(mA - m == 2u * q.lvl[0].size, "level 0 shared: two level-0 images fewer");
    }

    /* (6) F5d S2: the x4 tier. The note's section 8: kernel 548.0, FSR4 1440p pairs 168.0, x3 pool 232.0, x4 pool
     * (option B, made from S3 on) 254.0 -> the game keeps 126.0; S2's x4 pool (the x3 pyramids) 264.0 -> 116.0 */
    {
        const uint64_t P4B = MIB(254.0), P4 = MIB(264.0);
        CHECK(f5_tier(K, K, ALL, N1440, P1, P2, P4B, false, true, &take) == F5_TIER_X4 && take == N1440,
              "548 / 168 / 254: X4");
        CHECK((int64_t)K - (int64_t)N1440 - (int64_t)P4B == (int64_t)MIB(126.0), "X4 (option B) keeps 126 for the game");
        CHECK(f5_tier(K, K, ALL, N1440, P1, P2, P4, false, true, &take) == F5_TIER_X4 && take == N1440 &&
                  K - N1440 - P4 >= F5_HEADROOM,
              "548 / 168 / 264: X4, keeps >= 80");
        CHECK(f5_tier(K, K, ALL, N1440, P1, P2, P4B, true, true, &take) == F5_TIER_X4, "x3 and x4 both asked: X4");
        /* 1 MiB short of x4: x3 */
        const uint64_t e4 = N1440 + P4B + F5_HEADROOM;
        CHECK(f5_tier(e4, e4, ALL, N1440, P1, P2, P4B, false, true, &take) == F5_TIER_X4, "x4 at the edge");
        CHECK(f5_tier(e4 - MIB(1.0), e4, ALL, N1440, P1, P2, P4B, false, true, &take) == F5_TIER_X3 && take == N1440,
              "x4 1 MiB short: X3");
        CHECK(f5_tier(e4 - 1, e4, ALL, N1440, P1, P2, P4B, false, true, &take) == F5_TIER_X3, "x4 one byte short: X3");
        CHECK(f5_tier(K, P4B - 1, ALL, N1440, P1, P2, P4B, false, true, &take) == F5_TIER_X3,
              "the largest block does not hold the x4 pool: X3");
        CHECK(f5_tier(K, K, ALL, N1440, P1, P2, 0, false, true, &take) == F5_TIER_X3, "the x4 pool refused: X3");
        /* x3 short too: the launch's own tier, as without either switch */
        const uint64_t e3 = N1440 + P2 + F5_HEADROOM;
        uint64_t t_no = 0;
        const int no = f5_tier(e3 - 1, e3 - 1, ALL, N1440, P1, P2, P4B, false, false, &t_no);
        CHECK(f5_tier(e3 - 1, e3 - 1, ALL, N1440, P1, P2, P4B, false, true, &take) == no && take == t_no,
              "x4 and x3 short: the launch's own tier");
        /* the Output rule: no 1440p pair, no X3 / X4 */
        CHECK(f5_tier(K, K, ALL, 0, P1, P2, P4B, true, true, &take) == F5_TIER_BOTH && take == ALL,
              "no 1440p pair: neither X4 nor X3");
        /* random: x4 not asked = F5c to the byte (x3 asked or not, any pool3); x4 asked = X4 when it fits, else x3
         * asked's result; X3 / X4 reserve the 1440p pairs only and keep 80 */
        bool same = true, fall = true, rule = true;
        for (int i = 0; i < 200000; i++)
        {
            const uint64_t sum = rnd() % MIB(700.0), big = rnd() % (sum + 1u);
            const uint64_t all = (rnd() % 4u == 0u) ? rnd() % MIB(20.0) : MIB(200.0) + rnd() % MIB(200.0);
            const uint64_t n1440 = (rnd() % 8u == 0u) ? 0u : rnd() % (all + 1u);
            const uint64_t pool = (rnd() % 16u == 0u) ? 0u : MIB(100.0) + rnd() % MIB(200.0);
            const uint64_t pool2 = (rnd() % 16u == 0u) ? 0u : pool + rnd() % MIB(80.0);
            const uint64_t pool3 = (rnd() % 16u == 0u) ? 0u : pool2 + rnd() % MIB(60.0);
            const bool x3a = rnd() % 2u == 0u;
            uint64_t t0 = 0, t1 = 0;
            const int want = f5c_tier(sum, big, all, n1440, pool, pool2, x3a, &t0);
            const int got = f5_tier(sum, big, all, n1440, pool, pool2, pool3, x3a, false, &t1);
            if (want != got || t0 != t1)
                same = false;
            const int g4 = f5_tier(sum, big, all, n1440, pool, pool2, pool3, x3a, true, &t1);
            const bool fits4 = pool3 != 0 && n1440 != 0 && sum >= n1440 + pool3 + F5_HEADROOM && big >= n1440 &&
                               big >= pool3;
            const int w4 = fits4 ? (int)F5_TIER_X4 : f5c_tier(sum, big, all, n1440, pool, pool2, true, &t0);
            if (fits4)
                t0 = n1440;
            if (w4 != g4 || t0 != t1)
                fall = false;
            if ((g4 == F5_TIER_X4 || g4 == F5_TIER_X3) &&
                (t1 != n1440 || sum - t1 - (g4 == F5_TIER_X4 ? pool3 : pool2) < F5_HEADROOM))
                rule = false;
            if (got == F5_TIER_X4)
                same = false;
        }
        CHECK(same, "200000 random kernels: x4 not asked = F5c's f5_tier to the byte, never X4");
        CHECK(fall, "200000 random kernels: x4 asked = X4 when it fits, else what x3 asked gives");
        CHECK(rule, "X3 / X4: FSR4's 1440p pairs only (Output held at 1440P), 80 MiB kept");
    }

    /* (7) F5d S4: the generated frames' times (f5_gen_t, fsr3.inc fsr3_record's pc.t for every resolve and the first
     * splat; the FSR3_X4 shaders' own 2.0 / 4.0 and 3.0 / 4.0) */
    {
        /* F5c's fsr3_record, copied: t0 = gens == 2 ? 1/3 : 1/2, t1 = 2/3, pc.t = g == 0 ? t0 : t1 */
        auto f5c_t = [](uint32_t g, uint32_t gens) {
            const float t0 = gens == 2u ? (1.0f / 3.0f) : 0.5f;
            const float t1 = 2.0f / 3.0f;
            return g == 0u ? t0 : t1;
        };
        auto same_bits = [](float a, float b) { return memcmp(&a, &b, sizeof(a)) == 0; };
        bool x2x3 = true;
        for (uint32_t gens = 1; gens <= 2u; gens++)
            for (uint32_t g = 0; g < gens; g++)
                x2x3 = x2x3 && same_bits(f5_gen_t(g, gens), f5c_t(g, gens));
        CHECK(x2x3, "t: one and two generated frames get F5c's floats to the bit");
        CHECK(same_bits(f5_gen_t(0u, 2u), 1.0f / 3.0f) && same_bits(f5_gen_t(1u, 2u), 2.0f / 3.0f),
              "t: two = 1/3, 2/3 (the x3 shaders' 2.0 / 3.0)");
        CHECK(same_bits(f5_gen_t(0u, 1u), 0.5f), "t: one = 1/2");
        CHECK(f5_gen_t(0u, 3u) == 0.25f && f5_gen_t(1u, 3u) == 0.5f && f5_gen_t(2u, 3u) == 0.75f,
              "t: three = 1/4, 2/4, 3/4");
        CHECK(same_bits(f5_gen_t(1u, 3u), (float)(2.0 / 4.0)) && same_bits(f5_gen_t(2u, 3u), (float)(3.0 / 4.0)),
              "t: three = the FSR3_X4 splats' 2.0 / 4.0 and 3.0 / 4.0");
        CHECK(1.0f - f5_gen_t(1u, 3u) == 0.5f && 1.0f - f5_gen_t(2u, 3u) == 0.25f && 1.0f - f5_gen_t(0u, 3u) == 0.75f,
              "t: three - the splats' 1 - t are exact");
        /* every count: (g + 1) / (gens + 1), rising, inside (0, 1), mirrored about 1/2 */
        bool formula = true, rising = true, inside = true, mirror = true;
        for (uint32_t gens = 1; gens <= 3u; gens++)
            for (uint32_t g = 0; g < gens; g++)
            {
                const float t = f5_gen_t(g, gens);
                formula = formula && same_bits(t, (float)(g + 1u) / (float)(gens + 1u));
                rising = rising && (g == 0u || t > f5_gen_t(g - 1u, gens));
                inside = inside && t > 0.0f && t < 1.0f;
                const double m = (double)t + (double)f5_gen_t(gens - 1u - g, gens);
                mirror = mirror && m > 1.0 - 1e-6 && m < 1.0 + 1e-6;
            }
        CHECK(formula, "t: (g + 1) / (gens + 1) for one, two and three");
        CHECK(rising, "t: each generated frame later than the one before");
        CHECK(inside, "t: strictly between the two real frames");
        CHECK(mirror, "t: t_g + t_(gens-1-g) = 1");
        CHECK(f5_gen_t(0u, 0u) == 0.5f && f5_gen_t(0u, 4u) == 0.5f, "t: outside 1..3 - 1/2, as for one");
    }

    /* (8) F5d S3: the x4 layout is option B - three pyramids, level 0 shared - and its pool is the note's 254.0 */
    {
        const f5_layout x4 = f5_fg_layout(true, true, true);
        CHECK(x4.frames == 1u && x4.outs == 3u && x4.pyramids == 3u && x4.share_l0,
              "x4 layout: P + 3 outputs, 3 pyramids, level 0 shared (mvfg.inc mvfg_init makes these)");
        const f5_fg_reqs q = console_reqs();
        uint64_t s = 0, m = 0;
        CHECK(f5_fg_pool(&q, 1u, x4, 4ull << 20, &s, &m) == MIB(254.0) && s == MIB(128.0) && m == MIB(120.375),
              "console table: the x4 store's pool 254.0 (store 128.0, MOTION 120.4) - the game keeps 126 of 548 - 168");
        /* level 0 placed once for the three pyramids, levels 1..9 three times: as many images as mvfg_init makes */
        f5_fg_reqs one = {};
        one.nlvl = q.nlvl;
        for (uint32_t l = 0; l < q.nlvl; l++)
            one.lvl[l] = f5_req{1u, 1u};
        uint64_t s1 = 0, m1 = 0;
        (void)f5_fg_pool(&one, 1u, x4, 0u, &s1, &m1);
        CHECK(m1 == 1u + 3u * (q.nlvl - 1u), "x4: MOTION's images = level 0 once + levels 1..9 three times");
    }

    /* (9) F5d S5: copy first, flip after */
    {
        /* on: the x4 layout by default, elsewhere the switch; the off switch wins */
        bool tab = true;
        for (int m = 0; m < 8; m++)
        {
            const bool x4 = m & 1, sw = m & 2, off = m & 4;
            tab = tab && f5p_on(x4, sw, off) == (!off && (x4 || sw));
        }
        CHECK(tab, "f5p_on: (x4 layout or /data/ps5-fg-f5-copyfirst) and not /data/ps5-fg-f5-copyfirst-off");
        CHECK(!f5p_on(false, false, false), "f5p_on: neither the x4 layout nor the switch - off (F5c)");
        CHECK(!f5p_on(true, false, true) && !f5p_on(false, true, true), "f5p_on: the off switch wins over both");
        /* a job: 1..3 generated frames, the copier and the present thread up, no capture */
        bool job = true;
        for (int m = 0; m < 16; m++)
            for (uint32_t g = 0; g <= 5u; g++)
            {
                const bool on = m & 1, cp = m & 2, pt = m & 4, cap = m & 8;
                job = job && f5p_job_ok(on, cp, pt, g, cap) == (on && cp && pt && !cap && g >= 1u && g <= 3u);
            }
        CHECK(job, "f5p_job_ok: on, copier, present thread, 1..3 generated frames, no capture");

        /* f5p_take: take_buffer's candidate, given only when free and unreserved; nothing moves when refused */
        bool take = true;
        for (int i = 0; i < 200000; i++)
        {
            int64_t last[4];
            const int64_t flips = 4 + (int64_t)(rnd() % 40u);
            for (int k = 0; k < 4; k++)
                last[k] = (rnd() % 5u == 0u) ? -1000 : flips - 1 - (int64_t)(rnd() % 8u);
            const int64_t pending = (rnd() % 10u == 0u) ? -1 : (int64_t)(rnd() % 5u);
            const uint32_t rr0 = (uint32_t)(rnd() % 4u), res = (uint32_t)(rnd() % 16u);
            const int pin = (int)(rnd() % 5u) - 1;
            uint32_t rr = rr0, rr_tb = rr0;
            uint64_t sk = 0, sk_tb = 0;
            const uint32_t cand = f4v_next_buf(&rr_tb, pin, &sk_tb);
            const int b = f5p_take(&rr, pin, &sk, res, last, flips, pending);
            const bool free_now = pending >= 0 && last[cand] < flips - pending - 1;
            if (b >= 0)
                take = take && (uint32_t)b == cand && free_now && !((res >> b) & 1u) && b != pin && rr == rr_tb &&
                       sk == sk_tb;
            else
                take = take && rr == rr0 && sk == 0 && (!free_now || ((res >> cand) & 1u));
        }
        CHECK(take, "f5p_take: take_buffer's candidate when free and unreserved, never the pinned one; refused - "
                    "nothing moves");

        /* f5p_next: every state */
        bool next = true;
        for (uint32_t n = 1; n <= 4u; n++)
            for (uint32_t p = 0; p <= n; p++)
                for (uint32_t c = 0; c <= p; c++)
                    for (uint32_t f = 0; f <= c; f++)
                        for (int buf = 0; buf < 2; buf++)
                        {
                            const int a = f5p_next(n, p, f, c, buf);
                            const int want = f >= n               ? F5P_DONE
                                             : (p < n && buf)     ? F5P_POST
                                             : f < c              ? F5P_FLIP
                                             : p == f             ? F5P_WAIT_BUF
                                                                  : F5P_WAIT_COPY;
                            next = next && a == want;
                            /* never a flip of an image not copied, never a post past the job */
                            next = next && !(a == F5P_FLIP && f >= c) && !(a == F5P_POST && p >= n);
                            /* waiting for a buffer only with nothing in flight (take_buffer's wait cannot stall a flip) */
                            next = next && !(a == F5P_WAIT_BUF && p != f);
                        }
        CHECK(next, "f5p_next: post, flip once copied, take_buffer's wait only with nothing in flight");

        /* f5p_slice_us: never past 1 ms before the flip is due, at most 0.5 ms, none outside the polled wait */
        bool slice = true;
        for (uint64_t gap = 0; gap <= 20000u; gap += 250u)
            for (uint64_t left = 0; left <= 22000u; left += 37u)
                for (int m = 0; m < 4; m++)
                {
                    const bool poll = m & 1, first = m & 2;
                    const uint64_t us = f5p_slice_us(poll, first, left, gap);
                    if (!poll || first || gap == 0u || left > gap || left <= F5P_TAIL_US)
                        slice = slice && us == 0u;
                    else
                        slice = slice && us > 0u && us <= F5P_SLICE_US && left - us >= 1000u;
                }
        CHECK(slice, "f5p_slice_us: slices of 0.5 ms at most, waking 1 ms before the flip is due at the latest");

        /* f5p_copy_wait (review: the present thread's wait for the copier is bounded): late and dead each need the time
         * AND the polls; dead implies late; a normal copy (4.93 ms, at 50 us polls ~100 of them) is never late; a
         * suspend (one poll, seconds) is never late or dead */
        bool cw = true;
        for (uint64_t us = 0; us <= 3000000u; us += 997u)
            for (uint32_t polls = 0; polls <= 6000u; polls += 37u)
            {
                const int s = f5p_copy_wait(us, polls);
                const bool late = us >= F5P_LATE_US && polls >= F5P_LATE_POLLS;
                const bool dead = us >= F5P_DEAD_US && polls >= F5P_DEAD_POLLS;
                cw = cw && s == (dead ? F5P_COPY_DEAD : late ? F5P_COPY_LATE : F5P_COPY_WAIT);
                cw = cw && !(dead && !late);
            }
        CHECK(cw, "f5p_copy_wait: late at 50 ms and 200 polls, dead at 2 s and 4000 polls, both needed");
        CHECK(f5p_copy_wait(4930u, 99u) == F5P_COPY_WAIT && f5p_copy_wait(49999u, 100000u) == F5P_COPY_WAIT,
              "f5p_copy_wait: a copy's own time is never late");
        CHECK(f5p_copy_wait(60000000u, 1u) == F5P_COPY_WAIT && f5p_copy_wait(60000000u, 3999u) == F5P_COPY_LATE,
              "f5p_copy_wait: a suspend (one long poll) is neither late nor dead; dead needs 4000 polls");
        CHECK(f5p_copy_wait(F5P_DEAD_US, F5P_DEAD_POLLS) == F5P_COPY_DEAD &&
                  f5p_copy_wait(F5P_DEAD_US - 1u, 1000000u) == F5P_COPY_LATE,
              "f5p_copy_wait: dead at the edge, one microsecond short is late");

        /* the model, against the old path, from the same moment */
        double cf = 0, old = 0;
        int64_t late = 0;
        bool ok = false;
        const int64_t vb = 8342, spacing = vb - vb / 16; /* pace_gap_ticks: a vblank less 1/16 */
        p5_compare(4u, spacing, 4 * vb, 4930, 2000, &cf, &old, &late, &ok);
        printf("  S5 model x4 (3 generated, vblank spacing, 30 fps): job start -> copied %.2f ms (old path: done %.2f "
               "ms), latest flip vs old +%.2f ms\n",
               cf / 1000.0, old / 1000.0, (double)late / 1000.0);
        CHECK(ok, "x4 model: safe, published after every copy and never after the old path, gaps kept");
        CHECK(cf <= 21000.0 && old >= 27500.0, "x4 model: copied ~19.7 ms (4 copies) where the old path is done ~28.4");
        CHECK(late <= 1000, "x4 model: no flip more than 1 ms after the old path's");
        p5_compare(2u + 1u, 9840, 29520, 4930, 2000, &cf, &old, &late, &ok);
        printf("  S5 model x3 (2 generated, even pacing 9.84 ms, 33.9 fps): job start -> copied %.2f ms (old path: done "
               "%.2f ms), latest flip vs old +%.2f ms\n",
               cf / 1000.0, old / 1000.0, (double)late / 1000.0);
        CHECK(ok, "x3 model: safe, published after every copy and never after the old path, gaps kept");
        CHECK(cf <= 15500.0 && old >= 24000.0, "x3 model: copied ~14.8 ms where the old path is done ~24.6");
        CHECK(late <= 1000, "x3 model: no flip more than 1 ms after the old path's");
        p5_compare(3u, spacing, 3 * vb, 4930, 2000, &cf, &old, &late, &ok);
        CHECK(ok && late <= 1000 && cf < old, "x3 model, 40 -> 120 (vblank spacing): safe, copied before done");
        p5_compare(2u, spacing, 2 * vb, 4930, 2000, &cf, &old, &late, &ok);
        CHECK(ok && late <= 1000 && cf <= old, "x2 model, 60 -> 120: safe, copied no later than done");
        p5_compare(4u, 0, 4 * vb, 4930, 1000, &cf, &old, &late, &ok);
        CHECK(ok && late <= 1000 && cf <= old, "x4 model, flip spacing off: safe, copied no later than done");

        /* random: any count, gap, copy time, poll, start, and the F4v pin - many jobs a world: always safe, every job
         * over, each image flipped after its copy, the copier idle between jobs, no guard timeout */
        bool safe = true, over = true, idle = true, order = true, no_to = true;
        for (int wi = 0; wi < 400; wi++)
        {
            p5_world w;
            w.next_vb = (int64_t)(rnd() % (uint64_t)w.vb);
            const bool pins = rnd() % 2u == 0u;
            int64_t t = 0;
            for (int j = 0; j < 150; j++)
            {
                const uint32_t n = 1u + (uint32_t)(rnd() % 4u);
                const int64_t gaps[4] = {0, spacing, 9840, 2 * vb - vb / 8};
                const int64_t gap = gaps[rnd() % 4u];
                int64_t dur[F5P_IMAGES];
                for (uint32_t k = 0; k < F5P_IMAGES; k++)
                    dur[k] = 2000 + (int64_t)(rnd() % 7001u);
                const int64_t poll = 20 + (int64_t)(rnd() % 300u);
                const bool cfj = rnd() % 4u != 0u; /* now and then a job the old way (copy first switched live) */
                const size_t base = w.reqs.size();
                const p5_out o = cfj ? p5_cf(w, t, n, dur, gap, poll, pins) : p5_old(w, t, n, dur, gap, pins);
                if (o.stuck)
                    over = false;
                for (size_t i = base; i < w.reqs.size(); i++)
                    if (w.reqs[i].end > o.end)
                        idle = false;
                for (uint32_t k = 0; k < n; k++)
                    if (o.flip[k] < o.copy_end[k] || (k > 0 && o.flip[k] < o.flip[k - 1]))
                        order = false;
                if (cfj && o.pub != o.copy_end[n - 1u])
                    order = false;
                if (w.reserved != 0u)
                    idle = false;
                t = o.end + (int64_t)(rnd() % 20000u);
            }
            w.advance(t + 20 * w.vb);
            safe = safe && !w.bad;
            no_to = no_to && w.guard_timeouts == 0u;
        }
        CHECK(safe, "random: no buffer written while on screen, queued, pinned or reserved");
        CHECK(over, "random: every copy-first job ends");
        CHECK(idle, "random: every copy of a job over by its end (the copier idle between jobs), nothing reserved");
        CHECK(order, "random: images flipped in order, each after its copy; copied published after the last copy");
        CHECK(no_to, "random: no guard timeout (a free buffer always comes)");
    }

    /* (10) F5h (run-f6b-1211a): x4's fallback - 30 real + one generated, 2 vblanks each. A model of f5d_poll's windows:
     * real frames at a given interval, a poll every ~500 ms (+-20 ms), the frames in each window counted as g_flip_seq
     * counts them (a window under 8 frames or over 1.5 s is no sample) */
    {
        const uint64_t VB = 8341700ull; /* the run's tracked vblank: 8.3417 ms, 119.88 Hz */
        const double NEED = 4.0 * (double)VB; /* x4's real interval: 33.37 ms */
        struct sim
        {
            f5_h30 s{};
            double clock = 1e11, next = 1e11; /* ns: the last poll, the next real frame */
            uint32_t late_windows = 0;        /* windows whose own mean was 4.04 vblanks or more */
        };
        auto run = [&](sim &m, double sec, auto ivl, bool at_x4) {
            bool on = m.s.on;
            const double end = m.clock + sec * 1e9;
            while (m.clock < end)
            {
                const double pe = m.clock + 500e6 + (double)(rnd() % 40001u) * 1e3 - 20e6;
                uint64_t frames = 0;
                while (m.next <= pe)
                {
                    frames++;
                    m.next += ivl();
                }
                const double win = pe - m.clock;
                const bool sample = frames >= 8u && win <= 1.5e9;
                if (sample && (uint64_t)win * 100u / (frames * VB) >= F5H_LATE_X100)
                    m.late_windows++;
                on = f5_h30_step(&m.s, at_x4, (uint64_t)win, sample ? frames : 0u, VB, (uint64_t)(pe / 1e6));
                m.clock = pe;
            }
            return on;
        };
        auto ms = [&](const sim &m) { return (uint64_t)(m.clock / 1e6); };
        auto at = [](double v) { return [v]() { return v; }; };
        /* a game that holds 30 (the limiter's grid: intervals around 4 vblanks, +-1.5 ms, the mean exact) */
        auto holds = [&]() {
            static double carry = 0.0;
            const double j = (double)(rnd() % 3001u) * 1e3 - 1.5e6;
            const double v = NEED + j - carry;
            carry = j;
            return v;
        };
        {
            sim m;
            CHECK(!run(m, 1200.0, holds, true) && m.s.enters == 0u, "h30: a game holding 30 for 20 min: never");
            CHECK(m.late_windows > 0u, "h30: ... though single windows read 4.04 or more (why spans: +-7 % a window)");
            CHECK(m.s.last_x100 >= 397u && m.s.last_x100 <= 403u, "h30: ... its spans read 4.00 +- 0.03");
        }
        {
            /* the run's x4: 34.06 ms (4.08 vblanks) - on after two spans (16 windows, ~8 s), not before */
            sim m;
            CHECK(!run(m, 7.4, at(34.06e6), true), "h30: 34.06 ms: not after 7.4 s");
            CHECK(run(m, 1.5, at(34.06e6), true) && m.s.enters == 1u, "h30: 34.06 ms: on after two spans (~8 s)");
            CHECK(m.s.last_x100 >= 406u && m.s.last_x100 <= 410u, "h30: ... the span read 4.08 vblanks");
            CHECK(f5_h30_gens(m.s.on, 4u) == 1u && f5_h30_gens(false, 4u) == 3u && f5_h30_gens(false, 3u) == 2u,
                  "h30: one generated frame while on, else the count's");
        }
        {
            /* 2 % late (the run's 4.08): on; exactly 4 vblanks, no jitter, 20 min: never (a span's error is one frame
             * in ~120 either way: 4.00 reads 3.97 .. 4.03, under 4.04) */
            sim a, b;
            CHECK(run(a, 12.0, at(NEED * 1.02), true), "h30: 2 % late: on");
            CHECK(!run(b, 1200.0, at(NEED), true) && b.s.enters == 0u, "h30: exactly 4 vblanks for 20 min: never");
        }
        {
            /* one 100 ms stall in a span that holds 30, again and again 30 s apart: never on (one late span alone) */
            sim m;
            bool any = false;
            for (int i = 0; i < 20; i++)
            {
                int k = 0;
                any = run(m, 1.0, [&]() { return k++ == 10 ? NEED + 100e6 : NEED; }, true) || any;
                any = run(m, 29.0, at(NEED), true) || any;
            }
            CHECK(!any && m.s.enters == 0u, "h30: a 100 ms stall every 30 s: never");
        }
        {
            /* a window without a sample (a menu, a load) starts the run over */
            sim m;
            (void)run(m, 4.2, at(34.06e6), true); /* one late span */
            f5_h30_step(&m.s, true, 500000000ull, 0u, VB, ms(m));
            CHECK(!run(m, 4.2, at(34.06e6), true), "h30: late, no sample, late: not on (the run started over)");
            CHECK(run(m, 4.5, at(34.06e6), true), "h30: ... and a second late span after it: on");
        }
        {
            /* the way back: a try after 60 s while 30 holds; a try that fails waits 2 min, doubling to 16; one that
             * holds 20 s clears the wait */
            sim m;
            (void)run(m, 9.0, at(34.06e6), true);
            CHECK(m.s.on, "h30 back: on");
            const uint64_t t_on = m.s.t_on_ms;
            CHECK(run(m, 58.0, at(NEED), true), "h30 back: still on before 60 s, 30 held");
            CHECK(!run(m, 6.0, at(NEED), true) && m.s.tries == 1u && m.s.t_try_ms - t_on >= F5H_TRY_WAIT_MS &&
                      m.s.t_try_ms - t_on < F5H_TRY_WAIT_MS + 5000u,
                  "h30 back: the try at the first span after 60 s");
            CHECK(run(m, 9.0, at(34.06e6), true) && m.s.fails == 1u && m.s.backoff_ms == F5H_BACKOFF_MS,
                  "h30 back: x4 missed 30 again within 20 s: failed, 2 min");
            const uint64_t t2 = m.s.t_on_ms;
            bool still = true;
            while (ms(m) - t2 < F5H_BACKOFF_MS - 3000u)
                still = run(m, 0.5, at(NEED), true) && still;
            CHECK(still && m.s.tries == 1u, "h30 back: no try before 2 min");
            CHECK(!run(m, 6.0, at(NEED), true) && m.s.tries == 2u && m.s.t_try_ms - t2 >= F5H_BACKOFF_MS,
                  "h30 back: the second try after 2 min");
            uint64_t want = F5H_BACKOFF_MS;
            for (int i = 0; i < 6; i++)
            {
                (void)run(m, 9.0, at(34.06e6), true); /* fails */
                want = want * 2u > F5H_BACKOFF_MAX ? F5H_BACKOFF_MAX : want * 2u;
                CHECK(m.s.on && m.s.backoff_ms == want, "h30 back: each failed try doubles the wait");
                const uint64_t t0 = m.s.t_on_ms;
                while (m.s.on)
                    (void)run(m, 0.5, at(NEED), true);
                CHECK(m.s.t_try_ms - t0 >= want && m.s.t_try_ms - t0 < want + 5000u, "h30 back: ... and the try waits it");
            }
            CHECK(m.s.backoff_ms == F5H_BACKOFF_MAX, "h30 back: the wait stays at 16 min");
            CHECK(!run(m, 21.0, at(NEED), true) && m.s.backoff_ms == 0u && m.s.t_try_ms == 0u,
                  "h30 back: a try that holds 20 s clears the wait");
            CHECK(!run(m, 600.0, at(NEED), true), "h30 back: x4 holds 30 for 10 min: stays x4");
        }
        {
            /* the fallback cannot hold 30 either (the game slower still): it stays, no try */
            sim m;
            (void)run(m, 9.0, at(36e6), true);
            CHECK(run(m, 600.0, at(36e6), true) && m.s.tries == 0u, "h30: a game at 27.8 fps stays in the fallback");
        }
        {
            /* not at x4: off, nothing counted; a quick return to x4 with the fallback on resumes it (an x3 try the GPU
             * could not hold), a later one starts over */
            sim m;
            CHECK(!run(m, 60.0, at(34.06e6), false) && m.s.enters == 0u, "h30: never while the count is not at x4");
            (void)run(m, 9.0, at(34.06e6), true);
            CHECK(m.s.on, "h30 resume: on");
            CHECK(!run(m, 2.0, at(25e6), false), "h30 resume: the count stepped to x3: off");
            CHECK(run(m, 0.5, at(34.06e6), true) && m.s.resumes == 1u && m.s.enters == 1u,
                  "h30 resume: back to x4 within 20 s: on again at once");
            CHECK(!run(m, 25.0, at(25e6), false), "h30 resume: x3 again, 25 s");
            CHECK(!run(m, 0.5, at(34.06e6), true) && m.s.resumes == 1u, "h30 resume: back to x4 after 20 s: starts over");
            CHECK(run(m, 8.5, at(34.06e6), true) && m.s.enters == 2u, "h30 resume: ... and enters by the spans");
            /* a try ended by the count's own step is not judged */
            sim t;
            (void)run(t, 9.0, at(34.06e6), true);
            (void)run(t, 66.0, at(NEED), true); /* 60 s from the start, then the next span's end */
            CHECK(!t.s.on && t.s.tries == 1u, "h30: a try");
            (void)run(t, 2.0, at(25e6), false);
            (void)run(t, 9.0, at(34.06e6), true);
            CHECK(t.s.on && t.s.fails == 0u && t.s.backoff_ms == 0u, "h30: a try the count stepped away from: no fail");
            const uint32_t e = t.s.enters, tr = t.s.tries;
            f5_h30_restart(&t.s);
            CHECK(!t.s.on && t.s.t_try_ms == 0u && t.s.backoff_ms == 0u && t.s.enters == e && t.s.tries == tr,
                  "h30: restart clears the state, keeps the counts");
        }
    }

    printf("f5_pick_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
