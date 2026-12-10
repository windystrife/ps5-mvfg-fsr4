/* Host test of the preset key's safety net (native/one/ssk_build.h, F4z3; THIET-KE-F4Z3-FULL-GFX.md v2 1.4, T9).
 * Checks the 51 bytes against the design's listing, every rel32 (two of them have an imm8 after: +5), and on x86-64
 * RUNS the piece: a hit (al = 1), a miss (al = 0: the loader is called again with the manager, 0xcafed00d and the
 * block, the block's key is 0xcafed00d again, KEYHIT = 2), and garbage in the high bits of eax.
 *   bash native/one/tests/run_ssk_test.sh */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <sys/mman.h>
#include "../ssk_build.h"

static int fails = 0, checks = 0;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        checks++;                                                                                                      \
        if (!(c)) {                                                                                                    \
            fails++;                                                                                                   \
            printf("FAIL: " __VA_ARGS__);                                                                              \
            printf("\n");                                                                                              \
        }                                                                                                              \
    } while (0)

/* the design's listing (1.4), rel32s zero */
static const char *DOC_HEX = "84c07523504889dfbe0dd0feca4c89e2418"
                             "9b42498060000e800000000"
                             "58c605000000000"
                             "2eb07c605000000000"
                             "1e900000000";

static uint32_t tgt(const uint8_t *c, uint32_t va, uint32_t at, uint32_t end) {
    int32_t r;
    memcpy(&r, c + at, 4);
    return va + end + (uint32_t)r;
}

static void test_bytes(void) {
    CHECK(strlen(DOC_HEX) == 2u * SSK_LEN, "the listing is %zu bytes", strlen(DOC_HEX) / 2);
    uint8_t want[SSK_LEN];
    for (unsigned i = 0; i < SSK_LEN; i++) {
        unsigned b;
        sscanf(DOC_HEX + 2 * i, "%2x", &b);
        want[i] = (uint8_t)b;
    }
    CHECK(memcmp(want, SSK_CODE, SSK_LEN) == 0, "SSK_CODE is the design's listing");
    static const uint32_t vas[] = {SSK_PREF, 0x8f69400u, 0x8f6c000u - SSK_LEN};
    for (unsigned k = 0; k < 3; k++) {
        uint8_t c[SSK_LEN];
        const uint32_t va = vas[k], go = 0x8f6bb80u;
        ssk_build(c, va, go);
        CHECK(tgt(c, va, SSK_REL_LOAD, 0x1d) == SSK_LOAD, "the call goes to the loader (at %#x)", va);
        CHECK(tgt(c, va, SSK_REL_MISS, 0x25) == SSK_KEYHIT, "the miss write goes to KEYHIT (+5)");
        CHECK(tgt(c, va, SSK_REL_HIT, 0x2e) == SSK_KEYHIT, "the hit write goes to KEYHIT (+5)");
        CHECK(tgt(c, va, SSK_REL_GO, 0x33) == go && ssk_go_target(c, va) == go, "the jmp goes on to the piece");
        CHECK(ssk_is_ours(c, va), "a built piece is recognised");
        c[0x0a] ^= 1;
        CHECK(!ssk_is_ours(c, va), "a changed byte is not ours");
    }
    CHECK(SSK_KEYHIT == 0xe7c7bf0u && SSK_KEYHIT + 4u <= 0xe7c7c00u, "KEYHIT below the v3 OLD");
}

#if defined(__x86_64__)
static uint8_t *R;
#define R_SSK 0x000u
#define R_LOAD 0x100u /* trampoline to fake_load, recording rsp */
#define R_GO 0x180u
#define R_KEYHIT 0x200u
#define R_RSP 0x208u
#define R_LEN 0x1000u
static uint32_t A(uint32_t off) { return (uint32_t)(uintptr_t)(R + off); }

static int g_calls;
static uint64_t g_mgr;
static uint32_t g_key;
static uint8_t *g_blk;
static uint8_t fake_load(uint64_t mgr, uint32_t key, uint8_t *blk) {
    g_calls++, g_mgr = mgr, g_key = key, g_blk = blk;
    return 1;
}

static uint8_t run(uint64_t rax_in, uint64_t mgr, uint8_t *blk) {
    uint64_t rax = rax_in;
    void *fn = R + R_SSK;
    __asm__ volatile("mov %%rsp, %%r13\n\t" /* rsp % 16 == 0 at the call, as at the game's site; past the red zone */
                     "and $-16, %%rsp\n\t"
                     "sub $128, %%rsp\n\t"
                     "mov %[blk], %%r12\n\t"
                     "mov %[mgr], %%rbx\n\t"
                     "call *%[fn]\n\t"
                     "mov %%r13, %%rsp\n\t"
                     : "+a"(rax)
                     : [blk] "r"(blk), [mgr] "r"(mgr), [fn] "r"(fn)
                     : "rbx", "r12", "r13", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11", "memory", "cc");
    return (uint8_t)rax;
}

static void test_run(void) {
    R = mmap(0, R_LEN, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (R == MAP_FAILED) {
        printf("ssk_test: no 32-bit RWX memory here - the run cases are skipped\n");
        return;
    }
    /* the loader: mov [rip+RSP], rsp; movabs rax, fake_load; jmp rax */
    uint8_t *t = R + R_LOAD;
    t[0] = 0x48, t[1] = 0x89, t[2] = 0x25;
    const int32_t rr = (int32_t)(A(R_RSP) - (A(R_LOAD) + 7));
    memcpy(t + 3, &rr, 4);
    t[7] = 0x48, t[8] = 0xb8;
    const uint64_t f = (uint64_t)(uintptr_t)&fake_load;
    memcpy(t + 9, &f, 8);
    t[17] = 0xff, t[18] = 0xe0;
    R[R_GO] = 0xb0, R[R_GO + 1] = 0x77, R[R_GO + 2] = 0xc3; /* the Series S piece: mov al, 0x77; ret */
    ssk_build_at(R + R_SSK, A(R_SSK), A(R_LOAD), A(R_KEYHIT), A(R_GO));
    static uint8_t blk[0x6a0];
    static const struct {
        uint64_t rax;
        int hit;
    } cases[] = {{1, 1}, {0, 0}, {0x12345600u, 0}, {0x12345601u, 1}, {0xffffffffffffff00ull, 0}};
    for (unsigned k = 0; k < sizeof(cases) / sizeof(cases[0]); k++) {
        memset(blk, 0xab, sizeof(blk));
        const uint32_t xkey = 0xbeefbabeu;
        memcpy(blk + 0x698, &xkey, 4);
        memset(R + R_KEYHIT, 0, 16);
        g_calls = 0, g_mgr = 0, g_key = 0, g_blk = 0;
        const uint8_t al = run(cases[k].rax, 0x1122334455ull, blk);
        uint32_t keyhit, key;
        memcpy(&keyhit, R + R_KEYHIT, 4);
        memcpy(&key, blk + 0x698, 4);
        uint64_t rsp;
        memcpy(&rsp, R + R_RSP, 8);
        CHECK(al == 0x77, "case %u: goes on to the piece (al %#x)", k, al);
        if (cases[k].hit) {
            CHECK(keyhit == 1 && g_calls == 0 && key == xkey, "case %u (eax %#llx): a hit - KEYHIT 1, no reload, key "
                  "kept (KEYHIT %u, calls %d)", k, (unsigned long long)cases[k].rax, keyhit, g_calls);
        } else {
            CHECK(keyhit == 2 && g_calls == 1, "case %u (eax %#llx): a miss - KEYHIT 2, one reload (KEYHIT %u, calls %d)",
                  k, (unsigned long long)cases[k].rax, keyhit, g_calls);
            CHECK(g_mgr == 0x1122334455ull && g_key == 0xcafed00du && g_blk == blk, "case %u: the reload's arguments", k);
            CHECK(key == 0xcafed00du, "case %u: the block's key is the base key again", k);
            CHECK((rsp & 15u) == 8u, "case %u: the loader is entered with an ABI stack (rsp %% 16 = %llu)", k,
                  (unsigned long long)(rsp & 15u));
        }
        CHECK(R[R_KEYHIT + 1] == 0 && R[R_KEYHIT + 2] == 0 && R[R_KEYHIT + 3] == 0 && R[R_KEYHIT + 4] == 0,
              "case %u: only KEYHIT's first byte is written", k);
        int same = 1;
        for (unsigned o = 0; o < sizeof(blk); o++)
            same &= o >= 0x698 && o < 0x69c ? 1 : blk[o] == 0xab;
        CHECK(same, "case %u: nothing else in the block changes", k);
    }
    munmap(R, R_LEN);
}
#endif

int main(void) {
    test_bytes();
#if defined(__x86_64__)
    test_run();
#else
    printf("ssk_test: not x86-64 - the run cases are skipped\n");
#endif
    printf("ssk_test: %s (%d checks, %d failed)\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails != 0;
}
