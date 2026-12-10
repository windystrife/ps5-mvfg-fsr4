/* Host test of the module's graphics settings reader (native/m3b3/gfxset.inc, F4z P2 / P3): a fake settings object and
 * fake bss words, one tick a "second" - the first dump, a change, the A/B record, a group, the switches.
 *   bash native/m3b3/tests/run_gfxset_test.sh */
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

/* ---- what gfxset.inc takes from the module ---- */
static std::vector<std::string> g_log;
static void flog(const char *, const char *fmt, ...)
{
    char b[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    g_log.push_back(b);
}
static bool g_probe_on = true, g_shots_on = false, g_f4v_busy = false;
static int g_shots_asked = 0;
static bool flag_on(const char *n)
{
    return !strcmp(n, "patch-gfxprobe") ? g_probe_on : !strcmp(n, "gfxset-shots") ? g_shots_on : false;
}
#define F4V_SW_ANY "/data/ps5-fg-shot"
static void sw_set(const char *p, bool on)
{
    if (!strcmp(p, F4V_SW_ANY) && on)
        g_shots_asked++;
}
static bool f4v_busy(void)
{
    return g_f4v_busy;
}
static int fake_qmp(void *addr, void **start, void **end, uint32_t *prot)
{
    *start = (void *)((uintptr_t)addr & ~(uintptr_t)0xfff);
    *end = (void *)((uintptr_t)addr + 0x100000);
    *prot = 1;
    return 0;
}
static int (*sceKernelQueryMemoryProtection)(void *, void **, void **, uint32_t *) = fake_qmp;

/* the image: its vtable, a Series S table (eboot 0xe7c7b00), the page tail from 0xe7c7e00 with the probe's two words
 * at 0xe7c7f10 (GAME_BASE so that GAME_BASE + GS_SLOT_PTR is fake.slots) and the Series S words after them */
static struct
{
    uint64_t vtable[12];
    uint8_t tab[0x300];  /* eboot 0xe7c7b00 */
    uint8_t tail[0x110]; /* 0xe7c7e00: SS_OLD (u32 x 64) */
    uint64_t slots[2];   /* 0xe7c7f10 */
    uint8_t post[0x20];  /* 0xe7c7f20: RUNS, ROWS, MASK, MGR, TAB */
} fake;
static uint8_t g_obj[4096] __attribute__((aligned(16)));
#define GAME_BASE ((uint64_t)(uintptr_t)fake.slots - 0xe7c7f10ull)

#define GS_SS_TAB_LO 0xe7c7b00u /* the fake table's place (the console's: the data padding) */
#define GS_SS_TAB_HI 0xe7c7e00u
#include "../gfxset.inc"

static int fails = 0, checks = 0;
#define CHECK(c, ...)                                                                                                  \
    do                                                                                                                 \
    {                                                                                                                  \
        checks++;                                                                                                      \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            fails++;                                                                                                   \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                                \
            printf(__VA_ARGS__);                                                                                       \
            printf("\n");                                                                                              \
        }                                                                                                              \
    } while (0)
static int count(const char *needle)
{
    int n = 0;
    for (const auto &l : g_log)
        n += strstr(l.c_str(), needle) != nullptr;
    return n;
}
static const std::string *find(const char *needle)
{
    for (const auto &l : g_log)
        if (strstr(l.c_str(), needle))
            return &l;
    return nullptr;
}
static void set_u32(const char *name, uint32_t v)
{
    for (int i = 0; i < GS_NROWS; i++)
        if (!strcmp(k_gs_rows[i].name, name))
        {
            if (k_gs_rows[i].kind == GS_BOOL)
                g_obj[k_gs_rows[i].off] = (uint8_t)v;
            else
                memcpy(g_obj + k_gs_rows[i].off, &v, 4);
            return;
        }
    printf("no row %s\n", name);
    exit(2);
}
static void tick(unsigned real_x100, int gpu_x100, int gb, int draws, uint64_t calls)
{
    char keys[160];
    snprintf(keys, sizeof(keys), " draws=%d dapx=0 prims=- papx=- gpu=%d gb=%d gfg=-", draws, gpu_x100, gb);
    if (gpu_x100 < 0)
        snprintf(keys, sizeof(keys), " draws=- dapx=- prims=- papx=- gpu=- gb=- gfg=-");
    fake.slots[1] = calls;
    gfxset_tick(keys, real_x100);
}


/* ---- F4z2: the Series S words, and the piece's work done by hand (seriess_test.c runs the real piece) ---- */
static uint8_t g_mgr[0x1000] __attribute__((aligned(16)));
static void ss_put(uint32_t va, const void *v, size_t n)
{
    memcpy((void *)(uintptr_t)(GAME_BASE + va), v, n);
}
static void mgr_set(const char *name, uint32_t v)
{
    for (int i = 0; i < SS_NROWS; i++)
        if (!strcmp(k_ss_rows[i].name, name))
        {
            if (k_ss_rows[i].type == SS_T_BOOL)
                g_mgr[k_ss_rows[i].gfx_off] = (uint8_t)v;
            else
                memcpy(g_mgr + k_ss_rows[i].gfx_off, &v, 4); /* gfxrows off: from the manager (L13) */
            return;
        }
    printf("no Series S row %s\n", name);
    exit(2);
}
/* what the piece does at a pass (THIET-KE 4.2), over g_mgr's block (manager + 0x808) */
static void piece_pass(void)
{
    uint8_t *blk = g_mgr + 0x808;
    uint32_t runs;
    uint64_t mask;
    memcpy(&runs, fake.post, 4);
    memcpy(&mask, fake.post + 8, 8);
    runs++;
    const uint64_t mgr = (uint64_t)(uintptr_t)g_mgr;
    bool prev = false;
    for (int i = 0; i < SS_NROWS; i++)
    {
        const uint8_t *p = fake.tab + i * SS_ROW_LEN;
        uint16_t off;
        uint32_t v, mx;
        memcpy(&off, p, 2), memcpy(&v, p + 4, 4), memcpy(&mx, p + 8, 4);
        const uint8_t kind = p[2], bit = p[3] & 63u, op = kind >> 1;
        const bool one = kind & 1u;
        uint32_t cur = 0;
        if (one)
            cur = blk[off];
        else
            memcpy(&cur, blk + off, 4);
        memcpy(fake.tail + 4u * bit, &cur, 4);
        bool w = false;
        if (cur <= mx && op >= 2)
            w = (op == 2 && cur > v) || (op == 3 && cur < v) || (op == 4 && cur != v) || (op == 5 && prev && cur != v);
        if (w)
        {
            if (one)
                blk[off] = (uint8_t)v;
            else
                memcpy(blk + off, &v, 4);
            mask |= 1ull << bit;
        }
        prev = w;
    }
    memcpy(fake.post, &runs, 4);
    memcpy(fake.post + 8, &mask, 8);
    memcpy(fake.post + 0x10, &mgr, 8);
}

static unsigned row_bit(const char *name)
{
    for (int i = 0; i < SS_NROWS; i++)
        if (!strcmp(k_ss_rows[i].name, name))
            return k_ss_rows[i].bit;
    printf("no Series S row %s\n", name);
    exit(2);
}

/* M7-M9: the 60 s window */
static void window_cases(void)
{
    const uint64_t vb = 1000;
    g_gw = {};
    gw_tick(0, -1, -1, -1, -1); /* the first tick only starts the count */
    g_log.clear();
    for (int sec = 0; sec < 60; sec++)
    {
        for (int f = 0; f < 40; f++) /* 40 frames a second, one of 4 vblanks every 10 s */
            gs_frame_interval(f == 0 && sec % 10 == 0 ? 4 * vb : 3 * vb, vb);
        gs_frame_interval(vb / 4, vb); /* a double call: not a frame */
        const int gb = sec < 25 ? 97 : 80;
        gw_tick(3990, 2000 + 10 * (sec % 5), gb, 7743, 695798);
    }
    const std::string *w = find("gfxset: window 60 s: ");
    CHECK(w && strstr(w->c_str(), "base 39.9 fps, 0.2 % of 2400 frames of 4+ vblanks, gpu median 20.2 ms over 25 s with "
                                  "gb >= 95, draws 7743, prims 695798"),
          "the window: %s", w ? w->c_str() : "none");
    g_log.clear();
    for (int sec = 0; sec < 60; sec++)
    {
        for (int f = 0; f < 40; f++)
            gs_frame_interval(3 * vb, vb);
        gw_tick(3996, 2000, sec < 10 ? 99 : 60, -1, -1);
    }
    w = find("gfxset: window 60 s: ");
    CHECK(w && strstr(w->c_str(), "gpu: n/a (10 s with gb >= 95), draws -, prims -"), "the window without gpu: %s",
          w ? w->c_str() : "none");
    g_log.clear();
    for (int sec = 0; sec < 60; sec++) /* loading: no real frames */
        gw_tick(0, -1, -1, -1, -1);
    CHECK(count("window 60 s") == 0, "no window line without a world");
}

static void series_s_cases(void)
{
    /* installed (the payload's two words), the start-up has not passed yet */
    g_ss = {false, false, false, 0, 0, -1, -1, -1, 0, {}, 0, false};
    memset(fake.post, 0, sizeof(fake.post));
    memset(fake.tail, 0, sizeof(fake.tail));
    CHECK(ss_table_build(fake.tab, 1, nullptr, 0, 0, 1) == 40, "level 1 table: 40 rows write");
    const uint32_t rows = SS_ROWS_MAGIC, tva = 0xe7c7b00u, key = 0xcafed00du;
    ss_put(SS_SLOT_ROWS, &rows, 4);
    ss_put(SS_SLOT_TAB, &tva, 4);
    memcpy(g_mgr + 0xea0, &key, 4);
    g_log.clear();
    for (int i = 0; i < 70; i++)
        ss_tick();
    CHECK(count("series-s: installed, table at 0xe7c7b00 (45 rows: 40 to write, 5 noted), preset key -") == 1,
          "installed line: %s", find("series-s: installed") ? find("series-s: installed")->c_str() : "none");
    CHECK(count("(0 passes)") == 1, "0 passes said once, after 60 s");
    CHECK(count("series-s: pass") == 0 && count("in effect") == 0, "nothing more before a pass");

    /* the game's block: high values, one out of range, the volumetrics parent at 1 */
    memset(g_mgr, 0, sizeof(g_mgr));
    memcpy(g_mgr + 0xea0, &key, 4);
    for (int i = 0; i < SS_NROWS; i++)
    {
        const ss_row *r = &k_ss_rows[i];
        mgr_set(r->name, r->type == SS_T_QUALITY ? 3u : r->type == SS_T_BOOL ? 1u : r->type == SS_T_FLOAT ? 0x40000000u : 8u);
    }
    mgr_set("WaterReflectionResX", 1024);
    mgr_set("WaterReflectionResY", 512);
    mgr_set("LocalShadowQuality", 4); /* outside 0..3: left alone */
    mgr_set("VolumetricsQuality", 1);
    mgr_set("WaterQuality", 4);
    piece_pass();
    g_log.clear();
    ss_tick();
    CHECK(count("series-s: pass 1: the game's own values: DirectionalShadowQuality 3, LocalShadowQuality 4") == 1,
          "pass 1: the game's values");
    int nvals = 0;
    for (const auto &l : g_log)
        if (strstr(l.c_str(), "pass 1: the game's own values"))
            nvals++;
    CHECK(nvals >= 2 && count("the game's own values (more)") == nvals - 1, "long list cut into %d lines", nvals);
    CHECK(count("(45)") == 1, "the list ends with its count");
    const std::string *w = find("series-s: pass 1: 39 of 40 written: ");
    CHECK(w != nullptr, "39 of 40 written: %s", w ? w->c_str() : (find("written") ? find("written")->c_str() : "none"));
    CHECK(find("DirectionalShadowQuality 3 -> 1 (set)") != nullptr, "the sun shadow set");
    CHECK(find("WaterReflectionResX 1024 -> 512") && find("WaterReflectionResY 512 -> 256"), "the water pair");
    CHECK(find("series-s: pass 1: 0 kept") != nullptr, "0 kept");
    CHECK(find("series-s: pass 1: 1 left alone, outside their range: LocalShadowQuality is 4 (0..3)") != nullptr,
          "left alone");
    CHECK(find("series-s: VolumetricsQuality is 1 on this console (Series S: 4) - not proven on this console, an A/B "
               "decides: VolumetricsRaymarchResolutionUnclamped") != nullptr,
          "the volumetrics parent, without VolumetricsLightingQuality (M5)");
    CHECK(count("WaterQuality is") == 0, "the water parent at 4: nothing said");
    CHECK(find("series-s: in effect 39/39 (1 outside their range, not counted)") != nullptr, "in effect: %s",
          find("in effect") ? find("in effect")->c_str() : "none");
    /* quiet while nothing changes */
    g_log.clear();
    for (int i = 0; i < 5; i++)
        ss_tick();
    CHECK(g_log.empty(), "quiet: %zu lines", g_log.size());
    /* the game puts a value back (at the manager's offset: the L13 formula) */
    mgr_set("ShadowSoftShadows", 3);
    ss_tick();
    CHECK(find("series-s: in effect 38/39 (1 outside their range, not counted) - no longer: ShadowSoftShadows is 3 "
               "(wanted at most 2). The game put its own value back") != nullptr,
          "no longer: %s", find("in effect") ? find("in effect")->c_str() : "none");
    mgr_set("DirectionalShadowQuality", 2);
    mgr_set("WaterReflectionResX", 1024);
    g_log.clear();
    ss_tick();
    CHECK(find("DirectionalShadowQuality is 2 (wanted exactly 1)") && find("WaterReflectionResX is 1024 (wanted at most "
                                                                             "512)") && find("WaterReflectionResY is"),
          "set and the pair: %s", find("in effect") ? find("in effect")->c_str() : "none");
    CHECK(find("in effect 35/39") != nullptr, "35/39");
    /* a second pass (the start-up ran again): the pass lines again */
    piece_pass();
    g_log.clear();
    ss_tick();
    CHECK(count("series-s: pass 2: the game's own values") == 0, "pass 2: no second list of values");
    const std::string *d2 = find("game values differ from pass 1");
    CHECK(d2 && strstr(d2->c_str(), "series-s: pass 2: ") && strstr(d2->c_str(), "DirectionalShadowQuality 3 -> 2"),
          "pass 2: what differs from pass 1 (M1): %s", d2 ? d2->c_str() : "none");
    CHECK(find("series-s: pass 2: 3 of 40 written: ") != nullptr, "pass 2: written from its own OLD (M4): %s",
          find("pass 2: ") ? find("pass 2: 3")->c_str() : "none");
    {
        uint32_t g = 0;
        CHECK(ss_game(row_bit("DirectionalShadowQuality"), &g) && g == 3u, "Game: still pass 1's value (M1): %u", g);
        CHECK(ss_game(row_bit("LocalShadowQuality"), &g) && g == 4u, "Game: out of range kept as is");
    }
    CHECK(find("series-s: in effect 39/39") != nullptr, "in effect again after pass 2");
    CHECK(count("so these may do nothing") == 0, "the parents said once");
    /* M1 (c): first seen at a second pass - a written row that reads back at its value is not known */
    g_ss = {false, false, false, 0, 0, -1, -1, -1, 0, {}, 0, false};
    {
        uint32_t two = 2;
        memcpy(fake.post, &two, 4);
    }
    g_log.clear();
    ss_tick();
    {
        uint32_t g = 0;
        CHECK(!ss_game(row_bit("ShadowAlphaShadowQuality"), &g), "first seen at pass 2: a written row's game value not known");
        CHECK(ss_game(row_bit("ShadowSoftShadows"), &g) && g == 3u, "a written row the game put back above: known (3)");
        CHECK(ss_game(row_bit("LocalShadowQuality"), &g) && g == 4u, "a row never written: known");
        CHECK(find("series-s: first seen at pass 2: the game's value not known") != nullptr, "said");
    }
    /* M11: a table address outside the data padding is not read */
    g_ss = {false, false, false, 0, 0, -1, -1, -1, 0, {}, 0, false};
    {
        const uint32_t bad = 0xe7c7e00u;
        ss_put(SS_SLOT_TAB, &bad, 4);
        g_log.clear();
        ss_tick();
        CHECK(find("not readable or not in the data padding") != nullptr && count("series-s: pass") == 0,
              "a table outside the padding is not used");
        ss_put(SS_SLOT_TAB, &tva, 4);
    }
    /* not installed at this launch: the words empty */
    g_ss = {false, false, false, 0, 0, -1, -1, -1, 0, {}, 0, false};
    memset(fake.post, 0, sizeof(fake.post));
    g_log.clear();
    ss_tick();
    ss_tick();
    CHECK(count("series-s: not installed at this launch") == 1 && g_log.size() == 1, "not installed");
}

int main()
{
    CHECK(GS_NROWS == 108, "108 rows");
    for (int i = 1; i < GS_NROWS; i++)
        CHECK(k_gs_rows[i].off > k_gs_rows[i - 1].off, "rows sorted by offset");
    CHECK(GS_OFF_MIN == 3124u && GS_OFF_END == 3560u, "range %u..%u", GS_OFF_MIN, GS_OFF_END);

    /* 1. the probe off: one line, then quiet */
    g_probe_on = false;
    for (int i = 0; i < 3; i++)
        tick(4000, 2500, 90, 2500, 0);
    CHECK(count("no probe") == 1, "probe off said once");
    g_probe_on = true;

    /* 2. the words still 0: quiet for 59 s, one line at 60 */
    for (int i = 0; i < 70; i++)
        tick(4000, 2500, 90, 2500, 0);
    CHECK(count("still 0 after 60 s") == 1, "zero words said once");

    /* 3. the object: a vtable in the image, defaults written */
    for (int i = 0; i < 12; i++)
        fake.vtable[i] = GAME_BASE + 0x1000000ull + 0x10u * (uint64_t)i;
    const uint64_t vt = (uint64_t)(uintptr_t)fake.vtable;
    memcpy(g_obj, &vt, 8);
    set_u32("DirectionalShadowQuality", 3);
    set_u32("VolumetricsRaymarchQuality", 2);
    set_u32("Hdr", 1);
    const float lod = 1.0f;
    for (int i = 0; i < GS_NROWS; i++)
        if (!strcmp(k_gs_rows[i].name, "LodScale"))
            memcpy(g_obj + k_gs_rows[i].off, &lod, 4);
    fake.slots[0] = (uint64_t)(uintptr_t)g_obj;
    g_log.clear();
    uint64_t calls = 100;
    tick(4000, 2500, 90, 2500, calls);
    CHECK(count("gfxset: object ") == 1, "object said");
    CHECK(count("a vtable") == 1, "vtable recognised");
    CHECK(count("gfxset: vtable +") == 12, "12 slots, %d", count("gfxset: vtable +"));
    CHECK(find("vtable +0x20 = eboot+0x1000040 (PS5: update)") != nullptr, "slot 4 as eboot+ and its PS5 name (N19)");
    CHECK(find("vtable +0x28 = eboot+0x1000050 (PS5: needs_update)") != nullptr, "slot 5's PS5 name (N19)");
    CHECK(find("vtable +0x48 = eboot+0x1000090 (PS5: set)") != nullptr, "slot 9's PS5 name (N19)");
    CHECK(count("(PC: ") == 0, "no PC slot names");
    CHECK(count("(definition default ") == 108, "108 values, %d", count("(definition default "));
    CHECK(find("gfxset: DirectionalShadowQuality = 3 (definition default ") != nullptr, "a quality value");
    CHECK(find("gfxset: LodScale = 1 (definition default") != nullptr || !find("LodScale"), "a float value");

    /* 4. 10 quiet seconds at 40 fps, gpu 25 ms; then one change; 10 s later the A/B record */
    for (int i = 0; i < 10; i++)
        tick(4000, 2500, 90, 2500, calls += 40);
    CHECK(count("apply calls +400 / 10 s") == 1, "the rate line (every frame): %s",
          find("apply calls") ? find("apply calls")->c_str() : "none");
    set_u32("DirectionalShadowQuality", 1);
    tick(4000, 2500, 90, 2500, calls += 40);
    CHECK(find("gfxset: DirectionalShadowQuality 3 -> 1 (apply calls +40 in the last second)") != nullptr, "the change");
    for (int i = 0; i < 9; i++) /* faster after it: 45 fps, gpu 19 ms */
        tick(4500, 1900, 80, 2510, calls += 45);
    CHECK(count("A/B") == 0, "no record before 10 quiet seconds");
    tick(4500, 1900, 80, 2510, calls += 45);
    const std::string *ab = find("gfxset: A/B DirectionalShadowQuality 3->1");
    CHECK(ab != nullptr, "the A/B record");
    if (ab)
    {
        printf("%s", ab->c_str());
        CHECK(strstr(ab->c_str(), "before 5 s: real 40.0 fps (25.0 ms), gpu 25.0 ms, gb 90%, draws 2500, GPU-bound"),
              "before part");
        CHECK(strstr(ab->c_str(), "after 4 s: real 45.0 fps (22.2 ms), gpu 19.0 ms, gb 80%, draws 2510, CPU/other-bound "
                                  "(frame - gpu 3.2 ms)"),
              "after part");
        CHECK(strstr(ab->c_str(), "camera still: yes"), "camera still");
    }
    CHECK(g_shots_asked == 0, "no shot without the switch");

    /* 5. a group: two changes 4 s apart, shots on; the camera moved (draws +20 %) */
    g_shots_on = true;
    tick(4500, 2100, 80, 2510, calls += 45);
    CHECK(count("a screenshot after each change ON") == 1, "shots ON said");
    for (int i = 0; i < 6; i++)
        tick(4500, 2100, 80, 2500, calls += 45);
    set_u32("VolumetricsRaymarchQuality", 0);
    tick(4500, 2100, 80, 2500, calls += 45);
    for (int i = 0; i < 3; i++)
        tick(4600, 2000, 80, 3000, calls += 46);
    set_u32("Hdr", 0);
    for (int i = 0; i < 11; i++)
        tick(4700, 2000, 80, 3000, calls += 47);
    const std::string *g = find("A/B group: VolumetricsRaymarchQuality 2->0, Hdr 1->0");
    CHECK(g != nullptr, "the group record");
    if (g)
    {
        printf("%s", g->c_str());
        CHECK(strstr(g->c_str(), "camera still: no"), "the camera moved");
    }
    CHECK(g_shots_asked == 1, "one shot asked, %d", g_shots_asked);
    CHECK(count("screenshot asked") == 1, "shot said");

    /* 6. no rstat keys: unknown parts, still a record */
    set_u32("Hdr", 1);
    for (int i = 0; i < 12; i++)
        tick(4700, -1, -1, -1, calls += 47);
    const std::string *u = find("A/B Hdr 0->1");
    CHECK(u && strstr(u->c_str(), "camera still: unknown"), "unknown camera without draws");

    /* 7. another object: said, values read again */
    static uint8_t obj2[4096];
    memcpy(obj2, g_obj, sizeof(obj2));
    fake.slots[0] = (uint64_t)(uintptr_t)obj2;
    tick(4700, 2000, 80, 3000, calls += 47);
    CHECK(count("(another one)") == 1, "another object said");

    /* 8. F4z2: the Series S settings (ss_tick; THIET-KE-F4Z2 v2 5.2, 6) */
    series_s_cases();
    window_cases();

    printf("gfxset_test: %s (%d checks, %zu log lines)\n", fails ? "FAIL" : "PASS", checks, g_log.size());
    return fails != 0;
}
