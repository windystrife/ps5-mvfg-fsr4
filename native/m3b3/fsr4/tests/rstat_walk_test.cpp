/* rstat_walk_test.cpp - host test of rstat_pm4.h (the frame's chain walk, DRAWS) and rstat_gpu.h (GPU TIME, the
 * GPU-bound share, the status keys): design onionhen-mod/THIET-KE-STAT-UNIT-GTAVI.md steps F1, F2, F4, F5.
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
    /* the whole status line fits the writer's 400 bytes with the longest values */
    char line[400];
    const int n = snprintf(line, sizeof(line),
                           "v=1 seq=18446744073709551615 fg=1 eng=fsr3 gens=1 base=4294967295 out=4294967295 "
                           "real=4294967295 total=4294967295 hz=4294967295 hdr=1 ul=-2 ups=fsr4full rin=65535x65535 "
                           "rout=65535x65535%s\n",
                           " draws=4294967295 dapx=100 prims=- papx=- gpu=4294967295 gb=100 gfg=4294967295");
    CHECK(n > 0 && n < (int)sizeof(line), "the longest line fits 400");
}

int main()
{
    test_basic();
    test_loop_and_stop();
    test_multi();
    test_kick_changed();
    test_drops();
    test_depth();
    test_gpu();
    test_keys();
    printf("rstat_walk_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
