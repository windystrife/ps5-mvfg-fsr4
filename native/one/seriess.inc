/* seriess.inc (included by ps5fg.c after gfxprobe.inc) - F4z2: the Series S settings and the Game graphics page's
 * own choices, written at launch (ps5-fsr4-lite THIET-KE-F4Z2-SERIES-S.md v2 sections 4-5; the bytes and the table are
 * seriess_build.h, the rows seriess_rows.h from native/one/seriess.json).
 *
 * The game's start-up loads its platform preset into the settings block and calls 0x3f71360 right before it applies
 * the block; that call goes to a piece of ours that, for each of the table's 45 rows, notes the game's own value
 * (OLD[bit], for the module and the Game graphics page) and writes the row's value where its op says. Off by itself on
 * every console (owner decision 1, F4z2 critique): /data/ps5-fg-patch-seriess (level 1, the game's own Series S preset
 * values), /data/ps5-fg-patch-seriess-low (level 2, one step lower), /data/ps5-fg-patch-gamegfx (the Game graphics
 * page: the piece goes in to read the game's values, and the page's own choices from /data/ps5-fg-game-graphics.txt
 * are written - lower only). A PS5 Pro (or a console not known) writes nothing without /data/ps5-fg-patch-seriess-pro;
 * /data/ps5-fg-patch-seriess-off leaves everything out. /data/ps5-fg-seriess-skip.txt (test): member names whose rows
 * only note.
 *
 * Order (4.1): the piece already there (a payload sent again into the same game) -> the game's bytes -> room -> the
 * page-tail words empty -> the table, the two words the module reads, the piece, the site last; a failed step puts back
 * every step before it. */
#include "seriess_build.h"
#include "gamegfx_file.h"

/* the words live in the image's page tail: nothing of ours may reach them (F4z2 critique 2 M11) */
_Static_assert(VA_ALLOC_DATA + sizeof(struct alloc_shared) <= SS_WORDS_A, "alloc_shared reaches the Series S words");
_Static_assert(SS_WORDS_A + SS_WORDS_A_LEN <= 0xe7c7f00u && SS_WORDS_B >= 0xe7c7f20u &&
                   SS_WORDS_B + SS_WORDS_B_LEN <= 0xe7c7f80u && SS_WORDS_B + SS_WORDS_B_LEN <= VA_COUNT,
               "the Series S words reach a neighbour (Weather fix f00, probe f10 / f18, VI-Patch / FOV f80.., world-wait ff8)");
_Static_assert(SS_TAB_LO == GX_LO && SS_TAB_HI == GX_HI, "the module's table range is not the data padding");

#define SS_NAME "Series S graphics settings"
#define SS_SKIP_FILE "/data/ps5-fg-seriess-skip.txt"
#define SS_OWN_FILE "/data/ps5-fg-game-graphics.txt"

/* what this launch wants: 0 = nothing goes in; else 1, with the level (0..2), whether writing is allowed (a base PS5,
 * or -pro) and whether the page's own choices are read */
static int ss_wanted(int model, int *level, int *allow, int *page) {
    *level = gp_on("seriess-low") ? 2 : gp_on("seriess") ? 1 : 0;
    *page = gp_on("gamegfx");
    *allow = model == GP_MODEL_BASE || gp_on("seriess-pro");
    if (gp_on("seriess-off"))
        return 0;
    return *level || *page;
}

/* said once a launch, with the other switches (patches.inc) */
static void ss_say_switches(int model) {
    int level, allow, page;
    if (gp_on("seriess-off"))
        out("game patches: \"" SS_NAME "\" off (/data/ps5-fg-patch-seriess-off)\n");
    else if (!ss_wanted(model, &level, &allow, &page))
        out("game patches: \"" SS_NAME "\" off by default - /data/ps5-fg-patch-seriess turns it on (next launch)\n");
    else if (!allow)
        out("game patches: " SS_NAME ": a PS5 Pro (or a console not known): nothing is written without "
            "/data/ps5-fg-patch-seriess-pro\n");
}

/* /data/ps5-fg-seriess-skip.txt: one member name a line -> its bit only notes */
static uint64_t ss_skip_read(void) {
    FILE *f = fopen(SS_SKIP_FILE, "r");
    if (!f)
        return 0;
    uint64_t skip = 0;
    char line[128], left[256] = "", bad[256] = "";
    int nl = 0;
    while (fgets(line, sizeof(line), f)) {
        char *s = line, *e;
        while (*s == ' ' || *s == '\t' || (unsigned char)*s == 0xef || (unsigned char)*s == 0xbb ||
               (unsigned char)*s == 0xbf)
            s++;
        for (e = s + strlen(s); e > s && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t'); e--)
            ;
        *e = 0;
        if (!*s || *s == '#' || *s == ';')
            continue;
        int found = 0;
        for (int i = 0; i < SS_NROWS; i++)
            if (strcasecmp(k_ss_rows[i].name, s) == 0) {
                skip |= 1ull << k_ss_rows[i].bit, found = 1, nl++;
                if (strlen(left) + strlen(s) + 3 < sizeof(left))
                    snprintf(left + strlen(left), sizeof(left) - strlen(left), "%s%s", left[0] ? ", " : "", s);
            }
        if (!found && strlen(bad) + strlen(s) + 3 < sizeof(bad))
            snprintf(bad + strlen(bad), sizeof(bad) - strlen(bad), "%s%s", bad[0] ? ", " : "", s);
    }
    fclose(f);
    out("game patches: " SS_NAME ": left out by " SS_SKIP_FILE ": %s (%d)%s%s\n", left[0] ? left : "none", nl,
        bad[0] ? "; not a setting of the table: " : "", bad);
    return skip;
}

/* /data/ps5-fg-game-graphics.txt (the page's own choices; gamegfx_file.h) */
static int ss_own_read(struct ss_own *own, int cap) {
    static char buf[GG_MAX_BYTES + 2];
    FILE *f = fopen(SS_OWN_FILE, "rb");
    if (!f)
        return 0;
    const size_t n = fread(buf, 1, GG_MAX_BYTES + 1, f);
    fclose(f);
    char report[768] = "";
    const int nown = gg_parse(buf, n, own, cap, report, sizeof(report));
    out("game graphics: " SS_OWN_FILE ": %s\n", report[0] ? report : nown < 0 ? "not used" : "no own choices");
    return nown < 0 ? 0 : nown;
}

/* a place for the table in the data padding, clear of the other patches' lines and of the Graphics tab's text */
static uint32_t ss_table_place(pid_t pid, uintptr_t base) {
    enum { SS_TEXT_STARTS = (GX_HI - GX_LO) / GX_ALIGN };
    static uint8_t area[GX_HI - GX_LO], data[GX_DATA_MAX];
    static uint32_t va[2 * CL_MAX_EXTRA + 1 + SS_TEXT_STARTS], len[2 * CL_MAX_EXTRA + 1 + SS_TEXT_STARTS];
    if (rd(pid, base + GX_LO, area, sizeof(area)) != 0)
        return 0;
    int nt = up_written_ranges(va, len, CL_MAX_EXTRA, GX_LO, GX_HI);
    nt += up_psp_padding_ranges(va + nt, len + nt, CL_MAX_EXTRA, GX_LO, GX_HI, 0);
    if (g_gx_dva) /* the tab's text ends in zeros, which gx_find takes for free (N2) */
        va[nt] = g_gx_dva, len[nt] = g_gx_dlen, nt++;
    else if (gt_in_place(pid, base)) {
        /* written by an earlier send: where is not known here. The text starts GX_ALIGN-aligned with its count (not
         * zero) after GX_MARGIN zeros (gx_find), so every such start keeps the text's length clear after it */
        uint32_t q;
        const uint32_t dlen = gx_data_build(data, sizeof(data), 0, 0, &q);
        for (uint32_t s = 0; dlen && s < sizeof(area); s += GX_ALIGN) {
            int lead = area[s] != 0;
            for (uint32_t k = s >= GX_MARGIN ? s - GX_MARGIN : 0; lead && k < s; k++)
                lead = area[k] == 0;
            if (lead)
                va[nt] = GX_LO + s, len[nt] = dlen, nt++;
        }
    }
    for (int i = 0; i < nt; i++) {
        const uint32_t a = va[i] > GX_LO + GX_MARGIN ? va[i] - GX_MARGIN : GX_LO;
        len[i] = va[i] + len[i] + GX_MARGIN - a, va[i] = a;
    }
    return gx_find(area, va, len, nt, SS_TAB_LEN);
}


/* does another patch write into the words, or address them from its code (rip-relative), at this launch? (F4z2
 * critique 2 M11) The entries the payload wrote, and every entry of this build in the PS Patch System's own file (it
 * writes the ones switched on in ITS settings after us). A rel32 anywhere in a line's bytes whose target falls in the
 * words counts: no instruction decoding, so an immediate after the displacement (up to 4 bytes) is allowed for by a
 * window 4 bytes wider below; a false hit costs a skipped feature, a missed one a corrupted value. */
static int ss_words_taken(char *who, size_t n) {
    static struct xp_line l;
    const uint32_t lo = SS_WORDS_A - 4u, hi = SS_WORDS_B + SS_WORDS_B_LEN; /* [lo, hi) */
    for (int k = 0; k < up_n; k++) {
        const struct up_ent *u = &up_ents[k];
        const int psp = up_is_psp_file(u->file) && !u->e.bad && u->e.psp_ver_ok &&
                        (!u->e.appelf[0] || strcasecmp(u->e.appelf, "eboot.bin") == 0);
        if (!psp && u->state != UP_APPLIED && u->state != UP_ALREADY)
            continue;
        size_t pos = u->e.body;
        char lwhy[XP_WHY_MAX];
        int r;
        while ((r = xp_entry_line(&u->e, up_files[u->file].buf, &pos, &l, lwhy, sizeof(lwhy))) != XP_LINE_NONE) {
            if (r != XP_LINE_OK || l.addr < GP_BASE)
                continue;
            const uint32_t va = (uint32_t)(l.addr - GP_BASE);
            int hit = va < SS_WORDS_B + SS_WORDS_B_LEN && va + l.len > SS_WORDS_A; /* writes into them */
            for (uint32_t i = 0; !hit && i + 4u <= l.len; i++) {
                int32_t rel;
                memcpy(&rel, l.bytes + i, 4);
                const uint32_t to = (uint32_t)((int64_t)va + i + 4 + rel);
                hit = to >= lo && to < hi;
            }
            if (hit) {
                snprintf(who, n, "the patch \"%s\"%s", u->e.name, psp ? " (PS Patch System file)" : "");
                return 1;
            }
        }
    }
    return 0;
}

/* with the game stopped (one_patch_game, after the tab and the probe) */
static void ss_apply(pid_t pid, uintptr_t base, int model) {
    int level, allow, page;
    if (!ss_wanted(model, &level, &allow, &page))
        return;
    static uint8_t tab[SS_TAB_LEN], cur_tab[SS_TAB_LEN], code[SS_LEN], cur[SS_LEN], zero[SS_TAB_LEN];
    static struct ss_own own[SS_NROWS];
    const uint64_t skip = ss_skip_read();
    const int nown = page ? ss_own_read(own, SS_NROWS) : 0;
    if (allow && ss_keytest_wanted()) { /* n4: the key test is read on its own */
        allow = 0;
        out("game patches: " SS_NAME ": TEST preset key on (/data/ps5-fg-test-preset-key-s): every row only notes the "
            "game's values at this launch\n");
    }
    const int writes = ss_table_build(tab, level, own, nown, skip, allow);
    const char *why = ss_table_check(tab);
    if (why) {
        out("game patches: " SS_NAME ": SKIPPED: the table did not pass its own check (%s) - a bug, nothing written\n",
            why);
        return;
    }
    uint8_t site[5], ctx[10], hook[5];
    if (rd(pid, base + SS_SITE, site, sizeof(site)) != 0 || rd(pid, base + SS_CTX, ctx, sizeof(ctx)) != 0) {
        out("game patches: " SS_NAME ": SKIPPED, the game's code cannot be read\n");
        return;
    }
    /* (1) already there: the site calls a piece of ours that is exactly what we would write for its table */
    const uint32_t t = ss_hook_target(site);
    if (t && t != SS_CALLEE && t >= CL_LO && t + SS_LEN <= CL_HI) {
        uint32_t tva = 0;
        if (rd(pid, base + t, cur, SS_LEN) == 0 && rd(pid, base + SS_SLOT_TAB, &tva, 4) == 0 && tva >= GX_LO &&
            tva + SS_TAB_LEN <= GX_HI) {
            ss_build(code, t, tva);
            if (memcmp(code, cur, SS_LEN) == 0) { /* its table stays: OLD and MASK belong to it (F4z2 critique 2 M2) */
                const int same = rd(pid, base + tva, cur_tab, SS_TAB_LEN) == 0 && memcmp(cur_tab, tab, SS_TAB_LEN) == 0;
                out("game patches: " SS_NAME ": already in place (code at %#x); %s\n", t,
                    same ? "table as wanted"
                         : "this launch keeps the table it started with; the new choices apply at the next launch");
                return;
            }
        }
    }
    /* (2) the game's bytes */
    if (memcmp(ctx, SS_CTX_ORIG, sizeof(ctx)) != 0) {
        out("game patches: " SS_NAME ": SKIPPED: the game's bytes at %#x differ (another build or another patch)\n",
            SS_CTX);
        return;
    }
    /* (3) room */
    if (!one_cave_compute(pid, base)) {
        out("game patches: " SS_NAME ": SKIPPED: frame generation's code has no room in the game's code padding at "
            "this launch (see \"code area\" above)\n");
        return;
    }
    if (!g_ss_va) {
        out("game patches: " SS_NAME ": SKIPPED, no room for its %u bytes in the game's code padding\n", SS_LEN);
        return;
    }
    /* (4) the page-tail words and the piece's place */
    static uint8_t words[SS_WORDS_A_LEN];
    uint8_t words_b[SS_WORDS_B_LEN];
    if (rd(pid, base + SS_WORDS_A, words, sizeof(words)) != 0 || rd(pid, base + SS_WORDS_B, words_b, sizeof(words_b)) != 0)
        return;
    if (memcmp(words, zero, sizeof(words)) != 0 || memcmp(words_b, zero, sizeof(words_b)) != 0) {
        out("game patches: " SS_NAME ": SKIPPED: its words at %#x..%#x are not empty (another mod uses them)\n",
            SS_WORDS_A, SS_WORDS_B + SS_WORDS_B_LEN - 1u);
        return;
    }
    char who[160];
    if (ss_words_taken(who, sizeof(who))) {
        out("game patches: " SS_NAME ": SKIPPED: %s uses its words at %#x..%#x\n", who, SS_WORDS_A,
            SS_WORDS_B + SS_WORDS_B_LEN - 1u);
        return;
    }
    if (rd(pid, base + g_ss_va, cur, SS_LEN) != 0)
        return;
    for (uint32_t i = 0; i < SS_LEN; i++)
        if (cur[i] != g_cl_pad) {
            out("game patches: " SS_NAME ": SKIPPED, its place %#x is not empty\n", g_ss_va);
            return;
        }
    const uint32_t tva = ss_table_place(pid, base);
    if (!tva) {
        out("game patches: " SS_NAME ": SKIPPED, no room for its table (%u bytes) in the game's data padding\n",
            SS_TAB_LEN);
        return;
    }
    /* the writes: the table (read back whole), the two words, the piece, the site */
    if (gt_write(pid, base + tva, tab, SS_TAB_LEN) != 0 || rd(pid, base + tva, cur_tab, SS_TAB_LEN) != 0 ||
        memcmp(cur_tab, tab, SS_TAB_LEN) != 0) {
        const int back = gt_write(pid, base + tva, zero, SS_TAB_LEN) == 0;
        out("game patches: " SS_NAME ": FAILED to write its table%s\n",
            back ? " - put back as it was" : ", and putting it back FAILED");
        return;
    }
    const uint32_t rows = SS_ROWS_MAGIC;
    if (up_write(pid, base + SS_SLOT_ROWS, (const uint8_t *)&rows, 4) != 0 ||
        up_write(pid, base + SS_SLOT_TAB, (const uint8_t *)&tva, 4) != 0) {
        int back = gt_write(pid, base + tva, zero, SS_TAB_LEN) == 0;
        back &= up_write(pid, base + SS_WORDS_B, zero, SS_WORDS_B_LEN) == 0;
        out("game patches: " SS_NAME ": FAILED to write its words%s\n",
            back ? " - put back as it was" : ", and putting it back FAILED");
        return;
    }
    ss_build(code, g_ss_va, tva);
    if (up_write(pid, base + g_ss_va, code, SS_LEN) != 0) {
        memset(cur, g_cl_pad, SS_LEN);
        int back = up_write(pid, base + g_ss_va, cur, SS_LEN) == 0;
        back &= up_write(pid, base + SS_WORDS_B, zero, SS_WORDS_B_LEN) == 0;
        back &= gt_write(pid, base + tva, zero, SS_TAB_LEN) == 0;
        out("game patches: " SS_NAME ": FAILED to write its code%s\n",
            back ? " - put back as it was" : ", and putting it back FAILED - close the game");
        return;
    }
    ss_hook(hook, g_ss_va);
    if (up_write(pid, base + SS_SITE, hook, sizeof(hook)) != 0) {
        int back = up_write(pid, base + SS_SITE, SS_SITE_ORIG, sizeof(SS_SITE_ORIG)) == 0;
        if (back) { /* nothing calls them now: the module and the page must not read the words as installed */
            memset(cur, g_cl_pad, SS_LEN);
            back &= up_write(pid, base + SS_WORDS_B, zero, SS_WORDS_B_LEN) == 0;
            back &= up_write(pid, base + g_ss_va, cur, SS_LEN) == 0;
            back &= gt_write(pid, base + tva, zero, SS_TAB_LEN) == 0;
        }
        out("game patches: " SS_NAME ": FAILED to write its call%s\n",
            back ? " - put back as it was" : ", and putting it back FAILED - close the game");
        return;
    }
    char what[64];
    if (!allow)
        snprintf(what, sizeof(what), "a Pro without -pro: nothing written");
    else if (level)
        snprintf(what, sizeof(what), "level %d: %d settings", level, writes);
    else
        snprintf(what, sizeof(what), "no preset");
    out("game patches: " SS_NAME ": applied (%s; %d own choices; %d noted; code at %#x..%#x, table at %#x, words "
        "%#x..%#x)\n", what, nown, SS_NROWS, g_ss_va, g_ss_va + SS_LEN, tva, SS_WORDS_A,
        SS_WORDS_B + SS_WORDS_B_LEN - 1u);
}

/* the test-only preset key swap (4.7, /data/ps5-fg-test-preset-key-s): the start-up asks the preset file for the
 * Series S key. A base PS5 only (on a Pro the key comes from eax there; changing esi means nothing) */
static int ss_keytest_wanted(void) {
    struct stat st;
    return stat("/data/ps5-fg-test-preset-key-s", &st) == 0;
}

static void ss_keytest_apply(pid_t pid, uintptr_t base, int model) {
    if (model != GP_MODEL_BASE) {
        out("game patches: TEST preset key: SKIPPED - a base PS5 only\n");
        return;
    }
    uint8_t cur5[5];
    if (rd(pid, base + SS_KEYTEST_SITE, cur5, 5) != 0)
        return;
    if (memcmp(cur5, SS_KEYTEST_NEW, 5) == 0) {
        out("game patches: TEST preset key: already in place\n");
        return;
    }
    if (memcmp(cur5, SS_KEYTEST_ORIG, 5) != 0) {
        out("game patches: TEST preset key: SKIPPED: the game's bytes at %#x differ\n", SS_KEYTEST_SITE);
        return;
    }
    if (up_write(pid, base + SS_KEYTEST_SITE, SS_KEYTEST_NEW, 5) != 0) {
        const int back = up_write(pid, base + SS_KEYTEST_SITE, SS_KEYTEST_ORIG, 5) == 0;
        out("game patches: TEST preset key: FAILED%s\n", back ? " - put back as it was" : ", and putting it back FAILED");
        return;
    }
    out("game patches: TEST preset key: the start-up preset asks for 0xdeadbeef (Series S) instead of 0xcafed00d - "
        "test only\n");
}
