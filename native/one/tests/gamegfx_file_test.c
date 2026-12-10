/* Host test of /data/ps5-fg-game-graphics.txt's reader and writer (native/one/gamegfx_file.h, F4z2 part B;
 * THIET-KE-F4Z2-SERIES-S.md v2 section 6, critique 2 n11 / n12): kittygasm's real settings.ini as it is (11 own
 * choices taken, the sun shadow LOW and small_cull_threshold refused with their reasons, the 4 [picture] keys not
 * used); CRLF, BOM, comments, sections, `default`, case, numbers in other forms; a last line with no '\n'; a key given
 * twice; a file over 32 KiB; written and read back to the same table, other keys' lines kept as they were; the file
 * write (tmp + rename) and its failure.
 *   bash native/one/tests/run_gamegfx_file_test.sh */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "../gamegfx_file.h"

static int fails = 0, checks = 0;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        checks++;                                                                                                      \
        if (!(c)) {                                                                                                    \
            fails++;                                                                                                   \
            printf("FAIL (line %d): ", __LINE__);                                                                      \
            printf(__VA_ARGS__);                                                                                       \
            printf("\n");                                                                                              \
        }                                                                                                              \
    } while (0)

static const struct ss_row *row(const char *key) {
    return gg_row_by_key_n(key, strlen(key), SS3_NROWS);
}
/* the own value of a key, or -1 */
static long long own_of(const struct ss_own *own, int n, const char *key) {
    const struct ss_row *r = row(key);
    for (int k = 0; r && k < n; k++)
        if (own[k].bit == r->bit)
            return own[k].value;
    return -1;
}
static int parse(const char *s, struct ss_own *own, char *rep, size_t rep_sz) {
    return gg_parse(s, strlen(s), own, SS_NROWS, rep, rep_sz);
}
/* the same choices, whatever their order */
static int same_table(const struct ss_own *a, int na, const struct ss_own *b, int nb) {
    if (na != nb)
        return 0;
    for (int i = 0; i < na; i++) {
        int found = 0;
        for (int j = 0; j < nb; j++)
            found |= a[i].bit == b[j].bit && a[i].value == b[j].value;
        if (!found)
            return 0;
    }
    return 1;
}

static void test_real_file(const char *path) {
    static char buf[GG_MAX_BYTES + 2];
    FILE *f = fopen(path, "rb");
    CHECK(f != NULL, "cannot open %s", path);
    if (!f)
        return;
    const size_t n = fread(buf, 1, GG_MAX_BYTES + 1, f);
    fclose(f);
    CHECK(n == 18880, "settings.ini is %zu bytes, the design's copy 18 880", n);
    struct ss_own own[SS_NROWS] = {{0, 0}};
    char rep[768];
    const int k = gg_parse(buf, n, own, SS_NROWS, rep, sizeof(rep));
    printf("real settings.ini: %s\n", rep);
    CHECK(k == 11, "the real file: %d own choices, want 11", k);
    CHECK(own_of(own, k, "particle_quality") == 0, "particle_quality = low");
    CHECK(own_of(own, k, "grass_lod") == 0x3f000000, "grass_lod = 0.5 (bits %llx)", own_of(own, k, "grass_lod"));
    CHECK(own_of(own, k, "lod_scale") == 0x3f400000, "lod_scale = 0.75");
    CHECK(own_of(own, k, "rt_dynamic_shadows") == 0, "rt_dynamic_shadows = off");
    CHECK(own_of(own, k, "shadow_soft_shadows") == 0, "shadow_soft_shadows = low");
    CHECK(own_of(own, k, "directional_shadow_quality") == -1, "directional_shadow_quality = low is not taken");
    CHECK(own_of(own, k, "small_cull_threshold") == -1, "small_cull_threshold is not taken");
    CHECK(strstr(rep, "directional_shadow_quality = low: only medium") != NULL, "the sun shadow's reason: %s", rep);
    CHECK(strstr(rep, "small_cull_threshold = 2: not offered yet") != NULL, "small_cull's reason: %s", rep);
    CHECK(strstr(rep, "6 not used") != NULL, "6 lines not used (4 [picture] + 2): %s", rep);
    CHECK(strstr(rep, "upscaler = off: not offered on a PS5") && strstr(rep, "frame_generation = off: not offered") &&
              strstr(rep, "scaling_mode = 1/1: not offered") && strstr(rep, "motion_blur = off: not offered"),
          "the 4 [picture] keys not used: %s", rep);
    CHECK(strstr(rep, "given twice") == NULL, "no key twice in the real file");
    CHECK(gg_count_own(buf, n) == 11, "gg_count_own on the real file");

    /* written and read back: the same table; the other keys' lines as they were (the [picture] ones, small_cull's) */
    static char text[GG_MAX_BYTES + 1024];
    const long w = gg_write_text(own, k, buf, n, text, sizeof(text));
    CHECK(w > 0 && (size_t)w == strlen(text), "the real file written again (%ld)", w);
    struct ss_own back[SS_NROWS];
    const int k2 = gg_parse(text, (size_t)(w > 0 ? w : 0), back, SS_NROWS, rep, sizeof(rep));
    CHECK(same_table(own, k, back, k2), "read back: %d choices (%s)", k2, rep);
    CHECK(strstr(text, "\nupscaler = off\n") && strstr(text, "\nscaling_mode = 1/1\n") &&
              strstr(text, "\nsmall_cull_threshold = 2\n"),
          "other keys' lines kept as they were");
    CHECK(strstr(text, "directional_shadow_quality") == NULL, "a refused line of an own key is not kept");
    CHECK(strstr(text, "; The compatibility layer") == NULL && strstr(text, "[picture]") == NULL,
          "comments and sections not kept");
    CHECK(strstr(text, "\nwater_reflection_res_x = default\n") != NULL, "a default line of another key is kept");
    CHECK(strstr(text, "\nlod_scale = 0.75\n") && strstr(text, "\ngrass_lod = 0.5\n"), "own lines written");
}

static void test_forms(void) {
    struct ss_own own[SS_NROWS] = {{0, 0}};
    char rep[768];
    /* BOM, CRLF, comments, a section, a trailing comment, case, spaces, numbers in other forms, default */
    const char *s = "\xef\xbb\xbfparticle_quality = low\r\n"
                    "; a comment = not a key\r\n"
                    "# another = no\r\n"
                    "[untested]\r\n"
                    "\r\n"
                    "   \t\r\n"
                    "DECAL_Quality=MEDIUM ; and a comment\r\n"
                    "\tgrass_lod\t=\t.50 # half\r\n"
                    "lod_scale = 1.0\r\n"
                    "ssro_sample_count = 02\r\n"
                    "tree_quality = default\r\n"
                    "Shadow_Long_Shadows = Off\r\n";
    int k = parse(s, own, rep, sizeof(rep));
    CHECK(k == 6, "forms: %d own (%s)", k, rep);
    CHECK(own_of(own, k, "particle_quality") == 0, "the BOM is not part of the first key");
    CHECK(own_of(own, k, "decal_quality") == 1, "case and the end-of-line comment");
    CHECK(own_of(own, k, "grass_lod") == 0x3f000000, ".50 is 0.5");
    CHECK(own_of(own, k, "lod_scale") == 0x3f800000, "1.0 is 1");
    CHECK(own_of(own, k, "ssro_sample_count") == 2, "02 is 2");
    CHECK(own_of(own, k, "shadow_long_shadows") == 0, "Off");
    CHECK(own_of(own, k, "tree_quality") == -1, "default: no choice");
    CHECK(strstr(rep, "not used") == NULL, "nothing refused: %s", rep);

    /* refused, each with its reason; the rest still taken */
    s = "water_reflection_res_x = 256\n"
        "volumetrics_quality = low\n"
        "no_such_key = 1\n"
        "this line has no equals sign\n"
        "lighting_quality = epic\n"
        "grass_lod = 0.3\n"
        "grass_lod = -1\n"
        " = low\n"
        "mirror_quality =\n"
        "directional_shadow_quality = medium\n";
    k = parse(s, own, rep, sizeof(rep));
    CHECK(k == 1 && own_of(own, k, "directional_shadow_quality") == 1, "the sun shadow's medium taken (%s)", rep);
    CHECK(strstr(rep, "water_reflection_res_x = 256: only with the Series S preset") != NULL, "the pair: %s", rep);
    CHECK(strstr(rep, "volumetrics_quality = low: not offered on a PS5") != NULL, "a note row: %s", rep);
    CHECK(strstr(rep, "no_such_key = 1: not offered on a PS5") != NULL, "an unknown key: %s", rep);
    CHECK(strstr(rep, "\"this line has no equals sign\": not a key = value line") != NULL, "no '=': %s", rep);
    CHECK(strstr(rep, "lighting_quality = epic: not one of its values") != NULL, "not a value: %s", rep);
    CHECK(strstr(rep, "grass_lod = 0.3: not one") && strstr(rep, "grass_lod = -1: not one"), "numbers: %s", rep);
    CHECK(strstr(rep, "\" = low\": not a key = value line") != NULL, "no key: %s", rep);
    CHECK(strstr(rep, "mirror_quality = : not one of its values") != NULL, "no value: %s", rep);
    CHECK(strstr(rep, "9 not used") != NULL, "9 refused: %s", rep);
}

static void test_last_line_and_twice(void) {
    struct ss_own own[SS_NROWS] = {{0, 0}};
    char rep[768];
    /* n12: a last line with no '\n' is taken; one cut in the middle of "1.5" is "1", still a choice */
    int k = parse("decal_quality = low\nlod_scale = 1", own, rep, sizeof(rep));
    CHECK(k == 2 && own_of(own, k, "lod_scale") == 0x3f800000, "a last line with no newline: %d (%s)", k, rep);
    k = parse("decal_quality = low\nlod_scale = 1.", own, rep, sizeof(rep));
    CHECK(k == 2 && own_of(own, k, "lod_scale") == 0x3f800000, "cut after the dot: %d (%s)", k, rep);
    k = parse("decal_quality = low\nlod_sc", own, rep, sizeof(rep));
    CHECK(k == 1 && strstr(rep, "\"lod_sc\": not a key = value line"), "cut in the key: %d (%s)", k, rep);
    k = parse("decal_quality = low\r", own, rep, sizeof(rep));
    CHECK(k == 1 && own_of(own, k, "decal_quality") == 0, "a last line ending in \\r: %d (%s)", k, rep);

    /* a key twice: the later line wins, said once; default later drops an earlier choice */
    k = parse("decal_quality = low\nparticle_quality = low\ndecal_quality = high\nDECAL_QUALITY = medium\n"
              "pom_quality = low\npom_quality = default\n",
              own, rep, sizeof(rep));
    CHECK(k == 2 && own_of(own, k, "decal_quality") == 1 && own_of(own, k, "pom_quality") == -1,
          "the later line wins: %d (%s)", k, rep);
    CHECK(strstr(rep, "given twice, the later line used: decal_quality, pom_quality") != NULL, "said: %s", rep);
    /* a refused later line does not take an earlier choice away */
    k = parse("decal_quality = low\ndecal_quality = epic\n", own, rep, sizeof(rep));
    CHECK(k == 1 && own_of(own, k, "decal_quality") == 0, "a refused later line: %s", rep);
}

static void test_limits(void) {
    struct ss_own own[SS_NROWS] = {{0, 0}};
    char rep[768];
    /* over 32 KiB: nothing used */
    static char big[GG_MAX_BYTES + 64];
    memset(big, ';', sizeof(big));
    memcpy(big, "decal_quality = low\n", 20);
    CHECK(gg_parse(big, GG_MAX_BYTES, own, SS_NROWS, rep, sizeof(rep)) == 1, "exactly 32 KiB is used");
    const int k = gg_parse(big, GG_MAX_BYTES + 1, own, SS_NROWS, rep, sizeof(rep));
    CHECK(k == -1 && strstr(rep, "longer than 32 KiB"), "over 32 KiB: %d (%s)", k, rep);
    CHECK(gg_count_own(big, GG_MAX_BYTES + 1) == -1, "gg_count_own over 32 KiB");
    static char text[1024];
    CHECK(gg_write_text(own, 0, big, GG_MAX_BYTES + 1, text, sizeof(text)) == -1, "an old file over 32 KiB not cut");

    /* a short report buffer: cut with "...", never past its end; no report at all */
    char small[40];
    memset(small, 'x', sizeof(small));
    const char *s = "decal_quality = low\nparticle_quality = low\npom_quality = low\nno_key = 1\n";
    CHECK(gg_parse(s, strlen(s), own, SS_NROWS, small, sizeof(small)) == 3, "a short report");
    CHECK(strlen(small) < sizeof(small) && strstr(small, "..."), "cut: \"%s\"", small);
    CHECK(gg_parse(s, strlen(s), own, SS_NROWS, NULL, 0) == 3, "no report");
    /* room for 2: the third is refused, said */
    CHECK(gg_parse(s, strlen(s), own, 2, rep, sizeof(rep)) == 2 && strstr(rep, "more own choices than room"),
          "room for 2: %s", rep);
    /* the writer: too small an output */
    CHECK(gg_write_text(own, 2, s, strlen(s), text, 60) == -1, "the writer's output too small");
    /* every manual key once at each of its choices: read back exactly */
    for (int c = 0; c < SS_MAX_CHOICES; c++) {
        struct ss_own all[SS_NROWS], back[SS_NROWS];
        int n = 0;
        for (int i = 0; i < SS_NROWS; i++)
            if (k_ss_rows[i].manual && c < k_ss_rows[i].nchoices)
                all[n].bit = k_ss_rows[i].bit, all[n].value = k_ss_rows[i].choice_val[c], n++;
        static char t2[8192];
        const long w = gg_write_text(all, n, NULL, 0, t2, sizeof(t2));
        const int nb = gg_parse(t2, (size_t)(w > 0 ? w : 0), back, SS_NROWS, rep, sizeof(rep));
        CHECK(w > 0 && same_table(all, n, back, nb), "choice %d of every row read back (%d of %d: %s)", c, nb, n, rep);
    }
    int manual = 0;
    for (int i = 0; i < SS_NROWS; i++)
        manual += k_ss_rows[i].manual;
    CHECK(manual == 40, "40 manual keys (%d)", manual);
}

static void test_write_unowned(void) {
    struct ss_own own[SS_NROWS] = {{0, 0}};
    char rep[768];
    const char *old = "; mine\r\n"
                      "[x]\r\n"
                      "decal_quality = low\r\n"
                      "upscaler = off   ; a note\r\n"
                      "  motion_blur=OFF\r\n"
                      "upscaler = fsr\r\n"
                      "garbage line\r\n"
                      "small_cull_threshold = 2";
    const int k = parse(old, own, rep, sizeof(rep));
    CHECK(k == 1, "old: %s", rep);
    own[0].bit = (uint8_t)row("pom_quality")->bit, own[0].value = 1; /* the menu changed it */
    char text[1024];
    const long w = gg_write_text(own, 1, old, strlen(old), text, sizeof(text));
    const char *want = "# Game graphics: the in-game menu's own choices (larp / kittygasm settings.ini keys; lower only)\n"
                       "pom_quality = medium\n"
                       "  motion_blur=OFF\n"
                       "upscaler = fsr\n"
                       "small_cull_threshold = 2\n";
    CHECK(w > 0 && strcmp(text, want) == 0, "written:\n%s---want:\n%s---", text, want);
}

static void test_reset_and_file(const char *dir) {
    char rep[768];
    struct ss_own own[SS_NROWS] = {{0, 0}};
    const char *old = "decal_quality = low\nupscaler = off\npom_quality = low\n";
    char text[512];
    const long w = gg_write_text(own, 0, old, strlen(old), text, sizeof(text));
    CHECK(w > 0 && strstr(text, "decal_quality") == NULL && strstr(text, "pom_quality") == NULL &&
              strstr(text, "\nupscaler = off\n"),
          "reset: own lines gone, others kept:\n%s", text);
    CHECK(parse(text, own, rep, sizeof(rep)) == 0, "reset read back: %s", rep);

    char path[256], tmp[300];
    snprintf(path, sizeof(path), "%s/ps5-fg-game-graphics.txt", dir);
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    CHECK(gg_write_file(path, old, strlen(old)) == 0, "written by rename");
    static char got[1024];
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(got, 1, sizeof(got) - 1, f) : 0;
    if (f)
        fclose(f);
    got[n] = 0;
    CHECK(strcmp(got, old) == 0, "the file holds the text");
    struct stat st;
    CHECK(stat(tmp, &st) != 0, "no .tmp left");
    /* written again over it (rename over an existing file) */
    CHECK(gg_write_file(path, text, (size_t)w) == 0, "written again");
    f = fopen(path, "rb");
    n = f ? fread(got, 1, sizeof(got) - 1, f) : 0;
    if (f)
        fclose(f);
    got[n] = 0;
    CHECK(strcmp(got, text) == 0, "the file holds the new text");
    /* the rename cannot happen (the path is a folder) and the file cannot be written in its place: -1, no .tmp */
    char dpath[256], dtmp[300];
    snprintf(dpath, sizeof(dpath), "%s/a-folder", dir);
    snprintf(dtmp, sizeof(dtmp), "%s.tmp", dpath);
    CHECK(mkdir(dpath, 0777) == 0, "mkdir");
    CHECK(gg_write_file(dpath, old, strlen(old)) == -1, "a folder in the way: not written");
    CHECK(stat(dtmp, &st) != 0, "no .tmp left after a failed rename");
    /* the .tmp cannot be made (its name is a folder): written in place, said by 1 */
    char p2[256], t2[300];
    snprintf(p2, sizeof(p2), "%s/in-place.txt", dir);
    snprintf(t2, sizeof(t2), "%s.tmp", p2);
    CHECK(mkdir(t2, 0777) == 0, "mkdir tmp");
    CHECK(gg_write_file(p2, old, strlen(old)) == 1, "no .tmp possible: written in place (1)");
    f = fopen(p2, "rb");
    n = f ? fread(got, 1, sizeof(got) - 1, f) : 0;
    if (f)
        fclose(f);
    got[n] = 0;
    CHECK(strcmp(got, old) == 0, "in place: the file holds the text");
}

/* ---- F4z3 T10 (THIET-KE-F4Z3 6 / 8.3): flags 0 is F4z2b byte for byte; the full list's reasons and tiers ---- */
static size_t slurp(const char *path, char *buf, size_t cap) {
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    const size_t n = fread(buf, 1, cap, f);
    fclose(f);
    return n;
}
static void test_v2_golden(const char *ini, const char *data) {
    static char buf[GG_MAX_BYTES + 2], want[4096], wwant[GG_MAX_BYTES], out[GG_MAX_BYTES * 2], path[512];
    const size_t n = slurp(ini, buf, sizeof(buf));
    snprintf(path, sizeof(path), "%s/seriess_v2_report.txt", data);
    const size_t rn = slurp(path, want, sizeof(want) - 1);
    want[rn] = 0;
    snprintf(path, sizeof(path), "%s/seriess_v2_written.txt", data);
    const size_t wn = slurp(path, wwant, sizeof(wwant));
    CHECK(n && rn && wn, "golden files read (%zu %zu %zu)", n, rn, wn);
    for (int ex = 0; ex < 2; ex++) {
        char rep[GG_REPORT_V2], got[GG_REPORT_V2 + 32];
        struct ss_own own[SS3_NROWS];
        const int nown = ex ? gg_parse_ex(buf, n, own, SS_NROWS, rep, sizeof(rep), 0)
                            : gg_parse(buf, n, own, SS_NROWS, rep, sizeof(rep));
        snprintf(got, sizeof(got), "%d\n%s\n", nown, rep);
        CHECK(strcmp(got, want) == 0, "flags 0 report (%s) is F4z2b's:\n got %s\nwant %s", ex ? "_ex" : "old", got,
              want);
        const long wl = ex ? gg_write_text_ex(own, nown, buf, n, out, sizeof(out), 0)
                           : gg_write_text(own, nown, buf, n, out, sizeof(out));
        CHECK(wl == (long)wn && memcmp(out, wwant, wn) == 0, "flags 0 written file (%s) is F4z2b's (%ld vs %zu)",
              ex ? "_ex" : "old", wl, wn);
    }
    CHECK(gg_count_own_ex(buf, n, 0) == gg_count_own(buf, n), "count_own_ex(0) = count_own");
}
static void test_full(const char *ini) {
    static char buf[GG_MAX_BYTES + 2];
    const size_t n = slurp(ini, buf, sizeof(buf));
    struct ss_own own[SS3_NROWS];
    static char rep[GG_REPORT_FULL];
    /* the real file with the full list */
    const int n0 = gg_parse(buf, n, own, SS_NROWS, 0, 0);
    const int nf = gg_parse_ex(buf, n, own, SS3_NROWS, rep, sizeof(rep), GG_FULL);
    printf("real settings.ini, full list: %s\n", rep);
    /* the real file gives only 17 lines a value (the rest are `default` or comments): none of them is a tier A key */
    CHECK(nf == n0 && nf == 11, "the full list takes the same 11 of the real file (%d, %d)", nf, n0);
    CHECK(strstr(rep, "the fork drives this, use its own menu: ") != 0, "fork group: %s", rep);
    CHECK(strstr(rep, "6 not used (not offered on a PS5: upscaler, frame_generation; the fork drives this, use its own menu: "
                      "scaling_mode, motion_blur; only medium is offered (LOW costs more here): directional_shadow_quality = "
                      "low; not offered yet: small_cull_threshold)") != 0,
          "grouped by reason, in the order first seen");
    CHECK(strstr(rep, "...") == 0, "the full report is not cut");
    for (int k = 0; k < nf; k++) {
        const struct ss_row *r = ss_row_by_bit(own[k].bit);
        CHECK(r && ss_row_offered(r, SS_F_FULL), "own choice of bit %d is offered with the full list", own[k].bit);
    }
    const int nu = gg_parse_ex(buf, n, own, SS3_NROWS, rep, sizeof(rep), GG_FULL | GG_UNTESTED);
    CHECK(nu == nf, "with untested: the same %d (no tier B key in the real file)", nu);
    CHECK(gg_count_own_ex(buf, n, GG_FULL) == nf, "count_own_ex(FULL)");

    /* by hand: the reasons in their order */
    const char *t = "lens_flares_screen_res_div_exponent = 4\nmax_tex_upgrades_per_frame = 40\nscaling_mode = 1/1\n"
                    "gamma = 2.2\ntexture_quality = low\ntaa = -3\nmax_tex_upgrades_per_frame_x = 1\n"
                    "vehicle_hd_count = 5\nasync_compute_enabled = off\n";
    char r0[GG_REPORT_V2];
    CHECK(gg_parse_ex(t, strlen(t), own, SS3_NROWS, r0, sizeof(r0), 0) == 0, "flags 0: nothing of the full list");
    CHECK(strstr(r0, "lens_flares_screen_res_div_exponent = 4: not offered on a PS5") != 0 &&
              strstr(r0, "gamma = 2.2: not offered on a PS5") != 0 &&
              strstr(r0, "scaling_mode = 1/1: not offered on a PS5") != 0,
          "flags 0: the old sentence for new keys and gamma: %s", r0);
    int nh = gg_parse_ex(t, strlen(t), own, SS3_NROWS, rep, sizeof(rep), GG_FULL);
    CHECK(nh == 2 && own_of(own, nh, "lens_flares_screen_res_div_exponent") == 4 &&
              own_of(own, nh, "max_tex_upgrades_per_frame") == 40,
          "full: lens flare 4 and texture upgrades 40 taken (%d)", nh);
    CHECK(strstr(rep, "the fork drives this, use its own menu: scaling_mode, taa") != 0, "fork, keys only: %s", rep);
    CHECK(strstr(rep, "the game saves this itself: gamma") != 0, "gamma");
    CHECK(strstr(rep, "untested, needs ps5-fg-test-gamegfx-untested: texture_quality") != 0, "tier B");
    CHECK(strstr(rep, "not one of its values: vehicle_hd_count = 5") != 0, "a wrong value keeps its value: %s", rep);
    CHECK(strstr(rep, "not offered on a PS5: max_tex_upgrades_per_frame_x, async_compute_enabled") != 0,
          "unknown key and a ps5 refusal share the old sentence: %s", rep);
    CHECK(strstr(rep, "7 not used (") != 0, "7 not used: %s", rep);
    nh = gg_parse_ex(t, strlen(t), own, SS3_NROWS, rep, sizeof(rep), GG_FULL | GG_UNTESTED);
    CHECK(nh == 3 && own_of(own, nh, "texture_quality") == 0, "untested: texture_quality low taken (%d)", nh);
    nh = gg_parse_ex(t, strlen(t), own, SS3_NROWS, rep, sizeof(rep), GG_UNTESTED);
    CHECK(nh == 0, "untested without full: nothing");

    /* the written file: tier lines kept when their tier is off (C5) */
    struct ss_own mine[3];
    int nm = 0;
    mine[nm].bit = row("particle_quality")->bit, mine[nm].value = 0, nm++;
    mine[nm].bit = gg_row_by_key_n("max_tex_upgrades_per_frame", 26, SS3_NROWS)->bit, mine[nm].value = 5, nm++;
    static char w1[4096], w2[4096];
    const long l1 = gg_write_text_ex(mine, nm, 0, 0, w1, sizeof(w1), GG_FULL);
    CHECK(l1 > 0 && strstr(w1, "; cheaper only)\n") != 0 && strstr(w1, "particle_quality = low\n") != 0 &&
              strstr(w1, "max_tex_upgrades_per_frame = 5\n") != 0,
          "full: header and both lines: %s", w1);
    const long l2 = gg_write_text_ex(mine, 1, w1, (size_t)l1, w2, sizeof(w2), 0);
    CHECK(l2 > 0 && strstr(w2, "; lower only)\n") != 0 && strstr(w2, "particle_quality = low\n") != 0 &&
              strstr(w2, "max_tex_upgrades_per_frame = 5\n") != 0,
          "full off: the tier A line is kept as it was: %s", w2);
    const long l3 = gg_write_text_ex(mine, 1, w1, (size_t)l1, w2, sizeof(w2), GG_FULL);
    CHECK(l3 > 0 && strstr(w2, "max_tex_upgrades_per_frame") == 0, "full on, the choice reset: its line goes");
}

int main(int argc, char **argv) {
    if (argc < 3) {
        printf("usage: gamegfx_file_test <settings.ini> <scratch folder>\n");
        return 2;
    }
    test_real_file(argv[1]);
    test_forms();
    test_last_line_and_twice();
    test_limits();
    test_write_unowned();
    test_reset_and_file(argv[2]);
    if (argc > 3)
        test_v2_golden(argv[1], argv[3]);
    test_full(argv[1]);
    printf("gamegfx_file_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
