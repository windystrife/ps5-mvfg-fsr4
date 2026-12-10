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
    return gg_row_by_key(key, strlen(key));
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
    printf("gamegfx_file_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
