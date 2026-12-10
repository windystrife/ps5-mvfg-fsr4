/* Host test of cave.inc's rule for the PS Patch System's lines in the game's code padding (issue #2: base PS5 13.42,
 * 17 such lines, no room around them, our code went under them and the game crashed at its display registration).
 * The PS Patch System writes the entries switched on in ITS settings (/data/user/patches/xml_prospero/!_settings.xml)
 * after frame generation's code is placed, so:
 *   - room around every line of its file: kept clear of all of them;
 *   - no room around all, room around the switched-on ones: kept clear of those;
 *   - no room around the switched-on ones: nothing placed (the game plays without frame generation), names given;
 *   - none switched on: placed as before, said so.
 *   bash native/one/tests/run_cave_psp_test.sh */
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

/* what ps5fg.c gives user_patches.inc and cave.inc */
#define TITLE_ID "PPSA38500"
#define VA_EBOOT_END 0xe7c8000u
#define VA_APPLY_SLOT (0xa34c4e0u + 13u * 8u)
#define VA_APPLY_SLOT_PSSR (0xa34c440u + 13u * 8u)
#define GP_BASE 0x400000u
#define VA_STUB 0x8f6af80u
#define VA_STUB_PSSR 0x8f6afa0u
#define STUB_LEN 21u
static char g_out[1 << 16];
static void out(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void out(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    char line[2048];
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    fputs(line, stdout);
    if (strlen(g_out) + strlen(line) < sizeof(g_out))
        strcat(g_out, line);
}
static uint8_t *g_mem; /* the fake eboot image: VA 0 .. VA_EBOOT_END, its padding all 0xcc */
static int rd(pid_t pid, uintptr_t addr, void *dst, size_t n) {
    (void)pid;
    const uintptr_t b = (uintptr_t)g_mem;
    if (addr < b || addr + n > b + VA_EBOOT_END)
        return -1;
    memcpy(dst, (const void *)addr, n);
    return 0;
}
static int wr(pid_t pid, uintptr_t addr, const void *src, size_t n) {
    (void)pid, (void)addr, (void)src, (void)n;
    return -1; /* nothing is written in this test */
}
unsigned one_reghook_len(void);
unsigned one_reghook_len(void) {
    return 3877u;
}
unsigned one_threadblob_len(void);
unsigned one_threadblob_len(void) {
    return 2068u;
}

#define UP_HOST_TEST 1
static char g_dir[256], g_psp[300], g_ours[300], g_list[300], g_flag[300], g_allow[300], g_allow_res[300];
static char g_pspset[300];
#define UP_ALLOW_WEATHER g_allow
#define UP_ALLOW_RES g_allow_res
#define UP_PSP_XML g_psp
#define UP_PSP_SETTINGS g_pspset
#define UP_DIR g_ours
#define UP_LIST g_list
#define UP_FLAG_PREFIX g_flag
#pragma GCC diagnostic ignored "-Wunused-function" /* the payload's other helpers in these files */
#include "../fingerprint.h"
#include "../game_patches.h"
#include "../user_patches.inc"
static int gt_wanted(void) { return 0; } /* gfxtab.inc / gfxprobe.inc: their switches, off here (cave.inc asks, F4z2) */
static int gpb_wanted(void) { return 0; }
static int gp_model(int64_t *mib) { *mib = 12800; return 1; } /* F4z3: cave.inc asks whether the Series X key test wants its net */
static int ss_keyx_wanted(int model) { (void)model; return 0; }
#include "../cave.inc"

static int g_fail;
#define CHECK(c, ...)                                                                                                   \
    do {                                                                                                                \
        if (!(c)) {                                                                                                     \
            g_fail++;                                                                                                   \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);                                                                 \
            printf(__VA_ARGS__);                                                                                        \
            printf("\n");                                                                                               \
        }                                                                                                               \
    } while (0)

static void put(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    fputs(text, f);
    fclose(f);
}

/* one entry with one line of len 0xcc bytes at VA va (written at va + 0x400000, as the file has it) */
static void entry(char *buf, size_t cap, const char *name, uint32_t va, uint32_t len) {
    size_t n = strlen(buf);
    n += (size_t)snprintf(buf + n, cap - n,
                          "<Metadata Title=\"the game\" Name=\"%s\" AppVer=\"01.002.001\" AppElf=\"eboot.bin\">"
                          "<PatchList><Line Type=\"bytes\" Address=\"0x%08x\" Value=\"",
                          name, va + 0x400000u);
    for (uint32_t i = 0; i < len && n + 3 < cap; i++)
        buf[n++] = 'c', buf[n++] = 'c';
    buf[n] = 0;
    snprintf(buf + n, cap - n, "\"/></PatchList></Metadata>\n");
}
/* keys (tests/psp_key.py; Title "the game" and AppElf "eboot.bin" are part of them, so not psp_key's defaults):
 * filled in main from up_psp_key once the file is read, and checked against psp_key.py's values for the defaults */
static uint32_t key_of(const char *name) {
    for (int k = 0; k < up_n; k++)
        if (strcmp(up_ents[k].e.name, name) == 0)
            return up_psp_key(&up_ents[k].e);
    return 0;
}
static void settings_on(const char *const *names, int n) {
    char s[1024] = "<?xml version=\"1.0\"?>\n<Settings>\n";
    for (int i = 0; i < n; i++)
        snprintf(s + strlen(s), sizeof(s) - strlen(s), "  <Patch hash=\"%08x\" enabled=\"true\"/>\n",
                 key_of(names[i]));
    strcat(s, "</Settings>\n");
    put(g_pspset, s);
}
static int overlaps(uint32_t a, uint32_t al, uint32_t b, uint32_t bl) {
    return a < b + bl && b < a + al;
}
static int g_pid = 100;
static int run(void) {
    g_out[0] = 0;
    up_load();
    return one_cave_compute((pid_t)++g_pid, (uintptr_t)g_mem);
}
/* every piece placed (ours, and the tab / probe when they got a place) clear of [va, va + len) by the margin */
static void check_clear(uint32_t va, uint32_t len, const char *what) {
    for (int k = 0; k < 3; k++)
        CHECK(!overlaps(g_cl[k].va, g_cl[k].len, va - CL_MARGIN, len + 2 * CL_MARGIN), "%s at %#x clear of %s",
              g_cl[k].name, g_cl[k].va, what);
    if (g_gt_va)
        CHECK(!overlaps(g_gt_va, GT_LEN, va - CL_MARGIN, len + 2 * CL_MARGIN), "the tab at %#x clear of %s", g_gt_va,
              what);
    if (g_gpb_va)
        CHECK(!overlaps(g_gpb_va, GPB_LEN, va - CL_MARGIN, len + 2 * CL_MARGIN), "the probe at %#x clear of %s",
              g_gpb_va, what);
}

#define BIG_VA 0x8f69300u /* the padding's first 4 KiB */
#define BIG_LEN 0x1000u
#define MID_VA 0x8f6b000u /* the module loader's usual place */
#define MID_LEN 0x400u
#define SMALL_VA 0x8f6bf00u
#define SMALL_LEN 0x40u

int main(void) {
    g_mem = calloc(1, VA_EBOOT_END);
    memset(g_mem + CL_LO, 0xcc, CL_HI - CL_LO);
    snprintf(g_dir, sizeof(g_dir), "/tmp/cave-psp-XXXXXX");
    if (!g_mem || !mkdtemp(g_dir)) {
        printf("FAIL setup\n");
        return 1;
    }
    snprintf(g_psp, sizeof(g_psp), "%s/PPSA38500.xml", g_dir);
    snprintf(g_pspset, sizeof(g_pspset), "%s/!_settings.xml", g_dir);
    snprintf(g_ours, sizeof(g_ours), "%s/patches", g_dir);
    snprintf(g_list, sizeof(g_list), "%s/list.txt", g_dir);
    snprintf(g_flag, sizeof(g_flag), "%s/xml-", g_dir);
    snprintf(g_allow, sizeof(g_allow), "%s/allow-weather-fix", g_dir);
    snprintf(g_allow_res, sizeof(g_allow_res), "%s/allow-res", g_dir);
    static char xml[64 * 1024];
    snprintf(xml, sizeof(xml), "<Patch><TitleID><ID>PPSA38500</ID></TitleID>\n");
    entry(xml, sizeof(xml), "Big", BIG_VA, BIG_LEN);
    entry(xml, sizeof(xml), "Mid", MID_VA, MID_LEN);
    entry(xml, sizeof(xml), "Small", SMALL_VA, SMALL_LEN);
    strcat(xml, "</Patch>\n");
    put(g_psp, xml);

    /* 1. no settings file: it writes none of them - no room around all three, placed as before, and said so */
    CHECK(run() == 1, "no settings file: placed");
    CHECK(strstr(g_out, "writes none of them at this launch") != NULL, "no settings file: said so");
    CHECK(g_cl[0].va == 0x8f6a000u, "no settings file: the launch hook at its usual place (%#x)", g_cl[0].va);
    const char *mid[] = {"Mid"}, *big_mid[] = {"Big", "Mid"}, *small[] = {"Small"};

    /* 2. Mid switched on there: no room around all three, room around Mid - kept clear of Mid only */
    settings_on(mid, 1);
    CHECK(run() == 1, "Mid on: placed");
    CHECK(up_psp_set == 1, "Mid on: up_psp_set %d (1 expected)", up_psp_set);
    CHECK(strstr(g_out, "kept clear of the 1 of the entries it writes at this launch") != NULL, "Mid on: said so");
    check_clear(MID_VA, MID_LEN, "Mid (switched on)");
    CHECK(strstr(g_out, "kept clear for the PS Patch System's file: 0x8f6b000..0x8f6b400") != NULL,
          "Mid on: its range listed");

    /* 3. Big and Mid switched on: no room around them - nothing placed, both named */
    settings_on(big_mid, 2);
    CHECK(run() == 0, "Big and Mid on: refused");
    CHECK(strstr(g_out, "NO ROOM for frame generation's code beside the PS Patch System's entries switched on") !=
              NULL,
          "Big and Mid on: the refusal");
    CHECK(strstr(g_out, "\"Big\", \"Mid\"") != NULL, "Big and Mid on: both named");

    /* 4. a file whose lines all leave room (Mid and Small only), Small on: kept clear of every line */
    snprintf(xml, sizeof(xml), "<Patch><TitleID><ID>PPSA38500</ID></TitleID>\n");
    entry(xml, sizeof(xml), "Mid", MID_VA, MID_LEN);
    entry(xml, sizeof(xml), "Small", SMALL_VA, SMALL_LEN);
    strcat(xml, "</Patch>\n");
    put(g_psp, xml);
    g_out[0] = 0;
    up_load();
    settings_on(small, 1);
    CHECK(run() == 1, "room around all: placed");
    check_clear(MID_VA, MID_LEN, "Mid (switched off, room for all)");
    check_clear(SMALL_VA, SMALL_LEN, "Small");
    CHECK(strstr(g_out, "no room around") == NULL, "room around all: no 'no room' line");

    /* 5. its settings cannot be read (a directory): every entry counts as switched on - Big + Mid refuse */
    snprintf(xml, sizeof(xml), "<Patch><TitleID><ID>PPSA38500</ID></TitleID>\n");
    entry(xml, sizeof(xml), "Big", BIG_VA, BIG_LEN);
    entry(xml, sizeof(xml), "Mid", MID_VA, MID_LEN);
    strcat(xml, "</Patch>\n");
    put(g_psp, xml);
    unlink(g_pspset);
    mkdir(g_pspset, 0777);
    CHECK(run() == 0, "unreadable settings: refused");
    CHECK(up_psp_set == -2, "unreadable settings: up_psp_set %d (-2 expected)", up_psp_set);
    rmdir(g_pspset);

    char cmd[400];
    snprintf(cmd, sizeof(cmd), "rm -rf '%s'", g_dir);
    if (system(cmd) != 0)
        printf("note: could not remove %s\n", g_dir);
    free(g_mem);
    printf("%s (%d failure%s)\n", g_fail ? "FAIL" : "PASS", g_fail, g_fail == 1 ? "" : "s");
    return g_fail ? 1 : 0;
}
