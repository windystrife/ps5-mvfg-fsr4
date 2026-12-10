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
    for (int i = 0; i < SS_NROWS; i++)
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

int main(void) {
    test_bytes();
    test_tables();
    test_words();
#if defined(__x86_64__)
    test_run();
#else
    printf("seriess_test: not x86-64 - the run cases are skipped\n");
#endif
    printf("seriess_test: %s (%d checks, %d failed)\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails != 0;
}
