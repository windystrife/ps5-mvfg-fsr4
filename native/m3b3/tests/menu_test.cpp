/* Host test of the in-game menu's Game graphics pages (native/m3b3/menu_draw.h md_build_gg_pages, F4z2 part B;
 * ps5-fsr4-lite THIET-KE-F4Z2-SERIES-S.md v2 B5 and section 6, critique 2 M1, M5, M6, n8-n12). Built like
 * menu_preview.cpp (the console's own drawing code on a PC), under ASan + UBSan:
 *   - MD_PAGES 12 (F4z3: pages 10 / 11, the full list), every page at most 10 rows; page 5's rows, the four pages' members in seriess_rows.h's order, the
 *     water reflection pair on none; the Upscaling page's Game graphics row right after the Graphics menu row;
 *   - Circle's way back (md_gg_back) and the page rows (md_gg_action);
 *   - each page state (OFF, Game graphics OFF, Pro, over 32 KiB, not installed at this launch, ON from the next launch,
 *     no pass, normal) and each row state (the launch row against the next launch's, kept, changed back; Lighter
 *     shadows; small_cull; outside the range; the lowest; a child row; the MVFG tab; the sun shadow);
 *   - no choice above the game's own value on any row (Rt*, BvhQuality included), the sun shadow GAME-less: PRESET /
 *     MEDIUM, MEDIUM only when the game's is LOW, HIGH or ULTRA;
 *   - every help: exactly two lines, each within 848 px of MF_HELP, at the widest values; labels within 520 px of
 *     MF_ROW (capitals); the page titles within the header;
 *   - md_render of every page with every row selected (no crash, no out-of-bounds).
 *   bash native/m3b3/tests/run_menu_test.sh */
#include <stdio.h>
#include <stdlib.h>

#include "../menu_draw.h"

static int g_fail = 0;
static long g_checks = 0;
/* F4z3: the own choices and the piece's bits are 128 (ss_bits) */
static ss_bits B1(int bit)
{
    ss_bits b = {};
    ss_bit_set(&b, (unsigned)bit);
    return b;
}
static ss_bits B2(int a, int c)
{
    ss_bits b = B1(a);
    ss_bit_set(&b, (unsigned)c);
    return b;
}
static ss_bits ALL_V2(void) /* every bit of the 45 rows */
{
    ss_bits b = {};
    for (int i = 0; i < SS_NROWS; i++)
        ss_bit_set(&b, (unsigned)i);
    return b;
}
static ss_bits ALL128(void)
{
    ss_bits b;
    b.w[0] = b.w[1] = ~0ull;
    return b;
}
#define CHECK(c, ...)                                                                                                  \
    do                                                                                                                 \
    {                                                                                                                  \
        g_checks++;                                                                                                    \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            if (g_fail < 60)                                                                                           \
            {                                                                                                          \
                printf("FAIL (line %d): ", __LINE__);                                                                  \
                printf(__VA_ARGS__);                                                                                   \
                printf("\n");                                                                                          \
            }                                                                                                          \
            g_fail++;                                                                                                  \
        }                                                                                                              \
    } while (0)

static const float HELP_W = (float)(MD_W - 2 * MD_L); /* 848 */
static float g_help_max = 0.f;
static char g_help_max_s[248] = "";

static int bit_of(const char *name)
{
    for (int i = 0; i < SS3_NROWS; i++)
        if (strcmp(k_ss_rows[i].name, name) == 0)
            return k_ss_rows[i].bit;
    return -1;
}
static const ss_row *row_of(int bit)
{
    return ss_row_by_bit((unsigned)bit);
}
/* the row of a member on its page, -1: not there */
static int row_at(int page, int bit)
{
    for (int i = 0; i < g_md_rcount[page]; i++)
        if (g_md_rowid[page][i] == MD_GG_ID_BIT + bit)
            return i;
    return -1;
}
static int page_of(int bit)
{
    const ss_row *r = row_of(bit);
    return r && r->page ? MD_GG + r->page : -1;
}
static const md_item &item_of(int bit)
{
    static md_item none = {};
    const int p = page_of(bit), i = p >= 0 ? row_at(p, bit) : -1;
    return i >= 0 ? g_md_rows[p][i] : none;
}
static const md_gg_row &ggr_of(int bit)
{
    static md_gg_row none = {};
    const int p = page_of(bit), i = p >= 0 ? row_at(p, bit) : -1;
    return i >= 0 ? g_md_ggr[p - MD_GG][i] : none;
}
static int val_of(int bit)
{
    const int p = page_of(bit), i = p >= 0 ? row_at(p, bit) : -1;
    return i >= 0 ? g_md_gg_val[p][i] : -9;
}
/* the help's second line (or "" with one line) */
static const char *line2(const char *h)
{
    const char *nl = h ? strchr(h, '\n') : nullptr;
    return nl ? nl + 1 : "";
}
static bool line1_has(const char *h, const char *s)
{
    const char *nl = strchr(h, '\n');
    const char *at = strstr(h, s);
    return at && (!nl || at < nl);
}
/* a help: exactly two lines, each within 848 px */
static void check_help(const char *h, const char *where)
{
    CHECK(h && *h, "%s: no help", where);
    if (!h)
        return;
    int nl = 0;
    for (const char *p = h; *p; p++)
        nl += *p == '\n';
    CHECK(nl == 1, "%s: %d line breaks in \"%s\"", where, nl, h);
    char line[240];
    for (const char *p = h; *p;)
    {
        const char *e = strchr(p, '\n');
        const size_t n = e ? (size_t)(e - p) : strlen(p);
        snprintf(line, sizeof(line), "%.*s", (int)n, p);
        const float w = md_text_w(MF_HELP, line, 0.f);
        CHECK(w <= HELP_W, "%s: %.1f px > 848: \"%s\"", where, w, line);
        if (w > g_help_max)
            g_help_max = w, snprintf(g_help_max_s, sizeof(g_help_max_s), "%s", line);
        p += n + (e ? 1 : 0);
    }
}

/* the normal pages, so md_row_of(4, IT_GAMEGFX) has its page */
static void build_main(void)
{
    md_state s = {};
    s.render_top = 0;
    s.npresets = 1;
    s.preset_names[0] = "AUTO";
    s.preset_names[1] = "CUSTOM";
    md_build_pages(s);
}
/* a base PS5 with Game graphics on, the piece in and passed, the game's values as base_val, now = game, every row of
 * this launch's table a note (no preset, no own choices at this launch) */
static uint32_t base_val(const ss_row *r)
{
    switch (r->type)
    {
    case SS_T_QUALITY:
        return 2; /* HIGH */
    case SS_T_BOOL:
        return 1;
    default:
        return r->nchoices ? r->choice_val[r->nchoices - 1] : 0; /* the highest choice */
    }
}
static md_gg normal(void)
{
    md_gg g;
    memset(&g, 0, sizeof(g));
    g.on = true, g.preset = 0, g.on_start = true, g.any_start = true;
    g.live.allow = true, g.live.installed = true, g.live.tab_ok = true, g.live.runs = 1;
    for (int i = 0; i < SS_NROWS; i++)
    {
        const ss_row *r = &k_ss_rows[i];
        g.live.game[r->bit] = g.live.now[r->bit] = base_val(r);
        ss_bit_set(&g.live.game_known, r->bit), ss_bit_set(&g.live.now_known, r->bit);
        g.live.tab_kind[r->bit] = (uint8_t)(SS_OP_NOTE * 2 + (r->kind & 1u));
    }
    g.live.game[bit_of("WaterQuality")] = 4; /* the parent at the Series S value: no "not proven" */
    return g;
}
/* this launch's table as the plan of g (as if g were what the launch started with) */
static void launch_as(md_gg &g)
{
    for (int i = 0; i < SS_NROWS; i++)
    {
        const ss_row *r = &k_ss_rows[i];
        uint32_t v = 0;
        const uint8_t k = md_gg_plan(g, r, &v);
        g.live.tab_kind[r->bit] = k ? k : (uint8_t)(SS_OP_NOTE * 2 + (r->kind & 1u));
        g.live.tab_val[r->bit] = k ? v : 0;
    }
}
static void build(const md_gg &g)
{
    build_main();
    md_build_gg_pages(g);
}

static void test_structure(void)
{
    CHECK(MD_PAGES == 12, "MD_PAGES %d", MD_PAGES);
    md_gg g = normal();
    build(g);
    for (int p = 0; p < MD_PAGES; p++)
        CHECK(g_md_rcount[p] <= MD_MAX_ITEMS, "page %d has %d rows", p, g_md_rcount[p]);
    CHECK(g_md_rcount[MD_GG] == 7, "page 5: %d rows", g_md_rcount[MD_GG]);
    static const int WANT[4] = {10, 8, 7, 10};
    for (int k = 0; k < 4; k++)
        CHECK(g_md_rcount[MD_GG + 1 + k] == WANT[k], "page %d: %d rows, want %d", MD_GG + 1 + k, g_md_rcount[MD_GG + 1 + k],
              WANT[k]);
    CHECK(g_md_rowid[MD_GG][0] == MD_GG_ID_ON && g_md_rowid[MD_GG][1] == MD_GG_ID_PRESET &&
              g_md_rowid[MD_GG][2] == MD_GG_ID_SUB && g_md_rowid[MD_GG][5] == MD_GG_ID_SUB + 3 &&
              g_md_rowid[MD_GG][6] == MD_GG_ID_RESET,
          "page 5's rows");
    CHECK(strcmp(g_md_rows[MD_GG][1].label, "Graphics preset") == 0, "n9: Graphics preset, not Preset");
    CHECK(g_md_rows[MD_GG][1].nvals == 4 && strcmp(g_md_rows[MD_GG][1].vals[0], "GAME") == 0 &&
              strcmp(g_md_rows[MD_GG][1].vals[1], "SERIES X") == 0 && strcmp(g_md_rows[MD_GG][1].vals[2], "SERIES S") == 0 &&
              strcmp(g_md_rows[MD_GG][1].vals[3], "SERIES S LOW") == 0,
          "the preset's values (F4z3: GAME / SERIES X / SERIES S / SERIES S LOW)");
    CHECK(g_md_rcount[MD_GG + 5] == 0 && g_md_rcount[MD_GG + 6] == 0, "full list off: pages 10 / 11 empty");
    /* the members, in the table's order, every one of its page and none else */
    for (int k = 0; k < 4; k++)
    {
        int last = -1, i = 0;
        for (int b = 0; b < SS_NROWS; b++)
            if (row_of(b)->page == k + 1)
            {
                const int at = row_at(MD_GG + 1 + k, b);
                CHECK(at == i && at > last, "%s on page %d at row %d", row_of(b)->name, MD_GG + 1 + k, at);
                last = at, i++;
            }
    }
    CHECK(page_of(bit_of("WaterReflectionResX")) < 0 && page_of(bit_of("WaterReflectionResY")) < 0,
          "L10: the water reflection pair on no page");
    CHECK(page_of(bit_of("BvhQuality")) < 0 && page_of(bit_of("VolumetricsQuality")) < 0, "file-only / note rows");
    /* the Upscaling page: Game graphics right after the Graphics menu row */
    const int gt = md_row_of(4, IT_GFXTAB), gg = md_row_of(4, IT_GAMEGFX);
    CHECK(gt >= 0 && gg == gt + 1, "Upscaling: Graphics menu at %d, Game graphics at %d", gt, gg);
    CHECK(g_md_rcount[4] + (G6_FSR4_F4 ? 0 : 3) <= MD_MAX_ITEMS, "Upscaling with the F4 rows: %d + 3",
          g_md_rcount[4]);
    check_help(MD_IT[IT_GAMEGFX].help, "IT_GAMEGFX");
    /* the titles in the header (the sparkle at MD_W - MD_INSET - 150) */
    for (int k = 0; k < MD_GG_NPAGES; k++)
    {
        const float w = md_text_w(MF_SUB, MD_GG_TITLES[k], 7.f);
        CHECK(MD_L + 2 + w <= MD_W - MD_INSET - 150 - 20, "title %s %.1f px", MD_GG_TITLES[k], w);
    }
}

static void test_labels(void)
{
    md_gg g = normal();
    build(g);
    for (int p = MD_GG; p < MD_GG + MD_GG_NPAGES; p++)
        for (int i = 0; i < g_md_rcount[p]; i++)
        {
            char caps[128];
            const char *l = md_caps(g_md_rows[p][i].label, caps, sizeof(caps));
            const float w = md_text_w(MF_ROW, l, 0.f);
            CHECK(w <= 520.f, "n8: label \"%s\" (page %d) is %.1f px > 520", l, p, w);
        }
}

static void test_back_and_actions(void)
{
    md_gg g = normal();
    build(g);
    int row = -9;
    CHECK(md_gg_back(MD_GG, &row) == 4 && row == md_row_of(4, IT_GAMEGFX), "Circle on 5 -> Upscaling's row (%d)", row);
    for (int k = 0; k < 4; k++)
    {
        row = -9;
        CHECK(md_gg_back(MD_GG + 1 + k, &row) == MD_GG && row == 2 + k, "Circle on %d -> page 5 row %d (%d)",
              MD_GG + 1 + k, 2 + k, row);
        int to = -1;
        CHECK(md_gg_action(g, MD_GG, 2 + k, false, &to) == 3 && to == MD_GG + 1 + k, "page row %d opens %d", k, to);
    }
    for (int p = 0; p < MD_GG; p++)
        CHECK(md_gg_back(p, &row) < 0, "page %d is not a Game graphics page", p);
    /* Reset own choices: greyed with none, clears the 40 manual keys' */
    CHECK(g_md_rows[MD_GG][6].greyed, "Reset greyed with no own choice");
    int to = -1;
    CHECK(md_gg_action(g, MD_GG, 6, true, &to) == 0, "Reset greyed does nothing");
    const int d = bit_of("DecalQuality"), p2 = bit_of("pOMQuality");
    g.pick_set = B2(d, p2), g.pick[d] = 0, g.pick[p2] = 1;
    build(g);
    CHECK(!g_md_rows[MD_GG][6].greyed && strstr(g_md_rows[MD_GG][6].help, "Takes the 2 own choices"), "Reset: %s",
          g_md_rows[MD_GG][6].help);
    CHECK(md_gg_action(g, MD_GG, 6, false, &to) == 0, "Reset needs Cross");
    CHECK(md_gg_action(g, MD_GG, 6, true, &to) == 2 && !ss_bit_any(&g.pick_set), "Reset clears");
    check_help(g_md_rows[MD_GG][6].help, "Reset");
}

static void test_page_states(void)
{
    /* -off: everything greyed */
    md_gg g = normal();
    g.live.off = true;
    build(g);
    for (int p = MD_GG; p < MD_GG + MD_GG_NPAGES; p++)
        for (int i = 0; i < g_md_rcount[p]; i++)
            if (g_md_rows[p][i].nvals)
                CHECK(g_md_rows[p][i].greyed, "-off: page %d row %d greyed", p, i);
    CHECK(strstr(item_of(bit_of("LodScale")).help, "OFF (/data/ps5-fg-patch-seriess-off)") != nullptr, "-off help");
    CHECK(md_gg_pick(g, MD_GG, 0, 1) == 0 && md_gg_pick(g, MD_GG, 1, 1) == 0, "-off: nothing changes");

    /* Game graphics OFF: members greyed, the preset not (n10) */
    g = normal();
    g.on = false;
    build(g);
    CHECK(g_md_gg_val[MD_GG][0] == 0 && !g_md_rows[MD_GG][0].greyed, "the Game graphics row OFF, changeable");
    CHECK(!g_md_rows[MD_GG][1].greyed, "n10: the preset row is not greyed with Game graphics OFF");
    CHECK(item_of(bit_of("LodScale")).greyed && strstr(item_of(bit_of("LodScale")).help, "Turn Game graphics ON"),
          "Game graphics OFF: members greyed");
    CHECK(md_gg_pick(g, MD_GG, 0, 1) == 1 && g.on, "Game graphics -> ON");

    /* a Pro without -pro: Game / Now shown, greyed; the preset greyed */
    g = normal();
    g.live.allow = false;
    build(g);
    const md_item &lod = item_of(bit_of("LodScale"));
    CHECK(lod.greyed && line1_has(lod.help, "Game: 4. Now: 4.") &&
              strcmp(line2(lod.help), "A Pro keeps the game’s values (patch-seriess-pro).") == 0,
          "Pro: %s", lod.help);
    CHECK(g_md_rows[MD_GG][1].greyed && strstr(g_md_rows[MD_GG][1].help, "seriess-pro"), "Pro: the preset greyed");

    /* over 32 KiB */
    g = normal();
    g.file_big = true;
    build(g);
    CHECK(item_of(bit_of("LodScale")).greyed && strstr(item_of(bit_of("LodScale")).help, "Over 32 KiB"), "big: %s",
          item_of(bit_of("LodScale")).help);
    CHECK(strstr(g_md_rows[MD_GG][0].help, "over\n32 KiB") && g_md_rows[MD_GG][6].greyed, "big: page 5 says it");

    /* M6.3: not in at this launch although a switch was on as it started / turned on in this session */
    g = normal();
    g.live.installed = false, g.live.runs = 0, g.live.game_known = ss_bits{}, g.live.now_known = ss_bits{}, g.live.tab_ok = false;
    build(g);
    const md_item &sk = item_of(bit_of("LodScale"));
    CHECK(!sk.greyed && strcmp(line2(sk.help), "Not installed at this launch: see ps5-fg-loader.txt") == 0 &&
              line1_has(sk.help, "Game: not known yet."),
          "skipped: %s", sk.help);
    CHECK(sk.nvals == 1 + row_of(bit_of("LodScale"))->nchoices, "M1: the game's value not known: every choice (%d)",
          sk.nvals);
    g.any_start = false, g.on_start = false;
    build(g);
    CHECK(strcmp(line2(item_of(bit_of("LodScale")).help), "ON from the next launch.") == 0, "next launch: %s",
          item_of(bit_of("LodScale")).help);
    CHECK(strstr(g_md_rows[MD_GG][0].help, "ON from the next launch"), "page 5: %s", g_md_rows[MD_GG][0].help);

    /* in, no pass */
    g = normal();
    g.live.runs = 0, g.live.game_known = ss_bits{};
    build(g);
    CHECK(strstr(item_of(bit_of("LodScale")).help, "did not pass the hook") && !item_of(bit_of("LodScale")).greyed,
          "no pass: %s", item_of(bit_of("LodScale")).help);
}

static void test_row_states(void)
{
    const int lod = bit_of("LodScale"), decal = bit_of("DecalQuality"), sun = bit_of("DirectionalShadowQuality");
    /* (1) this launch's row differs from the next launch's: an own choice made now */
    md_gg g = normal();
    launch_as(g);
    ss_bit_set(&g.pick_set, decal), g.pick[decal] = 0;
    build(g);
    CHECK(strcmp(line2(item_of(decal).help), "Applies at the next launch.") == 0, "(1) %s", item_of(decal).help);
    CHECK(val_of(decal) >= 1 && strcmp(item_of(decal).vals[val_of(decal)], "LOW") == 0, "the pick shown: %d",
          val_of(decal));
    /* (1) also the preset changed */
    g = normal();
    launch_as(g);
    g.preset = 1;
    build(g);
    CHECK(strcmp(line2(item_of(bit_of("LocalShadowQuality")).help), "Applies at the next launch.") == 0,
          "(1) preset: %s", item_of(bit_of("LocalShadowQuality")).help);

    /* (2) the same row, not written: a choice above the game's own (pasted) */
    g = normal();
    g.live.game[decal] = g.live.now[decal] = 1; /* MEDIUM */
    ss_bit_set(&g.pick_set, decal), g.pick[decal] = 3; /* ULTRA, from another file */
    launch_as(g);
    build(g);
    const md_item &kd = item_of(decal);
    CHECK(strcmp(line2(kd.help), "Kept: the game’s own value is already lower.") == 0, "(2) %s", kd.help);
    CHECK(val_of(decal) == kd.nvals && strcmp(kd.vals[kd.nvals], "ULTRA") == 0, "(2) ULTRA shown only (%d of %d)",
          val_of(decal), kd.nvals);

    /* (3) the same row, written, still in effect: what a change does */
    g = normal();
    ss_bit_set(&g.pick_set, decal), g.pick[decal] = 0;
    launch_as(g);
    ss_bit_set(&g.live.mask, decal), g.live.now[decal] = 0;
    build(g);
    CHECK(strcmp(line2(item_of(decal).help), "Applies at the next launch.") == 0 &&
              line1_has(item_of(decal).help, "Game: HIGH. Now: LOW."),
          "(3) %s", item_of(decal).help);
    /* (4) ... and put back by the game */
    g.live.now[decal] = 2;
    build(g);
    CHECK(strcmp(line2(item_of(decal).help), "The game changed it back; again at the next launch.") == 0, "(4) %s",
          item_of(decal).help);
    /* the sun shadow's set: in effect only at exactly MEDIUM */
    g = normal();
    ss_bit_set(&g.pick_set, sun), g.pick[sun] = 1;
    launch_as(g);
    ss_bit_set(&g.live.mask, sun), g.live.now[sun] = 1;
    build(g);
    CHECK(strcmp(line2(item_of(sun).help), "MEDIUM is the cheapest (1280); LOW is 1536.") == 0, "sun set: %s",
          item_of(sun).help);
    g.live.now[sun] = 0;
    build(g);
    CHECK(strcmp(line2(item_of(sun).help), "The game changed it back; again at the next launch.") == 0,
          "sun put back: %s", item_of(sun).help);

    /* Lighter shadows: the two rows held */
    g = normal();
    g.lightgfx = true;
    build(g);
    const md_item &hs = item_of(sun), &hv = item_of(bit_of("VolumetricsLightingQuality"));
    CHECK(hs.greyed && line1_has(hs.help, "Held at MEDIUM by Lighter shadows.") &&
              strcmp(line2(hs.help), "/data/ps5-fg-patch-lightgfx-off lets this row work.") == 0,
          "L11 sun: %s", hs.help);
    CHECK(hv.greyed && line1_has(hv.help, "Held at LOW by Lighter shadows."), "L11 volumetrics: %s", hv.help);
    int held = 0;
    for (int p = MD_GG + 1; p < MD_GG + MD_GG_NPAGES; p++)
        for (int i = 0; i < g_md_rcount[p]; i++)
            held += strstr(g_md_rows[p][i].help, "Lighter shadows") != nullptr;
    CHECK(held == 2, "exactly two rows held (%d)", held);

    /* small_cull: not offered yet */
    const md_item &sc = item_of(bit_of("SmallCullThreshold"));
    CHECK(sc.greyed && strcmp(line2(sc.help), "Not offered yet: not measured on a PS5.") == 0 && sc.nvals == 1,
          "N12: %s", sc.help);

    /* outside the range (n10) */
    g = normal();
    g.live.game[decal] = 4, g.live.game[lod] = 0xbf800000u; /* quality 4; -1.0 */
    build(g);
    CHECK(item_of(decal).greyed && strcmp(line2(item_of(decal).help), "The game’s value 4 is outside 0..3: left alone.") == 0,
          "n10: %s", item_of(decal).help);
    CHECK(item_of(lod).greyed && strstr(item_of(lod).help, "outside its range"), "n10 float: %s", item_of(lod).help);
    CHECK(item_of(decal).nvals == 1, "outside: no choice");

    /* the lowest already */
    g = normal();
    g.live.game[decal] = 0;
    build(g);
    CHECK(item_of(decal).greyed && strcmp(line2(item_of(decal).help), "The game’s own value is already the lowest.") == 0,
          "lowest: %s", item_of(decal).help);

    /* M5: a child of WaterQuality while it is not 4 */
    g = normal();
    const int wl = bit_of("WaterLightingQuality");
    build(g);
    CHECK(strcmp(line2(item_of(wl).help), "Applies at the next launch.") == 0, "parent 4: %s", item_of(wl).help);
    g.live.game[bit_of("WaterQuality")] = 2;
    build(g);
    CHECK(strcmp(line2(item_of(wl).help), "Applies at the next launch. Not proven on this console.") == 0,
          "parent 2: %s", item_of(wl).help);
    CHECK(strcmp(line2(item_of(bit_of("VolumetricsLightingQuality")).help), "Applies at the next launch.") == 0,
          "M5: volumetric lighting has no parent: %s", item_of(bit_of("VolumetricsLightingQuality")).help);

    /* L16: the MVFG tab */
    g = normal();
    g.gfxtab = true;
    build(g);
    CHECK(strcmp(line2(item_of(decal).help), "Next launch here; at once in the game’s MVFG tab.") == 0, "tab: %s",
          item_of(decal).help);
    CHECK(strcmp(line2(item_of(bit_of("SsroSampleCount")).help), "Applies at the next launch.") == 0,
          "not in the tab: %s", item_of(bit_of("SsroSampleCount")).help);
}

/* no choice above the game's own value, at every game value a row can have */
static void test_lower_only(void)
{
    const int sun = bit_of("DirectionalShadowQuality");
    for (int i = 0; i < SS_NROWS; i++)
    {
        const ss_row *r = &k_ss_rows[i];
        if (!r->page || r->page > MD_GG_NSUB_V2) /* the full list's pages: test_full */
            continue;
        uint32_t games[SS_MAX_CHOICES + 4];
        int ng = 0;
        for (int c = 0; c < r->nchoices; c++)
            games[ng++] = r->choice_val[c];
        if (r->type == SS_T_QUALITY)
            for (uint32_t q = 0; q <= 3; q++)
                games[ng++] = q;
        for (int k = 0; k < ng; k++)
        {
            md_gg g = normal();
            g.live.game[r->bit] = g.live.now[r->bit] = games[k];
            build(g);
            const md_gg_row &gr = ggr_of(r->bit);
            const md_item &it = item_of(r->bit);
            CHECK(gr.bit == r->bit, "%s: on its page", r->name);
            for (int j = 1; j < gr.nopt; j++)
            {
                if (r->bit == sun)
                    CHECK(gr.opt[j] == 1u && games[k] != 1u && strcmp(it.vals[j], "MEDIUM") == 0,
                          "C1: the sun shadow at game %u offers %s", games[k], it.vals[j]);
                else
                    CHECK(gr.opt[j] <= games[k], "%s: game %#x offers %s (%#x)", r->name, games[k], it.vals[j],
                          gr.opt[j]);
            }
            CHECK(strcmp(it.vals[0], "PRESET") == 0, "%s: PRESET first", r->name);
            if (r->bit != sun && r->manual)
                CHECK(gr.nopt >= 2 && strcmp(it.vals[1], "GAME") == 0 && gr.opt[1] == games[k],
                      "n9: %s: GAME = the game's value %#x", r->name, games[k]);
            if (r->bit == sun)
                CHECK(gr.nopt == (games[k] == 1u ? 1 : 2), "C1: the sun shadow at %u: %d choices", games[k], gr.nopt);
            check_help(it.help, r->name);
        }
    }
}

/* the pad on a member row: PRESET -> GAME -> lower ones -> PRESET; PRESET clears the own line */
static void test_pick(void)
{
    const int decal = bit_of("DecalQuality");
    md_gg g = normal(); /* HIGH: PRESET, GAME, LOW, MEDIUM */
    build(g);
    const int p = page_of(decal), r = row_at(p, decal);
    CHECK(item_of(decal).nvals == 4, "HIGH: 4 choices (%d)", item_of(decal).nvals);
    CHECK(md_gg_pick(g, p, r, 1) == 2 && ss_bit_get(&g.pick_set, decal) && g.pick[decal] == 2, "-> GAME (an own line)");
    build(g);
    CHECK(val_of(decal) == 1, "GAME shown");
    CHECK(md_gg_pick(g, p, r, 1) == 2 && g.pick[decal] == 0, "-> LOW");
    build(g);
    CHECK(md_gg_pick(g, p, r, 1) == 2 && g.pick[decal] == 1, "-> MEDIUM");
    build(g);
    CHECK(md_gg_pick(g, p, r, 1) == 2 && !ss_bit_get(&g.pick_set, decal), "-> PRESET (no own line)");
    build(g);
    CHECK(md_gg_pick(g, p, r, -1) == 2 && g.pick[decal] == 1, "left from PRESET: the last");
    /* from a value shown only: an end */
    g.pick[decal] = 3;
    build(g);
    CHECK(val_of(decal) == item_of(decal).nvals, "ULTRA shown only");
    CHECK(md_gg_pick(g, p, r, 1) == 2 && !ss_bit_get(&g.pick_set, decal), "right from shown-only: PRESET");
    /* greyed: nothing */
    g.live.game[decal] = 0;
    build(g);
    CHECK(md_gg_pick(g, p, r, 1) == 0, "the lowest: nothing to pick");
    /* the preset row cycles */
    g = normal();
    build(g);
    CHECK(md_gg_pick(g, MD_GG, 1, 1) == 1 && g.preset == 1, "-> SERIES X");
    build(g);
    CHECK(md_gg_pick(g, MD_GG, 1, 1) == 1 && g.preset == 2, "-> SERIES S");
    build(g);
    CHECK(md_gg_pick(g, MD_GG, 1, 1) == 1 && g.preset == 3, "-> SERIES S LOW");
    build(g);
    CHECK(md_gg_pick(g, MD_GG, 1, 1) == 1 && g.preset == 0, "-> GAME");
}

/* every help of every state at the widest values: two lines, each within 848 px */
static void test_widths(void)
{
    static const uint32_t ODD[] = {0u, 1u, 2u, 3u, 4u, 0xffffffffu, 0x7fc00000u, 0xbf800000u, 0x7f7fffffu, 0x3fc00000u,
                                   12345678u};
    for (int st = 0; st < 9; st++)
        for (unsigned o = 0; o < sizeof(ODD) / sizeof(ODD[0]); o++)
        {
            md_gg g = normal();
            g.lightgfx = o & 1u, g.gfxtab = (o >> 1) & 1u;
            for (int b = 0; b < SS_NROWS; b++)
                g.live.game[b] = ODD[o], g.live.now[b] = ODD[(o + 5) % (sizeof(ODD) / sizeof(ODD[0]))];
            switch (st)
            {
            case 0: g.live.off = true; break;
            case 1: g.on = false; break;
            case 2: g.live.allow = false; break;
            case 3: g.file_big = true; break;
            case 4: g.live.installed = false; break;
            case 5: g.live.installed = false, g.any_start = false; break;
            case 6: g.live.runs = 0; break;
            case 7: g.live.game_known = ss_bits{}; break; /* M1: in, but not known */
            default: g.live.now_known = ss_bits{}; g.pick_set = ALL_V2(); break;
            }
            for (int b = 0; b < SS_NROWS; b++)
                g.pick[b] = row_of(b)->nchoices ? row_of(b)->choice_val[0] : 0;
            launch_as(g);
            g.live.mask = o & 4u ? ALL128() : ss_bits{};
            build(g);
            char where[64];
            for (int p = MD_GG; p < MD_GG + MD_GG_NPAGES; p++)
                for (int i = 0; i < g_md_rcount[p]; i++)
                {
                    snprintf(where, sizeof(where), "state %d odd %u page %d row %d", st, o, p, i);
                    check_help(g_md_rows[p][i].help, where);
                    const md_item &it = g_md_rows[p][i];
                    CHECK(it.nvals < MD_MAX_VALS && g_md_gg_val[p][i] >= 0 && g_md_gg_val[p][i] <= it.nvals,
                          "%s: value %d of %d", where, g_md_gg_val[p][i], it.nvals);
                }
        }
    /* page 5's rows with every count */
    md_gg g = normal();
    g.pick_set = ALL_V2();
    for (int b = 0; b < SS_NROWS; b++)
        g.pick[b] = row_of(b)->nchoices ? row_of(b)->choice_val[0] : 0;
    g.live.mask = ALL128();
    for (int pr = 0; pr < MD_GG_NPRESETS; pr++)
    {
        g.preset = pr;
        build(g);
        for (int i = 0; i < g_md_rcount[MD_GG]; i++)
            check_help(g_md_rows[MD_GG][i].help, "page 5, all chosen");
    }
}


/* ---- F4z3 (THIET-KE-F4Z3 7): the full list's pages, the dir-up row, SERIES X, Reset by tier ---- */
static md_gg full_normal(bool untested)
{
    md_gg g = normal();
    g.full = true, g.untested = untested, g.up_ok = true;
    g.live.ver = 3;
    for (int i = SS_NROWS; i < SS3_NROWS; i++)
    {
        const ss_row *r = &k_ss_rows[i];
        g.live.game[r->bit] = g.live.now[r->bit] = base_val(r);
        ss_bit_set(&g.live.game_known, r->bit), ss_bit_set(&g.live.now_known, r->bit);
        g.live.tab_kind[r->bit] = (uint8_t)(SS_OP_NOTE * 2 + (r->kind & 1u));
    }
    return g;
}
static void test_full(void)
{
    for (int u = 0; u < 2; u++)
    {
        md_gg g = full_normal(u != 0);
        build(g);
        CHECK(g_md_rcount[MD_GG] == 9, "full: page 5 has 9 rows (%d)", g_md_rcount[MD_GG]);
        CHECK(g_md_rowid[MD_GG][6] == MD_GG_ID_SUB + 4 && g_md_rowid[MD_GG][7] == MD_GG_ID_SUB + 5 &&
                  g_md_rowid[MD_GG][8] == MD_GG_ID_RESET && MD_GG_ID_RESET == 1008,
              "full: Textures, Post and more, then Reset (1008)");
        CHECK(strcmp(g_md_rows[MD_GG][6].label, "Textures") == 0 && strcmp(g_md_rows[MD_GG][7].label, "Post and more") == 0,
              "full: the two rows' labels");
        CHECK(g_md_rcount[MD_GG + 5] == (u ? 9 : 6) && g_md_rcount[MD_GG + 6] == (u ? 6 : 4),
              "full%s: pages 10 / 11 have %d / %d rows", u ? " + untested" : "", g_md_rcount[MD_GG + 5],
              g_md_rcount[MD_GG + 6]);
        CHECK(page_of(bit_of("MaxTexUpgradesPerFrame")) == MD_GG + 5 && page_of(bit_of("MotionBlurLimit")) == MD_GG + 6 &&
                  page_of(bit_of("ShadowAlphaTintedShadows")) == MD_GG + 6,
              "the full list's rows on their pages");
        CHECK((row_at(MD_GG + 5, bit_of("TextureQuality")) >= 0) == (u != 0), "TEXTURE QUALITY (tier B) only untested");
        for (int p = MD_GG; p < MD_GG + MD_GG_NPAGES; p++)
            for (int i = 0; i < g_md_rcount[p]; i++)
            {
                char where[64], caps[128];
                snprintf(where, sizeof(where), "full%s page %d row %d", u ? "+untested" : "", p, i);
                check_help(g_md_rows[p][i].help, where);
                const char *l = md_caps(g_md_rows[p][i].label, caps, sizeof(caps));
                CHECK(md_text_w(MF_ROW, l, 0.f) <= 520.f, "%s: label \"%s\" over 520 px", where, l);
            }
        int row = -9, to = -1;
        CHECK(md_gg_back(MD_GG + 5, &row) == MD_GG && row == 6 && md_gg_back(MD_GG + 6, &row) == MD_GG && row == 7,
              "Circle on 10 / 11 -> their rows");
        CHECK(md_gg_action(g, MD_GG, 6, true, &to) == 3 && to == MD_GG + 5, "Cross on Textures opens 10, not Reset (%d)", to);
        CHECK(md_gg_action(g, MD_GG, 7, false, &to) == 3 && to == MD_GG + 6, "Post and more opens 11");
    }
    /* the dir-up row: LENS FLARE RES offers the values above the game's */
    md_gg g = full_normal(false);
    const int lens = bit_of("LensFlaresScreenResDivExponent");
    g.live.game[lens] = g.live.now[lens] = 1;
    build(g);
    {
        const md_gg_row &gr = ggr_of(lens);
        bool above = gr.nopt == 5; /* PRESET, GAME, 2, 3, 4 */
        for (int j = 2; j < gr.nopt; j++)
            above = above && gr.opt[j] > 1u;
        CHECK(above, "dir up: lens flare at 1 offers 2, 3, 4 (%d choices)", gr.nopt);
        CHECK(strcmp(line2(item_of(lens).help), "A higher number is a smaller lens flare buffer.") == 0, "lens: %s",
              item_of(lens).help);
    }
    g.live.game[lens] = g.live.now[lens] = 4;
    build(g);
    CHECK(item_of(lens).greyed && strcmp(line2(item_of(lens).help), "The game’s own value is already the cheapest.") == 0,
          "dir up at 4: the cheapest: %s", item_of(lens).help);
    /* pick a tier A row: bit 89 is set, bit 25 is not (no folding) */
    g = full_normal(false);
    const int hd = bit_of("VehicleHDCount");
    g.live.game[hd] = g.live.now[hd] = 8;
    build(g);
    {
        const int p = page_of(hd), r = row_at(p, hd);
        CHECK(md_gg_pick(g, p, r, 1) == 2 && md_gg_pick(g, p, r, 1) == 2 && ss_bit_get(&g.pick_set, (unsigned)hd) &&
                  !ss_bit_get(&g.pick_set, (unsigned)(hd & 63)),
              "a tier A pick sets bit %d only", hd);
        /* Reset with the full list off keeps it (its page is not shown); with it on, it goes */
        md_gg off = g;
        off.full = false;
        build(off);
        int to = -1;
        ss_bit_set(&off.pick_set, (unsigned)bit_of("DecalQuality"));
        build(off);
        CHECK(md_gg_action(off, MD_GG, 6, true, &to) == 2 && ss_bit_get(&off.pick_set, (unsigned)hd) &&
                  !ss_bit_get(&off.pick_set, (unsigned)bit_of("DecalQuality")),
              "Reset, full list off: the tier A choice stays");
        build(g);
        CHECK(md_gg_action(g, MD_GG, 8, true, &to) == 2 && !ss_bit_any(&g.pick_set), "Reset, full list on: cleared");
    }
    /* SERIES X: the plan sets GrassLod 1.0 with the fuse's leave, notes it without */
    g = full_normal(false);
    g.preset = 1;
    uint32_t v = 0;
    const ss_row *grass = row_of(bit_of("GrassLod"));
    CHECK(md_gg_plan(g, grass, &v) == SS_OP_SET * 2 && v == 0x3f800000u, "SERIES X with leave: GrassLod set 1.0");
    g.up_ok = false;
    CHECK((md_gg_plan(g, grass, &v) >> 1) <= SS_OP_NOTE, "SERIES X without leave: GrassLod only noted");
    build(g);
    CHECK(strstr(g_md_rows[MD_GG][1].help, "raised rows are off") != nullptr, "the preset's help says the fuse: %s",
          g_md_rows[MD_GG][1].help);
    check_help(g_md_rows[MD_GG][1].help, "SERIES X without leave");
    /* the 45-row piece runs: the full list's rows greyed until the next launch */
    g = full_normal(false);
    g.live.ver = 2;
    build(g);
    CHECK(g_md_rows[MD_GG][6].greyed && item_of(bit_of("MaxTexUpgradesPerFrame")).greyed &&
              strcmp(line2(item_of(bit_of("MaxTexUpgradesPerFrame")).help), "The full list starts at the next launch.") == 0,
          "v2 piece: greyed: %s", item_of(bit_of("MaxTexUpgradesPerFrame")).help);
    /* Motion blur off (its patch): the blur rows greyed */
    g = full_normal(false);
    g.noblur = true;
    build(g);
    CHECK(item_of(bit_of("MotionBlurLimit")).greyed && item_of(bit_of("MotionBlurScale")).greyed, "noblur: blur rows greyed");
}

/* md_render of every page, every row selected */
static uint16_t g_cv[(size_t)MD_W * MD_H * 4u];
static void test_render(void)
{
    md_gg g = normal();
    g.pick_set = B2(bit_of("DecalQuality"), bit_of("LodScale"));
    g.pick[bit_of("DecalQuality")] = 3, g.pick[bit_of("LodScale")] = 0x3e800000u;
    build(g);
    for (int p = MD_GG; p < MD_GG + MD_GG_NPAGES; p++)
        for (int s = 0; s < g_md_rcount[p]; s++)
        {
            md_view v = {};
            v.page = p, v.sel = s, v.real_fps = 40, v.gen_fps = 0;
            for (int i = 0; i < g_md_rcount[p]; i++)
                v.vals[i] = g_md_gg_val[p][i];
            md_render(g_cv, v);
        }
    CHECK(true, "rendered");
}

int main(void)
{
    test_structure();
    test_labels();
    test_back_and_actions();
    test_page_states();
    test_row_states();
    test_lower_only();
    test_full();
    test_pick();
    test_widths();
    test_render();
    printf("widest help line: %.1f px of 848 (\"%s\")\n", g_help_max, g_help_max_s);
    printf("menu_test: %s (%ld checks, %d failed)\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
