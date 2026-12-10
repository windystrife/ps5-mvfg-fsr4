/* Host test of the Series S settings' bytes and table (native/one/seriess_build.h, F4z2; THIET-KE-F4Z2-SERIES-S.md v2
 * section 6). Builds the piece, checks every rel32 and the bytes against the design's assembled string, builds and
 * checks tables, and on x86-64 RUNS the piece over hostile settings blocks (out-of-range values, the sun shadow set,
 * the water pair, bool neighbours, rows outside the block, a bit above 63).
 *   bash native/one/tests/run_seriess_test.sh */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <sys/mman.h>
#include "../seriess_build.h"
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

/* THIET-KE 4.2, the assembled piece with its six rel32 zero */
static const char *DOC_HEX =
    "48891d00000000ff0500000000488d3500000000488d3d000000004531c90fb70e0fb65602440fb646038b46044883c60c41d1e14183e0"
    "3fd1ea410f92c3747081f99c06000077d6458b140c4584db7404450fb6d246891487443b56fc77bf83fa0272ba743483fa04740d723883"
    "fa0575ac41f6c10274a64139c274a14584db75064189040ceb044188040c4180c9014c0fab0500000000eb844139c20f867bffffffebd8"
    "4139c20f8370ffffffebcde900000000";

static uint32_t target(const uint8_t *c, uint32_t va, uint32_t at) {
    int32_t r;
    memcpy(&r, c + at, 4);
    return va + at + 4u + (uint32_t)r;
}

static const struct ss_row *row(const char *name) {
    for (int i = 0; i < SS3_NROWS; i++)
        if (strcmp(k_ss_rows[i].name, name) == 0)
            return &k_ss_rows[i];
    printf("FAIL: no row %s\n", name);
    exit(1);
}

static void put32(uint8_t *blk, unsigned off, uint32_t v) { memcpy(blk + off, &v, 4); }
static uint32_t get32(const uint8_t *blk, unsigned off) {
    uint32_t v;
    memcpy(&v, blk + off, 4);
    return v;
}
static uint32_t cur_of(const uint8_t *blk, const struct ss_row *r) {
    return r->type == SS_T_BOOL ? blk[r->off] : get32(blk, r->off);
}
static void set_of(uint8_t *blk, const struct ss_row *r, uint32_t v) {
    if (r->type == SS_T_BOOL)
        blk[r->off] = (uint8_t)v;
    else
        put32(blk, r->off, v);
}

static void test_bytes(void) {
    uint8_t want[SS_LEN];
    CHECK(strlen(DOC_HEX) == 2u * SS_LEN, "the design's string is %zu bytes, SS_LEN %u", strlen(DOC_HEX) / 2, SS_LEN);
    for (unsigned i = 0; i < SS_LEN; i++) {
        unsigned b;
        sscanf(DOC_HEX + 2 * i, "%2x", &b);
        want[i] = (uint8_t)b;
    }
    CHECK(memcmp(want, SS_CODE, SS_LEN) == 0, "SS_CODE differs from the design's assembled bytes");
    static const uint32_t vas[] = {SS_PREF, 0x8f69440u, 0x8f6c000u - SS_LEN, 0x8f69300u};
    for (size_t k = 0; k < sizeof(vas) / sizeof(vas[0]); k++) {
        const uint32_t va = vas[k], tab = 0x9ec9100u;
        uint8_t c[SS_LEN];
        ss_build(c, va, tab);
        CHECK(target(c, va, SS_REL_MGR) == SS_SLOT_MGR, "MGR rel32 at %#x", va);
        CHECK(target(c, va, SS_REL_RUNS) == SS_SLOT_RUNS, "RUNS rel32 at %#x", va);
        CHECK(target(c, va, SS_REL_TAB) == tab, "table rel32 at %#x", va);
        CHECK(target(c, va, SS_REL_OLD) == SS_OLD, "OLD rel32 at %#x", va);
        CHECK(target(c, va, SS_REL_MASK) == SS_SLOT_MASK, "MASK rel32 at %#x", va);
        CHECK(target(c, va, SS_REL_JMP) == SS_CALLEE, "jmp rel32 at %#x", va);
        uint8_t z[SS_LEN];
        memcpy(z, c, SS_LEN);
        static const unsigned rels[] = {SS_REL_MGR, SS_REL_RUNS, SS_REL_TAB, SS_REL_OLD, SS_REL_MASK, SS_REL_JMP};
        for (size_t i = 0; i < 6; i++)
            memset(z + rels[i], 0, 4);
        CHECK(memcmp(z, SS_CODE, SS_LEN) == 0, "bytes besides the rel32 differ at %#x", va);
        /* no data rel32 points into the code padding (a console runs it execute-only) */
        for (size_t i = 0; i < 5; i++) {
            const uint32_t t = target(c, va, rels[i]);
            CHECK(t < 0x8f69300u || t >= 0x8f6c000u, "rel32 %zu points into the code area (%#x)", i, t);
        }
        uint8_t h[5];
        ss_hook(h, va);
        CHECK(h[0] == 0xe8 && ss_hook_target(h) == va, "hook to %#x", va);
    }
    CHECK(ss_hook_target(SS_SITE_ORIG) == SS_CALLEE, "the site's own call goes to 0x3f71360");
    CHECK(memcmp(SS_CTX_ORIG + 5, SS_SITE_ORIG, 5) == 0, "the context ends with the site");
    CHECK(SS_TAB_LEN == 552u, "the table is %u bytes", SS_TAB_LEN);
    CHECK(SS_ROWS_MAGIC == 0x5353022du, "rows magic %#x", SS_ROWS_MAGIC);
}

static int count_kind(const uint8_t *tab, int writes_only) {
    int n = 0;
    for (int i = 0; i < SS_NROWS; i++) {
        const uint8_t k = tab[i * SS_ROW_LEN + 2];
        n += writes_only ? (k >> 1) != SS_OP_NOTE : 1;
    }
    return n;
}

static void test_tables(void) {
    static uint8_t tab[SS_TAB_LEN];
    /* the rows themselves */
    for (int i = 0; i < SS_NROWS; i++) {
        const struct ss_row *r = &k_ss_rows[i];
        CHECK(r->off == r->gfx_off - 0x808u, "%s: block offset", r->name);
        CHECK(r->off >= SS_OFF_LO && r->off <= SS_OFF_HI, "%s: offset in 0x450..0x5df", r->name);
        CHECK((r->kind & 1u) == (r->type == SS_T_BOOL), "%s: bool <=> odd kind", r->name);
        CHECK(!r->has_l1 || r->l1 <= r->max, "%s: l1 <= max", r->name);
        CHECK(!r->has_l2 || r->l2 <= r->max, "%s: l2 <= max", r->name);
    }
    const struct ss_row *dsq = row("DirectionalShadowQuality");
    CHECK((dsq->kind >> 1) == SS_OP_SET && dsq->l1 == 1 && !dsq->has_l2, "sun shadow: set 1, no l2 (C1)");
    CHECK(dsq->nchoices == 1 && strcmp(dsq->choice[0], "medium") == 0, "sun shadow: only MEDIUM to choose (C1)");
    CHECK(row("WaterReflectionResY")->after == row("WaterReflectionResX")->bit, "the water pair");
    CHECK(!row("SmallCullThreshold")->has_l1 && row("SmallCullThreshold")->has_l2, "small cull: level 2 only (N12)");
    for (int level = 0; level <= 2; level++)
        for (int allow = 0; allow <= 1; allow++) {
            const int w = ss_table_build(tab, level, 0, 0, 0, allow);
            const int want = !allow ? 0 : level == 0 ? 0 : level == 1 ? 40 : 43;
            CHECK(w == want && count_kind(tab, 1) == want, "level %d allow %d: %d rows write (want %d)", level, allow,
                  w, want);
            CHECK(count_kind(tab, 0) == SS_NROWS, "always %d rows", SS_NROWS);
            const char *why = ss_table_check(tab);
            CHECK(!why, "level %d allow %d: the table's own check: %s", level, allow, why ? why : "");
            for (int i = 0; i < SS_NROWS; i++) {
                const uint8_t *p = tab + i * SS_ROW_LEN;
                if (p[3] == dsq->bit) {
                    uint32_t v;
                    memcpy(&v, p + 4, 4);
                    CHECK((p[2] >> 1) == SS_OP_NOTE || ((p[2] >> 1) == SS_OP_SET && v == 1), "sun shadow row: set 1 or "
                          "note only");
                }
            }
        }
    /* skip and own choices */
    const struct ss_row *soft = row("ShadowSoftShadows"), *rtd = row("RtDynamicShadows");
    ss_table_build(tab, 2, 0, 0, 1ull << rtd->bit, 1);
    CHECK(count_kind(tab, 1) == 42, "level 2 with RtDynamicShadows skipped: 42 rows write");
    {
        const struct ss_row *wx = row("WaterReflectionResX"), *wy = row("WaterReflectionResY");
        ss_table_build(tab, 1, 0, 0, 1ull << wy->bit, 1);
        int notes = 0;
        for (int i = 0; i < SS_NROWS; i++) {
            const uint8_t *p = tab + i * SS_ROW_LEN;
            if ((p[3] == wx->bit || p[3] == wy->bit) && (p[2] >> 1) == SS_OP_NOTE)
                notes++;
        }
        CHECK(notes == 2 && count_kind(tab, 1) == 38, "skipping ResY alone skips the pair (n1)");
        CHECK(!ss_table_check(tab), "the skipped-pair table passes its check");
    }
    /* M5: no row is left out for its parent; VolumetricsLightingQuality has none */
    CHECK(row("VolumetricsLightingQuality")->parent == SS_NO_BIT, "VolumetricsLightingQuality has no parent (M5)");
    const struct ss_own own[] = {{soft->bit, 1}, {row("SmallCullThreshold")->bit, 0x40800000u}, {dsq->bit, 1}};
    ss_table_build(tab, 1, own, 3, 0, 1);
    for (int i = 0; i < SS_NROWS; i++) {
        const uint8_t *p = tab + i * SS_ROW_LEN;
        uint32_t v;
        memcpy(&v, p + 4, 4);
        if (p[3] == soft->bit)
            CHECK((p[2] >> 1) == SS_OP_LOWER && v == 1, "own choice replaces level 1's value");
        if (p[3] == row("SmallCullThreshold")->bit)
            CHECK((p[2] >> 1) == SS_OP_NOTE, "own choice on a row without choices is ignored");
        if (p[3] == dsq->bit)
            CHECK((p[2] >> 1) == SS_OP_SET && v == 1, "own sun shadow choice stays a set 1");
    }
    CHECK(!ss_table_check(tab), "own-choice table passes its check");
    /* the check refuses */
    struct {
        int row;
        int field; /* 0 kind, 1 bit, 2 off, 3 value */
        uint32_t v;
        const char *what;
    } bad[] = {{0, 0, 1, "kind 1"},   {0, 0, 7, "kind 7"},     {0, 0, 11, "kind 11"},     {0, 0, 12, "kind 12"},
               {0, 1, 64, "bit 64"},  {1, 1, 0, "bit twice"},   {0, 2, 0x42c, "off 0x42c"}, {0, 2, 0x44c, "off 0x44c"},
               {0, 2, 0x5e0, "off 0x5e0"}, {1, 3, 4, "value > max"}, {0, 2, 0x5dd, "a u32 at 0x5dd (n2)"},
               {0, 2, 0x45e, "a u32 at 0x45e, not aligned (n2)"}};
    for (size_t k = 0; k < sizeof(bad) / sizeof(bad[0]); k++) {
        ss_table_build(tab, 1, 0, 0, 0, 1);
        uint8_t *p = tab + bad[k].row * SS_ROW_LEN;
        if (bad[k].field == 0)
            p[2] = (uint8_t)bad[k].v;
        else if (bad[k].field == 1)
            p[3] = (uint8_t)bad[k].v;
        else if (bad[k].field == 2) {
            const uint16_t o = (uint16_t)bad[k].v;
            memcpy(p, &o, 2);
        } else
            memcpy(p + 4, &bad[k].v, 4);
        CHECK(ss_table_check(tab) != 0, "the check refuses %s", bad[k].what);
    }
    ss_table_build(tab, 1, 0, 0, 0, 1);
    tab[SS_NROWS * SS_ROW_LEN] = 4;
    CHECK(ss_table_check(tab) != 0, "the check refuses a table without its end row");
}

#if defined(__x86_64__)
/* the piece run natively: one RWX region below 2 GiB so that eboot-style 32-bit addresses work */
static uint8_t *R;
#define R_CALLEE 0x0000u
#define R_PIECE 0x1000u
#define R_TAB 0x2000u
#define R_OLD 0x3000u
#define R_RUNS 0x3100u
#define R_MASK 0x3108u
#define R_MGR 0x3110u
#define R_LEN 0x4000u

static uint32_t A(uint32_t off) { return (uint32_t)(uintptr_t)(R + off); }

static uint8_t run_piece(uint8_t *blk, uint64_t mgr) {
    uint8_t ret;
    void *fn = R + R_PIECE;
    __asm__ volatile("sub $128, %%rsp\n\t" /* keep clear of the red zone */
                     "mov %[blk], %%r12\n\t"
                     "mov %[mgr], %%rbx\n\t"
                     "call *%[fn]\n\t"
                     "add $128, %%rsp\n\t"
                     : "=a"(ret)
                     : [blk] "r"(blk), [mgr] "r"(mgr), [fn] "r"(fn)
                     : "rbx", "r12", "rcx", "rdx", "rsi", "rdi", "r8", "r9", "r10", "r11", "memory", "cc");
    return ret;
}

static void load(const uint8_t *tab, uint32_t len) {
    memset(R + R_TAB, 0, 0x1000);
    memcpy(R + R_TAB, tab, len);
}
static uint64_t mask(void) {
    uint64_t m;
    memcpy(&m, R + R_MASK, 8);
    return m;
}
static uint32_t old(unsigned bit) { return get32(R + R_OLD, bit * 4u); }
static void clear_words(void) { memset(R + R_OLD, 0, 0x200); }

/* a block where every row is at a high in-range value */
static void fill_high(uint8_t *blk) {
    memset(blk, 0xcc, SS_BLOCK_LEN + 0x100);
    for (int i = 0; i < SS_NROWS; i++) {
        const struct ss_row *r = &k_ss_rows[i];
        uint32_t v = r->type == SS_T_QUALITY ? 3 : r->type == SS_T_BOOL ? 1 : r->type == SS_T_FLOAT ? 0x40000000u : 8;
        set_of(blk, r, v);
    }
    put32(blk, row("WaterReflectionResX")->off, 1024);
    put32(blk, row("WaterReflectionResY")->off, 512);
    put32(blk, row("SmallCullThreshold")->off, 0x3f800000u);
    put32(blk, row("VolumetricsQuality")->off, 4);
    put32(blk, row("WaterQuality")->off, 4);
    blk[0x54e] = 0x77; /* not a row: the byte after RtDynamicShadows */
    blk[0x566] = 0x66; /* not a row: after ShadowParticleShadows */
}

static void test_run(void) {
    R = mmap(0, R_LEN, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (R == MAP_FAILED) {
        printf("seriess_test: no 32-bit RWX memory here - the run cases are skipped\n");
        return;
    }
    R[R_CALLEE] = 0xb0, R[R_CALLEE + 1] = 0x5a, R[R_CALLEE + 2] = 0xc3; /* mov al, 0x5a; ret */
    ss_build_at(R + R_PIECE, A(R_PIECE), A(R_TAB), A(R_OLD), A(R_RUNS), A(R_MASK), A(R_MGR), A(R_CALLEE));
    static uint8_t blk[SS_BLOCK_LEN + 0x100], before[SS_BLOCK_LEN + 0x100], tab[SS_TAB_LEN];

    /* level 1 over a high block */
    clear_words();
    fill_high(blk);
    memcpy(before, blk, sizeof(blk));
    ss_table_build(tab, 1, 0, 0, 0, 1);
    load(tab, SS_TAB_LEN);
    const uint8_t al = run_piece(blk, 0x123456789abcull);
    CHECK(al == 0x5a, "the callee's al comes back (%#x)", al);
    CHECK(get32(R, R_RUNS) == 1, "RUNS 1");
    uint64_t mgr;
    memcpy(&mgr, R + R_MGR, 8);
    CHECK(mgr == 0x123456789abcull, "MGR = rbx");
    uint64_t want_mask = 0;
    for (int i = 0; i < SS_NROWS; i++) {
        const struct ss_row *r = &k_ss_rows[i];
        const uint32_t was = cur_of(before, r), now = cur_of(blk, r);
        CHECK(old(r->bit) == was, "%s: OLD = the game's value (%#x, want %#x)", r->name, old(r->bit), was);
        if (r->has_l1 && was != r->l1) {
            CHECK(now == r->l1, "%s: written %#x (want %#x)", r->name, now, r->l1);
            want_mask |= 1ull << r->bit;
        } else
            CHECK(now == was, "%s: kept (%#x -> %#x)", r->name, was, now);
    }
    CHECK(mask() == want_mask, "MASK %#llx (want %#llx)", (unsigned long long)mask(), (unsigned long long)want_mask);
    CHECK(blk[0x565] == 1 && blk[0x54d] == 1, "level 1 leaves the level-2 bools next door");
    CHECK(blk[0x54e] == 0x77 && blk[0x566] == 0x66, "bytes next to bool rows untouched");
    for (unsigned o = SS_BLOCK_LEN; o < sizeof(blk); o++)
        CHECK(blk[o] == 0xcc, "nothing written past the block (+%#x)", o);
    /* again: nothing more to write */
    memset(R + R_MASK, 0, 8);
    memcpy(before, blk, sizeof(blk));
    run_piece(blk, 1);
    CHECK(mask() == 0 && memcmp(before, blk, sizeof(blk)) == 0 && get32(R, R_RUNS) == 2, "a second pass writes nothing");

    /* out of range: left alone, OLD still noted */
    clear_words();
    fill_high(blk);
    const uint32_t qbad[] = {4, 5, 0xffffffffu};
    const uint32_t fbad[] = {0x7fc00000u, 0xbf800000u, 0x7f800000u};
    for (int k = 0; k < 3; k++) {
        clear_words();
        fill_high(blk);
        for (int i = 0; i < SS_NROWS; i++) {
            const struct ss_row *r = &k_ss_rows[i];
            set_of(blk, r, r->type == SS_T_QUALITY ? qbad[k] : r->type == SS_T_FLOAT ? fbad[k] : r->type == SS_T_BOOL ? 2
                                                                                                                    : 0x80000000u);
        }
        memcpy(before, blk, sizeof(blk));
        load(tab, SS_TAB_LEN);
        run_piece(blk, 1);
        CHECK(memcmp(before, blk, sizeof(blk)) == 0 && mask() == 0, "out-of-range case %d: nothing written", k);
        for (int i = 0; i < SS_NROWS; i++)
            CHECK(old(k_ss_rows[i].bit) == cur_of(before, &k_ss_rows[i]), "out-of-range case %d: OLD of %s", k,
                  k_ss_rows[i].name);
    }

    /* the sun shadow set: 0 -> 1, 2 -> 1, 3 -> 1, 1 kept, 4 kept */
    const struct ss_row *dsq = row("DirectionalShadowQuality");
    const uint32_t from[] = {0, 2, 3, 1, 4}, to[] = {1, 1, 1, 1, 4};
    for (int k = 0; k < 5; k++) {
        clear_words();
        fill_high(blk);
        put32(blk, dsq->off, from[k]);
        run_piece(blk, 1);
        CHECK(get32(blk, dsq->off) == to[k], "sun shadow %u -> %u (got %u)", from[k], to[k], get32(blk, dsq->off));
        CHECK(((mask() >> dsq->bit) & 1u) == (from[k] != to[k]), "sun shadow %u: bit only when written", from[k]);
    }

    /* the water pair */
    const struct ss_row *wx = row("WaterReflectionResX"), *wy = row("WaterReflectionResY");
    /* n1: follow writes when different, so it can raise Y (1024x128 -> 512x256) and change the ratio (768x512) - the
     * design's behaviour, kept as is (the byte version "follow only lowers" is +2 bytes) */
    const uint32_t px[] = {1024, 512, 2048, 1024, 1024, 768}, py[] = {512, 512, 256, 0x80000000u, 128, 512};
    const uint32_t ex[] = {512, 512, 512, 512, 512, 512}, ey[] = {256, 512, 256, 0x80000000u, 256, 256};
    for (int k = 0; k < 6; k++) {
        clear_words();
        fill_high(blk);
        put32(blk, wx->off, px[k]);
        put32(blk, wy->off, py[k]);
        run_piece(blk, 1);
        CHECK(get32(blk, wx->off) == ex[k] && get32(blk, wy->off) == ey[k], "water %ux%u -> %ux%u (got %ux%u)", px[k],
              py[k], ex[k], ey[k], get32(blk, wx->off), get32(blk, wy->off));
    }

    /* level 2: small cull raised to 2.0, the level-2 bools off */
    clear_words();
    fill_high(blk);
    ss_table_build(tab, 2, 0, 0, 0, 1);
    load(tab, SS_TAB_LEN);
    run_piece(blk, 1);
    CHECK(get32(blk, row("SmallCullThreshold")->off) == 0x40000000u, "level 2 raises small cull to 2.0");
    CHECK(blk[0x565] == 0 && blk[0x54d] == 0 && blk[0x54e] == 0x77 && blk[0x566] == 0x66, "level 2 bools, neighbours");
    CHECK(get32(blk, row("LodScale")->off) == 0x3f400000u, "level 2 lod scale 0.75");

    /* a Pro without -pro: every row a note */
    clear_words();
    fill_high(blk);
    memcpy(before, blk, sizeof(blk));
    ss_table_build(tab, 2, 0, 0, 0, 0);
    load(tab, SS_TAB_LEN);
    run_piece(blk, 1);
    CHECK(memcmp(before, blk, sizeof(blk)) == 0 && mask() == 0 && old(dsq->bit) == 3, "notes only: nothing written");

    /* hostile hand-made rows: off 0x6a0, kind 12, bit 76 -> 12, then the end */
    clear_words();
    fill_high(blk);
    memcpy(before, blk, sizeof(blk));
    uint8_t h[5 * SS_ROW_LEN];
    memset(h, 0, sizeof(h));
    ss_put_row(h + 0, 0x6a0, 4, 1, 0, 3);
    ss_put_row(h + 12, 0x474, 12, 2, 0, 3);
    ss_put_row(h + 24, 0x474, 4, 76, 0, 3);
    ss_put_row(h + 36, 0x464, 0, 3, 0, 3); /* kind 0: the end, even with an offset */
    load(h, sizeof(h));
    run_piece(blk, 1);
    CHECK(get32(blk, 0x474) == 0 && mask() == (1ull << 12) && old(12) == 3, "bit 76 is bit 12; off 0x6a0 and kind 12 "
                                                                         "do nothing");
    CHECK(get32(blk, 0x464) == 3, "the end row stops the table");
    CHECK(old(1) == 0 && old(2) == 3, "off 0x6a0 notes nothing; kind 12 notes OLD only");
    for (unsigned b = 13; b < 64; b++)
        CHECK(old(b) == 0, "nothing written past OLD[63] (OLD[%u])", b);
    /* an empty table */
    memset(h, 0, sizeof(h));
    load(h, SS_ROW_LEN);
    memcpy(before, blk, sizeof(blk));
    CHECK(run_piece(blk, 1) == 0x5a && memcmp(before, blk, sizeof(blk)) == 0, "an empty table changes nothing");
    munmap(R, R_LEN);
}
#endif

/* F4z2b: another patch's line against the words the piece uses (console 10/12: F4z2 refused the PS Patch System's
 * "Weather fix", whose own words are 0xe7c7f00..07) */
static void put_rel(uint8_t *b, uint32_t va, uint32_t at, uint32_t end, uint32_t to) {
    const int32_t r = (int32_t)(to - (va + end));
    memcpy(b + at, &r, 4);
}
static void test_words(void) {
    const uint32_t va = 0x8f6a4b1u; /* where the Weather fix's lines sit (its piece at 0x8f6a400) */
    uint8_t b[64];
    /* its four references, as assembled on the console's copy (objdump of PPSA38500.xml's entry):
     * movb $0, f00(%rip) = c6 05 rel32 00; cmp f00(%rip), %dl = 3a 15 rel32; cmpw $0, f02(%rip) = 66 83 3d rel32 00;
     * lea f00(%rip), %r13 = 4c 8d 2d rel32 */
    memset(b, 0x90, sizeof(b));
    b[0] = 0xc6, b[1] = 0x05, put_rel(b, va, 2, 7, 0xe7c7f00u), b[6] = 0x00;
    b[7] = 0x3a, b[8] = 0x15, put_rel(b, va, 9, 13, 0xe7c7f00u);
    b[13] = 0x66, b[14] = 0x83, b[15] = 0x3d, put_rel(b, va, 16, 21, 0xe7c7f02u), b[20] = 0x00;
    b[21] = 0x4c, b[22] = 0x8d, b[23] = 0x2d, put_rel(b, va, 24, 28, 0xe7c7f00u);
    CHECK(!ss_words_hit(va, b, 28), "the Weather fix's own words (0xe7c7f00..07) are not the piece's");
    {   /* what F4z2 did: the whole 0xe7c7e00..0xe7c7f3f - the movb reads as 0xe7c7eff */
        int32_t rel;
        memcpy(&rel, b + 2, 4);
        CHECK((uint32_t)(va + 2 + 4 + rel) == 0xe7c7effu, "the movb's window reads as 0xe7c7eff (the false refusal)");
    }
    CHECK(SS_OLD_USED_END + 16u <= 0xe7c7f00u, "OLD's used range ends well below the Weather fix's words");
    /* real uses are still caught */
    static const uint32_t hits[] = {SS_OLD, SS_OLD + 4u, SS_OLD_USED_END - 4u, SS_SLOT_RUNS, SS_SLOT_MASK, SS_SLOT_TAB,
                                    SS_OLD - 4u};
    for (unsigned k = 0; k < sizeof(hits) / sizeof(hits[0]); k++) {
        memset(b, 0x90, sizeof(b));
        b[0] = 0x48, b[1] = 0x8b, b[2] = 0x05, put_rel(b, va, 3, 7, hits[k]); /* mov rax, [rip+x] */
        CHECK(ss_words_hit(va, b, 7), "a pointer at %#x is caught", hits[k]);
    }
    static const uint32_t misses[] = {0xe7c7f00u, 0xe7c7f08u, 0xe7c7f10u, 0xe7c7f18u, 0xe7c7f40u, 0xe7c7f80u,
                                      SS_OLD - 8u, SS_OLD_USED_END + 0x10u};
    for (unsigned k = 0; k < sizeof(misses) / sizeof(misses[0]); k++) {
        memset(b, 0x90, sizeof(b));
        b[0] = 0x48, b[1] = 0x8b, b[2] = 0x05, put_rel(b, va, 3, 7, misses[k]);
        CHECK(!ss_words_hit(va, b, 7), "a pointer at %#x is not the piece's", misses[k]);
    }
    memset(b, 0, sizeof(b));
    CHECK(ss_words_hit(SS_OLD + 8u, b, 4), "a line written into OLD is caught");
    CHECK(ss_words_hit(SS_SLOT_MASK, b, 8), "a line written into the slots is caught");
    CHECK(!ss_words_hit(0xe7c7f00u, b, 8), "a line written at the Weather fix's words is not the piece's");
    CHECK(!ss_words_hit(0xe7c7f10u, b, 8), "a line written at the probe's words is not the piece's");
}

/* ---- F4z3 (THIET-KE-F4Z3-FULL-GFX.md v2, 8.3) ---- */
#include "data/seriess_v2_golden.h"
#define GI(l, a, s, al) ((((l) * 2 + (a)) * 2 + (s)) * 2 + (al))

/* T3: every new switch off = F4z2b, byte for byte (the golden bytes are f0f51eb's) */
static void test_golden(void) {
    uint8_t c[SS_LEN];
    static uint8_t tab[SS_TAB_LEN], tab3[SS3_TAB_LEN];
    ss_build(c, 0x8f6bb80u, 0x9ec9000u);
    CHECK(memcmp(c, k_v2_piece, SS_LEN) == 0, "T3: the v2 piece is F4z2b's");
    const struct ss_own own[3] = {{1, 0}, {15, 0x3f000000u}, {0, 1}};
    for (int l = 0; l < 3; l++)
        for (int a = 0; a < 2; a++)
            for (int s = 0; s < 2; s++)
                for (int al = 0; al < 2; al++) {
                    const uint64_t sk = s ? (1ull << 15) : 0;
                    const int w = ss_table_build(tab, l, own, a ? 3 : 0, sk, al);
                    CHECK(w == k_v2_writes[GI(l, a, s, al)] && memcmp(tab, k_v2_tab[GI(l, a, s, al)], SS_TAB_LEN) == 0,
                          "T3: level %d own %d skip %d allow %d: the table is F4z2b's", l, a, s, al);
                    /* the same through the _ex function with x = 0, flags = 0 */
                    const struct ss_bits b = ss_bits_from_u64(sk);
                    ss_table_build_ex(tab, SS_NROWS, l, 0, 0, own, a ? 3 : 0, &b, al);
                    CHECK(memcmp(tab, k_v2_tab[GI(l, a, s, al)], SS_TAB_LEN) == 0, "T3: _ex(v2) = F4z2b (%d %d %d %d)", l,
                          a, s, al);
                    /* the v3 table's first 45 rows are the v2 table's, under every full / untested flag */
                    for (unsigned fl = 0; fl < 4; fl++) {
                        ss_table_build_ex(tab3, SS3_NROWS, l, 0, fl, own, a ? 3 : 0, &b, al);
                        CHECK(memcmp(tab3, k_v2_tab[GI(l, a, s, al)], SS_NROWS * SS_ROW_LEN) == 0,
                              "T3: v3's first 45 rows = v2's (%d %d %d %d flags %u)", l, a, s, al, fl);
                        CHECK(!ss_table_check_ex(tab3, SS3_NROWS, 0, fl), "T3: the v3 table passes its check");
                    }
                }
    CHECK(SS_NROWS == 45 && SS_ROWS_MAGIC == 0x5353022du && SS_TAB_LEN == 552u, "T3: the v2 constants");
    /* bit 45..98: the 54 other members in offset order, no bit or offset twice */
    unsigned prev = 0;
    for (int i = SS_NROWS; i < SS3_NROWS; i++) {
        const struct ss_row *r = &k_ss_rows[i];
        CHECK(r->bit == (unsigned)i && r->off > prev, "T3: row %d (%s) bit and offset order", i, r->name);
        prev = r->off;
        CHECK((r->kind >> 1) == SS_OP_NOTE && !r->has_l1 && !r->has_l2 && !r->has_lx, "T3: %s: no preset value",
              r->name);
    }
    for (int i = 0; i < SS3_NROWS; i++)
        for (int j = i + 1; j < SS3_NROWS; j++) {
            const unsigned wi = k_ss_rows[i].type == SS_T_BOOL ? 1u : 4u;
            CHECK(!(k_ss_rows[j].off < k_ss_rows[i].off + wi && k_ss_rows[i].off < k_ss_rows[j].off +
                    (k_ss_rows[j].type == SS_T_BOOL ? 1u : 4u)), "T3: %s and %s overlap", k_ss_rows[i].name,
                  k_ss_rows[j].name);
        }
}

/* T1: the v3 piece */
static void test_v3_bytes(void) {
    uint8_t c2[SS_LEN], c3[SS_LEN];
    const uint32_t va = 0x8f69440u, tab = 0x9ec9100u;
    ss_build_at(c2, va, tab, SS3_OLD, SS_SLOT_RUNS, SS3_MASK, SS_SLOT_MGR, SS_CALLEE);
    ss3_build(c3, va, tab);
    int diff = 0;
    for (unsigned i = 0; i < SS_LEN; i++)
        diff += c2[i] != c3[i] && i != SS3_AND_AT;
    CHECK(diff == 0 && c2[SS3_AND_AT] == 0x3f && c3[SS3_AND_AT] == 0x7f, "T1: v3 = v2 with +0x37 3f -> 7f");
    CHECK(target(c3, va, SS_REL_MASK) == 0xe7c7e00u && target(c3, va, SS_REL_OLD) == 0xe7c7c00u,
          "T1: v3 MASK at 0xe7c7e00 (not f28), OLD at 0xe7c7c00");
    CHECK(target(c3, va, SS_REL_RUNS) == SS_SLOT_RUNS && target(c3, va, SS_REL_MGR) == SS_SLOT_MGR &&
              target(c3, va, SS_REL_TAB) == tab && target(c3, va, SS_REL_JMP) == SS_CALLEE,
          "T1: v3 RUNS, MGR, table, callee");
    CHECK(SS3_OLD_USED_END == 0xe7c7d8cu && SS3_MASK + 16u + 16u <= 0xe7c7f00u, "T1: v3 words below the Weather fix");
}

static int count_writes(const uint8_t *tab, int nrows) {
    int n = 0;
    for (int i = 0; i < nrows; i++)
        n += (tab[i * SS_ROW_LEN + 2] >> 1) != SS_OP_NOTE;
    return n;
}
static const uint8_t *row_of_bit(const uint8_t *tab, int nrows, unsigned bit) {
    for (int i = 0; i < nrows; i++)
        if (tab[i * SS_ROW_LEN + 3] == bit)
            return tab + i * SS_ROW_LEN;
    return 0;
}

/* T4 / T5: the v3 table's check, SERIES X */
static void test_v3_tables(void) {
    static uint8_t tab[SS3_TAB_LEN];
    const struct ss_bits none = {{0, 0}};
    /* SERIES X (1.3): x = 1 with leave to go up: the 12 rows; without: 10, bits 6 and 15 note */
    static const struct {
        const char *name;
        uint8_t kind;
        uint32_t v;
    } X[] = {{"ShadowLongShadows", 5, 0}, {"ShadowAlphaTintedShadows", 9, 1}, {"DirectionalScreenSpaceShadowQuality", 4, 0},
             {"WorldHeightShadowQuality", 4, 0}, {"SsroSampleCount", 4, 2}, {"GrassLod", 8, 0x3f800000u},
             {"LodScale", 4, 0x3f800000u}, {"TreeTessellationEnabled", 5, 0},
             {"VolumetricsRaymarchResolutionUnclamped", 5, 0}, {"WaterReflectionResX", 4, 512},
             {"WaterReflectionResY", 10, 256}, {"RtLODLightShadows", 5, 0}};
    int lower = 0, set = 0;
    CHECK(ss_x_rows(SS_NROWS, &lower, &set) == 12 && lower == 10 && set == 2, "T5: SERIES X has 10 lower + 2 set rows");
    for (int nrows = SS_NROWS; nrows <= SS3_NROWS; nrows += SS3_NROWS - SS_NROWS)
        for (int up = 0; up < 2; up++) {
            const unsigned fl = (up ? SS_F_UP_OK : 0u) | (nrows == SS3_NROWS ? SS_F_FULL : 0u);
            const int w = ss_table_build_ex(tab, nrows, 0, 1, fl, 0, 0, &none, 1);
            CHECK(w == (up ? 12 : 10) && count_writes(tab, nrows) == w, "T5: SERIES X (%d rows, up %d): %d rows write",
                  nrows, up, w);
            const char *why = ss_table_check_ex(tab, nrows, 1, fl);
            CHECK(!why, "T5: the SERIES X table passes its check: %s", why ? why : "");
            for (size_t k = 0; k < sizeof(X) / sizeof(X[0]); k++) {
                const uint8_t *p = row_of_bit(tab, nrows, row(X[k].name)->bit);
                uint32_t v;
                memcpy(&v, p + 4, 4);
                const int is_set = X[k].kind == 8 || X[k].kind == 9;
                if (is_set && !up)
                    CHECK((p[2] >> 1) == SS_OP_NOTE && v == 0, "T5: %s only notes without leave to go up", X[k].name);
                else
                    CHECK(p[2] == X[k].kind && v == X[k].v, "T5: %s kind %u value %#x (want %u %#x)", X[k].name, p[2],
                          v, X[k].kind, X[k].v);
            }
            /* never: the fork's FsrQuality / ManualMipBias, the memory-heavy VehicleHDCount / DecorationResolutionShift */
            CHECK(!row("VehicleHDCount")->has_lx && !row("DecorationResolutionShift")->has_lx &&
                      !row("ManualMipBias")->has_lx && !row("FsrQuality")->has_lx, "T5: no lx on the D13 / fork rows");
            /* the same table checked as if x were off: the set rows are refused */
            if (up)
                CHECK(ss_table_check_ex(tab, nrows, 0, fl) != 0 && ss_table_check_ex(tab, nrows, 1, fl & ~SS_F_UP_OK),
                      "T5: a SERIES X set row is refused without x / without leave");
        }
    /* x with a preset level: the level wins (x is only asked at level 0, but the plan is safe anyway) */
    ss_table_build_ex(tab, SS_NROWS, 1, 1, SS_F_UP_OK, 0, 0, &none, 1);
    {
        const uint8_t *p = row_of_bit(tab, SS_NROWS, row("GrassLod")->bit);
        uint32_t v;
        memcpy(&v, p + 4, 4);
        CHECK(p[2] == 4 && v == 0x3f4ccccdu, "T5: level 1 beats SERIES X on GrassLod");
    }
    /* own choices on the full list's rows */
    const struct ss_row *prop = row("PedPropMaxTextureQuality"), *lens = row("LensFlaresScreenResDivExponent"),
                        *texq = row("TextureQuality"), *blur = row("MotionBlurLimit"), *scal = row("ScalingMode");
    const struct ss_own own[] = {{(uint8_t)prop->bit, 0}, {(uint8_t)lens->bit, 4}, {(uint8_t)texq->bit, 0},
                                 {(uint8_t)blur->bit, 0x41000000u}, {(uint8_t)scal->bit, 1}};
    for (unsigned fl = 0; fl < 4; fl++) {
        const int w = ss_table_build_ex(tab, SS3_NROWS, 0, 0, fl, own, 5, &none, 1);
        const int full = fl & SS_F_FULL, unt = full && (fl & SS_F_UNTESTED);
        CHECK(w == (full ? 3 : 0) + unt, "T4: own choices under flags %u: %d write", fl, w);
        CHECK(!ss_table_check_ex(tab, SS3_NROWS, 0, fl), "T4: flags %u: the table passes its check", fl);
        const uint8_t *p = row_of_bit(tab, SS3_NROWS, lens->bit);
        CHECK(!full || p[2] == 6, "T4: LENS FLARE RES (dir up) is a raise row");
        p = row_of_bit(tab, SS3_NROWS, scal->bit);
        CHECK((p[2] >> 1) == SS_OP_NOTE, "T4: scaling_mode (the fork's) never writes");
        if (full) {
            CHECK(ss_table_check_ex(tab, SS3_NROWS, 0, 0) != 0, "T4: a full-list row writing without full is refused");
            if (unt)
                CHECK(ss_table_check_ex(tab, SS3_NROWS, 0, SS_F_FULL) != 0, "T4: a B row writing without its switch");
        }
    }
    /* the check refuses */
    struct {
        const char *name;
        int field; /* 0 kind, 1 bit, 2 value */
        uint32_t v;
        const char *what;
    } bad[] = {{"PedPropMaxTextureQuality", 0, 6, "kind 6 on a row that is not dir up"},
               {"GrassLod", 0, 8, "a set row outside SERIES X"},
               {"LensFlaresScreenResDivExponent", 2, 5, "lens flare 5 (an 8-entry table, no bounds check)"},
               {"ManualMipBias", 1, 99, "bit 99 in a 99-row table"},
               {"ManualMipBias", 1, 200, "bit 200"},
               {"TimecycleQuality", 0, 4, "a full-list row writing without full"}};
    for (size_t k = 0; k < sizeof(bad) / sizeof(bad[0]); k++) {
        ss_table_build_ex(tab, SS3_NROWS, 0, 0, SS_F_FULL, 0, 0, &none, 1);
        uint8_t *p = (uint8_t *)row_of_bit(tab, SS3_NROWS, row(bad[k].name)->bit);
        if (bad[k].field == 0)
            p[2] = (uint8_t)bad[k].v;
        else if (bad[k].field == 1)
            p[3] = (uint8_t)bad[k].v;
        else
            p[2] = 6, memcpy(p + 4, &bad[k].v, 4);
        const unsigned fl = strcmp(bad[k].name, "TimecycleQuality") == 0 ? 0u : SS_F_FULL;
        CHECK(ss_table_check_ex(tab, SS3_NROWS, 0, fl) != 0, "T4: the check refuses %s", bad[k].what);
    }
    ss_table_build_ex(tab, SS3_NROWS, 0, 0, SS_F_FULL, 0, 0, &none, 1);
    tab[SS3_NROWS * SS_ROW_LEN] = 4;
    CHECK(ss_table_check_ex(tab, SS3_NROWS, 0, SS_F_FULL) != 0, "T4: no end row");
    CHECK(SS3_TAB_LEN + 8192u + 4u * 32u <= 0x9ecc000u - 0x9ec8f00u, "T4: the v3 table fits the data padding with gfxtab");
    /* ss_bits: bit 70 is not bit 6 */
    struct ss_bits b = {{0, 0}};
    ss_bit_set(&b, 70);
    CHECK(ss_bit_get(&b, 70) && !ss_bit_get(&b, 6) && b.w[0] == 0, "ss_bits: bit 70 does not fold onto bit 6");
    ss_bit_set(&b, 200);
    CHECK(!ss_bit_get(&b, 200) && b.w[0] == 0 && b.w[1] == (1ull << 6), "ss_bits: bit 200 is dropped");
    {   /* a skip of bit 70 (TexLodScale_SLOD4, a note) leaves bit 6's row alone */
        struct ss_bits sk = {{0, 0}};
        ss_bit_set(&sk, 70);
        ss_table_build_ex(tab, SS3_NROWS, 0, 1, SS_F_FULL | SS_F_UP_OK, 0, 0, &sk, 1);
        CHECK(row_of_bit(tab, SS3_NROWS, 6)[2] == 9, "skip bit 70: bit 6 still sets");
    }
}

/* T6: each F4z3 feature's words against the Weather fix and real uses */
static void test_words3(void) {
    const uint32_t va = 0x8f6a4b1u;
    uint8_t b[64];
    memset(b, 0x90, sizeof(b));
    b[0] = 0xc6, b[1] = 0x05, put_rel(b, va, 2, 7, 0xe7c7f00u), b[6] = 0x00;
    b[7] = 0x3a, b[8] = 0x15, put_rel(b, va, 9, 13, 0xe7c7f00u);
    b[13] = 0x66, b[14] = 0x83, b[15] = 0x3d, put_rel(b, va, 16, 21, 0xe7c7f02u), b[20] = 0x00;
    b[21] = 0x4c, b[22] = 0x8d, b[23] = 0x2d, put_rel(b, va, 24, 28, 0xe7c7f00u);
    CHECK(!ss_words_hit_rng(va, b, 28, SS_RNG_V3, 3), "T6: the Weather fix is not v3's");
    static const uint32_t hits[] = {0xe7c7c00u, 0xe7c7d88u, 0xe7c7e00u, 0xe7c7e08u, SS_SLOT_RUNS, SS_SLOT_TAB};
    for (unsigned k = 0; k < sizeof(hits) / sizeof(hits[0]); k++) {
        memset(b, 0x90, sizeof(b));
        b[0] = 0x48, b[1] = 0x8b, b[2] = 0x05, put_rel(b, va, 3, 7, hits[k]);
        CHECK(ss_words_hit_rng(va, b, 7, SS_RNG_V3, 3), "T6: a pointer at %#x is v3's", hits[k]);
    }
    static const uint32_t misses[] = {0xe7c7d8cu, 0xe7c7e10u, 0xe7c7e80u, 0xe7c7f00u, 0xe7c7f10u, 0xe7c7bf8u};
    for (unsigned k = 0; k < sizeof(misses) / sizeof(misses[0]); k++) {
        memset(b, 0x90, sizeof(b));
        b[0] = 0x48, b[1] = 0x8b, b[2] = 0x05, put_rel(b, va, 3, 7, misses[k]);
        CHECK(!ss_words_hit_rng(va, b, 7, SS_RNG_V3, 3), "T6: a pointer at %#x is not v3's", misses[k]);
    }
    memset(b, 0, sizeof(b));
    CHECK(ss_words_hit_rng(0xe7c7c00u, b, 4, SS_RNG_V3, 3), "T6: a write over 0xe7c7c00 is v3's");
    CHECK(!ss_words_hit_rng(0xe7c7f00u, b, 8, SS_RNG_V3, 3), "T6: a write at the Weather fix's words is not v3's");
    CHECK(ss_words_hit_rng(0xe7c7bf0u, b, 4, SSK_RNG, 1) && !ss_words_hit_rng(0xe7c7c00u, b, 4, SSK_RNG, 1) &&
              !ss_words_hit_rng(0xe7c7be0u, b, 4, SSK_RNG, 1), "T6: KEYHIT's word");
}

#if defined(__x86_64__)
/* T1 / T2: the v3 piece run natively */
#define R3_OLD 0x3200u  /* 512 bytes */
#define R3_MASK 0x3400u /* 16 bytes, then a guard */
static void test_run3(void) {
    R = mmap(0, R_LEN, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (R == MAP_FAILED) {
        printf("seriess_test: no 32-bit RWX memory here - the v3 run cases are skipped\n");
        return;
    }
    R[R_CALLEE] = 0xb0, R[R_CALLEE + 1] = 0x5a, R[R_CALLEE + 2] = 0xc3;
    ss3_build_at(R + R_PIECE, A(R_PIECE), A(R_TAB), A(R3_OLD), A(R_RUNS), A(R3_MASK), A(R_MGR), A(R_CALLEE));
    static uint8_t blk[SS_BLOCK_LEN + 0x100], before[SS_BLOCK_LEN + 0x100];
    /* hand-made rows at bits 0, 44, 45, 63, 64, 98, 100, 126, 127, 200 (-> 72): each lowers a u32 at its own offset */
    static const unsigned bits[] = {0, 44, 45, 63, 64, 98, 100, 126, 127, 200};
    uint8_t h[11 * SS_ROW_LEN];
    memset(h, 0, sizeof(h));
    for (int k = 0; k < 10; k++)
        ss_put_row(h + k * SS_ROW_LEN, (uint16_t)(0x460 + 4 * k), 4, (uint8_t)bits[k], 1, 3);
    memset(blk, 0xcc, sizeof(blk));
    for (int k = 0; k < 10; k++)
        put32(blk, 0x460u + 4u * k, 3);
    memset(R + R3_OLD - 0x10, 0xee, 0x10);
    memset(R + R3_OLD, 0, 0x200 + 16);
    memset(R + R3_MASK + 16, 0xee, 0x20);
    memset(R + R_RUNS, 0, 0x18);
    load(h, sizeof(h));
    run_piece(blk, 7);
    uint64_t m[2];
    memcpy(m, R + R3_MASK, 16);
    const uint64_t want0 = (1ull << 0) | (1ull << 44) | (1ull << 45) | (1ull << 63);
    const uint64_t want1 = (1ull << 0) | (1ull << 34) | (1ull << 36) | (1ull << 62) | (1ull << 63) | (1ull << 8);
    CHECK(m[0] == want0 && m[1] == want1, "T1: v3 MASK %#llx %#llx (want %#llx %#llx; 200 -> 72)",
          (unsigned long long)m[0], (unsigned long long)m[1], (unsigned long long)want0, (unsigned long long)want1);
    for (int k = 0; k < 10; k++) {
        const unsigned b = bits[k] & 127u;
        CHECK(get32(R + R3_OLD, b * 4u) == 3 && get32(blk, 0x460u + 4u * k) == 1, "T1: bit %u: OLD and the write",
              bits[k]);
    }
    int guard = 1;
    for (unsigned i = 0; i < 0x10; i++)
        guard &= R[R3_OLD - 0x10 + i] == 0xee;
    for (unsigned i = 0; i < 0x20; i++)
        guard &= R[R3_MASK + 16 + i] == 0xee;
    CHECK(guard, "T1: nothing written below OLD[0] or past MASK+16");

    /* T2: the real 99-row table over a "high" block: every OLD[bit] is the game's value; only own choices write */
    static uint8_t tab[SS3_TAB_LEN];
    memset(blk, 0xcc, sizeof(blk));
    for (int i = 0; i < SS3_NROWS; i++) {
        const struct ss_row *r = &k_ss_rows[i];
        set_of(blk, r, r->type == SS_T_QUALITY ? 3 : r->type == SS_T_BOOL ? 1 : r->type == SS_T_FLOAT ? 0x41800000u : 8);
    }
    blk[0x5d6] = 0x77, blk[0x5b5] = 0x66; /* not rows: after VrsEnabled, after WaterReflectionSSR */
    put32(blk, row("LensFlaresScreenResDivExponent")->off, 2);
    memcpy(before, blk, sizeof(blk));
    const struct ss_own own[] = {{79, 1}, {73, 4}, {91, 0}, {75, 0x41000000u}};
    const struct ss_bits none = {{0, 0}};
    ss_table_build_ex(tab, SS3_NROWS, 0, 0, SS_F_FULL | SS_F_UNTESTED, own, 4, &none, 1);
    CHECK(!ss_table_check_ex(tab, SS3_NROWS, 0, SS_F_FULL | SS_F_UNTESTED), "T2: the own-choice table passes");
    memset(R + R3_OLD, 0, 0x200 + 16);
    memset(R + R_RUNS, 0, 0x18);
    load(tab, SS3_TAB_LEN);
    run_piece(blk, 7);
    memcpy(m, R + R3_MASK, 16);
    for (int i = 0; i < SS3_NROWS; i++) {
        const struct ss_row *r = &k_ss_rows[i];
        CHECK(get32(R + R3_OLD, r->bit * 4u) == cur_of(before, r), "T2: OLD of %s", r->name);
    }
    CHECK(get32(blk, row("PedPropMaxTextureQuality")->off) == 1, "T2: PROP TEXTURES 3 -> 1");
    CHECK(get32(blk, row("LensFlaresScreenResDivExponent")->off) == 4, "T2: LENS FLARE RES 2 -> 4 (raise)");
    CHECK(blk[row("WaterReflectionSSR")->off] == 0, "T2: WATER SSR on -> off");
    CHECK(get32(blk, row("MotionBlurLimit")->off) == 0x41000000u, "T2: BLUR LIMIT 16 -> 8");
    CHECK(blk[0x5d6] == 0x77 && blk[0x5b5] == 0x66 && blk[0x5d4] == 1 && blk[0x5d5] == 1, "T2: bool neighbours kept");
    int changed = 0;
    for (unsigned o = 0; o < sizeof(blk); o++)
        changed += blk[o] != before[o];
    CHECK(changed == 4, "T2: only the four written members changed (one byte each here; %d bytes)", changed);
    CHECK(m[0] == 0 && m[1] == ((1ull << (79 - 64)) | (1ull << (73 - 64)) | (1ull << (91 - 64)) | (1ull << (75 - 64))),
          "T2: MASK has bits 73, 75, 79, 91");
    /* SERIES X on a "base" block: grass 0.8 -> 1.0, 1.5 -> 1.0, tinted off -> on, already so -> no bit */
    const struct ss_row *gr = row("GrassLod"), *ti = row("ShadowAlphaTintedShadows");
    const uint32_t g_from[] = {0x3f4ccccdu, 0x3fc00000u, 0x3f800000u};
    const uint8_t t_from[] = {0, 0, 1};
    ss_table_build_ex(tab, SS_NROWS, 0, 1, SS_F_UP_OK, 0, 0, &none, 1);
    for (int k = 0; k < 3; k++) {
        memset(blk, 0xcc, sizeof(blk));
        for (int i = 0; i < SS_NROWS; i++)
            set_of(blk, &k_ss_rows[i], k_ss_rows[i].has_lx ? k_ss_rows[i].lx : 0);
        put32(blk, gr->off, g_from[k]);
        blk[ti->off] = t_from[k];
        memset(R + R3_OLD, 0, 0x200 + 16);
        load(tab, SS3_TAB_LEN);
        run_piece(blk, 7);
        memcpy(m, R + R3_MASK, 16);
        CHECK(get32(blk, gr->off) == 0x3f800000u && blk[ti->off] == 1, "T5: SERIES X case %d: grass 1.0, tinted on", k);
        CHECK(m[0] == (k < 2 ? (1ull << 15) | (1ull << 6) : 0) && m[1] == 0, "T5: case %d: MASK %#llx", k,
              (unsigned long long)m[0]);
    }
    munmap(R, R_LEN);
}
#endif

int main(void) {
    test_bytes();
    test_tables();
    test_words();
    test_golden();
    test_v3_bytes();
    test_v3_tables();
    test_words3();
#if defined(__x86_64__)
    test_run();
    test_run3();
#else
    printf("seriess_test: not x86-64 - the run cases are skipped\n");
#endif
    printf("seriess_test: %s (%d checks, %d failed)\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails != 0;
}
