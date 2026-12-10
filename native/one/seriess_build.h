/* seriess_build.h - the Series S settings' bytes (F4z2; ps5-fsr4-lite THIET-KE-F4Z2-SERIES-S.md v2, sections 4.1-4.4,
 * 4.7). Pure bytes, no process access: the host test builds and runs them too (native/one/tests/seriess_test.c).
 *
 * At the game's start-up the settings manager loads the platform preset into the settings block and then calls
 * 0x3f71360 (eboot 0x3f72d1d, 5 bytes), right before it applies the block (0x3f73560). We retarget that call to a
 * piece of 181 bytes in the code padding: for each row of a 12-byte-row table it notes the game's own value in OLD[bit],
 * leaves alone a value above the row's max (quality 4/5, negative, NaN: F4z2 critique L3), and writes the row's value
 * where its op says (lower / raise / set / follow), marking the bit in MASK; then it jumps to 0x3f71360 (a tail call:
 * the stack is the game's, 0x3f71360 returns to 0x3f72d22). At the site r12 = the block, rbx = the manager; the call
 * boundary leaves rax rcx rdx rsi rdi r8-r11 and the flags dead; 0x3f71360 takes no arguments. Nothing is read from the
 * code area (a console runs it execute-only).
 *
 * The table is always SS_NROWS rows + an end row (552 bytes), bits fixed by member (seriess_rows.h), so OLD holds the
 * game's value of every member at every launch and the table's size and place never depend on the switches: a row not
 * wanted at this launch is a note (it only records). */
#pragma once
#include <stdint.h>
#include <string.h>
#include "seriess_rows.h"

#define SS_SITE 0x3f72d1du   /* call 0x3f71360 (XML 0x04372d1d, file 0x3f76d1d) */
#define SS_RET (SS_SITE + 5u)
#define SS_CTX 0x3f72d18u    /* the 10 bytes that must match before anything is written: call 0x3f72db0; call 0x3f71360 */
#define SS_CALLEE 0x3f71360u
#define SS_LEN 181u
#define SS_PREF 0x8f6bb80u   /* its usual place: after the probe's usual place (0x8f6bb20 + 36) + margin */

/* the page tail after the image's bss (bss ends at 0xe7c54e8; the 16 KiB page runs to 0xe7c8000): neighbours the
 * Weather fix 0xe7c7f00..07, the probe 0xe7c7f10 / f18, VI-Patch 0xe7c7f80, the world-wait word 0xe7c7ff8 */
#define SS_OLD 0xe7c7e00u        /* u32 x 64: the game's value per bit at the latest pass (the piece) */
#define SS_SLOT_RUNS 0xe7c7f20u  /* u32: the passes (the piece) */
#define SS_SLOT_ROWS 0xe7c7f24u  /* u32: SS_ROWS_MAGIC (the payload) */
#define SS_SLOT_MASK 0xe7c7f28u  /* u64: the bits written (the piece, over every pass) */
#define SS_SLOT_MGR 0xe7c7f30u   /* u64: the settings manager (the piece) */
#define SS_SLOT_TAB 0xe7c7f38u   /* u32: the table's eboot address (the payload) */
#define SS_WORDS_A SS_OLD        /* must be zero before the first write: 0xe7c7e00..0xe7c7eff */
#define SS_WORDS_A_LEN 0x100u
#define SS_WORDS_B SS_SLOT_RUNS  /* ... and 0xe7c7f20..0xe7c7f3f */
#define SS_WORDS_B_LEN 0x20u
#define SS_ROWS_MAGIC (0x53530200u + (uint32_t)SS_NROWS)

/* F4z3 (THIET-KE-F4Z3-FULL-GFX.md v2, 3.2-3.5): the full list - every member of the block, 99 rows. SS_NROWS keeps its
 * meaning (the v2 table, 45 rows): the v2 magic, table length and OLD range are made from it and must never move (A5).
 * The v3 piece is the v2 piece with one byte changed (and r8d, 127); its OLD (u32 x 128) and MASK (2 x u64) are below
 * the v2 words, so OLD of bit 127 and MASK+16 stay under the Weather fix's 0xe7c7f00; RUNS, ROWS, MGR and TAB are the v2
 * slots (the v2 MASK slot f28 stays 0 in v3). */
#define SS3_OLD 0xe7c7c00u
#define SS3_MASK 0xe7c7e00u
#define SS3_OLD_USED_END (SS3_OLD + 4u * (uint32_t)SS3_NROWS)
#define SS3_TAB_LEN ((uint32_t)(SS3_NROWS + 1) * 12u) /* 1200 */
#define SS3_ROWS_MAGIC (0x53530300u + (uint32_t)SS3_NROWS)
#define SS3_WORDS_A SS3_OLD /* must be zero before the first write: 0xe7c7c00..0xe7c7e0f */
#define SS3_WORDS_A_LEN 0x210u
#ifdef __cplusplus
#define SS_SASSERT static_assert
#else
#define SS_SASSERT _Static_assert
#endif
SS_SASSERT(SS_NROWS == 45 && SS_ROWS_MAGIC == 0x5353022du && (SS_NROWS + 1) * 12 == 552,
               "the v2 table must stay as F4z2b wrote it (magic 0x5353022d, 552 bytes)");
SS_SASSERT(SS3_NROWS == 99 && SS3_ROWS_MAGIC == 0x53530363u && SS3_TAB_LEN == 1200u, "the v3 table");
SS_SASSERT(SS3_OLD + 512u == SS3_MASK && SS3_MASK + 16u + 16u <= 0xe7c7f00u,
               "v3 OLD (128 bits) and MASK below the Weather fix, 16 bytes of room for an immediate after a rel32");

/* the bits of a 99-row table: bit 64..127 must never fold onto 0..63 (`1ull << 70` is `1ull << 6` on x86) */
struct ss_bits {
    uint64_t w[2];
};
static inline int ss_bit_get(const struct ss_bits *b, unsigned bit) {
    return bit < 128u && ((b->w[bit >> 6] >> (bit & 63u)) & 1u);
}
static inline void ss_bit_set(struct ss_bits *b, unsigned bit) {
    if (bit < 128u)
        b->w[bit >> 6] |= (uint64_t)1 << (bit & 63u);
}
static inline void ss_bit_clr(struct ss_bits *b, unsigned bit) {
    if (bit < 128u)
        b->w[bit >> 6] &= ~((uint64_t)1 << (bit & 63u));
}
static inline int ss_bit_any(const struct ss_bits *b) {
    return (b->w[0] | b->w[1]) != 0;
}
static inline struct ss_bits ss_bits_from_u64(uint64_t v) {
    struct ss_bits b = {{v, 0}};
    return b;
}
static inline int ss_bits_eq(const struct ss_bits *a, const struct ss_bits *b) {
    return a->w[0] == b->w[0] && a->w[1] == b->w[1];
}

#define SS_ROW_LEN 12u
#define SS_TAB_LEN ((uint32_t)(SS_NROWS + 1) * SS_ROW_LEN) /* 552 */
#define SS_BLOCK_LEN 0x6a0u
#define SS_OFF_LO 0x450u /* offsets below are written by the boot function right after the site, and saved by the game */
#define SS_OFF_HI 0x5dfu
/* where the payload puts the table: the data padding (gfxtab_build.h GX_LO / GX_HI; the module checks [SS_SLOT_TAB]
 * against these, M11) */
#define SS_TAB_LO 0x9ec8f00u
#define SS_TAB_HI 0x9ecc000u

/* the test-only preset key swap (L1; /data/ps5-fg-test-preset-key-s): mov esi, 0xcafed00d -> mov esi, 0xdeadbeef */
#define SS_KEYTEST_SITE 0x3f72d02u
static const uint8_t SS_KEYTEST_ORIG[5] = {0xbe, 0x0d, 0xd0, 0xfe, 0xca};
static const uint8_t SS_KEYTEST_NEW[5] = {0xbe, 0xef, 0xbe, 0xad, 0xde};
/* F4z3 (1.4): the Series X key (/data/ps5-fg-test-preset-key-x, with the SSK piece, ssk_build.h). Release switches
 * for the key routes: 0 in F4z3 (a key swap stays a test switch until launches KX1 / KX2 prove it) */
static const uint8_t SS_KEY_X[5] = {0xbe, 0xbe, 0xba, 0xef, 0xbe};
#define SSX_KEY_RELEASE 0
#define SSS_KEY_RELEASE 0

static const uint8_t SS_CTX_ORIG[10] = {0xe8, 0x93, 0x00, 0x00, 0x00, 0xe8, 0x3e, 0xe6, 0xff, 0xff};
static const uint8_t SS_SITE_ORIG[5] = {0xe8, 0x3e, 0xe6, 0xff, 0xff};

/* the piece with its six rel32 zero (THIET-KE 4.2, assembled with GNU as) */
static const uint8_t SS_CODE[SS_LEN] = {
    0x48, 0x89, 0x1d, 0, 0, 0, 0,             /* +00 mov [rip+MGR], rbx */
    0xff, 0x05, 0, 0, 0, 0,                   /* +07 inc dword [rip+RUNS] */
    0x48, 0x8d, 0x35, 0, 0, 0, 0,             /* +0d lea rsi, [rip+table] */
    0x48, 0x8d, 0x3d, 0, 0, 0, 0,             /* +14 lea rdi, [rip+OLD] */
    0x45, 0x31, 0xc9,                         /* +1b xor r9d, r9d (bit 1: the row before was written) */
    0x0f, 0xb7, 0x0e,                         /* +1e L: movzx ecx, word [rsi] (off) */
    0x0f, 0xb6, 0x56, 0x02,                   /* +21 movzx edx, byte [rsi+2] (kind) */
    0x44, 0x0f, 0xb6, 0x46, 0x03,             /* +25 movzx r8d, byte [rsi+3] (bit) */
    0x8b, 0x46, 0x04,                         /* +2a mov eax, [rsi+4] (value) */
    0x48, 0x83, 0xc6, 0x0c,                   /* +2d add rsi, 12 */
    0x41, 0xd1, 0xe1,                         /* +31 shl r9d, 1 */
    0x41, 0x83, 0xe0, 0x3f,                   /* +34 and r8d, 63 */
    0xd1, 0xea,                               /* +38 shr edx, 1 (CF = one byte wide, edx = op) */
    0x41, 0x0f, 0x92, 0xc3,                   /* +3a setb r11b */
    0x74, 0x70,                               /* +3e je done (op 0: the end) */
    0x81, 0xf9, 0x9c, 0x06, 0x00, 0x00,       /* +40 cmp ecx, 0x69c */
    0x77, 0xd6,                               /* +46 ja L (outside the block) */
    0x45, 0x8b, 0x14, 0x0c,                   /* +48 mov r10d, [r12+rcx] */
    0x45, 0x84, 0xdb,                         /* +4c test r11b, r11b */
    0x74, 0x04,                               /* +4f je have */
    0x45, 0x0f, 0xb6, 0xd2,                   /* +51 movzx r10d, r10b */
    0x46, 0x89, 0x14, 0x87,                   /* +55 have: mov [rdi+r8*4], r10d (OLD[bit]) */
    0x44, 0x3b, 0x56, 0xfc,                   /* +59 cmp r10d, [rsi-4] (max) */
    0x77, 0xbf,                               /* +5d ja L (outside its range: left alone) */
    0x83, 0xfa, 0x02,                         /* +5f cmp edx, 2 */
    0x72, 0xba,                               /* +62 jb L (op 1 note) */
    0x74, 0x34,                               /* +64 je lower */
    0x83, 0xfa, 0x04,                         /* +66 cmp edx, 4 */
    0x74, 0x0d,                               /* +69 je set */
    0x72, 0x38,                               /* +6b jb raise */
    0x83, 0xfa, 0x05,                         /* +6d cmp edx, 5 */
    0x75, 0xac,                               /* +70 jne L (op > 5: nothing) */
    0x41, 0xf6, 0xc1, 0x02,                   /* +72 test r9b, 2 (op 5 follow) */
    0x74, 0xa6,                               /* +76 je L */
    0x41, 0x39, 0xc2,                         /* +78 set: cmp r10d, eax */
    0x74, 0xa1,                               /* +7b je L (already so: no write, no bit) */
    0x45, 0x84, 0xdb,                         /* +7d store: test r11b, r11b */
    0x75, 0x06,                               /* +80 jne store8 */
    0x41, 0x89, 0x04, 0x0c,                   /* +82 mov [r12+rcx], eax */
    0xeb, 0x04,                               /* +86 jmp mark */
    0x41, 0x88, 0x04, 0x0c,                   /* +88 store8: mov [r12+rcx], al */
    0x41, 0x80, 0xc9, 0x01,                   /* +8c mark: or r9b, 1 */
    0x4c, 0x0f, 0xab, 0x05, 0, 0, 0, 0,       /* +90 bts qword [rip+MASK], r8 */
    0xeb, 0x84,                               /* +98 jmp L */
    0x41, 0x39, 0xc2,                         /* +9a lower: cmp r10d, eax */
    0x0f, 0x86, 0x7b, 0xff, 0xff, 0xff,       /* +9d jbe L */
    0xeb, 0xd8,                               /* +a3 jmp store */
    0x41, 0x39, 0xc2,                         /* +a5 raise: cmp r10d, eax */
    0x0f, 0x83, 0x70, 0xff, 0xff, 0xff,       /* +a8 jae L */
    0xeb, 0xcd,                               /* +ae jmp store */
    0xe9, 0, 0, 0, 0,                         /* +b0 done: jmp 0x3f71360 */
};

/* where each rel32 sits and what it points at */
enum { SS_REL_MGR = 0x03, SS_REL_RUNS = 0x09, SS_REL_TAB = 0x10, SS_REL_OLD = 0x17, SS_REL_MASK = 0x94, SS_REL_JMP = 0xb1 };

static inline void ss_rel(uint8_t *c, uint32_t va, uint32_t at, uint32_t to) {
    const int32_t r = (int32_t)(to - (va + at + 4u));
    memcpy(c + at, &r, 4);
}

/* the piece at `va` with its words and callee at the given addresses (the host test runs it in its own memory) */
static inline void ss_build_at(uint8_t *c, uint32_t va, uint32_t table_va, uint32_t old_va, uint32_t runs_va,
                               uint32_t mask_va, uint32_t mgr_va, uint32_t callee_va) {
    memcpy(c, SS_CODE, SS_LEN);
    ss_rel(c, va, SS_REL_MGR, mgr_va);
    ss_rel(c, va, SS_REL_RUNS, runs_va);
    ss_rel(c, va, SS_REL_TAB, table_va);
    ss_rel(c, va, SS_REL_OLD, old_va);
    ss_rel(c, va, SS_REL_MASK, mask_va);
    ss_rel(c, va, SS_REL_JMP, callee_va);
}

/* the piece at eboot `va` with its table at eboot `table_va` */
static inline void ss_build(uint8_t *c, uint32_t va, uint32_t table_va) {
    ss_build_at(c, va, table_va, SS_OLD, SS_SLOT_RUNS, SS_SLOT_MASK, SS_SLOT_MGR, SS_CALLEE);
}

/* F4z3 (3.1): the v3 piece = the v2 piece with `and r8d, 63` -> `and r8d, 127` (+0x37); OLD[bit] for bit 0..127 is
 * 512 bytes and `bts [rip+MASK], r8` with a memory operand reaches the next qword for bit > 63 */
#define SS3_AND_AT 0x37u
static inline void ss3_build_at(uint8_t *c, uint32_t va, uint32_t table_va, uint32_t old_va, uint32_t runs_va,
                                uint32_t mask_va, uint32_t mgr_va, uint32_t callee_va) {
    ss_build_at(c, va, table_va, old_va, runs_va, mask_va, mgr_va, callee_va);
    c[SS3_AND_AT] = 0x7f;
}
static inline void ss3_build(uint8_t *c, uint32_t va, uint32_t table_va) {
    ss3_build_at(c, va, table_va, SS3_OLD, SS_SLOT_RUNS, SS3_MASK, SS_SLOT_MGR, SS_CALLEE);
}

/* the site's 5 bytes: call the piece */
static inline void ss_hook(uint8_t *h, uint32_t va) {
    h[0] = 0xe8;
    const int32_t r = (int32_t)(va - SS_RET);
    memcpy(h + 1, &r, 4);
}

/* the site's call target, or 0 when the site is not a call */
static inline uint32_t ss_hook_target(const uint8_t *h) {
    if (h[0] != 0xe8)
        return 0;
    int32_t r;
    memcpy(&r, h + 1, 4);
    return (uint32_t)((int64_t)SS_RET + r);
}

/* F4z2b: the words the piece really uses - OLD of the table's bits, and RUNS..TAB - and whether another patch's line
 * (its bytes at eboot `va`) writes into them or points at them. A pointer is any 4 bytes read as a rel32 that ends the
 * instruction (`va + i + 4 + rel`); an access of up to 8 bytes may start up to 7 below a word. An immediate after the
 * rel32 makes the real target up to 4 bytes higher than that, so a neighbour's word just above OLD's range reads a little
 * below it: F4z2 checked the whole 0xe7c7e00..0xe7c7f3f and refused the PS Patch System's "Weather fix" (its own words
 * at 0xe7c7f00..07; `c6 05 <rel32> 00` = movb $0, 0xe7c7f00(%rip) reads as 0xe7c7eff) - console, 10/12. OLD's used range
 * ends at 0xe7c7eb4, well below 0xe7c7f00 - 4. */
#define SS_OLD_USED_END (SS_OLD + 4u * (uint32_t)SS_NROWS)
/* F4z3 (3.4a): the same test over any list of [lo, hi) ranges; each feature checks only its own words */
static inline int ss_words_hit_rng(uint32_t va, const uint8_t *b, uint32_t len, const uint32_t (*rng)[2], int n) {
    for (int k = 0; k < n; k++) {
        const uint64_t lo = rng[k][0], hi = rng[k][1];
        if ((uint64_t)va < hi && (uint64_t)va + len > lo) /* writes into them */
            return 1;
        for (uint32_t i = 0; i + 4u <= len; i++) {
            int32_t rel;
            memcpy(&rel, b + i, 4);
            const uint64_t to = (uint32_t)((int64_t)va + i + 4 + rel);
            if (to + 8u > lo && to < hi)
                return 1;
        }
    }
    return 0;
}
static const uint32_t SS_RNG_V2[2][2] = {{SS_OLD, SS_OLD_USED_END}, {SS_WORDS_B, SS_WORDS_B + SS_WORDS_B_LEN}};
static const uint32_t SS_RNG_V3[3][2] = {
    {SS3_OLD, SS3_OLD_USED_END}, {SS3_MASK, SS3_MASK + 16u}, {SS_WORDS_B, SS_WORDS_B + SS_WORDS_B_LEN}};
static inline int ss_words_hit(uint32_t va, const uint8_t *b, uint32_t len) {
    return ss_words_hit_rng(va, b, len, SS_RNG_V2, 2);
}

/* the player's own choice for a row (Game graphics page / ps5-fg-game-graphics.txt): always lower-only */
struct ss_own {
    uint8_t bit;
    uint32_t value;
};

static inline const struct ss_row *ss_row_by_bit(unsigned bit) {
    for (int i = 0; i < SS3_NROWS; i++)
        if (k_ss_rows[i].bit == bit)
            return &k_ss_rows[i];
    return 0;
}

static inline void ss_put_row(uint8_t *p, uint16_t off, uint8_t kind, uint8_t bit, uint32_t value, uint32_t max) {
    memcpy(p, &off, 2);
    p[2] = kind, p[3] = bit;
    memcpy(p + 4, &value, 4);
    memcpy(p + 8, &max, 4);
}

/* F4z3 flags (3.7): the full list (patch-gamegfx-full), its B rows (test-gamegfx-untested), and the fuse's leave to go
 * above this console's own values (4.3: SERIES X's two set rows, the key swap) */
#define SS_F_FULL 1u
#define SS_F_UNTESTED 2u
#define SS_F_UP_OK 4u

/* may a row take an own choice under these flags? (the tier A rows need the full list, the B rows its test switch) */
static inline int ss_row_offered(const struct ss_row *r, unsigned flags) {
    if (!r->manual)
        return 0;
    if (r->bit >= SS_NROWS && !(flags & SS_F_FULL))
        return 0;
    return r->tier != SS_TIER_B || (flags & SS_F_UNTESTED);
}

/* what a row does at this launch (3.7): 0 = note (only records), else its kind with *value. In order, the first that
 * applies: not allowed / skipped -> note; an own choice (lower; the sun shadow row keeps its set; a `dir up` row
 * raises: a higher number is cheaper there) -> it; a note row -> note; the preset level (l2, l1); SERIES X (x: lx; the
 * lx_set rows set it, only with SS_F_UP_OK) -> it; else note. x = 0, flags = 0 and a row of the first 45 give what
 * F4z2b's ss_row_plan gave. */
static inline uint8_t ss_row_plan_ex(const struct ss_row *r, int level, int x, unsigned flags, const struct ss_own *own,
                                     int nown, const struct ss_bits *skip, int allow, uint32_t *value) {
    const uint8_t wide1 = r->kind & 1u, op = (uint8_t)(r->kind >> 1);
    *value = 0;
    if (!allow || ss_bit_get(skip, r->bit))
        return 0;
    for (int k = 0; k < nown; k++)
        if (own[k].bit == r->bit && ss_row_offered(r, flags)) {
            *value = own[k].value;
            if (op == SS_OP_SET) /* owner decision 6, C1 */
                return r->kind;
            return r->dir_up ? (uint8_t)(SS_OP_RAISE * 2) : (uint8_t)(SS_OP_LOWER * 2 + wide1);
        }
    if (op == SS_OP_NOTE)
        return 0;
    if (level >= 2 && r->has_l2) {
        *value = r->l2;
        return r->kind;
    }
    if (level >= 1 && r->has_l1) {
        *value = r->l1;
        return r->kind;
    }
    if (x && r->has_lx) {
        *value = r->lx;
        if (!r->lx_set)
            return r->kind;
        if (flags & SS_F_UP_OK)
            return (uint8_t)(SS_OP_SET * 2 + wide1);
        *value = 0;
    }
    return 0;
}

/* F4z2b's: the v2 rows, no SERIES X, no flags */
static inline uint8_t ss_row_plan(const struct ss_row *r, int level, const struct ss_own *own, int nown,
                                  uint64_t skip, int allow, uint32_t *value) {
    const struct ss_bits sk = ss_bits_from_u64(skip);
    return ss_row_plan_ex(r, level, 0, 0, own, nown, &sk, allow, value);
}

/* the table for this launch, nrows = SS_NROWS (v2) or SS3_NROWS (v3): level 0 (none) / 1 (Series S) / 2 (one step
 * lower); x: SERIES X (level 0 only); own: the player's choices; skip: bits left out (ps5-fg-seriess-skip.txt);
 * allow 0: every row a note (a Pro without -pro). Returns the rows that write. */
static inline int ss_table_build_ex(uint8_t *out, int nrows, int level, int x, unsigned flags, const struct ss_own *own,
                                    int nown, const struct ss_bits *skip_in, int allow) {
    int writes = 0;
    struct ss_bits skip = *skip_in;
    memset(out, 0, (size_t)(nrows + 1) * SS_ROW_LEN);
    for (int i = 0; i < nrows; i++) { /* a follow row and its pair are one unit: skipping either skips both (n1) */
        const struct ss_row *r = &k_ss_rows[i];
        if (r->after != SS_NO_BIT && (ss_bit_get(&skip, r->bit) || ss_bit_get(&skip, r->after)))
            ss_bit_set(&skip, r->bit), ss_bit_set(&skip, r->after);
    }
    for (int i = 0; i < nrows; i++) {
        const struct ss_row *r = &k_ss_rows[i];
        uint32_t v;
        uint8_t kind = ss_row_plan_ex(r, level, x, flags, own, nown, &skip, allow, &v);
        if (!kind)
            kind = (uint8_t)(SS_OP_NOTE * 2 + (r->kind & 1u)), v = 0;
        else
            writes++;
        ss_put_row(out + (uint32_t)i * SS_ROW_LEN, r->off, kind, r->bit, v, r->max);
    }
    return writes;
}
static inline int ss_table_build(uint8_t *out, int level, const struct ss_own *own, int nown, uint64_t skip, int allow) {
    const struct ss_bits sk = ss_bits_from_u64(skip);
    return ss_table_build_ex(out, SS_NROWS, level, 0, 0, own, nown, &sk, allow);
}

/* SERIES X's rows (1.3): how many lower to the Series X value and how many set it */
static inline int ss_x_rows(int nrows, int *lower, int *set) {
    *lower = *set = 0;
    for (int i = 0; i < nrows; i++)
        if (k_ss_rows[i].has_lx)
            (*(k_ss_rows[i].lx_set ? set : lower))++;
    return *lower + *set;
}

/* a table's own check before it goes in (N3, N4; F4z3 3.7): NULL = fine, else why not. x / flags: the ones it was built
 * with (a set row is fine only where its plan can make one) */
static inline const char *ss_table_check_ex(const uint8_t *tab, int nrows, int x, unsigned flags) {
    struct ss_bits bits = {{0, 0}};
    int prev_bit = -1;
    for (int i = 0; i < nrows; i++) {
        const uint8_t *p = tab + (uint32_t)i * SS_ROW_LEN;
        uint16_t off;
        uint32_t value, max;
        memcpy(&off, p, 2), memcpy(&value, p + 4, 4), memcpy(&max, p + 8, 4);
        const uint8_t kind = p[2], bit = p[3];
        if (kind != 2 && kind != 3 && kind != 4 && kind != 5 && kind != 6 && kind != 8 && kind != 9 && kind != 10)
            return "a row's kind is not one the piece knows";
        if (bit >= (unsigned)nrows || ss_bit_get(&bits, bit))
            return "a bit beyond the table or used twice";
        ss_bit_set(&bits, bit);
        const uint32_t width = (kind & 1u) ? 1u : 4u;
        if (off < SS_OFF_LO || off + width > SS_OFF_HI + 1u || (width == 4u && (off & 3u)))
            return "a member outside 0x450..0x5df, or a 4-byte one not 4-aligned";
        const struct ss_row *r = ss_row_by_bit(bit);
        if (!r || r->off != off)
            return "a row that is not the member of its bit";
        if ((kind & 1u) != (r->type == SS_T_BOOL))
            return "a bool row that is not one byte wide, or the other way round";
        if (value > max || max != r->max)
            return "a value above its row's max";
        if (kind == 10 && (r->after == SS_NO_BIT || (int)r->after != prev_bit))
            return "a follow row that is not right after its pair";
        if (kind == 6 && !r->dir_up && (r->kind >> 1) != SS_OP_RAISE)
            return "a raise row that is not a `dir up` row or the small cull row";
        if ((kind == 8 || kind == 9) && (r->kind >> 1) != SS_OP_SET &&
            !(r->lx_set && x && (flags & SS_F_UP_OK) && value == r->lx))
            return "a set row outside the sun shadow row and SERIES X's two";
        if (kind > 3 && bit >= SS_NROWS && !ss_row_offered(r, flags))
            return "a row of the full list that writes without its switch";
        prev_bit = bit;
    }
    static const uint8_t zero[SS_ROW_LEN] = {0};
    if (memcmp(tab + (uint32_t)nrows * SS_ROW_LEN, zero, SS_ROW_LEN) != 0)
        return "no end row";
    return 0;
}
static inline const char *ss_table_check(const uint8_t *tab) {
    return ss_table_check_ex(tab, SS_NROWS, 0, 0);
}
