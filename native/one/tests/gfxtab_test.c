/* Host test of the Graphics settings tab's bytes (native/one/gfxtab_build.h): the tab's copy, the text lookup's
 * instructions, the text table and its place.
 *   bash native/one/tests/run_gfxtab_test.sh */
#include <stdio.h>
#include <stdlib.h>

#include "../gfxtab_build.h"

static int g_fail, g_checks;
#define CHECK(c, ...) \
    do { \
        g_checks++; \
        if (!(c)) { \
            printf("FAIL: "); \
            printf(__VA_ARGS__); \
            printf("\n"); \
            g_fail++; \
        } \
    } while (0)

static uint32_t rel_target(const uint8_t *b, uint32_t at, uint32_t p) { /* the 4 bytes at p, relative to their end */
    int32_t d;
    memcpy(&d, b + p, 4);
    return at + p + 4u + (uint32_t)d;
}

static void tab_at(uint32_t at) {
    uint8_t b[GT_LEN + 16];
    memset(b, 0xa5, sizeof(b));
    gt_build(b, at);
    CHECK(b[GT_TAB_LEN] == 0xa5 && b[GT_TAB_LEN - 1] == 0xc3, "at %#x: the copy is GT_TAB_LEN bytes and ends with ret", at);
    CHECK(b[0] == 0x53 && b[1] == 0x41 && b[2] == 0x54 && b[3] == 0x41 && b[4] == 0x57, "at %#x: saves rbx, r12, r15", at);
    for (int i = 0; i < 5; i++)
        CHECK(rel_target(b, at, GT_HEAD + gt_at(GT_REL[i].off)) == GT_REL[i].target, "at %#x: operand %d reaches %#x", at, i,
              GT_REL[i].target);
    /* the calls and leas kept their opcodes in front of the operands */
    CHECK(b[GT_HEAD + gt_at(0x1b)] == 0xe8 && b[GT_HEAD + gt_at(0x39)] == 0xe8 && b[GT_HEAD + gt_at(0x8c)] == 0xe8,
          "at %#x: the three calls", at);
    CHECK(b[GT_HEAD + gt_at(0x5a)] == 0x8d && b[GT_HEAD + gt_at(0x74)] == 0x8d, "at %#x: the two leas", at);
    /* the block's je lands on the pops */
    const uint32_t je = GT_HEAD + GT_JE;
    CHECK(b[je] == 0x74 && je + 2u + b[je + 1] == GT_HEAD + GT_BODY, "at %#x: je lands on the copy's end (%u)", at,
          je + 2u + b[je + 1]);
    const uint8_t *t = b + GT_HEAD + GT_BODY;
    CHECK(t[0] == 0x41 && t[1] == 0x5f && t[2] == 0x41 && t[3] == 0x5c && t[4] == 0x5b, "at %#x: restores r15, r12, rbx", at);
    CHECK(memcmp(t + 5, GT_SITE_ORIG, GT_SITE_LEN) == 0, "at %#x: does the site's own instruction last", at);
    /* nothing loads from the code area: no rip-relative vmovups, the descriptor comes as two immediates */
    int loads = 0;
    for (uint32_t i = 0; i + 4 <= GT_TAB_LEN; i++)
        loads += b[i] == 0xc5 && b[i + 1] == 0xf8 && b[i + 2] == 0x10 && b[i + 3] == 0x05;
    CHECK(loads == 0, "at %#x: no load from the code area", at);
    const uint8_t *im = b + GT_HEAD + gt_at(GT_LOAD_END) + (GT_STORE - GT_LOAD_END);
    uint32_t d[4];
    memcpy(&d[0], im + 2, 8), memcpy(&d[2], im + 17, 8);
    CHECK(im[0] == 0x48 && im[1] == 0xb8 && im[10] == 0x49 && im[14] == 0x28 && im[15] == 0x48 && im[16] == 0xb8 &&
              im[29] == 0x30, "at %#x: two immediates to +0x28 and +0x30", at);
    CHECK(d[0] == 0x7a62ca2du && d[1] == 0xbc098ed9u && d[2] == GX_TAB_TITLE && d[3] == 0xe4df46d5u,
          "at %#x: the descriptor (%#x %#x %#x %#x)", at, d[0], d[1], d[2], d[3]);
    CHECK(im[30] == 0x41 && im[31] == 0x0f && im[32] == 0x94, "at %#x: the sete follows the immediates", at);
    uint8_t h[GT_SITE_LEN];
    gt_hook(h, at);
    CHECK(h[0] == 0xe8 && rel_target(h, GT_SITE, 1) == at && h[5] == 0x0f && h[6] == 0x1f && h[7] == 0x00,
          "at %#x: the site calls the copy", at);
    /* the text lookup's instructions, right after */
    const uint32_t xat = at + GT_TAB_LEN, table = 0x9ec9000u;
    uint8_t x[GX_CODE_LEN + 8];
    memset(x, 0xa5, sizeof(x));
    gx_code_build(x, xat, table);
    CHECK(x[GX_CODE_LEN] == 0xa5 && x[48] == 0xe9, "at %#x: the lookup's code is GX_CODE_LEN bytes, a jump last", at);
    CHECK(rel_target(x, xat, 3) == table, "at %#x: lea reaches the table", at);
    CHECK(rel_target(x, xat, 49) == GX_SITE + GX_SITE_LEN, "at %#x: goes on after the site's 8 bytes", at);
    CHECK(memcmp(x + 40, GX_SITE_ORIG, GX_SITE_LEN) == 0, "at %#x: does the site's 8 bytes first", at);
    CHECK(x[15] == 0x73 && 17 + x[16] == 40 && x[22] == 0x74 && 24 + x[23] == 28 && x[26] == 0xeb &&
              28 + (int8_t)x[27] == 12, "at %#x: the loop's three jumps", at);
    uint32_t oo;
    memcpy(&oo, x + 35, 4);
    CHECK(oo == GX_OBJ_OFF(GX_NTEXT) && oo % 8 == 0 && oo >= 8u + 4u * GX_NTEXT && x[39] == 0xc3,
          "at %#x: returns an object, past the hashes (%#x)", at, oo);
    gx_hook(h, xat);
    CHECK(h[0] == 0xe9 && rel_target(h, GX_SITE, 1) == xat, "at %#x: the lookup jumps to our instructions", at);
    /* the title fallback's instructions, after those */
    const uint32_t qat = xat + GX_CODE_LEN, list = 0x9ecb000u;
    uint8_t q[GQ_CODE_LEN + 8];
    memset(q, 0xa5, sizeof(q));
    gq_code_build(q, qat, list);
    CHECK(q[GQ_CODE_LEN] == 0xa5 && q[GQ_CODE_LEN - 1] == 0xc3 && q[67] == 0xc3, "at %#x: the fallback is GQ_CODE_LEN bytes, two rets", at);
    CHECK(q[10] == 0x8b && q[11] == 0x35 && rel_target(q, qat, 12) == GQ_ATTR, "at %#x: reads the title attribute's id", at);
    CHECK(q[29] == 0x4c && q[30] == 0x8d && q[31] == 0x1d && rel_target(q, qat, 32) == list, "at %#x: lea reaches the list", at);
    CHECK(q[6] == 0x74 && 8 + q[7] == 29 && q[27] == 0x75 && 29 + q[28] == 67 && q[48] == 0x74 && 50 + q[49] == 68 &&
              q[53] == 0x74 && 55 + q[54] == 63 && q[61] == 0xeb && 63 + (int8_t)q[62] == 46,
          "at %#x: the fallback's five jumps", at);
    /* what it took from the site is what the site did: the same get, in the same order */
    CHECK(memcmp(q + 16, GQ_SITE_ORIG[0] + 11, 6) == 0 && memcmp(q + 24, GQ_SITE_ORIG[0] + 17, 3) == 0 &&
              memcmp(q + 3, GQ_SITE_ORIG[0], 3) == 0, "at %#x: the site's own test, get and test", at);
    for (int s = 0; s < GQ_SITES; s++) {
        uint8_t qh[GQ_SITE_LEN];
        gq_hook(qh, s, qat);
        CHECK(qh[0] == 0xe8 && rel_target(qh, GQ_SITE[s], 1) == qat, "at %#x: title site %d calls the fallback", at, s);
        for (int k = 5; k < (int)GQ_SITE_LEN; k += 5)
            CHECK(qh[k] == 0x0f && qh[k + 1] == 0x1f && qh[k + 2] == 0x44 && qh[k + 3] == 0 && qh[k + 4] == 0,
                  "at %#x: title site %d: a nop at +%d", at, s, k);
        /* the site as the game has it: its own id operand reaches the title attribute's id, a je follows the 20 bytes */
        CHECK(rel_target(GQ_SITE_ORIG[s], GQ_SITE[s], 7) == GQ_ATTR, "title site %d reads the title attribute's id", s);
    }
}

int main(void) {
    _Static_assert(GT_TAB_LEN == 179u && GT_LEN == 303u, "the piece's size changed: cave_layout_test.c's case 8 uses it");
    /* 1. the code, at its usual place and where the owner's Pro puts it */
    tab_at(GT_PREF);
    tab_at(0x8f6a040u);
    tab_at(0x8f69440u);
    /* a test descriptor replaces only the words it gives */
    {
        uint8_t b[GT_LEN];
        g_gt_test[0] = 0x85556c49u, g_gt_test[2] = 0x35168db3u;
        gt_build(b, GT_PREF);
        const uint8_t *im = b + GT_HEAD + gt_at(GT_LOAD_END) + (GT_STORE - GT_LOAD_END);
        uint32_t d[4];
        memcpy(&d[0], im + 2, 8), memcpy(&d[2], im + 17, 8);
        CHECK(d[0] == 0x85556c49u && d[1] == 0xbc098ed9u && d[2] == 0x35168db3u && d[3] == 0xe4df46d5u, "a test descriptor");
        memset(g_gt_test, 0, sizeof(g_gt_test));
    }
    /* 2. the table: every label gives an object of the game's text class whose text is the label's, the way the
     * instructions walk it and the game reads the object ([object] = the class, [object + 8] = the text) */
    static uint8_t data[GX_DATA_MAX];
    const uint32_t dva = 0x9ec9f40u;
    const uint64_t gbase = 0x400000u, tabs = gbase + dva, cls = gbase + GX_VT; /* as a game at 0x400000 sees them */
    uint32_t qoff = 0;
    const uint32_t dlen = gx_data_build(data, sizeof(data), gbase, dva, &qoff);
    CHECK(dlen > GX_OBJ_OFF(GX_NTEXT) + 16u * GX_NTEXT && dlen <= GX_DATA_MAX, "the table fits its buffer (%u bytes)", dlen);
    CHECK(dlen + 2 * GX_MARGIN <= GX_HI - GX_LO, "the table fits the data padding");
    {
        static uint8_t d0[GX_DATA_MAX];
        uint32_t q0 = 0;
        CHECK(gx_data_build(d0, sizeof(d0), 0, 0, &q0) == dlen && q0 == qoff, "the data's length does not depend on its place");
    }
    for (size_t i = 0; i < GX_NTEXT; i++) {
        const uint8_t *o = gx_lookup(data, GX_TEXT[i].hash);
        uint64_t c = 0, ta = 0;
        if (o)
            memcpy(&c, o, 8), memcpy(&ta, o + 8, 8);
        CHECK(o && (size_t)(o - data) % 8 == 0 && c == cls, "label %#x: an object of the text class", GX_TEXT[i].hash);
        const int in = o && ta >= tabs + GX_OBJ_OFF(GX_NTEXT) + 16u * GX_NTEXT &&
                       ta + strlen(GX_TEXT[i].text) < tabs + qoff;
        CHECK(in, "label %#x: its text is inside the table", GX_TEXT[i].hash);
        const char *t = in ? (const char *)data + (ta - tabs) : NULL;
        CHECK(t && strcmp(t, GX_TEXT[i].text) == 0, "label %#x gives \"%s\"", GX_TEXT[i].hash, GX_TEXT[i].text);
        for (size_t j = 0; j < i; j++)
            CHECK(GX_TEXT[j].hash != GX_TEXT[i].hash, "label %#x is there twice", GX_TEXT[i].hash);
        for (const char *c = GX_TEXT[i].text; *c; c++)
            CHECK(*c >= 32 && *c < 127, "label %#x: plain ASCII", GX_TEXT[i].hash);
        CHECK(GX_TEXT[i].hash != 0 && GX_TEXT[i].text[0], "label %zu: a hash and a text", i);
    }
    CHECK(gx_lookup(data, 0x12345678u) == NULL && gx_lookup(data, 0) == NULL, "a label that is not ours");
    CHECK(gx_lookup(data, GX_TAB_TITLE) != NULL, "the tab's title is in the table");
    {
        static uint8_t small[GX_DATA_MAX];
        CHECK(gx_data_build(small, GX_OBJ_OFF(GX_NTEXT) + 16u * (uint32_t)GX_NTEXT + 3u, 0, 0, NULL) == 0 &&
                  gx_data_build(small, 3, 0, 0, NULL) == 0 && gx_data_build(small, dlen - 1u, 0, 0, NULL) == 0 &&
                  gx_data_build(small, qoff + 1u, 0, 0, NULL) == 0,
              "a buffer too small");
    }
    /* 2b. the title fallback's list, after the text: each member's data gives {a label of ours, 0}, and that label
     * has a text */
    CHECK(qoff % 8 == 0 && qoff + GQ_DATA_LEN == dlen && GX_NTITLE == 7, "the list is the data's tail (%u rows)", (unsigned)GX_NTITLE);
    for (size_t i = 0; i < GX_NTITLE; i++) {
        const uint8_t *a = gq_lookup(data + qoff, dva + qoff, GX_TITLE[i].member);
        uint32_t w[2] = {0, 1};
        if (a)
            memcpy(w, a, 8);
        CHECK(a && w[0] == GX_TITLE[i].hash && w[1] == 0, "member %#x gives its label", GX_TITLE[i].member);
        CHECK(gx_lookup(data, GX_TITLE[i].hash) != NULL, "member %#x: its label has a text", GX_TITLE[i].member);
        CHECK(GX_TITLE[i].member > 0xab75000u && GX_TITLE[i].member < 0xab78000u, "member %#x is in the settings' records", GX_TITLE[i].member);
        for (size_t j = 0; j < i; j++)
            CHECK(GX_TITLE[j].member != GX_TITLE[i].member && GX_TITLE[j].hash != GX_TITLE[i].hash, "member %#x is there twice", GX_TITLE[i].member);
    }
    CHECK(gq_lookup(data + qoff, dva + qoff, 0xab76b29u - 0x18u) == NULL && gq_lookup(data + qoff, dva + qoff, 0) == NULL,
          "a member that has its own title is not in the list");
    /* 3. the table's place */
    static uint8_t area[GX_HI - GX_LO];
    const uint32_t n = GX_HI - GX_LO;
    CHECK(gx_find(area, NULL, NULL, 0, dlen) == GX_LO, "an empty padding: the bottom");
    area[0x10] = 1; /* something at the bottom: past it and the margin, aligned */
    {
        const uint32_t at = gx_find(area, NULL, NULL, 0, dlen);
        CHECK(at == GX_LO + 0x40u, "past a used byte (%#x)", at);
        area[0x10] = 0;
    }
    memset(area + 0x7d0, 0x11, 0x2400); /* VI-Patch's own tab and rows: 0x9ec96d0.. */
    {
        const uint32_t at = gx_find(area, NULL, NULL, 0, 0x700);
        CHECK(at == GX_LO, "beside another mod's data: below it (%#x)", at);
        CHECK(gx_find(area, NULL, NULL, 0, 0x7d0 - GX_MARGIN) == GX_LO && gx_find(area, NULL, NULL, 0, 0x7d0 - GX_MARGIN + 1) != GX_LO,
              "the margin below another mod's data");
        CHECK(gx_find(area, NULL, NULL, 0, 0x7e0) == 0, "too long for either side of it");
        CHECK(gx_find(area, NULL, NULL, 0, dlen) == 0, "no room for the whole table beside it");
        memset(area, 0x33, 0x7d0); /* the bottom taken too: the stretch above it */
        const uint32_t top = gx_find(area, NULL, NULL, 0, 0x400);
        CHECK(top >= GX_LO + 0x7d0 + 0x2400 + GX_MARGIN && top % GX_ALIGN == 0 && top + 0x400 <= GX_HI, "above it (%#x)", top);
        memset(area, 0, sizeof(area));
    }
    {
        const uint32_t tva[2] = {GX_LO + 0x100u, GX_HI - 0x80u}, tlen[2] = {0x40u, 0x200u}; /* XML lines: zeros count */
        const uint32_t at = gx_find(area, tva, tlen, 2, 0x200);
        CHECK(at >= GX_LO + 0x140u + GX_MARGIN && at % GX_ALIGN == 0, "past an XML line's range (%#x)", at);
        CHECK(gx_find(area, tva, tlen, 2, n - 0x100u) == 0, "no room between two ranges");
    }
    CHECK(gx_find(area, NULL, NULL, 0, n) == GX_LO && gx_find(area, NULL, NULL, 0, n + 1) == 0 && gx_find(area, NULL, NULL, 0, 0) == 0,
          "the whole padding, one byte more, nothing");
    memset(area, 0x22, sizeof(area));
    CHECK(gx_find(area, NULL, NULL, 0, 16) == 0, "a full padding");
    if (g_fail)
        printf("gfxtab_test: %d of %d checks FAILED\n", g_fail, g_checks);
    else
        printf("gfxtab_test: PASS (%d checks)\n", g_checks);
    return g_fail != 0;
}
