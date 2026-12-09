/* gfxprobe.inc (included by ps5fg.c after gfxtab.inc) - F4z: the graphics settings probe, written at launch when
 * /data/ps5-fg-patch-gfxprobe is there (THIET-KE-F4Z-GFXTAB-STATBAR.md 11.1). One 6-byte jump in the renderer's
 * settings reader to 36 bytes of ours (gfxprobe_build.h); the module reads what they note. Reads only: nothing of the
 * game's settings is changed. */
#include "gfxprobe_build.h"

static int gpb_wanted(void) { return gp_on("gfxprobe"); } /* /data/ps5-fg-patch-gfxprobe */

/* with the game stopped (one_patch_game: after lightgfx, which shares the site, and after the Graphics tab) */
static void gpb_apply(pid_t pid, uintptr_t base) {
    uint8_t site[6], cur[GPB_LEN], code[GPB_LEN], hook[6];
    uint64_t slots[2] = {1, 1};
    if (rd(pid, base + GPB_SITE, site, sizeof(site)) != 0 || rd(pid, base + GPB_SLOT_PTR, slots, sizeof(slots)) != 0) {
        out("game patches: graphics settings probe: SKIPPED, the game's code cannot be read\n");
        return;
    }
    if (!one_cave_compute(pid, base) || !g_gpb_va) {
        out("game patches: graphics settings probe: SKIPPED, no room for its %u bytes in the game's code padding\n",
            GPB_LEN);
        return;
    }
    gpb_hook(hook, g_gpb_va);
    if (memcmp(site, hook, sizeof(hook)) == 0) {
        out("game patches: graphics settings probe: already in place (code at %#x)\n", g_gpb_va);
        return;
    }
    const int light = memcmp(site, GPB_SITE_LIGHT, sizeof(site)) == 0;
    if (!light && memcmp(site, GPB_SITE_ORIG, sizeof(site)) != 0) {
        out("game patches: graphics settings probe: SKIPPED: the game's bytes at %#x differ (another build or another "
            "patch)\n", GPB_SITE);
        return;
    }
    if (slots[0] | slots[1]) {
        out("game patches: graphics settings probe: SKIPPED: its two words at %#x are not empty (another mod uses "
            "them)\n", GPB_SLOT_PTR);
        return;
    }
    if (rd(pid, base + g_gpb_va, cur, GPB_LEN) != 0)
        return;
    for (uint32_t i = 0; i < GPB_LEN; i++)
        if (cur[i] != g_cl_pad) {
            out("game patches: graphics settings probe: SKIPPED, its place %#x is not empty\n", g_gpb_va);
            return;
        }
    gpb_build(code, g_gpb_va, light);
    if (up_write(pid, base + g_gpb_va, code, GPB_LEN) != 0) {
        memset(code, g_cl_pad, GPB_LEN);
        const int back = up_write(pid, base + g_gpb_va, code, GPB_LEN) == 0;
        out("game patches: graphics settings probe: FAILED to write its code%s\n",
            back ? " - put back as it was" : ", and putting it back FAILED - close the game");
        return;
    }
    if (up_write(pid, base + GPB_SITE, hook, sizeof(hook)) != 0) {
        const int back = up_write(pid, base + GPB_SITE, site, sizeof(site)) == 0;
        out("game patches: graphics settings probe: FAILED to write its jump%s\n",
            back ? " - put back as it was" : ", and putting it back FAILED - close the game");
        return;
    }
    out("game patches: graphics settings probe: applied (code at %#x..%#x, slots %#x / %#x%s) - the module notes the "
        "game's graphics settings to ps5-gfxset.txt\n", g_gpb_va, g_gpb_va + GPB_LEN, GPB_SLOT_PTR, GPB_SLOT_CNT,
        light ? ", with Lighter shadows' volumetrics read kept" : "");
}
