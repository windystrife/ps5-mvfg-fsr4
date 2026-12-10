/* seriess.inc (included by ps5fg.c after gfxprobe.inc) - F4z2: the Series S settings and the Game graphics page's
 * own choices, written at launch (ps5-fsr4-lite THIET-KE-F4Z2-SERIES-S.md v2 sections 4-5; the bytes and the table are
 * seriess_build.h, the rows seriess_rows.h from native/one/seriess.json). F4z3 (THIET-KE-F4Z3-FULL-GFX.md v2): SERIES X,
 * the full list (v3), the fuse for anything above this console's own values, the preset key's test with its net.
 *
 * The game's start-up loads its platform preset into the settings block and calls 0x3f71360 right before it applies
 * the block; that call goes to a piece of ours that, for each of the table's rows, notes the game's own value
 * (OLD[bit], for the module and the Game graphics page) and writes the row's value where its op says. Off by itself on
 * every console (owner decision 1, F4z2 critique): /data/ps5-fg-patch-seriess (level 1, the game's own Series S preset
 * values), /data/ps5-fg-patch-seriess-low (level 2, one step lower), /data/ps5-fg-patch-seriesx (F4z3: the game's own
 * Xbox Series X values where they are numbers: 10 rows lower, 2 set - those two only with the fuse's leave),
 * /data/ps5-fg-patch-gamegfx (the Game graphics page: the piece goes in to read the game's values, and the page's own
 * choices from /data/ps5-fg-game-graphics.txt are written - lower only), /data/ps5-fg-patch-gamegfx-full (F4z3, with
 * gamegfx: the v3 piece and table, every member of the block noted, the tier A rows offered; B rows with
 * /data/ps5-fg-test-gamegfx-untested). A PS5 Pro (or a console not known) writes nothing without
 * /data/ps5-fg-patch-seriess-pro; /data/ps5-fg-patch-seriess-off leaves everything out. /data/ps5-fg-seriess-skip.txt
 * (test): member names whose rows only note. Several preset files at once: seriess-off > seriess-low > seriess >
 * seriesx. With every F4z3 switch off, what is written and logged is F4z2b's.
 *
 * Order (4.1): the piece already there (a payload sent again into the same game) -> the game's bytes -> room -> the
 * page-tail words empty -> the table, the two words the module reads, the piece, [the key's net], the site, [the key]
 * last; a failed step puts back every step before it. */
#include "seriess_build.h"
#include "ssk_build.h"
#include "gamegfx_file.h"

/* the words live in the image's page tail: nothing of ours may reach them (F4z2 critique 2 M11) */
_Static_assert(VA_ALLOC_DATA + sizeof(struct alloc_shared) <= SS_WORDS_A, "alloc_shared reaches the Series S words");
_Static_assert(SS_WORDS_A + SS_WORDS_A_LEN <= 0xe7c7f00u && SS_WORDS_B >= 0xe7c7f20u &&
                   SS_WORDS_B + SS_WORDS_B_LEN <= 0xe7c7f80u && SS_WORDS_B + SS_WORDS_B_LEN <= VA_COUNT,
               "the Series S words reach a neighbour (Weather fix f00, probe f10 / f18, VI-Patch / FOV f80.., world-wait ff8)");
_Static_assert(SS_TAB_LO == GX_LO && SS_TAB_HI == GX_HI, "the module's table range is not the data padding");
/* F4z3 (3.3): the lowest new word is KEYHIT (0xe7c7bf0); then the v3 OLD and MASK, 16 bytes clear below f00 */
_Static_assert(VA_ALLOC_DATA + sizeof(struct alloc_shared) <= SSK_KEYHIT, "alloc_shared reaches the F4z3 words");
_Static_assert(SSK_KEYHIT + 4u <= SS3_OLD && SS3_OLD + 512u == SS3_MASK && SS3_MASK + 16u + 16u <= 0xe7c7f00u,
               "the F4z3 words: KEYHIT, then OLD (128 bits), then MASK, below the Weather fix");
_Static_assert(GX_DATA_MAX + SS3_TAB_LEN + 4u * GX_MARGIN <= GX_HI - GX_LO, "the v3 table and the tab's text fit");

#define SS_NAME "Series S graphics settings"
#define SS_SKIP_FILE "/data/ps5-fg-seriess-skip.txt"
#define SS_OWN_FILE "/data/ps5-fg-game-graphics.txt"
#define SS_KEYX_FILE "/data/ps5-fg-test-preset-key-x"
#define SS_UNTESTED_FILE "/data/ps5-fg-test-gamegfx-untested"
/* the fuse (4.3): state files, never cleaned up (cleanup.inc runs at every tester payload start: a fuse it reset would
 * never trip, and a baseline it removed would keep every raise off) */
#define SS_UP_ARMED "/data/ps5-fg-gfx-up-armed.txt"
#define SS_UP_TRIPPED "/data/ps5-fg-gfx-up-tripped.txt"
#define SS_UP_KBASE "/data/ps5-fg-gfx-kbase.txt"
#define SS_GAME_ID "PPSA38500 01.002.003"

static int ss_file_on(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

/* what this launch wants (F4z3) */
struct ss_want {
    int level;    /* 0..2 */
    int x;        /* SERIES X (level 0 only) */
    int page;     /* the Game graphics page's own choices */
    int full;     /* the full list: v3 (needs page) */
    int untested; /* its B rows (needs full) */
    int allow;    /* writing allowed: a base PS5, or -pro */
    int keyx;     /* the Series X preset key test (a base PS5, not with key-s) */
};
static int ss_wanted_ex(int model, struct ss_want *w) {
    w->level = gp_on("seriess-low") ? 2 : gp_on("seriess") ? 1 : 0;
    w->x = !w->level && gp_on("seriesx");
    w->page = gp_on("gamegfx");
    w->full = w->page && gp_on("gamegfx-full");
    w->untested = w->full && ss_file_on(SS_UNTESTED_FILE);
    w->allow = model == GP_MODEL_BASE || gp_on("seriess-pro");
    w->keyx = model == GP_MODEL_BASE && ss_file_on(SS_KEYX_FILE) && !ss_keytest_wanted();
    if (gp_on("seriess-off"))
        return 0;
    return w->level || w->x || w->page || w->keyx;
}
/* what this launch wants: 0 = nothing goes in; else 1, with the level (0..2), whether writing is allowed (a base PS5,
 * or -pro) and whether the page's own choices are read */
static int ss_wanted(int model, int *level, int *allow, int *page) {
    struct ss_want w;
    const int r = ss_wanted_ex(model, &w);
    *level = w.level, *allow = w.allow, *page = w.page;
    return r;
}
/* cave.inc: place the key's net? */
static int ss_keyx_wanted(int model) {
    struct ss_want w;
    return ss_wanted_ex(model, &w) && w.keyx;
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
    /* F4z3: said only when one of its files is there */
    if (gp_on("gamegfx-full") && !gp_on("gamegfx"))
        out("game patches: the full list (/data/ps5-fg-patch-gamegfx-full) needs Game graphics ON "
            "(/data/ps5-fg-patch-gamegfx) - not used\n");
    if (ss_file_on(SS_UNTESTED_FILE) && !(gp_on("gamegfx") && gp_on("gamegfx-full")))
        out("game patches: " SS_UNTESTED_FILE " needs the full list (patch-gamegfx-full) - not used\n");
    if (gp_on("seriesx") && (gp_on("seriess") || gp_on("seriess-low")))
        out("game patches: SERIES X (/data/ps5-fg-patch-seriesx) left out: a Series S preset file is there too and "
            "wins\n");
    if (ss_file_on(SS_KEYX_FILE)) {
        if (model != GP_MODEL_BASE)
            out("game patches: TEST preset key x: SKIPPED - a base PS5 only\n");
        else if (ss_keytest_wanted())
            out("game patches: TEST preset key x: left out - /data/ps5-fg-test-preset-key-s is on and runs as in "
                "F4z2\n");
    }
}

/* /data/ps5-fg-seriess-skip.txt: one member name a line -> its bit only notes (the first nrows rows) */
static struct ss_bits ss_skip_read(int nrows) {
    struct ss_bits skip = {{0, 0}};
    FILE *f = fopen(SS_SKIP_FILE, "r");
    if (!f)
        return skip;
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
        for (int i = 0; i < nrows; i++)
            if (strcasecmp(k_ss_rows[i].name, s) == 0) {
                ss_bit_set(&skip, k_ss_rows[i].bit), found = 1, nl++;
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

/* /data/ps5-fg-game-graphics.txt (the page's own choices; gamegfx_file.h). gflags 0: F4z2b's reading and report */
static int ss_own_read(struct ss_own *own, int cap, unsigned gflags) {
    static char buf[GG_MAX_BYTES + 2];
    FILE *f = fopen(SS_OWN_FILE, "rb");
    if (!f)
        return 0;
    const size_t n = fread(buf, 1, GG_MAX_BYTES + 1, f);
    fclose(f);
    static char report[GG_REPORT_FULL];
    const int nown = gg_parse_ex(buf, n, own, cap, report, gflags ? sizeof(report) : (size_t)GG_REPORT_V2, gflags);
    out("game graphics: " SS_OWN_FILE ": %s\n", report[0] ? report : nown < 0 ? "not used" : "no own choices");
    return nown < 0 ? 0 : nown;
}

/* ---- the fuse (4.3): SERIES X's two set rows and the key swap go above this console's own values ---- */
/* the first line of a file, trimmed: 1 = the file is there */
static int ss_read_line(const char *path, char *b, size_t n) {
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    b[0] = 0;
    if (fgets(b, (int)n, f)) {
        size_t k = strlen(b);
        while (k && (b[k - 1] == '\n' || b[k - 1] == '\r' || b[k - 1] == ' '))
            b[--k] = 0;
    }
    fclose(f);
    return 1;
}
static void ss_put_file(const char *path, const char *text) {
    if (gg_write_file(path, text, strlen(text)) < 0)
        out("gfx-up: could not write %s\n", path);
}
struct ss_up {
    int wanted, ok, armed, trip_now;
    char why[160];
};
/* read only: what the fuse allows at this launch (written at the fresh install only: ss_up_commit) */
static void ss_up_check(struct ss_up *u, int wanted) {
    memset(u, 0, sizeof(*u));
    u->wanted = wanted;
    if (!wanted)
        return;
    char line[160];
    if (ss_read_line(SS_UP_TRIPPED, line, sizeof(line))) {
        snprintf(u->why, sizeof(u->why), "%s", line[0] ? line : "tripped");
        out("gfx-up: off (%s) - delete " SS_UP_TRIPPED " or pick SERIES X again\n", u->why);
        return;
    }
    if (!ss_read_line(SS_UP_KBASE, line, sizeof(line)) || atoi(line) <= 0 || !strstr(line, SS_GAME_ID)) {
        snprintf(u->why, sizeof(u->why), "no memory baseline yet");
        out("gfx-up: no memory baseline yet - play one launch without SERIES X / raise first\n");
        return;
    }
    u->armed = ss_read_line(SS_UP_ARMED, line, sizeof(line)) ? atoi(line) : 0;
    if (u->armed >= 2) {
        u->trip_now = 1;
        snprintf(u->why, sizeof(u->why), "two launches in a row ended before 120 s in the world");
        out("gfx-up: off (%s) - delete " SS_UP_TRIPPED " or pick SERIES X again\n", u->why);
        return;
    }
    u->ok = 1;
}
/* the fresh install's branch only (C14: a payload sent again into the same game does not count) */
static void ss_up_commit(const struct ss_up *u) {
    if (!u->wanted) {
        (void)unlink(SS_UP_ARMED);
        return;
    }
    if (u->trip_now) {
        char t[200];
        snprintf(t, sizeof(t), "%s\n", u->why);
        ss_put_file(SS_UP_TRIPPED, t);
        (void)unlink(SS_UP_ARMED);
        return;
    }
    if (u->ok) {
        char t[32];
        snprintf(t, sizeof(t), "%d\n", u->armed + 1);
        ss_put_file(SS_UP_ARMED, t);
        out("gfx-up: allowed at this launch (%d of 2 in a row without 120 s in the world; the module disarms it then)\n",
            u->armed + 1);
    }
}

/* a place for the table in the data padding, clear of the other patches' lines and of the Graphics tab's text */
static uint32_t ss_table_place(pid_t pid, uintptr_t base, uint32_t tab_len) {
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
    return gx_find(area, va, len, nt, tab_len);
}


/* does another patch write into the words, or address them from its code (rip-relative), at this launch? (F4z2
 * critique 2 M11) The entries the payload wrote, and every entry of this build in the PS Patch System's own file (it
 * writes the ones switched on in ITS settings after us). A rel32 anywhere in a line's bytes whose target falls in the
 * words counts: no instruction decoding, so an immediate after the displacement (up to 4 bytes) is allowed for by a
 * window 4 bytes wider below; a false hit costs a skipped feature, a missed one a corrupted value. F4z3: each feature
 * checks its own ranges (seriess_build.h SS_RNG_V2 / SS_RNG_V3, ssk_build.h SSK_RNG). */
static int ss_words_taken(char *who, size_t n, const uint32_t (*rng)[2], int nrng) {
    static struct xp_line l;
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
            if (ss_words_hit_rng((uint32_t)(l.addr - GP_BASE), l.bytes, l.len, rng, nrng)) { /* F4z2b: words used */
                snprintf(who, n, "the patch \"%s\"%s", u->e.name, psp ? " (PS Patch System file)" : "");
                return 1;
            }
        }
    }
    return 0;
}

/* the first byte that is not zero in [va, va + len) of the game, 0 = all zero (or not readable: *bad = 1) */
static uint32_t ss_first_set(pid_t pid, uintptr_t base, uint32_t va, uint32_t len, uint8_t *val, int *bad) {
    uint8_t b[0x210];
    *bad = 0;
    if (len > sizeof(b) || rd(pid, base + va, b, len) != 0) {
        *bad = 1;
        return va;
    }
    for (uint32_t i = 0; i < len; i++)
        if (b[i]) {
            *val = b[i];
            return va + i;
        }
    return 0;
}

/* the piece at eboot t, if it is ours: 2 (v2) / 3 (v3) with its table's address, else 0 */
static int ss_piece_at(pid_t pid, uintptr_t base, uint32_t t, uint32_t *tva_out) {
    static uint8_t cur[SS_LEN], code[SS_LEN];
    uint32_t tva = 0, rows = 0;
    if (!t || t == SS_CALLEE || t < CL_LO || t + SS_LEN > CL_HI || rd(pid, base + t, cur, SS_LEN) != 0 ||
        rd(pid, base + SS_SLOT_TAB, &tva, 4) != 0 || rd(pid, base + SS_SLOT_ROWS, &rows, 4) != 0)
        return 0;
    *tva_out = tva;
    if (tva >= GX_LO && tva + SS_TAB_LEN <= GX_HI) {
        ss_build(code, t, tva);
        if (memcmp(code, cur, SS_LEN) == 0) /* F4z2b's test: the bytes and the table's address */
            return 2;
    }
    if (rows == SS3_ROWS_MAGIC && tva >= GX_LO && tva + SS3_TAB_LEN <= GX_HI) {
        ss3_build(code, t, tva);
        if (memcmp(code, cur, SS_LEN) == 0)
            return 3;
    }
    return 0;
}

/* the table for this launch (v3: the full list) */
static int ss_table_for(uint8_t *tab, int v3, const struct ss_want *w, unsigned flags, const struct ss_own *own,
                        int nown, const struct ss_bits *skip) {
    if (!v3)
        flags &= ~(SS_F_FULL | SS_F_UNTESTED);
    return ss_table_build_ex(tab, v3 ? SS3_NROWS : SS_NROWS, w->level, w->x, flags, own, nown, skip, w->allow);
}

/* with the game stopped (one_patch_game, after the tab and the probe) */
static void ss_apply(pid_t pid, uintptr_t base, int model) {
    struct ss_want w;
    if (!ss_wanted_ex(model, &w))
        return;
    static uint8_t tab[SS3_TAB_LEN], cur_tab[SS3_TAB_LEN], code[SS_LEN], cur[SS_LEN], zero[SS3_TAB_LEN];
    static uint8_t ssk[SSK_LEN];
    static struct ss_own own[SS3_NROWS];
    int v3 = w.full;
    const unsigned gflags = (w.full ? GG_FULL : 0u) | (w.untested ? GG_UNTESTED : 0u);
    const struct ss_bits skip = ss_skip_read(v3 ? SS3_NROWS : SS_NROWS);
    const int nown = w.page ? ss_own_read(own, SS3_NROWS, gflags) : 0;
    if (w.allow && ss_keytest_wanted()) { /* n4: the key test is read on its own */
        w.allow = 0;
        out("game patches: " SS_NAME ": TEST preset key on (/data/ps5-fg-test-preset-key-s): every row only notes the "
            "game's values at this launch\n");
    }
    /* the fuse: SERIES X's set rows and the key swap (read only here; written at the fresh install) */
    struct ss_up up;
    ss_up_check(&up, (w.x && w.allow) || w.keyx);
    const unsigned flags = (w.full ? SS_F_FULL : 0u) | (w.untested ? SS_F_UNTESTED : 0u) | (up.ok ? SS_F_UP_OK : 0u);
    int writes = ss_table_for(tab, v3, &w, flags, own, nown, &skip);
    const char *why = ss_table_check_ex(tab, v3 ? SS3_NROWS : SS_NROWS, w.x, v3 ? flags : flags & SS_F_UP_OK);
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
    /* (1) already there: the site calls a piece of ours (through the key's net, F4z3) that is exactly what we would
     * write for its table */
    uint32_t t = ss_hook_target(site);
    int had_ssk = 0;
    if (t && t != SS_CALLEE && t >= CL_LO && t + SSK_LEN <= CL_HI && rd(pid, base + t, ssk, SSK_LEN) == 0 &&
        ssk_is_ours(ssk, t))
        had_ssk = 1, t = ssk_go_target(ssk, t);
    {
        uint32_t tva = 0;
        const int ver = ss_piece_at(pid, base, t, &tva);
        if (ver) { /* its table stays: OLD and MASK belong to it (F4z2 critique 2 M2); no v2 <-> v3 switch mid-game */
            const uint32_t tlen = ver == 3 ? SS3_TAB_LEN : SS_TAB_LEN;
            const int same = (ver == 3) == (v3 != 0) && rd(pid, base + tva, cur_tab, tlen) == 0 &&
                             memcmp(cur_tab, tab, tlen) == 0;
            if (ver == 2 && v3)
                out("series-s: v2 piece already installed, the full list starts at the next launch\n");
            else if (ver == 3 && !v3)
                out("series-s: v3 piece already installed (the 99-row list stays until the game closes)\n");
            else
                out("game patches: " SS_NAME ": already in place (code at %#x%s); %s\n", t,
                    ver == 3 ? ", the full list" : "",
                    same ? "table as wanted"
                         : "this launch keeps the table it started with; the new choices apply at the next launch");
            if (had_ssk)
                out("game patches: TEST preset key x: already in place\n");
            return;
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
    char who[160];
    /* (4a) F4z3 v3: its words empty and nobody else's (3.4); else the 45-row list runs (C11) */
    if (v3) {
        uint8_t val = 0;
        int bad = 0;
        uint32_t at = ss_first_set(pid, base, SS3_WORDS_A, SS3_WORDS_A_LEN, &val, &bad);
        if (!at && !bad)
            at = ss_first_set(pid, base, SS_WORDS_B, SS_WORDS_B_LEN, &val, &bad);
        char reason[220] = "";
        if (bad)
            snprintf(reason, sizeof(reason), "its words cannot be read");
        else if (at)
            snprintf(reason, sizeof(reason), "the word at %#x is %#x, not empty", at, val);
        else if (ss_words_taken(who, sizeof(who), SS_RNG_V3, 3))
            snprintf(reason, sizeof(reason), "%s uses its words at %#x..%#x or %#x..%#x", who, SS3_OLD,
                     SS3_MASK + 15u, SS_WORDS_B, SS_WORDS_B + SS_WORDS_B_LEN - 1u);
        if (reason[0]) {
            out("series-s: full list not installed (%s), the 45-row list runs\n", reason);
            v3 = 0;
            writes = ss_table_for(tab, 0, &w, flags, own, nown, &skip);
            if ((why = ss_table_check_ex(tab, SS_NROWS, w.x, flags & SS_F_UP_OK)) != 0) {
                out("game patches: " SS_NAME ": SKIPPED: the table did not pass its own check (%s) - a bug, nothing "
                    "written\n", why);
                return;
            }
        }
    }
    const uint32_t tlen = v3 ? SS3_TAB_LEN : SS_TAB_LEN;
    /* (4) the page-tail words and the piece's place */
    if (!v3) {
        static uint8_t words[SS_WORDS_A_LEN];
        uint8_t words_b[SS_WORDS_B_LEN];
        if (rd(pid, base + SS_WORDS_A, words, sizeof(words)) != 0 ||
            rd(pid, base + SS_WORDS_B, words_b, sizeof(words_b)) != 0)
            return;
        if (memcmp(words, zero, sizeof(words)) != 0 || memcmp(words_b, zero, sizeof(words_b)) != 0) {
            out("game patches: " SS_NAME ": SKIPPED: its words at %#x..%#x are not empty (another mod uses them)\n",
                SS_WORDS_A, SS_WORDS_B + SS_WORDS_B_LEN - 1u);
            return;
        }
        if (ss_words_taken(who, sizeof(who), SS_RNG_V2, 2)) {
            out("game patches: " SS_NAME ": SKIPPED: %s uses its words at %#x..%#x or %#x..%#x\n", who, SS_OLD,
                SS_OLD_USED_END - 1u, SS_WORDS_B, SS_WORDS_B + SS_WORDS_B_LEN - 1u);
            return;
        }
    }
    if (rd(pid, base + g_ss_va, cur, SS_LEN) != 0)
        return;
    for (uint32_t i = 0; i < SS_LEN; i++)
        if (cur[i] != g_cl_pad) {
            out("game patches: " SS_NAME ": SKIPPED, its place %#x is not empty\n", g_ss_va);
            return;
        }
    const uint32_t tva = ss_table_place(pid, base, tlen);
    if (!tva) {
        out("game patches: " SS_NAME ": SKIPPED, no room for its table (%u bytes) in the game's data padding\n", tlen);
        return;
    }
    /* (5) F4z3: the Series X key's net (1.4) - its place, its word, the key's bytes; any of them wrong = no key swap */
    int keyx = w.keyx;
    if (keyx) {
        uint8_t k5[5], val = 0;
        int bad = 0;
        const char *no = 0;
        static char nob[220];
        if (!up.ok)
            no = "the fuse does not allow it (gfx-up above)";
        else if (!g_ssk_va)
            no = "no room for its 51 bytes in the game's code padding";
        else if (rd(pid, base + SS_KEYTEST_SITE, k5, 5) != 0 || memcmp(k5, SS_KEYTEST_ORIG, 5) != 0)
            snprintf(nob, sizeof(nob), "the game's bytes at %#x differ", SS_KEYTEST_SITE), no = nob;
        else if (ss_first_set(pid, base, SSK_KEYHIT, 4, &val, &bad) || bad)
            snprintf(nob, sizeof(nob), "its word at %#x is not empty", SSK_KEYHIT), no = nob;
        else if (ss_words_taken(who, sizeof(who), SSK_RNG, 1))
            snprintf(nob, sizeof(nob), "%s uses its word at %#x", who, SSK_KEYHIT), no = nob;
        else if (rd(pid, base + g_ssk_va, ssk, SSK_LEN) != 0)
            no = "its place cannot be read";
        else
            for (uint32_t i = 0; i < SSK_LEN && !no; i++)
                if (ssk[i] != g_cl_pad)
                    snprintf(nob, sizeof(nob), "its place %#x is not empty", g_ssk_va), no = nob;
        if (no) {
            out("game patches: TEST preset key x: SKIPPED (%s) - the game's own preset loads\n", no);
            keyx = 0;
        }
    }
    /* the writes: the table (read back whole), the two words, the piece, [the net], the site, [the key] */
    if (gt_write(pid, base + tva, tab, tlen) != 0 || rd(pid, base + tva, cur_tab, tlen) != 0 ||
        memcmp(cur_tab, tab, tlen) != 0) {
        const int back = gt_write(pid, base + tva, zero, tlen) == 0;
        out("game patches: " SS_NAME ": FAILED to write its table%s\n",
            back ? " - put back as it was" : ", and putting it back FAILED");
        return;
    }
    const uint32_t rows = v3 ? SS3_ROWS_MAGIC : SS_ROWS_MAGIC;
    if (up_write(pid, base + SS_SLOT_ROWS, (const uint8_t *)&rows, 4) != 0 ||
        up_write(pid, base + SS_SLOT_TAB, (const uint8_t *)&tva, 4) != 0) {
        int back = gt_write(pid, base + tva, zero, tlen) == 0;
        back &= up_write(pid, base + SS_WORDS_B, zero, SS_WORDS_B_LEN) == 0;
        out("game patches: " SS_NAME ": FAILED to write its words%s\n",
            back ? " - put back as it was" : ", and putting it back FAILED");
        return;
    }
    if (v3)
        ss3_build(code, g_ss_va, tva);
    else
        ss_build(code, g_ss_va, tva);
    if (up_write(pid, base + g_ss_va, code, SS_LEN) != 0) {
        memset(cur, g_cl_pad, SS_LEN);
        int back = up_write(pid, base + g_ss_va, cur, SS_LEN) == 0;
        back &= up_write(pid, base + SS_WORDS_B, zero, SS_WORDS_B_LEN) == 0;
        back &= gt_write(pid, base + tva, zero, tlen) == 0;
        out("game patches: " SS_NAME ": FAILED to write its code%s\n",
            back ? " - put back as it was" : ", and putting it back FAILED - close the game");
        return;
    }
    if (keyx) {
        ssk_build(ssk, g_ssk_va, g_ss_va);
        if (up_write(pid, base + g_ssk_va, ssk, SSK_LEN) != 0) {
            memset(cur, g_cl_pad, SS_LEN);
            const int back = up_write(pid, base + g_ssk_va, cur, SSK_LEN) == 0;
            out("game patches: TEST preset key x: FAILED to write its net%s - no key swap\n",
                back ? " (put back)" : ", and putting it back FAILED - close the game");
            if (!back)
                return;
            keyx = 0;
        }
    }
    ss_hook(hook, keyx ? g_ssk_va : g_ss_va);
    if (up_write(pid, base + SS_SITE, hook, sizeof(hook)) != 0) {
        int back = up_write(pid, base + SS_SITE, SS_SITE_ORIG, sizeof(SS_SITE_ORIG)) == 0;
        if (back) { /* nothing calls them now: the module and the page must not read the words as installed */
            memset(cur, g_cl_pad, SS_LEN);
            back &= up_write(pid, base + SS_WORDS_B, zero, SS_WORDS_B_LEN) == 0;
            back &= up_write(pid, base + g_ss_va, cur, SS_LEN) == 0;
            if (keyx)
                back &= up_write(pid, base + g_ssk_va, cur, SSK_LEN) == 0;
            back &= gt_write(pid, base + tva, zero, tlen) == 0;
        }
        out("game patches: " SS_NAME ": FAILED to write its call%s\n",
            back ? " - put back as it was" : ", and putting it back FAILED - close the game");
        return;
    }
    if (keyx) { /* last: the net is at the site, so a miss loads the base preset again */
        if (up_write(pid, base + SS_KEYTEST_SITE, SS_KEY_X, 5) != 0) {
            const int back = up_write(pid, base + SS_KEYTEST_SITE, SS_KEYTEST_ORIG, 5) == 0;
            out("game patches: TEST preset key x: FAILED to write the key%s (its net stays: harmless, the base key "
                "hits)\n", back ? " - put back as it was" : ", and putting it back FAILED");
        } else
            out("game patches: TEST preset key x: the start-up preset asks for 0xbeefbabe (Series X); a miss loads the "
                "game's own again (net at %#x, KEYHIT at %#x)\n", g_ssk_va, SSK_KEYHIT);
    }
    ss_up_commit(&up);
    if (w.x) {
        int xl = 0, xs = 0;
        const int xn = ss_x_rows(v3 ? SS3_NROWS : SS_NROWS, &xl, &xs);
        out("game patches: Series X: %d rows (%d lower, %d set)%s\n", xn, xl, xs,
            !w.allow ? " - a Pro without -pro: nothing written" : up.ok ? "" : " - the set rows only note (gfx-up off)");
    }
    char what[64];
    if (!w.allow)
        snprintf(what, sizeof(what), "a Pro without -pro: nothing written");
    else if (w.level)
        snprintf(what, sizeof(what), "level %d: %d settings", w.level, writes);
    else if (w.x)
        snprintf(what, sizeof(what), "SERIES X: %d settings", writes);
    else
        snprintf(what, sizeof(what), "no preset");
    if (v3)
        out("game patches: " SS_NAME ": applied (v3: %s; %d own choices; %d noted; code at %#x..%#x, table at %#x, "
            "words %#x..%#x and %#x..%#x)\n", what, nown, SS3_NROWS, g_ss_va, g_ss_va + SS_LEN, tva, SS3_WORDS_A,
            SS3_WORDS_A + SS3_WORDS_A_LEN - 1u, SS_WORDS_B, SS_WORDS_B + SS_WORDS_B_LEN - 1u);
    else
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
