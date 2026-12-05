/* pm4_walk_test.cpp - host test of fsr4_f4_pm4.h (F4h): the walk of the game's upscaler words and the rule a
 * WAIT_REG_MEM has to pass before "Game TAA under FSR4 = SKIP" may patch a frame.
 *   bash native/m3b3/fsr4/tests/run_pm4_walk_test.sh
 * The ranges are made here, shaped like the console's census (DMA_DATA first, two DISPATCH_DIRECT, two RELEASE_MEM,
 * two WAIT_REG_MEM, two ACQUIRE_MEM); what the console's waits really are is only known from its log. */
#include "../fsr4_f4_pm4.h"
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
static void add(W &w, std::initializer_list<uint32_t> p)
{
    w.insert(w.end(), p);
}
static const uint64_t LABEL = 0x0000000812345680ull, OTHER = 0x0000000812345700ull;
static void dma_fill(W &w, uint64_t dst, uint32_t value, uint32_t bytes)
{
    add(w, {0xc0055000u, (2u << 29) | (3u << 20), value, 0u, (uint32_t)dst, (uint32_t)(dst >> 32), bytes});
}
static void dma_copy(W &w, uint64_t dst, uint64_t src, uint32_t bytes) /* the driver's ps5vk_encode_dma_copy */
{
    add(w, {0xc0055000u, 0x60300000u, (uint32_t)src, (uint32_t)(src >> 32), (uint32_t)dst, (uint32_t)(dst >> 32), bytes});
}
static void release32(W &w, uint64_t dst, uint32_t value) /* the driver's barrier release (ps5vk_encode_gpu_barrier) */
{
    add(w, {0xc0064900u, 0x0000c52du, 0x20000000u, (uint32_t)dst, (uint32_t)(dst >> 32), value, 0u, 0u});
}
static void release64(W &w, uint64_t dst, uint64_t value)
{
    add(w, {0xc0064900u, 0x0000c52du, 0x40000000u, (uint32_t)dst, (uint32_t)(dst >> 32), (uint32_t)value,
            (uint32_t)(value >> 32), 0u});
}
static void release_ts(W &w, uint64_t dst) /* the driver's timestamp (ps5vk_encode_trace_timestamp) */
{
    add(w, {0xc0064900u, 0x0030c528u, 0x63000000u, (uint32_t)dst, (uint32_t)(dst >> 32), 0u, 0u, 0u});
}
static void wait(W &w, uint32_t ctl, uint64_t addr, uint32_t ref, uint32_t mask)
{
    add(w, {0xc0053c00u, ctl, (uint32_t)addr, (uint32_t)(addr >> 32), ref, mask, 4u});
}
static void dispatch(W &w, uint32_t x, uint32_t y)
{
    add(w, {0xc0031500u, x, y, 1u, 0x41u});
}
static void state(W &w)
{
    add(w, {0xc0027600u, 0x240u, 0x11u, 0x22u});                      /* SET_SH_REG, two values */
    add(w, {0xc0055800u, 0x80000000u, 0xffffffffu, 0xffu, 0u, 0u, 10u}); /* ACQUIRE_MEM, 7 words */
    add(w, {0xc0004600u, 0x00000407u});                               /* EVENT_WRITE CS_PARTIAL_FLUSH */
}
#define MEM_EQ 0x13u      /* function 3 (==), memory, ME */
#define MEM_EQ_PFP 0x113u /* ... on the PFP */
#define MEM_GE_PFP 0x115u /* function 5 (>=), memory, PFP */

static f4_taa_rec walk(const W &w)
{
    static f4_taa_rec r;
    f4_taa_walk(w.data(), w.size(), &r);
    /* the text never runs past its buffer, whatever the packet */
    uint32_t i = 0, wk = 0;
    while (i < w.size())
    {
        const uint32_t h = w[i], size = ((h >> 30) == 2u || h == F4_NOP1) ? 1u : ((h >> 16) & 0x3fffu) + 2u;
        if ((h >> 30) == 1u || size > w.size() - i)
            break;
        char t[64];
        memset(t, 0x7f, sizeof(t));
        const f4_taa_wait *q = nullptr;
        if ((h >> 30) == 3u && ((h >> 8) & 0xffu) == 0x3cu)
        {
            if (wk < r.nwait && wk < F4_TAA_MAX_WAIT)
                q = &r.wait[wk];
            wk++;
        }
        f4pm_packet_text(w.data() + i, size, i, q, t, sizeof(t) - 8u);
        g_checks++;
        if (strlen(t) >= sizeof(t) - 8u || t[sizeof(t) - 8u] != 0x7f)
            g_failed++, printf("FAILED: the packet text ran past its buffer\n");
        i += size;
    }
    return r;
}

/* F4q (THIET-KE-F4Q 6.4, 8.1): the game's upscaler words as the console's census dumped them (ps5log1206, 12-05/06) -
 * the plain two passes and the game's Focus (L3+R3) with its third pass at half the render */
/* apply 1701: 1080 -> 4K (97 words) */
static const uint32_t k_dump_1701[97] = {
    0xc0055000, 0xe0302000, 0x4bbddb90, 0x00000010, 0x750d2800, 0x00000010, 0x400000d0, 0xc0064900,
    0x00000528, 0x20010000, 0x55c00260, 0x00000010, 0x0004c03d, 0x00000000, 0x00000000, 0xc0027904,
    0x00000342, 0xc8010010, 0x55c00260, 0xc0053c00, 0x00000013, 0x55c00260, 0x00000010, 0x0004c03d,
    0xffffffff, 0x00000019, 0xc0017904, 0x00000342, 0xc8000000, 0xc0065800, 0x80000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000019, 0x000203a0, 0xc0036300, 0x085a8f80, 0x00000010,
    0x80000000, 0x0000000a, 0xc0027600, 0x00000242, 0x4bbddaa8, 0x00000010, 0xc0031500, 0x000000f0,
    0x00000087, 0x00000001, 0x00000041, 0xc0004600, 0x0000002e, 0xc0064900, 0x0000052d, 0x20010000,
    0x55c00260, 0x00000010, 0x0004c03e, 0x00000000, 0x00000000, 0xc0027904, 0x00000342, 0xc8010010,
    0x55c00260, 0xc0053c00, 0x00000013, 0x55c00260, 0x00000010, 0x0004c03e, 0xffffffff, 0x00000019,
    0xc0017904, 0x00000342, 0xc8000000, 0xc0065800, 0x80000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00000019, 0x00020380, 0xc0036300, 0x08583830, 0x00000010, 0x80000000, 0x0000000a,
    0xc0027600, 0x00000242, 0x4bbdd808, 0x00000010, 0xc0031500, 0x000001e0, 0x0000010e, 0x00000001,
    0x00008041,
};
/* apply 469: native 1440 (320x180 + 320x180) (97 words) */
static const uint32_t k_dump_469[97] = {
    0xc0055000, 0xe0302000, 0x4c1bdb10, 0x00000010, 0x76b12600, 0x00000010, 0x400000d0, 0xc0064900,
    0x00000528, 0x20010000, 0x55c00220, 0x00000010, 0x0001dafa, 0x00000000, 0x00000000, 0xc0027904,
    0x00000342, 0xc8010010, 0x55c00220, 0xc0053c00, 0x00000013, 0x55c00220, 0x00000010, 0x0001dafa,
    0xffffffff, 0x00000019, 0xc0017904, 0x00000342, 0xc8000000, 0xc0065800, 0x80000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000019, 0x000203a0, 0xc0036300, 0x085e40d0, 0x00000010,
    0x80000000, 0x0000000a, 0xc0027600, 0x00000242, 0x4c1bda28, 0x00000010, 0xc0031500, 0x00000140,
    0x000000b4, 0x00000001, 0x00000041, 0xc0004600, 0x0000002e, 0xc0064900, 0x0000052d, 0x20010000,
    0x55c00220, 0x00000010, 0x0001dafb, 0x00000000, 0x00000000, 0xc0027904, 0x00000342, 0xc8010010,
    0x55c00220, 0xc0053c00, 0x00000013, 0x55c00220, 0x00000010, 0x0001dafb, 0xffffffff, 0x00000019,
    0xc0017904, 0x00000342, 0xc8000000, 0xc0065800, 0x80000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00000019, 0x00020380, 0xc0036300, 0x085e3690, 0x00000010, 0x80000000, 0x0000000a,
    0xc0027600, 0x00000242, 0x4c1bd788, 0x00000010, 0xc0031500, 0x00000140, 0x000000b4, 0x00000001,
    0x00008041,
};
/* apply 3380: 1080 -> 1440 (97 words) */
static const uint32_t k_dump_3380[97] = {
    0xc0055000, 0xe0302000, 0x4c4bdb10, 0x00000010, 0x76b12600, 0x00000010, 0x400000d0, 0xc0064900,
    0x00000528, 0x20010000, 0x55c00260, 0x00000010, 0x0007fe84, 0x00000000, 0x00000000, 0xc0027904,
    0x00000342, 0xc8010010, 0x55c00260, 0xc0053c00, 0x00000013, 0x55c00260, 0x00000010, 0x0007fe84,
    0xffffffff, 0x00000019, 0xc0017904, 0x00000342, 0xc8000000, 0xc0065800, 0x80000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000019, 0x000203a0, 0xc0036300, 0x085e40d0, 0x00000010,
    0x80000000, 0x0000000a, 0xc0027600, 0x00000242, 0x4c4bda28, 0x00000010, 0xc0031500, 0x000000f0,
    0x00000087, 0x00000001, 0x00000041, 0xc0004600, 0x0000002e, 0xc0064900, 0x0000052d, 0x20010000,
    0x55c00260, 0x00000010, 0x0007fe85, 0x00000000, 0x00000000, 0xc0027904, 0x00000342, 0xc8010010,
    0x55c00260, 0xc0053c00, 0x00000013, 0x55c00260, 0x00000010, 0x0007fe85, 0xffffffff, 0x00000019,
    0xc0017904, 0x00000342, 0xc8000000, 0xc0065800, 0x80000000, 0x00000000, 0x00000000, 0x00000000,
    0x00000000, 0x00000019, 0x00020380, 0xc0036300, 0x085e45f0, 0x00000010, 0x80000000, 0x0000000a,
    0xc0027600, 0x00000242, 0x4c4bd788, 0x00000010, 0xc0031500, 0x00000140, 0x000000b4, 0x00000001,
    0x00008041,
};
/* apply 4330: Focus 1080 -> 1440, 3 dispatches (143 words) */
static const uint32_t k_dump_4330[143] = {
    0xc0055000, 0xe0302000, 0x4c63dab0, 0x00000010, 0x76b12600, 0x00000010, 0x400000d0, 0xc0064900,
    0x00000528, 0x20010000, 0x55c002e0, 0x00000010, 0x000a4345, 0x00000000, 0x00000000, 0xc0027904,
    0x00000342, 0xc8010010, 0x55c002e0, 0xc0053c00, 0x00000013, 0x55c002e0, 0x00000010, 0x000a4345,
    0xffffffff, 0x00000019, 0xc0017904, 0x00000342, 0xc8000000, 0xc0065800, 0x80000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000019, 0x000203a0, 0xc0036300, 0x085e40d0, 0x00000010,
    0x80000000, 0x0000000a, 0xc0027600, 0x00000242, 0x4c63d9c8, 0x00000010, 0xc0031500, 0x000000f0,
    0x00000087, 0x00000001, 0x00000041, 0xc0004600, 0x0000002e, 0xc0004600, 0x0000002c, 0xc0064900,
    0x00000514, 0x20010000, 0x55c002e0, 0x00000010, 0x000a4346, 0x00000000, 0x00000000, 0xc0027904,
    0x00000342, 0xc8010010, 0x55c002e0, 0xc0053c00, 0x00000013, 0x55c002e0, 0x00000010, 0x000a4346,
    0xffffffff, 0x00000019, 0xc0017904, 0x00000342, 0xc8000000, 0xc0065800, 0x80000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000019, 0x000203a0, 0xc0036300, 0x085e45f0, 0x00000010,
    0x80000000, 0x0000000a, 0xc0027600, 0x00000242, 0x4c63d728, 0x00000010, 0xc0031500, 0x00000140,
    0x000000b4, 0x00000001, 0x00008041, 0xc0064900, 0x00000528, 0x20010000, 0x55c002e0, 0x00000010,
    0x000a4347, 0x00000000, 0x00000000, 0xc0027904, 0x00000342, 0xc8010010, 0x55c002e0, 0xc0053c00,
    0x00000013, 0x55c002e0, 0x00000010, 0x000a4347, 0xffffffff, 0x00000019, 0xc0017904, 0x00000342,
    0xc8000000, 0xc0065800, 0x80000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000019,
    0x000203a0, 0xc0036300, 0x085e3920, 0x00000010, 0x80000000, 0x0000000a, 0xc0027600, 0x00000242,
    0x4c63d6a0, 0x00000010, 0xc0031500, 0x00000078, 0x00000044, 0x00000001, 0x00000041,
};
/* apply 24642: Focus 1440 native, 3 dispatches (143 words) */
static const uint32_t k_dump_24642[143] = {
    0xc0055000, 0xe0302000, 0x4b1fdab0, 0x00000010, 0x76b12600, 0x00000010, 0x400000d0, 0xc0064900,
    0x00000528, 0x20010000, 0x55c002a0, 0x00000010, 0x004a629e, 0x00000000, 0x00000000, 0xc0027904,
    0x00000342, 0xc8010010, 0x55c002a0, 0xc0053c00, 0x00000013, 0x55c002a0, 0x00000010, 0x004a629e,
    0xffffffff, 0x00000019, 0xc0017904, 0x00000342, 0xc8000000, 0xc0065800, 0x80000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000019, 0x000203a0, 0xc0036300, 0x085e40d0, 0x00000010,
    0x80000000, 0x0000000a, 0xc0027600, 0x00000242, 0x4b1fd9c8, 0x00000010, 0xc0031500, 0x00000140,
    0x000000b4, 0x00000001, 0x00000041, 0xc0004600, 0x0000002e, 0xc0004600, 0x0000002c, 0xc0064900,
    0x00000514, 0x20010000, 0x55c002a0, 0x00000010, 0x004a629f, 0x00000000, 0x00000000, 0xc0027904,
    0x00000342, 0xc8010010, 0x55c002a0, 0xc0053c00, 0x00000013, 0x55c002a0, 0x00000010, 0x004a629f,
    0xffffffff, 0x00000019, 0xc0017904, 0x00000342, 0xc8000000, 0xc0065800, 0x80000000, 0x00000000,
    0x00000000, 0x00000000, 0x00000000, 0x00000019, 0x000203a0, 0xc0036300, 0x085e3690, 0x00000010,
    0x80000000, 0x0000000a, 0xc0027600, 0x00000242, 0x4b1fd728, 0x00000010, 0xc0031500, 0x00000140,
    0x000000b4, 0x00000001, 0x00008041, 0xc0064900, 0x00000528, 0x20010000, 0x55c002a0, 0x00000010,
    0x004a62a0, 0x00000000, 0x00000000, 0xc0027904, 0x00000342, 0xc8010010, 0x55c002a0, 0xc0053c00,
    0x00000013, 0x55c002a0, 0x00000010, 0x004a62a0, 0xffffffff, 0x00000019, 0xc0017904, 0x00000342,
    0xc8000000, 0xc0065800, 0x80000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000019,
    0x00020380, 0xc0036300, 0x085e3920, 0x00000010, 0x80000000, 0x0000000a, 0xc0027600, 0x00000242,
    0x4b1fd6a0, 0x00000010, 0xc0031500, 0x000000a0, 0x0000005a, 0x00000001, 0x00000041,
};

static f4_taa_rec walk_dump(const uint32_t *w, uint32_t n)
{
    f4_taa_rec r;
    f4_taa_walk(w, n, &r);
    return r;
}

int main()
{
    /* 1. the shape SKIP is for: fill the label, dispatch, release a value, wait for it - twice */
    {
        W w;
        dma_fill(w, LABEL, 0u, 8u);
        state(w);
        dispatch(w, 240, 135);
        release32(w, LABEL, 1u);
        wait(w, MEM_EQ, LABEL, 1u, 0xffffffffu);
        state(w);
        dispatch(w, 320, 180);
        release32(w, LABEL + 4u, 7u);
        wait(w, MEM_GE_PFP, LABEL + 4u, 7u, 0xffffffffu);
        const f4_taa_rec r = walk(w);
        CHECK(r.verdict == F4W_OK, "fill / dispatch / release / wait: ok");
        CHECK(r.ndisp == 2u && r.disp_at[0] == 7u + 13u && r.disp_h[0] == 0xc0031500u, "the two dispatches, the first at its word");
        CHECK(r.nwait == 2u && r.wait[0].why == F4Q_OK && r.wait[1].why == F4Q_OK, "both waits kept");
        CHECK(r.wait[0].wr_op == 0x49u && r.wait[0].wr_val == 1u && r.wait[0].addr == LABEL, "wait 1: the release's value");
        CHECK(r.wait[1].wr_val == 7u && r.wait[1].wr_at > r.wait[0].at, "wait 2: its own release");
        CHECK((r.flags & F4WF_DMA) && (r.flags & F4WF_WAIT), "the flags still say what was seen");
        /* the patch SKIP makes: one word a dispatch; the range walks the same, minus the dispatches */
        W p = w;
        for (uint32_t d = 0; d < r.ndisp; d++)
            p[r.disp_at[d]] = (r.disp_h[d] & 0x3fff0000u) | 0xc0001000u;
        const f4_taa_rec r2 = walk(p);
        CHECK(r2.verdict == F4W_NODISP && r2.packets == r.packets && r2.walked == r.walked && r2.nwait == 2u &&
                  r2.wait[0].why == F4Q_OK && r2.wait[1].why == F4Q_OK,
              "patched: the same packets, no dispatch, the waits still satisfied");
        uint32_t diff = 0;
        for (size_t i = 0; i < w.size(); i++)
            diff += w[i] != p[i];
        CHECK(diff == 2u, "exactly one word a dispatch changed");
    }
    /* 2. the wait BEFORE its release: the last writer is the fill (0), == 1 is not satisfied */
    {
        W w;
        dma_fill(w, LABEL, 0u, 8u);
        dispatch(w, 240, 135);
        wait(w, MEM_EQ, LABEL, 1u, 0xffffffffu);
        release32(w, LABEL, 1u);
        const f4_taa_rec r = walk(w);
        CHECK(r.verdict == F4W_REFUSED && r.wait[0].why == F4Q_NOTSAT && r.wait[0].wr_op == 0x50u, "a wait a shader has to satisfy");
        CHECK(r.why_at == 7u + 5u && ((r.why_h >> 8) & 0xffu) == 0x3cu, "the refusal names the wait");
    }
    /* 3. nobody in the range writes the address */
    {
        W w;
        dispatch(w, 240, 135);
        release32(w, OTHER, 1u);
        wait(w, MEM_EQ, LABEL, 1u, 0xffffffffu);
        const f4_taa_rec r = walk(w);
        CHECK(r.verdict == F4W_REFUSED && r.wait[0].why == F4Q_NOWRITER && r.wait[0].wr_op == 0u, "no writer in the range");
    }
    /* 4. a register wait; an unknown control bit; write-wait-write; function 7; an unaligned address; another size */
    {
        /* register; an unnamed bit; OPERATION; function 7; unaligned; the 0x93 wait's cache policy; functions 0 1 2 6 */
        const uint32_t ctl[10] = {0x03u, MEM_EQ | 0x800u, MEM_EQ | 0x40u, 0x17u, MEM_EQ, 0x06000115u, 0x10u, 0x11u, 0x12u, 0x16u};
        const uint32_t want[10] = {F4Q_REG, F4Q_CTL, F4Q_CTL, F4Q_CTL, F4Q_ADDR, F4Q_CTL, F4Q_CTL, F4Q_CTL, F4Q_CTL, F4Q_CTL};
        for (int k = 0; k < 10; k++)
        {
            W w;
            dispatch(w, 240, 135);
            release32(w, LABEL, 1u);
            wait(w, ctl[k], k == 4 ? LABEL + 1u : LABEL, 1u, 0xffffffffu);
            const f4_taa_rec r = walk(w);
            CHECK(r.verdict == F4W_REFUSED && r.wait[0].why == want[k], "a wait outside the rule is refused");
        }
        W w;
        dispatch(w, 240, 135);
        release32(w, LABEL, 1u);
        add(w, {0xc0043c00u, MEM_EQ, (uint32_t)LABEL, (uint32_t)(LABEL >> 32), 1u, 0xffffffffu}); /* six words */
        const f4_taa_rec r = walk(w);
        CHECK(r.verdict == F4W_REFUSED && r.wait[0].why == F4Q_SIZE, "a WAIT_REG_MEM of another length");
    }
    /* 5. the value is not known: a copy from memory over the label after the release; a timestamp; a 7-word release */
    {
        W w;
        dispatch(w, 240, 135);
        release32(w, LABEL, 1u);
        dma_copy(w, LABEL - 16u, OTHER, 64u);
        wait(w, MEM_EQ, LABEL, 1u, 0xffffffffu);
        f4_taa_rec r = walk(w);
        CHECK(r.verdict == F4W_REFUSED && r.wait[0].why == F4Q_UNKVAL && r.wait[0].wr_op == 0x50u, "a copy over the label");
        w.clear();
        dispatch(w, 240, 135);
        release_ts(w, LABEL);
        wait(w, 0x14u, LABEL, 0u, 0xffffffffu); /* != 0 */
        r = walk(w);
        CHECK(r.verdict == F4W_REFUSED && r.wait[0].why == F4Q_UNKVAL, "a timestamp's value is not known");
        w.clear();
        dispatch(w, 240, 135);
        add(w, {0xc0054900u, 0x0000c52du, 0x20000000u, (uint32_t)LABEL, (uint32_t)(LABEL >> 32), 1u, 0u}); /* seven */
        wait(w, MEM_EQ, LABEL, 1u, 0xffffffffu);
        r = walk(w);
        CHECK(r.verdict == F4W_REFUSED && r.wait[0].why == F4Q_UNKVAL, "a RELEASE_MEM of another length may write anywhere");
        w.clear();
        dispatch(w, 240, 135);
        add(w, {0xc0055000u, (2u << 29) | (3u << 20), 1u, 0u, (uint32_t)LABEL, (uint32_t)(LABEL >> 32), 0x00200008u});
        wait(w, MEM_EQ, LABEL, 1u, 0xffffffffu);
        r = walk(w);
        CHECK(r.verdict == F4W_REFUSED && r.wait[0].why == F4Q_UNKVAL, "a byte count the two layouts read differently");
    }
    /* 5b. every kept packet that may write memory is a writer: after one of them over the label, the release's value
     * no longer stands. A two-word EVENT_WRITE writes nothing: the wait stays kept */
    {
        const uint32_t eop[6] = {0xc0044700u, 0x00000528u, (uint32_t)LABEL, (uint32_t)(LABEL >> 32) | (1u << 29), 2u, 0u};
        const uint32_t eos[5] = {0xc0034800u, 0x00000407u, (uint32_t)LABEL, (uint32_t)(LABEL >> 32), 2u};
        const uint32_t zpass[4] = {0xc0024600u, 0x00000115u, (uint32_t)(LABEL - 64u), (uint32_t)(LABEL >> 32)};
        const uint32_t ev5[5] = {0xc0034600u, 0x00000115u, 0u, 0u, 0u};
        const uint32_t rel_dst2[8] = {0xc0064900u, 0x0000c52du, 0x20020000u, 0u, 0u, 1u, 0u, 0u};
        const uint32_t dma_dst2[7] = {0xc0055000u, (2u << 29) | (2u << 20), 1u, 0u, 0u, 0u, 8u};
        const struct
        {
            const uint32_t *p;
            size_t n;
            uint32_t op;
            const char *what;
        } k[6] = {{eop, 6, 0x47u, "EVENT_WRITE_EOP after the release"},
                  {eos, 5, 0x48u, "EVENT_WRITE_EOS after the release"},
                  {zpass, 4, 0x46u, "a 4-word EVENT_WRITE whose page holds the label"},
                  {ev5, 5, 0x46u, "an EVENT_WRITE of another length"},
                  {rel_dst2, 8, 0x49u, "a RELEASE_MEM with DST_SEL 2"},
                  {dma_dst2, 7, 0x50u, "a DMA_DATA with DST_SEL 2"}};
        for (int i = 0; i < 6; i++)
        {
            W w;
            dispatch(w, 240, 135);
            release32(w, LABEL, 1u);
            w.insert(w.end(), k[i].p, k[i].p + k[i].n);
            wait(w, MEM_EQ, LABEL, 1u, 0xffffffffu);
            const f4_taa_rec r = walk(w);
            CHECK(r.verdict == F4W_REFUSED && r.wait[0].why == F4Q_UNKVAL && r.wait[0].wr_op == k[i].op, k[i].what);
        }
        W w;
        dispatch(w, 240, 135);
        release32(w, LABEL, 1u);
        add(w, {0xc0004600u, 0x00000407u});                                               /* the event alone */
        add(w, {0xc0024600u, 0x00000115u, (uint32_t)OTHER + 0x2000u, (uint32_t)(OTHER >> 32)}); /* a sample elsewhere */
        add(w, {0xc0055000u, (2u << 29) | (1u << 20), 0u, 0u, (uint32_t)LABEL, (uint32_t)(LABEL >> 32), 8u}); /* to GDS */
        wait(w, MEM_EQ, LABEL, 1u, 0xffffffffu);
        const f4_taa_rec r = walk(w);
        CHECK(r.verdict == F4W_OK && r.wait[0].why == F4Q_OK && r.wait[0].wr_op == 0x49u,
              "a 2-word EVENT_WRITE, a sample elsewhere and a DMA to GDS do not touch the label");
    }
    /* 6. the 64-bit value's halves; the mask; each function */
    {
        W w;
        dispatch(w, 240, 135);
        release64(w, LABEL, 0x0000000500000009ull);
        wait(w, MEM_EQ, LABEL + 4u, 5u, 0xffffffffu);
        wait(w, MEM_EQ_PFP, LABEL, 1u, 0x1u);
        const f4_taa_rec r = walk(w);
        CHECK(r.verdict == F4W_OK && r.wait[0].wr_val == 5u && r.wait[1].wr_val == 9u, "the high and the low half, masked");
        CHECK(f4pm_wait_passes(0, 0, 0, 1) && f4pm_wait_passes(1, 1, ~0u, 2) && !f4pm_wait_passes(1, 2, ~0u, 2) &&
                  f4pm_wait_passes(2, 2, ~0u, 2) && f4pm_wait_passes(3, 0x12, 0xf, 2) && f4pm_wait_passes(4, 3, ~0u, 2) &&
                  !f4pm_wait_passes(4, 2, ~0u, 2) && f4pm_wait_passes(5, 2, ~0u, 2) && !f4pm_wait_passes(5, 1, ~0u, 2) &&
                  f4pm_wait_passes(6, 3, ~0u, 2) && !f4pm_wait_passes(6, 2, ~0u, 2) && !f4pm_wait_passes(7, 2, ~0u, 2),
              "the functions");
    }
    /* 7. what F4f refused stays refused: the console's 64-bit wait (the driver's own barrier), WRITE_DATA, an IB */
    {
        W w;
        dispatch(w, 240, 135);
        release32(w, LABEL, 1u);
        add(w, {0xc0079300u, 0x06000115u, (uint32_t)LABEL, (uint32_t)(LABEL >> 32), 1u, 0u, 0xffffffffu, 0xffffffffu, 0x40u});
        f4_taa_rec r = walk(w);
        CHECK(r.verdict == F4W_REFUSED && r.nwait == 0u && ((r.why_h >> 8) & 0xffu) == 0x93u, "0x93 is refused by name");
        w.clear();
        dispatch(w, 240, 135);
        add(w, {0xc0023700u, 0u, 0u, 0u});
        r = walk(w);
        CHECK(r.verdict == F4W_REFUSED, "WRITE_DATA");
        w.clear();
        dispatch(w, 240, 135);
        add(w, {0xc0023f00u, 0u, 0u, 0u});
        r = walk(w);
        CHECK(r.verdict == F4W_REFUSED && r.nib == 1u, "INDIRECT_BUFFER");
        w.clear();
        add(w, {0xc0054100u, 0u, 0u, 0u, 0u, 0u, 0u}); /* CP_DMA, and a DMA_DATA of another length */
        dispatch(w, 240, 135);
        r = walk(w);
        CHECK(r.verdict == F4W_REFUSED, "CP_DMA");
        w.clear();
        add(w, {0xc0045000u, 0u, 0u, 0u, 0u, 0u});
        dispatch(w, 240, 135);
        r = walk(w);
        CHECK(r.verdict == F4W_REFUSED, "a DMA_DATA of six words");
    }
    /* 8. more waits than the list; more writers than are remembered (the old one falls out: no writer) */
    {
        W w;
        dispatch(w, 240, 135);
        release32(w, LABEL, 1u);
        for (int k = 0; k < 5; k++)
            wait(w, MEM_EQ, LABEL, 1u, 0xffffffffu);
        f4_taa_rec r = walk(w);
        CHECK(r.verdict == F4W_REFUSED && r.nwait == 5u, "a fifth wait refuses the frame");
        w.clear();
        dispatch(w, 240, 135);
        release32(w, LABEL, 1u);
        for (uint32_t k = 0; k < F4_TAA_MAX_WR; k++)
            release32(w, OTHER + 16u * k, 1u);
        wait(w, MEM_EQ, LABEL, 1u, 0xffffffffu);
        r = walk(w);
        CHECK(r.verdict == F4W_REFUSED && r.wait[0].why == F4Q_NOWRITER, "a writer too far back counts as none");
    }
    /* 9. no wait at all: as F4f (and a DMA_DATA alone no longer refuses) */
    {
        W w;
        dma_copy(w, OTHER, LABEL, 64u);
        state(w);
        dispatch(w, 240, 135);
        const f4_taa_rec r = walk(w);
        CHECK(r.verdict == F4W_OK && r.nwait == 0u && r.ndisp == 1u, "DMA_DATA is kept");
    }
    /* 10. F4q: the shape guard on the console's own words, worked out from the pair running */
    {
        const f4_taa_rec n1440 = walk_dump(k_dump_469, 97), q1080 = walk_dump(k_dump_3380, 97),
                         k4 = walk_dump(k_dump_1701, 97), f1080 = walk_dump(k_dump_4330, 143),
                         f1440 = walk_dump(k_dump_24642, 143);
        CHECK(f4q_shape_ok(&n1440, 2560, 1440, 2560, 1440), "native 1440p, 97 words: the plain shape");
        CHECK(f4q_shape_ok(&q1080, 1920, 1080, 2560, 1440), "1080p -> 1440p, 97 words: the plain shape");
        CHECK(f4q_shape_ok(&k4, 1920, 1080, 3840, 2160), "1080p -> 4K, 97 words: the plain shape");
        CHECK(!f4q_shape_ok(&q1080, 1920, 1080, 3840, 2160), "1080p -> 1440p words judged against a 4K pair: not it");
        CHECK(!f4q_shape_ok(&n1440, 1920, 1080, 2560, 1440), "native words judged against a 1080p render: not it");
        CHECK(f1080.verdict == F4W_OK && f1080.ndisp == 3u, "Focus at 1080p: every packet on the list, 3 dispatches");
        CHECK(!f4q_shape_ok(&f1080, 1920, 1080, 2560, 1440), "Focus at 1080p, 143 words: odd");
        CHECK(f1080.disp_w[2][0] == 120u && f1080.disp_w[2][1] == 68u, "Focus' third pass: half the render / 8");
        CHECK(!f4q_shape_ok(&f1440, 2560, 1440, 2560, 1440), "Focus at native 1440p, 143 words: odd");
        CHECK(f1440.disp_w[2][0] == 160u && f1440.disp_w[2][1] == 90u, "Focus' third pass at 1440p: 160 x 90");
    }
    /* 11. F4r (THIET-KE-F4R P4): the first DMA_DATA - the TAA's 208-byte constants' source, from the console's words */
    {
        const f4_taa_rec k4 = walk_dump(k_dump_1701, 97), n1440 = walk_dump(k_dump_469, 97);
        CHECK(k4.ndma == 1u && k4.dma_src == 0x104bbddb90ull, "1080p -> 4K: one DMA_DATA, its source");
        CHECK(f4pm_dma_src(k4.dma_ctl) == 3u && (k4.dma_bytes & 0x3ffffffu) == 208u, "from an address via L2, 208 bytes");
        CHECK(n1440.ndma == 1u && n1440.dma_src == 0x104c1bdb10ull, "native 1440p: its own source");
    }
    printf("pm4_walk_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed != 0;
}
