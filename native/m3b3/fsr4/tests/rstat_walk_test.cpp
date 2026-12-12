/* rstat_walk_test.cpp - host test of rstat_pm4.h (the frame's chain walk: DRAWS, PRIMS, which frame is walked) and
 * rstat_gpu.h (GPU TIME, the GPU-bound share, the status keys): design onionhen-mod/THIET-KE-STAT-UNIT-GTAVI.md steps
 * F1 to F5.
 *   bash native/m3b3/fsr4/tests/run_rstat_test.sh
 * The chains are made here, shaped like probe 5/6's notes (a ~20-word kick ending in a CHAIN, job buffers, 14-word glue
 * buffers chaining on); what the console's frames really hold is only known from its log. */
#include "../rstat_pm4.h"
#include "../rstat_gpu.h"
#include <map>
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

typedef std::vector<uint32_t> W;
struct mem
{
    std::map<uint64_t, W> bufs; /* address -> words */
    uint64_t next = 0x0000001000000000ull;
    int late_after = -1, late_calls = 0;
    uint64_t place(const W &w)
    {
        const uint64_t a = next;
        bufs[a] = w;
        next += 0x10000ull;
        return a;
    }
};
static const uint32_t *rd(void *ctx, uint64_t a, uint64_t n)
{
    mem *const m = (mem *)ctx;
    auto it = m->bufs.upper_bound(a);
    if (it == m->bufs.begin())
        return nullptr;
    --it;
    const uint64_t off = a - it->first;
    if (off % 4u || off / 4u + n > it->second.size())
        return nullptr;
    return it->second.data() + off / 4u;
}
static bool late(void *ctx)
{
    mem *const m = (mem *)ctx;
    return m->late_after >= 0 && ++m->late_calls > m->late_after;
}

static uint32_t hdr(uint32_t op, uint32_t words) /* a type-3 header for a packet of `words` words in all */
{
    return 0xc0000000u | ((words - 2u) << 16) | (op << 8);
}
static void add(W &w, std::initializer_list<uint32_t> p)
{
    w.insert(w.end(), p);
}
static void ib(W &w, uint64_t a, uint32_t n, bool chain)
{
    add(w, {hdr(0x3f, 4), (uint32_t)a, (uint32_t)(a >> 32), n | (chain ? (1u << 20) : 0u)});
}
static void draw_indirect(W &w) { add(w, {hdr(0x24, 4), 0u, 0u, 2u}); }
static void draw_index_indirect(W &w) { add(w, {hdr(0x25, 5), 0u, 0u, 0u, 0u}); }
static void index_base(W &w) { add(w, {hdr(0x26, 3), 0x1000u, 0u}); }
static void num_instances(W &w) { add(w, {hdr(0x2f, 2), 7u}); }
static void draw_auto(W &w) { add(w, {hdr(0x2d, 3), 36u, 2u}); }
static void dispatch(W &w) { add(w, {hdr(0x15, 5), 8u, 8u, 1u, 1u}); }
static void release(W &w) { add(w, {hdr(0x49, 8), 0x0000c52du, 0x20000000u, 0x100u, 0x10u, 1u, 0u, 0u}); }
static void multi(W &w, uint32_t op, uint32_t count, uint64_t count_addr)
{
    add(w, {hdr(op, 10), 0u, 0x4cu, 0x4du, 0x4eu | (count_addr ? (1u << 30) : 0u), count, (uint32_t)count_addr,
            (uint32_t)(count_addr >> 32), 20u, 2u});
}
static W kick(uint64_t first, uint32_t first_n)
{
    W k;
    add(k, {RS_NOP1, 0x80000000u /* type 2 filler */});
    release(k);
    add(k, {hdr(0x10, 3), 0u, 0u}); /* some state packet */
    ib(k, first, first_n, true);
    return k;
}

/* a frame: `jobs` job buffers, each followed by a glue buffer; job j has (j % 3) + 1 indirect draws and one indexed;
 * every 4th job calls a state buffer with two auto draws. The last glue chains to `end` (0 = the end). */
struct frame
{
    uint64_t kick_a = 0;
    W kick_w;
    uint32_t expect_draws = 0, expect_links = 0;
    std::vector<uint64_t> links;
};
static frame make_frame(mem &m, int jobs, uint64_t end, uint32_t end_n = 14)
{
    frame f;
    const uint64_t called = [&] {
        W c;
        draw_auto(c);
        num_instances(c);
        draw_auto(c);
        return m.place(c);
    }();
    std::vector<W> bufs;
    for (int j = 0; j < jobs; j++)
    {
        W job;
        for (int d = 0; d < (j % 3) + 1; d++)
        {
            draw_indirect(job);
            f.expect_draws++;
        }
        index_base(job);
        draw_index_indirect(job);
        f.expect_draws++;
        dispatch(job);
        if (j % 4 == 0)
        {
            ib(job, called, 8, false);
            f.expect_draws += 2;
        }
        bufs.push_back(job);
        W glue;
        release(glue);
        bufs.push_back(glue); /* its CHAIN is added once the next address is known */
    }
    /* place back to front so each buffer knows where it chains */
    uint64_t nxt = end;
    uint32_t nxt_n = end ? end_n : 0u;
    std::vector<uint64_t> addrs(bufs.size());
    for (int i = (int)bufs.size() - 1; i >= 0; i--)
    {
        W b = bufs[(size_t)i];
        ib(b, nxt, nxt_n, true);
        addrs[(size_t)i] = m.place(b);
        nxt = addrs[(size_t)i];
        nxt_n = (uint32_t)b.size();
    }
    f.kick_w = kick(nxt, nxt_n);
    f.kick_a = m.place(f.kick_w);
    f.links = addrs;
    f.expect_links = (uint32_t)bufs.size() + 1u;
    return f;
}
static void setup(rs_walk &w, mem &m)
{
    memset(&w, 0, sizeof(w));
    w.read = rd;
    w.late = late;
    w.ctx = &m;
}

static rs_walk g_w; /* 64 KiB of seen links: not on the stack */

static void test_basic()
{
    mem m;
    frame f = make_frame(m, 12, 0);
    setup(g_w, m);
    const bool kept = rs_walk_frame(&g_w, f.kick_a, (uint32_t)f.kick_w.size(), f.kick_w.data());
    CHECK(kept, "a whole frame ending in a CHAIN to 0 is kept");
    CHECK(g_w.end == RS_END_ZERO, "it ends at the CHAIN to 0");
    CHECK(g_w.draws == f.expect_draws, "every draw packet counted, 0x26 / 0x2F not");
    CHECK(g_w.packets == f.expect_draws, "packets = draws without multi draws");
    CHECK(g_w.apx == 0 && rs_apx_pct(&g_w) == 0, "nothing unsure");
    CHECK(g_w.links == f.expect_links, "the kick + every job and glue");
    CHECK(g_w.dispatches == 12, "dispatches apart");
    CHECK(g_w.calls == 3, "the called buffer walked each time it is called");
    CHECK(g_w.hist[0x26] == 12 && g_w.hist[0x2f] == 3, "histogram");
    CHECK(g_w.multi_chain == 0 && g_w.truncated == 0, "clean");
    CHECK(rs_kick_target(f.kick_w.data(), f.kick_w.size()) == f.links[0], "the kick's first buffer");
}
static void test_loop_and_stop()
{
    mem m;
    frame f = make_frame(m, 10, 0);
    /* the last glue chains back to the first job: a loop */
    W &last = m.bufs[f.links.back()];
    last[last.size() - 3] = (uint32_t)f.links[0];
    last[last.size() - 2] = (uint32_t)(f.links[0] >> 32);
    last[last.size() - 1] = (uint32_t)m.bufs[f.links[0]].size() | (1u << 20);
    setup(g_w, m);
    CHECK(rs_walk_frame(&g_w, f.kick_a, (uint32_t)f.kick_w.size(), f.kick_w.data()), "a loop ends the walk, kept");
    CHECK(g_w.end == RS_END_LOOP, "ends as a loop");
    CHECK(g_w.draws == f.expect_draws, "nothing counted twice");

    mem m2;
    frame next = make_frame(m2, 10, 0);
    frame f2 = make_frame(m2, 10, next.links[0], (uint32_t)m2.bufs[next.links[0]].size());
    const uint64_t stop = next.links[0];
    setup(g_w, m2);
    g_w.stop = &stop;
    g_w.nstop = 1;
    CHECK(rs_walk_frame(&g_w, f2.kick_a, (uint32_t)f2.kick_w.size(), f2.kick_w.data()), "the next frame's first buffer ends it");
    CHECK(g_w.end == RS_END_KICK && g_w.draws == f2.expect_draws, "only this frame's draws");
}
static void test_multi()
{
    mem m;
    frame f = make_frame(m, 16, 0);
    const uint64_t cnt = m.place({3u});
    W &job = m.bufs[f.links[2]];
    W extra;
    multi(extra, 0x2c, 5, 0);           /* +5 */
    multi(extra, 0x38, 10, cnt);        /* min(10, 3) = +3 */
    multi(extra, 0x38, 9, 0x77770000u); /* count not readable: +1, unsure */
    add(extra, {hdr(0x9c, 6), 0u, 0u, 0u, 0u, 0u}); /* +1, unsure */
    add(extra, {hdr(0x30, 4), 3u, 2u, 0u});         /* +1 */
    job.insert(job.begin(), extra.begin(), extra.end());
    /* the job grew: its caller's CHAIN count follows */
    W &prev = m.bufs[f.links[1]];
    prev[prev.size() - 1] = (uint32_t)job.size() | (1u << 20);
    setup(g_w, m);
    CHECK(rs_walk_frame(&g_w, f.kick_a, (uint32_t)f.kick_w.size(), f.kick_w.data()), "kept");
    CHECK(g_w.draws == f.expect_draws + 5 + 3 + 1 + 1 + 1, "multi draws by their counts");
    CHECK(g_w.packets == f.expect_draws + 5, "five more packets");
    CHECK(g_w.apx == 2, "two unsure");
    CHECK(g_w.count_reads == 2 && g_w.count_fails == 1, "count reads");
}
static void test_kick_changed()
{
    mem m;
    frame f = make_frame(m, 12, 0);
    W copy = f.kick_w;
    W &live = m.bufs[f.kick_a];
    live[live.size() - 1] ^= 0x10u; /* only the CHAIN's count changed: the game relinks it */
    setup(g_w, m);
    CHECK(!rs_walk_frame(&g_w, f.kick_a, (uint32_t)copy.size(), copy.data()) ? g_w.drop != RS_DROP_KICK : true,
          "a relinked CHAIN is not a used-again kick");
    live[live.size() - 1] ^= 0x10u;
    live[3] ^= 1u; /* a word of the release packet */
    setup(g_w, m);
    CHECK(!rs_walk_frame(&g_w, f.kick_a, (uint32_t)copy.size(), copy.data()) && g_w.drop == RS_DROP_KICK,
          "another word changed: the kick's buffer was used again");
}
static void test_drops()
{
    {
        mem m;
        frame f = make_frame(m, 5, 0); /* 11 links */
        setup(g_w, m);
        CHECK(!rs_walk_frame(&g_w, f.kick_a, (uint32_t)f.kick_w.size(), f.kick_w.data()) && g_w.drop == RS_DROP_SHORT,
              "fewer than 16 links");
    }
    {
        mem m;
        frame f = make_frame(m, 12, 0);
        m.bufs.erase(f.links[7]);
        setup(g_w, m);
        CHECK(!rs_walk_frame(&g_w, f.kick_a, (uint32_t)f.kick_w.size(), f.kick_w.data()) &&
                  g_w.drop == RS_DROP_UNREADABLE && g_w.end == RS_END_UNREADABLE,
              "a link not readable");
    }
    {
        mem m;
        frame f = make_frame(m, 40, 0);
        setup(g_w, m);
        m.late_after = 1; /* the second check (link 64) is late */
        CHECK(!rs_walk_frame(&g_w, f.kick_a, (uint32_t)f.kick_w.size(), f.kick_w.data()) && g_w.drop == RS_DROP_BUDGET &&
                  g_w.end == RS_END_TIME,
              "the time budget");
    }
    {
        mem m;
        frame f = make_frame(m, 12, 0);
        /* a packet in job 4 claims more words than the buffer has: that link is truncated (its chain lost) */
        W &job = m.bufs[f.links[8]];
        job.insert(job.end() - 4, hdr(0x10, 9));
        W &prev = m.bufs[f.links[7]];
        prev[prev.size() - 1] = (uint32_t)job.size() | (1u << 20);
        setup(g_w, m);
        CHECK(!rs_walk_frame(&g_w, f.kick_a, (uint32_t)f.kick_w.size(), f.kick_w.data()), "dropped");
        CHECK(g_w.truncated == 1 && g_w.end == RS_END_NOCHAIN, "the truncated link has no chain left");
    }
    {
        mem m;
        frame f = make_frame(m, 12, 0);
        W &glue = m.bufs[f.links[3]];
        /* two CHAINs in one link: the last one is followed */
        W two;
        ib(two, 0x5555550000ull, 14, true);
        glue.insert(glue.begin(), two.begin(), two.end());
        W &prev = m.bufs[f.links[2]];
        prev[prev.size() - 1] = (uint32_t)glue.size() | (1u << 20);
        setup(g_w, m);
        CHECK(rs_walk_frame(&g_w, f.kick_a, (uint32_t)f.kick_w.size(), f.kick_w.data()) && g_w.multi_chain == 1 &&
                  g_w.draws == f.expect_draws,
              "a second CHAIN in a link: counted, the last followed");
    }
    {
        mem m;
        setup(g_w, m);
        const uint32_t k[4] = {0, 0, 0, 0};
        CHECK(!rs_walk_frame(&g_w, 0x123400ull, 4, k) && g_w.drop == RS_DROP_UNREADABLE, "the kick not readable");
    }
}
static void test_depth()
{
    mem m;
    /* calls nested 6 deep, a draw at each level: only levels 0..4 are walked */
    uint64_t inner = 0;
    uint32_t inner_n = 0;
    for (int lvl = 6; lvl >= 1; lvl--)
    {
        W b;
        draw_auto(b);
        if (inner)
            ib(b, inner, inner_n, false);
        inner = m.place(b);
        inner_n = (uint32_t)b.size();
    }
    frame f = make_frame(m, 12, 0);
    W &job = m.bufs[f.links[0]];
    W call;
    ib(call, inner, inner_n, false);
    job.insert(job.begin(), call.begin(), call.end());
    W &k = m.bufs[f.kick_a];
    k[k.size() - 1] = (uint32_t)job.size() | (1u << 20);
    f.kick_w = k;
    setup(g_w, m);
    CHECK(rs_walk_frame(&g_w, f.kick_a, (uint32_t)f.kick_w.size(), f.kick_w.data()), "kept");
    CHECK(g_w.draws == f.expect_draws + 4, "levels 1..4 called from the link (depth 0): four draws");
}

static rs_frame fr(uint64_t n, uint64_t e, uint64_t x, bool has_x)
{
    rs_frame f = {};
    f.n = n;
    f.e = e;
    f.x = x;
    f.has_e = 1;
    f.has_x = has_x ? 1 : 0;
    return f;
}
static void test_gpu()
{
    CHECK(rs_ticks_x100(2140000ull) == 2140u, "21.4 ms");
    CHECK(rs_ticks_x100(500ull) == 1u && rs_ticks_x100(499ull) == 0u, "rounding");
    /* 25 ms frames, the GPU busy 21.4 ms of each after the previous FG block, FG block 3.6 ms */
    std::vector<rs_frame> f;
    uint64_t t = 1000000000ull;
    for (int i = 0; i < 12; i++)
    {
        const uint64_t e = t + 2140000ull;
        f.push_back(fr(100u + (uint64_t)i, e, e + 360000ull, true));
        t = e + 360000ull + 100000ull; /* the next frame starts 1 ms after the FG block */
    }
    rs_gpu_out o;
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(o.gpu_ok && o.n_span == 11, "11 spans (f[0] is context)");
    CHECK(o.gpu_x100 == 2240u, "span = E_N - X_(N-1) = 21.4 + 1.0 ms");
    CHECK(o.gfg_ok && o.gfg_x100 == 360u && o.n_fg == 11, "the FG block's 3.6 ms");

    /* frames without an FG block: the span starts at the previous E */
    for (auto &x : f)
        x.has_x = 0;
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(o.gpu_ok && o.gpu_x100 == 2600u && !o.gfg_ok, "no X: span from E_(N-1)");

    /* an X that went in but reads stale (64 frames old): that frame ends nowhere, the next span is skipped */
    for (auto &x : f)
        x.has_x = 1;
    f[5].x = 5u;
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(o.n_span == 10 && o.n_fg == 10, "one span and one FG block fewer");
    f[5].x = f[5].e + 360000ull;

    /* a stale E (not written this round): out of order */
    f[7].e = 7u;
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(o.n_bad_order == 1, "a stale E refused");
    f[7].e = f[6].x + 2240000ull;

    /* a gap in the frame numbers: no span across it */
    f[9].n += 50u;
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(o.n_span == 9, "no span across a gap (both sides)");
    f[9].n -= 50u;

    /* a span of 250 ms: refused */
    f[3].e = f[2].x + 25000000ull;
    f[3].x = f[3].e + 360000ull;
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(o.n_too_long == 1, "longer than 200 ms refused");

    /* fewer than 4 frames: no number */
    rs_gpu_second(f.data(), 4u, &o);
    CHECK(!o.gpu_ok && !o.gb_ok && o.n_cls == 3, "3 frames are not enough");

    /* GPU bound */
    std::vector<rs_frame> g(9);
    for (int i = 0; i < 9; i++)
        g[(size_t)i] = fr(10u + (uint64_t)i, 0, 0, false);
    g[1].lbl_late = 1;                                        /* rule 1 */
    g[2].looked = 1, g[2].have_wait = 1, g[2].wait_ns = 2500000; /* rule 2 */
    g[3].looked = 1, g[3].have_wait = 1, g[3].wait_ns = 1500000; /* below 2 ms */
    g[4].looked = 0, g[4].have_wait = 1, g[4].wait_ns = 9000000; /* landed before the first look: rule 2 not used */
    g[5].lbl_late = 1, g[5].limited = 1;                       /* the limiter held it */
    g[6].looked = 1, g[6].have_wait = 0;                       /* wait unknown */
    rs_gpu_second(g.data(), (uint32_t)g.size(), &o);
    CHECK(o.gb_ok && o.n_cls == 8 && o.n_bound == 2 && o.gb_pct == 25u, "2 of 8 frames GPU bound");
}
/* F5f: GPU busy %. Frames of span_ms (E_N - X_(N-1)) and gfg_ms (X_N - E_N), the CPU's label-seen - submit lat_ms
 * (< 0: not known) */
static std::vector<rs_frame> busy_frames(int n, double span_ms, double gfg_ms, double lat_ms, bool has_x = true)
{
    std::vector<rs_frame> f;
    uint64_t t = 2000000000ull;
    for (int i = 0; i < n; i++)
    {
        const uint64_t e = t + (uint64_t)(span_ms * 100000.0 + 0.5);
        const uint64_t x = e + (uint64_t)(gfg_ms * 100000.0 + 0.5);
        rs_frame r = fr(500u + (uint64_t)i, e, has_x ? x : 0u, has_x);
        if (lat_ms >= 0.0)
            r.have_lat = 1, r.lat_ns = (uint64_t)(lat_ms * 1000000.0 + 0.5);
        f.push_back(r);
        t = has_x ? x : e;
    }
    return f;
}
static void test_gpu_busy()
{
    rs_gpu_out o;
    /* GPU-bound: the next frame was in before the GPU was free - label seen later than a span after the submit */
    auto f = busy_frames(30, 24.0, 7.0, 30.0);
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(o.busy_ok && o.n_busy == 29 && o.busy_pct == 100u, "GPU-bound: 100 %");
    CHECK(o.gpu_ok && o.gpu_x100 == 2400u && o.gfg_x100 == 700u, "gpu= / gfg= unchanged by the busy share");
    /* the console's x4 case (limiter at 30 fps): gpu=26.1 ms gfg=7.0 ms of a 33.4 ms frame. The span holds the limiter's
     * wait; the GPU's own time on the game's frame (lat, 14 ms assumed) does not: (14 + 7) / 33.1 */
    f = busy_frames(30, 26.1, 7.0, 14.0);
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    printf("  x4 limiter-held, lat 14 ms: busy %u %% (spans %u.%02u ms, gfg %u.%02u ms)\n", o.busy_pct, o.gpu_x100 / 100u,
           o.gpu_x100 % 100u, o.gfg_x100 / 100u, o.gfg_x100 % 100u);
    CHECK(o.busy_ok && o.busy_pct == 63u, "x4 limiter-held: 63 %, not the span's 100 %");
    CHECK(o.gpu_x100 + o.gfg_x100 == 3310u, "... while span + gfg is the whole period");
    /* the same with a looser label (seen 6 ms late): still well below 100 %, and only ever higher (an upper bound) */
    f = busy_frames(30, 26.1, 7.0, 20.0);
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(o.busy_ok && o.busy_pct == 82u, "x4, lat 20 ms: 27 / 33.1 = 82 %");
    {
        uint32_t last = 0;
        bool mono = true;
        for (double lat = 0.0; lat <= 40.0; lat += 0.5)
        {
            f = busy_frames(10, 26.1, 7.0, lat);
            rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
            mono = mono && o.busy_ok && o.busy_pct >= last;
            last = o.busy_pct;
        }
        CHECK(mono && last == 100u, "busy only grows with lat, and stops at 100 % once lat >= the span");
    }
    /* CPU-bound: the GPU idles waiting for the next frame; 8 ms of work + a 2 ms FG block in a 22 ms period */
    f = busy_frames(30, 20.0, 2.0, 8.0);
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(o.busy_ok && o.busy_pct == 45u, "CPU-bound: 10 / 22 = 45 %");
    /* no FG block (frame generation off): wall = the span alone */
    f = busy_frames(30, 25.0, 0.0, 10.0, false);
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(o.busy_ok && o.busy_pct == 40u, "no FG block: 10 / 25 = 40 %");
    /* missing timestamps: no E -> no span -> no value */
    f = busy_frames(30, 24.0, 7.0, 10.0);
    for (auto &x : f)
        x.has_e = 0, x.e = 0;
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(!o.busy_ok && o.n_busy == 0 && !o.gpu_ok, "no timestamps: no value");
    /* stale E (64 frames old, before the previous end): no value */
    f = busy_frames(30, 24.0, 7.0, 10.0);
    for (auto &x : f)
        x.e = 7u;
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(!o.busy_ok, "stale timestamps: no value");
    /* no latency (the worker never saw the labels): spans but no busy share */
    f = busy_frames(30, 24.0, 7.0, -1.0);
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(o.gpu_ok && !o.busy_ok && o.n_busy == 0, "no label times: gpu= yes, busy no");
    /* an X that went in but reads stale: that frame is left out of the busy share, the rest count */
    f = busy_frames(30, 24.0, 7.0, 10.0);
    f[10].x = 3u;
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(o.busy_ok && o.n_busy == 27 && o.busy_pct == 55u, "a bad X: its frame and the next left out (17 / 31)");
    /* fewer than RS_GPU_MIN frames: no value; RS_GPU_MIN of them: a value */
    f = busy_frames((int)RS_GPU_MIN, 24.0, 7.0, 10.0); /* f[0] is context: RS_GPU_MIN - 1 */
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(!o.busy_ok && o.n_busy == RS_GPU_MIN - 1u, "3 frames: no value");
    f = busy_frames((int)RS_GPU_MIN + 1, 24.0, 7.0, 10.0);
    rs_gpu_second(f.data(), (uint32_t)f.size(), &o);
    CHECK(o.busy_ok && o.n_busy == RS_GPU_MIN, "4 frames: a value");
    /* the submit time: the first kick after the hook's return, if it came before the label was seen */
    CHECK(rs_submit_tsc(1000, 1200, 5000) == 1200, "kick after the return: the kick");
    CHECK(rs_submit_tsc(1000, 0, 5000) == 1000, "no kick kept: the return");
    CHECK(rs_submit_tsc(1000, 900, 5000) == 1000, "a kick before the return: not this frame's");
    CHECK(rs_submit_tsc(1000, 5000, 5000) == 1000 && rs_submit_tsc(1000, 6000, 5000) == 1000,
          "a kick at / after the label was seen: not the one that carried it");
    CHECK(rs_ns_ticks(14000000ull) == 1400000ull, "14 ms = 1.4 M ticks at 100 MHz");
}
/* a chain by hand: the kick, then bufs in order (each gets its CHAIN to the next; the last one to 0) */
struct chain
{
    uint64_t kick_a = 0;
    W kick_w;
};
static chain make_chain(mem &m, std::vector<W> bufs)
{
    uint64_t nxt = 0;
    uint32_t nxt_n = 0;
    for (int i = (int)bufs.size() - 1; i >= 0; i--)
    {
        W b = bufs[(size_t)i];
        ib(b, nxt, nxt_n, true);
        nxt = m.place(b);
        nxt_n = (uint32_t)b.size();
    }
    chain c;
    c.kick_w = kick(nxt, nxt_n);
    c.kick_a = m.place(c.kick_w);
    return c;
}
static void uc(W &w, uint32_t reg, uint32_t v, uint32_t op = 0x79) { add(w, {hdr(op, 3), reg, v}); }
static void set_base(W &w, uint64_t a, uint32_t index = 1) { add(w, {hdr(0x11, 4), index, (uint32_t)a, (uint32_t)(a >> 32)}); }
static void ninst(W &w, uint32_t n) { add(w, {hdr(0x2f, 2), n}); }
static void auto_n(W &w, uint32_t n) { add(w, {hdr(0x2d, 3), n, 2u}); }
static void ind(W &w, uint32_t op, uint32_t off) { add(w, {hdr(op, 5), off, 0x4cu, 0x4du, 2u}); }
static uint32_t g_gpu_reads = 0;
static const uint32_t *rd_gpu(void *ctx, uint64_t a, uint64_t n)
{
    g_gpu_reads++;
    return rd(ctx, a, n);
}

static void test_prims_of()
{
    struct
    {
        uint32_t t;
        uint64_t c, p;
        bool sure;
    } k[] = {{0x01, 10, 10, true},  {0x02, 10, 5, true},  {0x03, 10, 9, true},  {0x03, 0, 0, true},
             {0x04, 10, 3, true},   {0x11, 9, 3, true},   {0x05, 10, 8, true},  {0x06, 2, 0, true},
             {0x0A, 8, 2, true},    {0x0B, 8, 5, true},   {0x0C, 12, 2, true},  {0x0D, 10, 3, true},
             {0x12, 7, 7, true},    {0x13, 8, 2, true},   {0x14, 8, 3, true},   {0x15, 5, 3, true},
             {0x08, 9, 3, false},   {0x00, 9, 3, false},  {0x3f, 9, 3, false}};
    for (auto &x : k)
    {
        bool sure = true;
        const uint64_t p = rs_prims_of(x.t, x.c, &sure);
        CHECK(p == x.p && sure == x.sure, "rs_prims_of: a primitive type's count");
    }
}
static void test_prims()
{
    mem m;
    /* indirect arguments, 16-byte slots: {30, 2}, {300, 1}, the multi draw's {3, 1} {6, 4}, then garbage */
    const uint64_t A = m.place({30u, 2u, 0u, 0u, 300u, 1u, 0u, 0u, 3u, 1u, 0u, 0u, 6u, 4u, 0u, 0u, 0x7fffffffu, 1u, 0u, 0u});
    const uint64_t T = m.place({RS_UC_PRIM_TYPE, 4u, RS_UC_NUM_INSTANCES, 2u}); /* a uconfig table: 2 records */
    W b;
    uc(b, RS_UC_PRIM_TYPE, 4u);           /* triangle list */
    set_base(b, A);
    set_base(b, 0x1234560000ull, 2u);     /* another base index: not the arguments' */
    auto_n(b, 36);                        /* 12 */
    ninst(b, 3);
    add(b, {hdr(0x27, 6), 1000u, 0u, 0u, 60u, 0u}); /* DRAW_INDEX_2: 20 x 3 = 60 */
    add(b, {hdr(0x35, 5), 1000u, 0u, 90u, 0u});     /* DRAW_INDEX_OFFSET_2: 30 x 3 = 90 */
    ind(b, 0x24, 0);                                /* {30, 2}: 10 x 2 = 20 */
    ind(b, 0x25, 16);                               /* {300, 1}: 100 */
    uc(b, RS_UC_PRIM_TYPE | (2u << 28), 6u, 0x7a);  /* SET_UCONFIG_REG_INDEX: triangle strip */
    auto_n(b, 10);                                  /* (10 - 2) x 3 = 24 */
    add(b, {hdr(0x64, 5), (uint32_t)T, (uint32_t)(T >> 32), 0u, 2u}); /* table: triangle list, 2 instances */
    auto_n(b, 9);                                   /* 3 x 2 = 6 */
    add(b, {hdr(0x38, 10), 32u, 0x4cu, 0x4du, 0x4eu, 2u, 0u, 0u, 16u, 2u}); /* multi: 2 records at +32: 1 + 8 */
    uc(b, RS_UC_PRIM_TYPE, 8u);                     /* a patch: guessed */
    auto_n(b, 30);                                  /* 10 x 2 = 20, guessed */
    uc(b, RS_UC_PRIM_TYPE, 4u);
    ind(b, 0x24, 64);                               /* garbage: guessed, nothing added */
    std::vector<W> bufs{b};
    for (int i = 0; i < 16; i++)
    {
        W g;
        release(g);
        bufs.push_back(g);
    }
    chain c = make_chain(m, bufs);
    setup(g_w, m);
    g_w.read_gpu = rd_gpu;
    g_gpu_reads = 0;
    CHECK(rs_walk_frame(&g_w, c.kick_a, (uint32_t)c.kick_w.size(), c.kick_w.data()), "kept");
    CHECK(g_w.draws == 11, "11 draws (the multi draw's 2)");
    CHECK(g_w.prims == 12 + 60 + 90 + 20 + 100 + 24 + 6 + 9 + 20, "primitives by type, instances and arguments");
    CHECK(g_w.papx_draws == 2 && rs_papx_pct(g_w.papx_draws, g_w.draws) == 18, "the patch and the garbage guessed");
    CHECK(g_w.ptype_sets == 5 && g_w.ptype_seen == ((1u << 4) | (1u << 6) | (1u << 8)), "the type's writes");
    CHECK(g_w.inst_sets == 2 && g_w.base_sets == 1 && g_w.base_other == 1, "instances and bases");
    CHECK(g_w.args_reads == 4 && g_w.args_fails == 0 && g_gpu_reads == 4, "arguments read through read_gpu");
    CHECK(g_w.tables_uc == 1 && g_w.tables_fail == 0, "the uconfig table");

    /* no type set yet, no SET_BASE, a table not readable, 0x30, 0x9C */
    mem m2;
    W b2;
    auto_n(b2, 30);    /* no type: as a triangle list, guessed: 10 */
    ind(b2, 0x25, 0);  /* no base: guessed, nothing */
    add(b2, {hdr(0x64, 5), 0x40u, 0x77u, 0u, 2u}); /* table not readable */
    add(b2, {hdr(0x30, 4), 7u, 2u, 0u});           /* DRAW_INDEX_MULTI_AUTO: its count, guessed */
    add(b2, {hdr(0x9c, 6), 0u, 0u, 0u, 0u, 0u});   /* guessed, nothing */
    std::vector<W> bufs2{b2};
    for (int i = 0; i < 16; i++)
    {
        W g;
        release(g);
        bufs2.push_back(g);
    }
    chain c2 = make_chain(m2, bufs2);
    setup(g_w, m2);
    CHECK(rs_walk_frame(&g_w, c2.kick_a, (uint32_t)c2.kick_w.size(), c2.kick_w.data()), "kept");
    CHECK(g_w.draws == 4 && g_w.prims == 10 + 7 && g_w.papx_draws == 4, "all four guessed");
    CHECK(g_w.args_reads == 1 && g_w.args_fails == 1 && g_w.tables_fail == 1, "no base, the table not readable");
    CHECK(rs_papx_pct(g_w.papx_draws, g_w.draws) == 100 && rs_papx_pct(5, 4) == 100 && rs_papx_pct(0, 0) == 0, "papx");

    /* the state carries through calls and links; instances reset to 1 for each walk */
    mem m3;
    W called;
    auto_n(called, 6); /* 2 x 4 */
    const uint64_t ca = m3.place(called);
    W b3;
    uc(b3, RS_UC_PRIM_TYPE, 4u);
    ninst(b3, 4);
    ib(b3, ca, (uint32_t)called.size(), false);
    W b4;
    auto_n(b4, 3); /* the next link: 1 x 4 */
    std::vector<W> bufs3{b3, b4};
    for (int i = 0; i < 16; i++)
    {
        W g;
        release(g);
        bufs3.push_back(g);
    }
    chain c3 = make_chain(m3, bufs3);
    setup(g_w, m3);
    CHECK(rs_walk_frame(&g_w, c3.kick_a, (uint32_t)c3.kick_w.size(), c3.kick_w.data()) && g_w.prims == 8 + 4 &&
              g_w.papx_draws == 0,
          "state through a call and the next link");
    setup(g_w, m3);
    CHECK(rs_walk_frame(&g_w, c3.kick_a, (uint32_t)c3.kick_w.size(), c3.kick_w.data()) && g_w.prims == 8 + 4 && g_w.ninst == 4u,
          "walked again: same count (state cleared, instances back to 1 first)");

    /* the old frames of test_basic: draws counted as before, their indirect draws (no base) guessed */
    mem m4;
    frame f = make_frame(m4, 12, 0);
    setup(g_w, m4);
    CHECK(rs_walk_frame(&g_w, f.kick_a, (uint32_t)f.kick_w.size(), f.kick_w.data()) && g_w.draws == f.expect_draws &&
              rs_papx_pct(g_w.papx_draws, g_w.draws) == 100,
          "no type, no base: DRAWS right, PRIMS all guessed");
}
static void test_pick()
{
    {
        const uint64_t t[8] = {10, 11, 12, 13, 13, 14, 9, 8};
        const bool ok[8] = {true, true, true, true, true, true, true, true};
        CHECK(rs_pick_frame(t, ok, 8, 15, 4) == 13, "the frame before the newest kick's (two kicks of it)");
        CHECK(rs_pick_frame(t, ok, 8, 18, 4) == 0, "older than 4 flips: none");
        CHECK(rs_pick_frame(t, ok, 8, 17, 4) == 13, "4 flips old: still");
    }
    {
        const uint64_t t[8] = {10, 11, 12, 13, 14, 15, 16, 17};
        const bool ok[8] = {true, true, true, true, true, true, false, false};
        CHECK(rs_pick_frame(t, ok, 8, 16, 4) == 14, "kicks not read stably are left out");
    }
    {
        const uint64_t t[8] = {20, 20, 20, 0, 0, 0, 0, 0};
        const bool ok[8] = {true, true, true, false, false, false, false, false};
        CHECK(rs_pick_frame(t, ok, 8, 20, 4) == 0, "one frame only: none before it");
    }
    {
        const uint64_t t[8] = {};
        const bool ok[8] = {};
        CHECK(rs_pick_frame(t, ok, 8, 100, 4) == 0, "no kicks");
    }
}

static void test_keys()
{
    char b[200];
    rs_keys k = {};
    rs_format_keys(b, sizeof(b), &k);
    CHECK(strcmp(b, " draws=- dapx=- prims=- papx=- gpu=- gb=- gfg=-") == 0, "nothing known");
    k.draws_ok = k.gpu_ok = k.gfg_ok = k.gb_ok = true;
    k.draws = 5123;
    k.dapx = 0;
    k.gpu_x100 = 2140;
    k.gb_pct = 85;
    k.gfg_x100 = 360;
    rs_format_keys(b, sizeof(b), &k);
    CHECK(strcmp(b, " draws=5123 dapx=0 prims=- papx=- gpu=2140 gb=85 gfg=360") == 0, "the design's example");
    k.dapx = 140;
    k.gb_pct = 101;
    rs_format_keys(b, sizeof(b), &k);
    CHECK(strstr(b, "dapx=100 ") && strstr(b, "gb=100 "), "percentages held at 100");
    k.dapx = 0;
    k.gb_pct = 85;
    k.prims_ok = true;
    k.prims = 2345678;
    k.papx = 3;
    rs_format_keys(b, sizeof(b), &k);
    CHECK(strcmp(b, " draws=5123 dapx=0 prims=2345678 papx=3 gpu=2140 gb=85 gfg=360") == 0, "the design's example, PRIMS in");
    k.draws_ok = false;
    rs_format_keys(b, sizeof(b), &k);
    CHECK(strstr(b, " draws=- dapx=- prims=- papx=- "), "no DRAWS sample: no PRIMS either");
    k.draws_ok = true;
    k.prims = 4294967295u;
    k.papx = 200;
    rs_format_keys(b, sizeof(b), &k);
    CHECK(strstr(b, " prims=4000000000 papx=100 "), "held at the design's ceilings");
    /* the whole status line fits the writer's 420 bytes with the longest values (F5h: dyn= at the end) */
    char line[420];
    const int n = snprintf(line, sizeof(line),
                           "v=1 seq=18446744073709551615 fg=1 eng=fsr3 gens=1 base=4294967295 out=4294967295 "
                           "real=4294967295 total=4294967295 hz=4294967295 hdr=1 ul=-2 ups=fsr4full rin=65535x65535 "
                           "rout=65535x65535%s dyn=%s\n",
                           " draws=4294967295 dapx=100 prims=4000000000 papx=100 gpu=4294967295 gb=100 gfg=4294967295",
                           "x4294967295");
    CHECK(n > 0 && n < (int)sizeof(line), "the longest line fits 420");
}

int main()
{
    test_basic();
    test_loop_and_stop();
    test_multi();
    test_kick_changed();
    test_drops();
    test_depth();
    test_prims_of();
    test_prims();
    test_pick();
    test_gpu();
    test_gpu_busy();
    test_keys();
    printf("rstat_walk_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
