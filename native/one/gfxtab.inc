/* gfxtab.inc (included by ps5fg.c after cave.inc) - writes the Graphics settings tab into the game at a launch: what
 * it is, why each byte is what it is and the bytes themselves are gfxtab_build.h (V0.10 TEST 5V;
 * /data/ps5-fg-patch-gfxtab).
 *
 * Nothing is written unless the game holds exactly the bytes this was made from: the Account tab's block with its
 * operands, and the site of the call. The code's place is found like our other code's (cave.inc: its usual place when
 * free, else the first free stretch, after ours are placed - no room means no tab and nothing else changes); the
 * text's place is the first free stretch of the padding after the game's read-only data, clear of what is there and of
 * every line an XML patch file holds for it. The order: the text, the code, the text lookup's jump, the two title
 * sites' calls, the tab's call - each needs only what is written before it, and a failed write puts back what it
 * changed. With the text lookup already hooked (another mod's own labels) or no room for the text, the tab is still
 * added: its rows work, without names. */
#include "gfxtab_build.h"

static int gt_wanted(void) { return gp_on("gfxtab"); } /* /data/ps5-fg-patch-gfxtab (patches.inc) */

/* where the tab's text went at this launch (0: none): the Series S table (seriess.inc) goes clear of it. gx_find takes
 * zero bytes for free, and the text can end in zeros (F4z2 critique N2) */
static uint32_t g_gx_dva, g_gx_dlen;

/* a test's descriptor: /data/ps5-fg-gfxtab-desc.txt, up to four hex numbers - page, id, title, pane; 0 or missing keeps
 * ours. For finding what a page needs: an existing tab's four words through this copy show the copy itself works. */
static void gt_test_read(void) {
    memset(g_gt_test, 0, sizeof(g_gt_test));
    FILE *f = fopen("/data/ps5-fg-gfxtab-desc.txt", "r");
    if (!f)
        return;
    for (int i = 0; i < 4; i++) {
        unsigned v = 0;
        if (fscanf(f, "%x", &v) != 1)
            break;
        g_gt_test[i] = (uint32_t)v;
    }
    fclose(f);
}

/* n bytes into the game (up_write reads back at most a line's length at a time) */
static int gt_write(pid_t pid, uintptr_t at, const uint8_t *src, uint32_t n) {
    for (uint32_t off = 0; off < n; off += 2048u)
        if (up_write(pid, at + off, src + off, n - off < 2048u ? n - off : 2048u) != 0)
            return -1;
    return 0;
}

/* a place for the text table in this game process: 0 = none (said in the report) */
static uint32_t gx_place(pid_t pid, uintptr_t base, uint32_t need) {
    static uint8_t area[GX_HI - GX_LO];
    static uint32_t va[2 * CL_MAX_EXTRA], len[2 * CL_MAX_EXTRA];
    if (rd(pid, base + GX_LO, area, sizeof(area)) != 0) {
        out("game patches: Graphics settings tab: the game's data padding cannot be read - no names\n");
        return 0;
    }
    int nt = up_written_ranges(va, len, CL_MAX_EXTRA, GX_LO, GX_HI);
    nt += up_psp_padding_ranges(va + nt, len + nt, CL_MAX_EXTRA, GX_LO, GX_HI, 0); /* every line: no room = no names */
    for (int i = 0; i < nt; i++) { /* with the margin */
        const uint32_t a = va[i] > GX_LO + GX_MARGIN ? va[i] - GX_MARGIN : GX_LO;
        len[i] = va[i] + len[i] + GX_MARGIN - a, va[i] = a;
    }
    const uint32_t at = gx_find(area, va, len, nt, need);
    if (!at)
        out("game patches: Graphics settings tab: no room for its %u bytes of text in the game's data padding (other "
            "patches use it) - no names\n", need);
    return at;
}

/* the two title sites' calls (gfxtab_build.h: the rows without a title): 1 = both written, 0 = left as the game has
 * them (said in the report), -1 = a site could not be put back */
static int gq_apply(pid_t pid, uintptr_t base, uint32_t qva) {
    uint8_t cur[GQ_SITE_LEN], hook[GQ_SITE_LEN];
    for (int s = 0; s < GQ_SITES; s++)
        if (rd(pid, base + GQ_SITE[s], cur, sizeof(cur)) != 0 || memcmp(cur, GQ_SITE_ORIG[s], GQ_SITE_LEN) != 0) {
            out("game patches: Graphics settings tab: the game's code that reads a row's title differs at %#x (another "
                "patch) - left alone, %u rows have no names\n", GQ_SITE[s], (unsigned)GX_NTITLE);
            return 0;
        }
    for (int s = 0; s < GQ_SITES; s++) {
        gq_hook(hook, s, qva);
        if (up_write(pid, base + GQ_SITE[s], hook, GQ_SITE_LEN) == 0)
            continue;
        int back = 1;
        for (int k = 0; k <= s; k++)
            back &= up_write(pid, base + GQ_SITE[k], GQ_SITE_ORIG[k], GQ_SITE_LEN) == 0;
        if (back)
            out("game patches: Graphics settings tab: FAILED to write a title site's call (put back as it was) - %u "
                "rows have no names\n", (unsigned)GX_NTITLE);
        else
            out("game patches: Graphics settings tab: FAILED to write a title site's call, and putting it back FAILED "
                "- close the game\n");
        return back ? 0 : -1;
    }
    return 1;
}

/* is the tab already in this game process (written by an earlier send of the payload)? Its text may be in the data
 * padding then, with g_gx_dva unknown (seriess.inc keeps clear of where it can be) */
static int gt_in_place(pid_t pid, uintptr_t base) {
    uint8_t site[GT_SITE_LEN], blk[GT_BLOCK_LEN];
    return rd(pid, base + GT_SITE, site, sizeof(site)) == 0 && rd(pid, base + GT_BLOCK, blk, sizeof(blk)) == 0 &&
           site[0] == 0xe8 && site[5] == 0x0f && site[6] == 0x1f && site[7] == 0x00 &&
           memcmp(blk, GT_BLOCK_ORIG, GT_BLOCK_LEN) == 0;
}

/* with the game stopped (one_patch_game, after every other patch of this launch is written) */
static void gt_apply(pid_t pid, uintptr_t base) {
    static uint8_t cur[GT_LEN], code[GT_LEN], data[GX_DATA_MAX], zero[GX_DATA_MAX];
    uint8_t site[GT_SITE_LEN], blk[GT_BLOCK_LEN], tsite[GX_SITE_LEN], hook[GT_SITE_LEN], thook[GX_SITE_LEN];
    if (rd(pid, base + GT_SITE, site, sizeof(site)) != 0 || rd(pid, base + GT_BLOCK, blk, sizeof(blk)) != 0 ||
        rd(pid, base + GX_SITE, tsite, sizeof(tsite)) != 0) {
        out("game patches: Graphics settings tab: SKIPPED, the game's code cannot be read\n");
        return;
    }
    if (site[0] == 0xe8 && site[5] == 0x0f && site[6] == 0x1f && site[7] == 0x00 &&
        memcmp(blk, GT_BLOCK_ORIG, GT_BLOCK_LEN) == 0) {
        out("game patches: Graphics settings tab: already in place\n");
        return;
    }
    if (memcmp(site, GT_SITE_ORIG, sizeof(site)) != 0 || memcmp(blk, GT_BLOCK_ORIG, GT_BLOCK_LEN) != 0) {
        out("game patches: Graphics settings tab: SKIPPED: the game's bytes differ (another build or another patch)\n");
        return;
    }
    if (!one_cave_compute(pid, base) || !g_gt_va) {
        out("game patches: Graphics settings tab: SKIPPED, no room for its %u bytes in the game's code padding\n", GT_LEN);
        return;
    }
    if (rd(pid, base + g_gt_va, cur, GT_LEN) != 0)
        return;
    for (uint32_t i = 0; i < GT_LEN; i++)
        if (cur[i] != g_cl_pad) {
            out("game patches: Graphics settings tab: SKIPPED, its place %#x is not empty\n", g_gt_va);
            return;
        }
    /* the text: only with the game's own lookup there, its text class where this build has it, and a place for the
     * data - which is then built for that place (each label is an object of that class: two addresses of this game) */
    uint32_t qoff = 0, dva = 0;
    const uint32_t dlen = gx_data_build(data, sizeof(data), 0, 0, &qoff);
    uint64_t vt[3] = {0, 0, 0};
    if (memcmp(tsite, GX_SITE_ORIG, sizeof(tsite)) != 0)
        out("game patches: Graphics settings tab: the game's text lookup is already hooked (another mod's own text, "
            "like VI-Patch's Unlock hidden settings) - left alone, the tab's rows have no names\n");
    else if (rd(pid, base + GX_VT, vt, sizeof(vt)) != 0 || vt[0] != (uint64_t)base + GX_VT_FIRST ||
             vt[2] != (uint64_t)base + GX_VT_TEXT)
        out("game patches: Graphics settings tab: the game's text class is not where this build has it (%#llx %#llx) - "
            "no names\n", (unsigned long long)vt[0], (unsigned long long)vt[2]);
    else if (dlen)
        dva = gx_place(pid, base, dlen);
    if (dva && gx_data_build(data, sizeof(data), (uint64_t)base, dva, &qoff) != dlen)
        dva = 0;
    gt_test_read();
    if (g_gt_test[0] | g_gt_test[1] | g_gt_test[2] | g_gt_test[3])
        out("game patches: Graphics settings tab: TEST descriptor from /data/ps5-fg-gfxtab-desc.txt: %#x %#x %#x %#x (0 = "
            "ours)\n", g_gt_test[0], g_gt_test[1], g_gt_test[2], g_gt_test[3]);
    /* one piece of code: the tab's copy, the text lookup's instructions, the title fallback's */
    const uint32_t xva = g_gt_va + GT_TAB_LEN, qva = xva + GX_CODE_LEN;
    gt_build(code, g_gt_va);
    gx_code_build(code + GT_TAB_LEN, xva, dva ? dva : GX_LO);
    gq_code_build(code + GT_TAB_LEN + GX_CODE_LEN, qva, dva ? dva + qoff : GX_LO);
    gt_hook(hook, g_gt_va);
    gx_hook(thook, xva);
    if (dva && gt_write(pid, base + dva, data, dlen) != 0) {
        const int back = gt_write(pid, base + dva, zero, dlen) == 0;
        out("game patches: Graphics settings tab: FAILED to write its text%s - no names\n",
            back ? " (put back as it was)" : ", and putting it back FAILED");
        dva = 0;
    }
    if (gt_write(pid, base + g_gt_va, code, GT_LEN) != 0) {
        memset(code, g_cl_pad, GT_LEN);
        int back = gt_write(pid, base + g_gt_va, code, GT_LEN) == 0;
        if (dva)
            back &= gt_write(pid, base + dva, zero, dlen) == 0;
        out("game patches: Graphics settings tab: FAILED to write its code%s\n",
            back ? " - put back as it was" : ", and putting it back FAILED - close the game");
        return;
    }
    if (dva && up_write(pid, base + GX_SITE, thook, sizeof(thook)) != 0) {
        const int back = up_write(pid, base + GX_SITE, GX_SITE_ORIG, sizeof(GX_SITE_ORIG)) == 0;
        out("game patches: Graphics settings tab: FAILED to write the text lookup's jump%s\n",
            back ? " (put back as it was) - no names" : ", and putting it back FAILED - close the game");
        if (!back)
            return;
        dva = 0;
    }
    int titles = 0; /* the rows without a title label: only with our text there to name them */
    if (dva && (titles = gq_apply(pid, base, qva)) < 0)
        return;
    if (dva) /* the text stays written from here on, whatever the call's write does */
        g_gx_dva = dva, g_gx_dlen = dlen;
    if (up_write(pid, base + GT_SITE, hook, sizeof(hook)) != 0) {
        const int back = up_write(pid, base + GT_SITE, GT_SITE_ORIG, sizeof(GT_SITE_ORIG)) == 0;
        out("game patches: Graphics settings tab: FAILED to write its call%s\n",
            back ? " - put back as it was" : ", and putting it back FAILED - close the game");
        return;
    }
    if (dva)
        out("game patches: Graphics settings tab: applied (code at %#x..%#x, %u labels of text at %#x..%#x, %u rows "
            "without a title of their own named) - the game's Settings menu opens on a Graphics Settings tab, its Graphics page, "
            "before Control scheme\n", g_gt_va, g_gt_va + GT_LEN, (unsigned)GX_NTEXT, dva, dva + dlen,
            titles ? (unsigned)GX_NTITLE : 0u);
    else
        out("game patches: Graphics settings tab: applied WITHOUT its text (code at %#x..%#x) - the game's Settings menu "
            "opens on a tab with no title, its rows have no names\n", g_gt_va, g_gt_va + GT_LEN);
}
