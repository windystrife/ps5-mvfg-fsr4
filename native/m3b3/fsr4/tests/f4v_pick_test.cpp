/* f4v_pick_test.cpp - host test of f4v_pick.h (F4v, THIET-KE-F4V-SHOT.md 7.1 H1):
 *   bash native/m3b3/fsr4/tests/run_f4v_test.sh
 * (1) no pin: exactly take_buffer's old round robin; (2) a pin: never returned, the other three in turn, skips
 * counted; (3) a VideoOut queue with p flips pending and take_buffer's rule "free once its last flip is older than
 * the one on screen" (loop_label_inline.inc): the buffer handed out is never on screen nor queued, with the ring of 4
 * and the ring of 3 (one pinned), and how often each has to wait; (4) f4v_kind_ok, all 3 x 2 cases. */
#include "../f4v_pick.h"
#include <cstdio>
#include <cstdlib>
#include <deque>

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

static uint32_t g_seed = 12345u;
static uint32_t rnd(void)
{
    g_seed = g_seed * 1664525u + 1013904223u;
    return g_seed >> 8;
}

/* (3): flips go into a queue that VideoOut drains one per vblank; a buffer is free when its last flip is older than
 * (flips - p - 1), p the flips still queued - the rule of take_buffer. Returns the share of takes that had to wait. */
static double sim(int pin, int steps)
{
    uint32_t rr = 0;
    uint64_t skips = 0, flips = 0;
    int64_t last[4] = {-1000, -1000, -1000, -1000};
    std::deque<uint32_t> q; /* the buffers of the flips still queued, oldest first */
    int64_t on_screen = -1; /* the buffer VideoOut shows */
    uint64_t waits = 0;
    for (int s = 0; s < steps; s++)
    {
        /* VideoOut takes 0..2 queued flips between two takes (a busy or an idle moment) */
        const int drain = (int)(rnd() % 3u);
        for (int d = 0; d < drain && !q.empty(); d++)
        {
            on_screen = q.front();
            q.pop_front();
        }
        const uint32_t b = f4v_next_buf(&rr, pin, &skips);
        CHECK(pin < 0 || b != (uint32_t)pin, "the pinned buffer was handed out");
        bool waited = false;
        for (int i = 0; i < 16; i++)
        {
            const int64_t p = (int64_t)q.size();
            if (last[b] < (int64_t)flips - p - 1)
                break;
            waited = true;
            if (!q.empty()) /* a vblank */
            {
                on_screen = q.front();
                q.pop_front();
            }
        }
        if (waited)
            waits++;
        /* free by the rule: it is neither on screen nor queued */
        bool queued = false;
        for (uint32_t x : q)
            queued |= x == b;
        CHECK(!queued, "a buffer still queued for a flip was handed out");
        CHECK(on_screen != (int64_t)b, "the buffer on screen was handed out");
        /* the flip; VideoOut's queue holds 2 at most here (a third waits a vblank, as flip_retry) */
        while (q.size() >= 2)
        {
            on_screen = q.front();
            q.pop_front();
        }
        last[b] = (int64_t)flips;
        flips++;
        q.push_back(b);
    }
    return (double)waits / (double)steps;
}

int main()
{
    /* (1) */
    {
        uint32_t rr = 0, old = 0;
        uint64_t skips = 0;
        bool same = true;
        for (int i = 0; i < 10000; i++)
        {
            const uint32_t b = f4v_next_buf(&rr, -1, &skips);
            const uint32_t ob = old;
            old = (old + 1u) & 3u;
            same &= b == ob && rr == old;
        }
        CHECK(same, "no pin: not the old round robin");
        CHECK(skips == 0, "no pin: a skip counted");
    }
    /* (2) */
    for (int pin = 0; pin < 4; pin++)
    {
        for (uint32_t start = 0; start < 4; start++)
        {
            uint32_t rr = start;
            uint64_t skips = 0;
            int count[4] = {0, 0, 0, 0};
            uint32_t prev = 99;
            bool repeat = false;
            for (int i = 0; i < 3000; i++)
            {
                const uint32_t b = f4v_next_buf(&rr, pin, &skips);
                count[b]++;
                repeat |= b == prev;
                prev = b;
            }
            CHECK(count[pin] == 0, "a pin: the pinned buffer handed out");
            for (int x = 0; x < 4; x++)
                if (x != pin)
                    CHECK(count[x] == 1000, "a pin: the other three not in turn");
            CHECK(!repeat, "a pin: the same buffer twice in a row");
            CHECK(skips == 1000 || skips == 999, "a pin: skips miscounted");
            CHECK(rr <= 3u, "rr out of range");
        }
    }
    {
        uint32_t rr = 2;
        uint64_t skips = 0;
        CHECK(f4v_next_buf(&rr, 7, &skips) == 2 && skips == 0, "a pin out of 0..3 is no pin");
        CHECK(f4v_next_buf(&rr, 3, nullptr) == 0, "skips may be null");
    }
    /* (3) */
    const double w4 = sim(-1, 20000);
    double w3 = 0.0;
    for (int pin = 0; pin < 4; pin++)
        w3 += sim(pin, 20000) / 4.0;
    printf("waits per take: ring of 4 %.2f %%, ring of 3 (one pinned) %.2f %%\n", w4 * 100.0, w3 * 100.0);
    CHECK(w3 >= w4, "the ring of 3 waits less than the ring of 4");
    /* (4) */
    CHECK(f4v_kind_ok(F4V_WANT_ANY, 0) && f4v_kind_ok(F4V_WANT_ANY, 1), "any");
    CHECK(f4v_kind_ok(F4V_WANT_REAL, 0) && !f4v_kind_ok(F4V_WANT_REAL, 1), "real");
    CHECK(!f4v_kind_ok(F4V_WANT_GEN, 0) && f4v_kind_ok(F4V_WANT_GEN, 1), "gen");
    printf("f4v_pick_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
