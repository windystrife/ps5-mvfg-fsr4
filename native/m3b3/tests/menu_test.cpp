/* Host test of the in-game menu's Game graphics pages (native/m3b3/menu_draw.h md_build_gg_pages, F4z2 part B;
 * ps5-fsr4-lite THIET-KE-F4Z2-SERIES-S.md v2 B5 and section 6, critique 2 M1, M5, M6, n8-n12). Built like
 * menu_preview.cpp (the console's own drawing code on a PC), under ASan + UBSan:
 *   - MD_PAGES 12 (F4z3: pages 10 / 11, the full list), every page at most 10 rows; page 5's rows, the four pages' members in seriess_rows.h's order, the
 *     water reflection pair on none; the Upscaling page's Game graphics row right after the Graphics menu row;
 *   - Circle's way back (md_gg_back) and the page rows (md_gg_action);
 *   - each page state (OFF, Game graphics OFF, Pro, over 32 KiB, not installed at this launch, ON from the next launch,
 *     no pass, normal) and each row state (the launch row against the next launch's, kept, changed back; Lighter
 *     shadows; small_cull; outside the range; the lowest; a child row; the Graphics tab; the sun shadow);
 *   - no choice above the game's own value on any row (Rt*, BvhQuality included), the sun shadow GAME-less: PRESET /
 *     MEDIUM, MEDIUM only when the game's is LOW, HIGH or ULTRA;
 *   - every help: exactly two lines, each within 848 px of MF_HELP, at the widest values; labels within 520 px of
 *     MF_ROW (capitals); the page titles within the header;
 *   - md_render of every page with every row selected (no crash, no out-of-bounds);
 *   - F5f: the Fan row on Tuning in every state, its switches, the clamp and the rewrite loop's plan (fan_switch.h).
 *   - F6f: the Multiplier row held at X2 while the Generator row is not FSR3.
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
    /* F5e: Game TAA under FSR4 is on the page again in FSR4 builds (right after Game graphics), the render-switch
     * test row is not */
    CHECK(md_row_of(4, IT_F4TAA) == (G6_FSR4_F4 ? gg + 1 : -1) && md_row_of(4, IT_F4R_KIT) < 0,
          "Upscaling: Game TAA under FSR4 at %d, the render-switch test at %d", md_row_of(4, IT_F4TAA),
          md_row_of(4, IT_F4R_KIT));
    check_help(MD_IT[IT_F4TAA].help, "IT_F4TAA");
    /* F5g: the Multiplier row - FSR4 builds' main page, right under Frame gen; four values; the page within its rows */
    CHECK(md_row_of(0, IT_FGMULT) == (G6_FSR4_F4 ? md_row_of(0, IT_F4FG) + 1 : -1), "main: Multiplier at %d",
          md_row_of(0, IT_FGMULT));
    CHECK(g_md_rcount[0] <= MD_MAX_ITEMS, "main has %d rows", g_md_rcount[0]);
    CHECK(MD_IT[IT_FGMULT].nvals == 4 && strcmp(MD_IT[IT_FGMULT].vals[0], "DYNAMIC (BETA)") == 0 &&
              strcmp(MD_IT[IT_FGMULT].vals[3], "X4") == 0,
          "Multiplier: DYNAMIC / X2 / X3 / X4");
    check_help(MD_IT[IT_FGMULT].help, "IT_FGMULT");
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

    /* L16: the Graphics Settings tab */
    g = normal();
    g.gfxtab = true;
    build(g);
    CHECK(strcmp(line2(item_of(decal).help), "Next launch here; at once in the game’s Graphics tab.") == 0, "tab: %s",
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

/* F5 (THIET-KE-F5-X3-FSR3.md S6): the Frame gen row's third value ON X3 and the Mode row's first slot - 40 LOCK 120HZ
 * (the lock, no generated frames) unless the x3 layout runs: then upstream's 40→120 and its help */
static const md_item *row_item(int id)
{
    for (int p = 0; p < MD_PAGES; p++)
    {
        const int r = md_row_of(p, id);
        if (r >= 0)
            return &g_md_rows[p][r];
    }
    return nullptr;
}
static void test_f5_frame_gen(void)
{
    CHECK(MD_IT[IT_F4FG].nvals == 4 && strcmp(MD_IT[IT_F4FG].vals[0], "OFF") == 0 &&
              strcmp(MD_IT[IT_F4FG].vals[1], "ON") == 0 && strcmp(MD_IT[IT_F4FG].vals[2], "ON X3") == 0 &&
              strcmp(MD_IT[IT_F4FG].vals[3], "ON X4") == 0,
          "Frame gen: OFF / ON / ON X3 / ON X4");
    check_help(MD_F5_X3_HELP[0], "Frame gen ON X3 (next launch)");
    check_help(MD_F5_X3_HELP[1], "Frame gen ON X3 (runs)");
    check_help(MD_F5_MODE_HELP, "Mode 40->120 on the x3 layout");
    md_state s = {};
    s.render_top = 0;
    s.npresets = 1;
    s.preset_names[0] = "AUTO";
    s.preset_names[1] = "CUSTOM";
    s.f4fg_now = true;
    s.v[IT_MODE] = MODE_40_120;
    s.v[IT_F4FG] = 2;
    md_build_pages(s); /* Frame gen runs, x2 */
    const md_item *m = row_item(IT_MODE);
    CHECK(m != nullptr, "the Mode row");
    if (!m)
        return;
    CHECK(strcmp(m->vals[MODE_40_120], "40 LOCK 120HZ") == 0 && m->help == MD_MODE_FG_HELP[MODE_40_120],
          "x2: the first slot is the lock (\"%s\")", m->vals[MODE_40_120]);
    if (const md_item *f = row_item(IT_F4FG)) /* an F4 build's row */
        CHECK(f->help == MD_F5_X3_HELP[0], "x2 this session, ON X3 picked: the next launch's help");
    s.f5_x3 = true;
    md_build_pages(s); /* the x3 layout runs */
    m = row_item(IT_MODE);
    CHECK(m && strcmp(m->vals[MODE_40_120], "40→120") == 0 && m->help == MD_F5_MODE_HELP,
          "x3: the first slot is 40→120 with its help");
    CHECK(m && strcmp(m->vals[MODE_60_120], MD_MODE_FG_NAMES[MODE_60_120]) == 0, "x3: the other slots keep their names");
    if (const md_item *f = row_item(IT_F4FG))
        CHECK(f->help == MD_F5_X3_HELP[1], "x3 runs: its help");
    s.v[IT_MODE] = MODE_60_120;
    md_build_pages(s);
    m = row_item(IT_MODE);
    CHECK(m && strcmp(m->vals[MODE_40_120], "40→120") == 0 && m->help == MD_MODE_FG_HELP[MODE_60_120],
          "x3, another mode picked: that mode's help");
    s.f4fg_now = false, s.f5_x3 = false;
    s.v[IT_MODE] = MODE_40_120;
    md_build_pages(s); /* no Frame gen this session */
    m = row_item(IT_MODE);
    CHECK(m && strcmp(m->vals[MODE_40_120], MD_IT[IT_MODE].vals[MODE_40_120]) == 0 && m->help == MD_MODE_HELP[MODE_40_120],
          "no Frame gen: the row as it was");
    build_main();
}

/* F5d (THIET-KE-F5D-X4.md S7): the Frame gen row's fourth value ON X4 - its name and width, its help in every state
 * (next launch, runs, did not fit, Output 4K; with x2 / x3 / x4 / no Frame gen running), the Mode row's slots on the
 * x4 layout, and the Output row greyed at 1440P with "4K: x2 only" while x3 or x4 runs (open with x2) */
static md_state f5d_state(bool fg_now, bool x3, bool x4, int f4fg, int mode)
{
    md_state s = {};
    s.render_top = 0;
    s.npresets = 1;
    s.preset_names[0] = "AUTO";
    s.preset_names[1] = "CUSTOM";
    s.v[IT_UPSCALER] = UPS_TAA;
    s.v[IT_OUTPUT] = OUT_1440;
    s.out_now = OUT_1440;
    s.f4fg_now = fg_now;
    s.f5_x3 = fg_now && (x3 || x4);
    s.f5_x4 = fg_now && x4;
    s.v[IT_F4FG] = f4fg;
    s.v[IT_MODE] = mode;
    return s;
}
static void test_f5d_x4(void)
{
    for (int i = 0; i < 4; i++)
    {
        char where[48];
        snprintf(where, sizeof(where), "Frame gen ON X4 [%d]", i);
        check_help(MD_F5_X4_HELP[i], where);
    }
    check_help(MD_F5_X4_UNLOCK_HELP, "Mode UNLOCK on the x4 layout");
    check_help(MD_OUT_X34_HELP, "Output greyed, x3 / x4 runs");
    /* the help names what the owner's rule says: x4 at 1440P only, 4K x2 only */
    CHECK(strstr(MD_OUT_X34_HELP, "1440P") && strstr(MD_OUT_X34_HELP, "x2 only"), "Output x3 / x4: 1440P, 4K x2 only");
    CHECK(strstr(MD_F5_X4_HELP[0], "1440P") && strstr(MD_F5_X4_HELP[1], "1440P"), "ON X4: Output 1440P");
    CHECK(strstr(MD_F5_X4_HELP[2], "memory") != nullptr, "ON X4 short: the reason (memory)");
    CHECK(strstr(MD_F5_X4_HELP[3], "4K") && strstr(MD_F5_X4_HELP[3], "x2 only"), "ON X4 at Output 4K: x2 only");
    /* the value's width: the pill sizes to it - no wider than ON X3's by more than a glyph, under the Mode row's longest */
    const float w3 = md_text_w(MF_PILL, "ON X3", 2.f), w4 = md_text_w(MF_PILL, "ON X4", 2.f);
    const float wm = md_text_w(MF_PILL, "UNLOCK FG 120HZ", 2.f);
    CHECK(w4 > 0.f && w4 <= w3 + 4.f && w4 < wm, "ON X4: %.1f px (ON X3 %.1f, UNLOCK FG 120HZ %.1f)", w4, w3, wm);
    for (int k = 0; k < 4; k++)
        CHECK(MD_IT[IT_F4FG].vals[k] && md_text_w(MF_PILL, MD_IT[IT_F4FG].vals[k], 2.f) < wm, "Frame gen value %d's width", k);

    /* the Frame gen row's help: [running: 0 none, 1 x2, 2 x3, 3 x4][the value] */
    const char *const WANT[4][4] = {
        {MD_F4FG_HELP[0][0], MD_F4FG_HELP[1][0], MD_F5_X3_HELP[0], MD_F5_X4_HELP[0]},
        {MD_F4FG_HELP[0][1], MD_F4FG_HELP[1][1], MD_F5_X3_HELP[0], MD_F5_X4_HELP[0]},
        {MD_F4FG_HELP[0][1], MD_F4FG_HELP[1][1], MD_F5_X3_HELP[1], MD_F5_X4_HELP[0]},
        {MD_F4FG_HELP[0][1], MD_F4FG_HELP[1][1], MD_F5_X3_HELP[0], MD_F5_X4_HELP[1]}};
    static const char *const RUN[4] = {"no Frame gen", "x2", "x3", "x4"};
    int rows_seen = 0;
    for (int r = 0; r < 4; r++)
        for (int v = 0; v < 4; v++)
        {
            md_state s = f5d_state(r >= 1, r == 2, r == 3, v, MODE_60_120);
            md_build_pages(s);
            if (const md_item *f = row_item(IT_F4FG))
            {
                rows_seen++;
                CHECK(f->help == WANT[r][v], "%s runs, value %s: help \"%s\"", RUN[r], MD_IT[IT_F4FG].vals[v], f->help);
                CHECK(!f->greyed && f->nvals == 4, "%s runs, value %d: the row can change", RUN[r], v);
                check_help(f->help, "Frame gen row");
            }
            /* ON X4 asked at this launch and short of memory (x3 or x2 runs, or none): the reason */
            s.f5_x4_short = r != 3;
            md_build_pages(s);
            if (const md_item *f = row_item(IT_F4FG))
                CHECK(f->help == (v == 3 && r != 3 ? MD_F5_X4_HELP[2] : WANT[r][v]), "%s runs, x4 short, value %d", RUN[r], v);
            /* Output 4K runs now (x2, or no Frame gen): ON X4 is x2 only there */
            s.f5_x4_short = false;
            if (r <= 1)
            {
                s.out_now = OUT_4K, s.v[IT_OUTPUT] = OUT_4K;
                md_build_pages(s);
                if (const md_item *f = row_item(IT_F4FG))
                    CHECK(f->help == (v == 3 ? MD_F5_X4_HELP[3] : WANT[r][v]), "%s at 4K, value %d", RUN[r], v);
                /* Frame gen stopped for Output 4K (F4n): that help first, whatever the value */
                s.f4fg_yield = v >= 1;
                md_build_pages(s);
                if (const md_item *f = row_item(IT_F4FG))
                    CHECK(f->help == (v >= 1 ? MD_F4FG_YIELD_HELP : WANT[r][v]), "%s, Frame gen gave way, value %d",
                          RUN[r], v);
            }
        }
#if G6_FSR4_F4
    CHECK(rows_seen == 16, "the Frame gen row in an FSR4 build (%d)", rows_seen);
#else
    CHECK(rows_seen == 0, "no Frame gen row outside FSR4 builds (%d)", rows_seen);
#endif

    /* the Mode row on the x4 layout: 40→120 (x3, fixed) in the first slot, UNLOCK picks x2 / x3 / x4 */
    {
        md_state s = f5d_state(true, false, true, 3, MODE_40_120);
        md_build_pages(s);
        const md_item *m = row_item(IT_MODE);
        CHECK(m && strcmp(m->vals[MODE_40_120], "40→120") == 0 && m->help == MD_F5_MODE_HELP, "x4: 40→120, x3 fixed");
        s.v[IT_MODE] = MODE_60_120;
        md_build_pages(s);
        m = row_item(IT_MODE);
        CHECK(m && m->help == MD_F5_X4_UNLOCK_HELP && strcmp(m->vals[MODE_60_120], MD_MODE_FG_NAMES[MODE_60_120]) == 0,
              "x4: UNLOCK - x2, x3 or x4");
        s = f5d_state(true, true, false, 2, MODE_60_120);
        md_build_pages(s);
        m = row_item(IT_MODE);
        CHECK(m && m->help == MD_MODE_FG_HELP[MODE_60_120], "x3: UNLOCK keeps F5c's help");
        for (int mode = 0; mode < 6; mode++)
            if (mode != MODE_40_120 && mode != MODE_60_120)
            {
                s = f5d_state(true, false, true, 3, mode);
                md_build_pages(s);
                m = row_item(IT_MODE);
                CHECK(m && m->help == MD_MODE_FG_HELP[mode], "x4: mode %d keeps its help", mode);
            }
    }

    /* the Output row: greyed at 1440P with "4K: x2 only" while x3 or x4 runs - whatever menu.inc's out_off says;
     * open with x2 or without Frame gen; PSSR keeps its own */
    for (int r = 0; r < 4; r++)
        for (int off = 0; off < 2; off++)
        {
            md_state s = f5d_state(r >= 1, r == 2, r == 3, r == 3 ? 3 : r == 2 ? 2 : 1, MODE_60_120);
            s.out_off = off;
            s.out_off_help = off ? MD_OUT_NOLIVE_HELP : nullptr;
            md_build_pages(s);
            const md_item *o = row_item(IT_OUTPUT);
            CHECK(o != nullptr, "the Output row");
            if (!o)
                continue;
            if (r >= 2)
                CHECK(o->greyed && o->help == MD_OUT_X34_HELP, "%s runs (out_off %d): Output greyed, 4K x2 only", RUN[r], off);
            else if (off)
                CHECK(o->greyed && o->help == MD_OUT_NOLIVE_HELP, "%s, no live output: as before", RUN[r]);
            else
                CHECK(!o->greyed && o->help == MD_OUT_HELP[OUT_1440][0], "%s: Output open at 1440P", RUN[r]);
        }
    {
        md_state s = f5d_state(true, false, true, 3, MODE_60_120);
        s.out_off = true, s.out_off_help = MD_OUT_PSSR_HELP, s.v[IT_UPSCALER] = UPS_PSSR;
        md_build_pages(s);
        const md_item *o = row_item(IT_OUTPUT);
        CHECK(o && o->greyed && o->help == MD_OUT_PSSR_HELP, "x4 with PSSR: PSSR's help");
    }

    /* every page drawn with ON X4 picked and each row selected, x4 running */
    {
        md_state s = f5d_state(true, false, true, 3, MODE_60_120);
        s.out_off = true;
        md_build_pages(s);
        for (int p = 0; p < MD_PAGES; p++)
            for (int sel = 0; sel < g_md_rcount[p]; sel++)
            {
                if (p == 3)
                    continue; /* the players' XML rows: built in menu.inc */
                md_view v = {};
                v.page = p, v.sel = sel, v.real_fps = 30, v.gen_fps = 90;
                for (int i = 0; i < g_md_rcount[p]; i++)
                    v.vals[i] = s.v[g_md_rowid[p][i]];
                md_render(g_cv, v);
            }
        CHECK(true, "rendered with ON X4");
    }
    build_main();
}

/* F5f: the Fan row (Tuning, before Save as preset, in every Tuning state), its switches (fan_switch.h: the lowest
 * threshold there wins, none = AUTO), the clamp, and the rewrite loop's plan (every 2 s while picked, 77 once back at
 * AUTO, nothing at all without a switch, a failure logged once) */
struct fan_fs
{
    const char *on[4];
};
static int fan_fs_on(const char *name, void *ctx)
{
    const fan_fs *f = (const fan_fs *)ctx;
    for (int i = 0; i < 4 && f->on[i]; i++)
        if (strcmp(f->on[i], name) == 0)
            return 1;
    return 0;
}
static void test_fan(void)
{
    /* the row: on the Tuning page, right before Save as preset, every generator / HDR mix, page within 10 rows */
    for (int gen = 0; gen < 3; gen++)
        for (int hdr = 0; hdr < 2; hdr++)
        {
            md_state s = {};
            s.render_top = 0, s.npresets = 1, s.preset_names[0] = "AUTO", s.preset_names[1] = "CUSTOM";
            s.v[IT_GEN] = gen, s.hdr = hdr != 0;
            md_build_pages(s);
            const int f = md_row_of(1, IT_FAN), sv = md_row_of(1, IT_SAVE);
            CHECK(f >= 0 && sv == f + 1, "gen %d hdr %d: Fan at %d, Save as preset at %d", gen, hdr, f, sv);
            CHECK(g_md_rcount[1] <= MD_MAX_ITEMS, "gen %d hdr %d: Tuning has %d rows", gen, hdr, g_md_rcount[1]);
            for (int p = 0; p < MD_PAGES; p++)
                CHECK(p == 1 || md_row_of(p, IT_FAN) < 0, "Fan on page %d too", p);
            for (int sel = 0; sel < g_md_rcount[1]; sel++) /* drawn, every value of the row */
                for (int val = 0; val < FAN_NVALS; val++)
                {
                    md_view v = {};
                    v.page = 1, v.sel = sel, v.real_fps = 30, v.gen_fps = 90;
                    for (int i = 0; i < g_md_rcount[1]; i++)
                        v.vals[i] = g_md_rowid[1][i] == IT_FAN ? val : s.v[g_md_rowid[1][i]];
                    md_render(g_cv, v);
                }
        }
    build_main();
    check_help(MD_IT[IT_FAN].help, "IT_FAN");
    CHECK(MD_IT[IT_FAN].nvals == FAN_NVALS, "Fan: %d values", MD_IT[IT_FAN].nvals);
    for (int i = 0; i < FAN_NVALS; i++)
        CHECK(MD_IT[IT_FAN].vals[i] && strcmp(MD_IT[IT_FAN].vals[i], k_fan_names[i]) == 0, "Fan value %d", i);
    {
        char caps[64];
        CHECK(md_text_w(MF_ROW, md_caps(MD_IT[IT_FAN].label, caps, sizeof(caps)), 0.f) <= 520.f, "Fan label width");
    }
    /* values <-> thresholds and switches */
    CHECK(fan_celsius(0) == -1 && fan_celsius(-1) == -1 && fan_celsius(FAN_NVALS) == -1, "AUTO / out of range: none");
    static const int WANT_C[FAN_NVALS] = {-1, 70, 65, 60, 55, 50};
    char b[16];
    for (int i = 1; i < FAN_NVALS; i++)
    {
        CHECK(fan_celsius(i) == WANT_C[i], "value %d: %d C", i, fan_celsius(i));
        CHECK(fan_celsius(i) > FAN_CLAMP_MIN_C && fan_celsius(i) < FAN_AUTO_C, "value %d inside the clamp, below 77", i);
        char want[16];
        snprintf(want, sizeof(want), "fan-%d", WANT_C[i]);
        CHECK(strcmp(fan_switch(b, sizeof(b), i), want) == 0, "switch %d: %s", i, b);
        CHECK(i == 1 || fan_celsius(i) < fan_celsius(i - 1), "the louder value later (%d)", i);
    }
    CHECK(fan_switch(b, sizeof(b), 0)[0] == 0, "AUTO has no switch");
    CHECK(fan_clamp(-5) == 0 && fan_clamp(150) == 100 && fan_clamp(77) == 77 && fan_clamp(0) == 0 && fan_clamp(100) == 100,
          "OnionHEN's clamp 0..100");
    {
        fan_fs none = {{nullptr}}, one = {{"fan-60", nullptr}}, two = {{"fan-70", "fan-50", nullptr}},
               odd = {{"fan-62", "fan", "fan-77", nullptr}}, other = {{"antilag", "stats", nullptr}};
        CHECK(fan_from_switches(fan_fs_on, &none) == 0, "no switch: AUTO");
        CHECK(fan_from_switches(fan_fs_on, &one) == 3, "fan-60: 60 C");
        CHECK(fan_from_switches(fan_fs_on, &two) == 5, "fan-70 and fan-50: the lower (50 C) wins");
        CHECK(fan_from_switches(fan_fs_on, &odd) == 0, "switches the row does not offer: AUTO");
        CHECK(fan_from_switches(fan_fs_on, &other) == 0, "other switches: AUTO");
        for (int i = 0; i < FAN_NVALS; i++) /* what the menu writes reads back as the same value */
        {
            fan_fs w = {{nullptr}};
            char sw[16];
            if (i)
                w.on[0] = fan_switch(sw, sizeof(sw), i);
            CHECK(fan_from_switches(fan_fs_on, &w) == i, "round trip %d", i);
        }
    }
    /* the rewrite loop */
    {
        fan_hold h;
        fan_hold_init(&h);
        int c = 0, ev = 0, writes = 0;
        for (double t = 0.0; t < 20.0; t += 1.0) /* no switch, ever: nothing written (behaviour before F5f) */
            writes += fan_plan(&h, -1, t, &c, &ev);
        CHECK(writes == 0 && h.held == -1, "no switch: never a write (%d)", writes);
        fan_hold_init(&h);
        CHECK(fan_plan(&h, 60, 100.0, &c, &ev) == 1 && c == 60 && ev == FAN_EV_START, "picked: written at once, start");
        CHECK(fan_plan(&h, 60, 101.0, &c, &ev) == 0, "not again within 2 s");
        CHECK(fan_plan(&h, 60, 102.0, &c, &ev) == 1 && c == 60 && ev == FAN_EV_NONE, "rewritten after 2 s, quietly");
        CHECK(fan_result(&h, 0) == 1 && fan_result(&h, 0) == 0, "a failure said once");
        CHECK(fan_result(&h, 1) == 0 && fan_result(&h, 0) == 1, "again after a write that worked");
        CHECK(fan_plan(&h, 50, 104.0, &c, &ev) == 1 && c == 50 && ev == FAN_EV_CHANGE && h.fail_said == 0,
              "another threshold: change, failures said anew");
        CHECK(fan_plan(&h, -1, 105.0, &c, &ev) == 0, "AUTO within 2 s: waits for the step");
        CHECK(fan_plan(&h, -1, 106.0, &c, &ev) == 1 && c == FAN_AUTO_C && ev == FAN_EV_RESTORE && h.held == -1,
              "back to AUTO: 77 C once");
        writes = 0;
        for (double t = 108.0; t < 130.0; t += 1.0)
            writes += fan_plan(&h, -1, t, &c, &ev);
        CHECK(writes == 0, "then nothing (%d writes)", writes);
        CHECK(fan_plan(&h, 150, 130.0, &c, &ev) == 1 && c == 100, "a threshold past the range is clamped");
    }
}

/* F6f (owner 12-12): the Multiplier row reads X2, greyed, while the Generator row is not FSR3 (DYNAMIC / X3 / X4 are
 * FSR3's); on FSR3 it is open. The Generator row: three values, its help by what runs */
static void gen_rows(bool fg_now, int gen, int f4s_gen, md_item out[3])
{
    md_state s = {};
    s.render_top = 0;
    s.npresets = 1;
    s.preset_names[0] = "AUTO";
    s.preset_names[1] = "CUSTOM";
    s.f4fg_now = fg_now;
    s.f4s_gen = f4s_gen;
    s.v[IT_GEN] = gen;
    s.v[IT_F4FG] = fg_now ? 1 : 0;
    s.v[IT_MODE] = MODE_60_120;
    md_build_pages(s);
    const int ids[3] = {IT_GEN, IT_FGMULT, IT_F4FG};
    for (int k = 0; k < 3; k++)
    {
        const md_item *r = row_item(ids[k]);
        out[k] = r ? *r : md_item{};
    }
}
static void test_f6f_mult(void)
{
#if G6_FSR4_F4
    check_help(MD_FGMULT_X2_HELP, "Multiplier held at X2 (not FSR3)");
#endif
    int cases = 0;
    const int gens[2] = {GEN_MOTION, GEN_FSR3};
    for (int fg = 0; fg < 2; fg++)
        for (int gi = 0; gi < 2; gi++)
        {
            const int gen = gens[gi];
            md_item r[3];
            gen_rows(fg != 0, gen, F4S_MS_WAIT, r);
#if G6_FSR4_F4
            cases++;
            const md_item &g = r[0], &m = r[1];
            CHECK(g.nvals == 3 && g.greyed == !fg, "fg %d, gen %d: Generator three values, greyed without Frame gen", fg, gen);
            CHECK(g.help == (!fg ? MD_GEN_F4_OFF_HELP : gen == GEN_FSR3 ? MD_GEN_F4_FSR3_HELP[F4S_MS_WAIT] : MD_GEN_F4_MOTION_HELP),
                  "fg %d, gen %d: Generator help", fg, gen);
            if (m.nvals > 0)
            {
                if (gen != GEN_FSR3)
                {
                    bool all = m.greyed && m.help == MD_FGMULT_X2_HELP;
                    for (int j = 0; j < m.nvals && j < MD_MAX_VALS; j++)
                        all = all && m.vals[j] && strcmp(m.vals[j], "X2") == 0;
                    CHECK(all, "fg %d: Multiplier X2, greyed, on MOTION", fg);
                }
                else
                    CHECK(!m.greyed && m.help != MD_FGMULT_X2_HELP, "fg %d: Multiplier open on FSR3", fg);
            }
#else
            (void)r;
            cases++;
#endif
        }
    CHECK(cases == 4, "%d cases", cases);
    build_main();
}

/* F6g (owner 12-12): the Frame gen row reads OFF / ON - every ON value (ON, ON X3, ON X4: the layout) shows what runs
 * now (ON X2 / X3 / X4, or ON with no generated frames now); a press turns it OFF, or ON at the layout it had */
static void test_f6g_frame_gen(void)
{
    static const char *const WANT[5] = {"ON", "ON", "ON X2", "ON X3", "ON X4"};
    const float wm = md_text_w(MF_PILL, "UNLOCK FG 120HZ", 2.f);
    for (int k = 0; k < 5; k++)
        CHECK(MD_F4FG_ON_NAMES[k] && strcmp(MD_F4FG_ON_NAMES[k], WANT[k]) == 0 &&
                  md_text_w(MF_PILL, MD_F4FG_ON_NAMES[k], 2.f) < wm,
              "Frame gen's live name %d: \"%s\"", k, MD_F4FG_ON_NAMES[k]);
    int rows_seen = 0;
    static const int MULT[4] = {0, 2, 3, 4};
    for (int mi = 0; mi < 4; mi++)
        for (int v = 0; v < 4; v++)
        {
            md_state s = f5d_state(MULT[mi] != 0, MULT[mi] == 3, MULT[mi] == 4, v, MODE_60_120);
            s.f4fg_mult = MULT[mi];
            md_build_pages(s);
            const md_item *f = row_item(IT_F4FG);
            if (!f)
                continue;
            rows_seen++;
            const char *want = v == 0 ? "OFF" : WANT[MULT[mi]];
            CHECK(f->nvals == 4 && f->vals[v] && strcmp(f->vals[v], want) == 0, "runs x%d, value %d: \"%s\" (want \"%s\")",
                  MULT[mi], v, f->vals[v] ? f->vals[v] : "(null)", want);
            CHECK(f->vals[0] && strcmp(f->vals[0], "OFF") == 0, "runs x%d, value %d: OFF stays OFF", MULT[mi], v);
            /* the help is the layout's, as before F6g (test_f5d_x4 tables it) */
            CHECK(f->help == (v == 3 ? MD_F5_X4_HELP[MULT[mi] == 4 ? 1 : 0]
                              : v == 2 ? MD_F5_X3_HELP[MULT[mi] == 3 ? 1 : 0]
                                       : MD_F4FG_HELP[v == 1 ? 1 : 0][MULT[mi] != 0 ? 1 : 0]),
                  "runs x%d, value %d: the layout's help", MULT[mi], v);
        }
#if G6_FSR4_F4
    CHECK(rows_seen == 16, "the Frame gen row in an FSR4 build (%d)", rows_seen);
#else
    CHECK(rows_seen == 0, "no Frame gen row outside FSR4 builds (%d)", rows_seen);
#endif
    /* the press: OFF from every ON; ON at the layout it had, 1 when it had none (or a value out of range) */
    for (int cur = 1; cur <= 3; cur++)
        for (int last = -1; last <= 4; last++)
            CHECK(md_f4fg_press(cur, last) == 0, "press at %d (last %d): OFF", cur, last);
    static const int BACK[6] = {1, 1, 1, 2, 3, 1}; /* last = -1 .. 4 */
    for (int last = -1; last <= 4; last++)
        CHECK(md_f4fg_press(0, last) == BACK[last + 1], "press at OFF (last %d): %d", last, md_f4fg_press(0, last));
    /* OFF -> ON -> OFF -> ON keeps the layout, as menu.inc does it (g_f4fg_last_on takes the value a press leaves) */
    int val = 3, last_on = 1;
    for (int i = 0; i < 4; i++)
    {
        if (val >= 1)
            last_on = val;
        val = md_f4fg_press(val, last_on);
        CHECK(val == (i % 2 == 0 ? 0 : 3), "press %d: %d", i, val);
    }
    /* the layout from the Multiplier row (menu.inc menu_write_switches): [f4fg 0..3][mult 0 DYNAMIC .. 3 X4], FSR3,
     * Mode not 40->120 - X4 ON X4, X3 at least ON X3, X2 plain ON, DYNAMIC leaves it; OFF stays OFF */
    static const int WANT_L[4][4] = {{0, 0, 0, 0}, {1, 1, 2, 3}, {2, 1, 2, 3}, {3, 1, 3, 3}};
    for (int f = 0; f < 4; f++)
        for (int m = 0; m < 4; m++)
        {
            CHECK(md_f4fg_layout(f, true, m, false) == WANT_L[f][m], "layout: Frame gen %d, Multiplier %d -> %d (want %d)",
                  f, m, md_f4fg_layout(f, true, m, false), WANT_L[f][m]);
            /* MOTION: the row as it is */
            CHECK(md_f4fg_layout(f, false, m, false) == f, "layout, not FSR3: Frame gen %d, Multiplier %d kept", f, m);
            /* Mode 40->120 runs on the x3 layout: X2 does not take it down; X3 / X4 raise as without it */
            CHECK(md_f4fg_layout(f, true, m, true) == (m == 1 ? f : WANT_L[f][m]), "layout, Mode 40->120: %d, %d", f, m);
        }
    CHECK(md_f4fg_layout(4, true, 3, false) == 4 && md_f4fg_layout(-1, true, 3, false) == -1,
          "layout: a value outside 0..3 left alone");
    build_main();
}

int main(void)
{
    test_f6g_frame_gen();
    test_fan();
    test_f6f_mult();
    test_f5_frame_gen();
    test_f5d_x4();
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
