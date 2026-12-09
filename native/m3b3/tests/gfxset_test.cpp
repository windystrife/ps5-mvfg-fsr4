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

/* the image: its vtable and the probe's two words (GAME_BASE so that GAME_BASE + GS_SLOT_PTR is fake.slots) */
static struct
{
    uint64_t vtable[12];
    uint64_t slots[2];
} fake;
static uint8_t g_obj[4096] __attribute__((aligned(16)));
#define GAME_BASE ((uint64_t)(uintptr_t)fake.slots - 0xe7c7f10ull)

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
    CHECK(find("vtable +0x18 = eboot+0x1000030 (PC: update)") != nullptr, "slot 3 as eboot+ and its PC name");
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

    printf("gfxset_test: %s (%d checks, %zu log lines)\n", fails ? "FAIL" : "PASS", checks, g_log.size());
    return fails != 0;
}
