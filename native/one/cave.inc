/* cave.inc (included by ps5fg.c after patches.inc) - where frame generation's code goes in the game's text padding at
 * this launch (v0.6, 2026-12-01; the rules are cave_layout.h's). Three pieces: m2inj's reghook blob (usually 0x8f6a000),
 * m3b3c's threadblob (usually 0x8f6b000) and the two world-wait counting stubs (usually 0x8f6af80). Decided once a
 * game process, when m2inj is about to hook it - after the built-in and the players' XML patches are written - so our
 * code goes around everything already there. Before v0.6 any byte in 0x8f6a000..0x8f6c000 made frame generation
 * refuse ("code cave NOT EMPTY"): game packages with VI-Patch fixes baked in (Blossy's 13.60 Pro: the Weather fix at
 * 0x8f6a400) could not use it at all. */
#include "cave_layout.h"

unsigned one_reghook_len(void);    /* part_m2inj.c */
unsigned one_threadblob_len(void); /* part_m3b3c.c */
#define CL_STUBS_LEN (VA_STUB_PSSR - VA_STUB + STUB_LEN) /* both stubs, one after the other */

static int g_cl_pid = -1, g_cl_ok = 0;
static uint8_t g_cl_pad = 0; /* the padding byte of this game process (cl_pad_byte) */
static struct cl_piece g_cl[3];
/* the Graphics settings tab's code (gfxtab.inc, V0.10 TEST 5V): a fourth piece, wanted only with its switch. It is
 * placed after ours and around them, so where ours go never depends on it; no room for it = no tab (g_gt_va 0). Its
 * usual place is clear of our pieces' usual places, of the built-in patches' code and of every VI-Patch piece.
 * GT_LEN / GT_PREF: gfxtab_build.h (the tab's copy and the text lookup's instructions, one piece). */
#include "gfxtab_build.h"
static uint32_t g_gt_va;
/* F4z: the graphics settings probe's code (gfxprobe.inc, 36 bytes): a fifth piece, placed after the tab's, around
 * all the others; no room = no probe (g_gpb_va 0) */
#include "gfxprobe_build.h"
static uint32_t g_gpb_va;
/* F4z2: the Series S settings piece (seriess.inc): a sixth, placed after the probe's, around all the others - the tab's
 * and the probe's places count only when their switches are on at this launch (on the owner's base PS5 the room left
 * beside them is 190 bytes for 181, F4z2 critique 2 M3); with no room clear of every line of the PS Patch System's
 * file, tried again clear of only the ones it writes at this launch; no room = no Series S settings (g_ss_va 0) */
#include "seriess_build.h"
static uint32_t g_ss_va;
/* F4z3: the Series X key's net (seriess.inc, 51 bytes, ssk_build.h): placed after the Series S piece, around all the
 * others, only when /data/ps5-fg-test-preset-key-x is wanted at this launch; no room = no key swap (g_ssk_va 0) */
#include "ssk_build.h"
static uint32_t g_ssk_va;

/* 1 = every piece has a place in this game process (computed once a pid); 0 = no room, or the code is not readable
 * yet (then not remembered: asked again at the next try) */
static int one_cave_compute(pid_t pid, uintptr_t base) {
    if (g_cl_pid == (int)pid)
        return g_cl_ok;
    static uint8_t area[CL_HI - CL_LO];
    if (rd(pid, base + CL_LO, area, sizeof(area)) != 0)
        return 0;
    g_cl_pid = (int)pid;
    static struct cl_range extra[CL_MAX_EXTRA];
    const char *who[CL_NKNOWN];
    const uint8_t pad = cl_pad_byte(area);
    g_cl_pad = pad;
    const int nk = cl_known_present(area, pad, extra, (int)CL_NKNOWN, who);
    int ne = nk;
    {
        static uint32_t va[CL_MAX_EXTRA], len[CL_MAX_EXTRA];
        const int nx = up_written_ranges(va, len, CL_MAX_EXTRA - ne, CL_LO, CL_HI);
        for (int i = 0; i < nx; i++)
            extra[ne].va = va[i], extra[ne].len = len[i], ne++;
    }
    /* test switch /data/ps5-fg-test-cavemove: the launch hook's usual place counts as taken, so it moves as it does
     * around a baked-in mod - the moved hook can be tried on a console without one */
    {
        struct stat st;
        if (stat("/data/ps5-fg-test-cavemove", &st) == 0 && ne < CL_MAX_EXTRA) {
            extra[ne].va = 0x8f6a000u, extra[ne].len = 0x40u, ne++;
            out("code area: TEST /data/ps5-fg-test-cavemove - the launch hook's usual place counts as taken\n");
        }
    }
    g_cl[0] = (struct cl_piece){"the launch hook (m2inj)", 0x8f6a000u, one_reghook_len(), 0};
    g_cl[1] = (struct cl_piece){"the module loader (m3b3c)", 0x8f6b000u, one_threadblob_len(), 0};
    g_cl[2] = (struct cl_piece){"the world-wait counters", VA_STUB, CL_STUBS_LEN, 0};
    /* what already uses the padding: the used runs as fwprobe reports them, named when they are a known VI-Patch piece */
    uint32_t used = 0;
    for (uint32_t i = 0; i < sizeof(area); i++)
        used += area[i] != pad;
    if (used) {
        out("code area: %u bytes of the game's code padding are already in use (other patches)\n", used);
        for (int k = 0; k < nk; k++)
            out("  %#x..%#x = %s\n", extra[k].va, extra[k].va + extra[k].len, who[k]);
    }
    /* what the PS Patch System may still write into the padding: it writes the entries switched on in its own settings
     * after this, so they are not in the area yet (user_patches.inc, up_psp_padding_ranges). Last in extra[], so that
     * when they leave no room the pieces can be placed again around fewer of them.
     * np: every such line; non: the lines of the entries it really writes at this launch (switched on in its
     * settings, up_psp_writes) - those must stay clear, or nothing is written: issue #2 (base PS5 13.42) had 17 lines
     * and no room around them, our code went under them and the game crashed at its display registration. */
    static uint32_t pva[CL_MAX_EXTRA], plen[CL_MAX_EXTRA], ova[CL_MAX_EXTRA], olen[CL_MAX_EXTRA];
    const int np = up_psp_padding_ranges(pva, plen, CL_MAX_EXTRA - ne, CL_LO, CL_HI, 0);
    const int non = up_psp_padding_ranges(ova, olen, CL_MAX_EXTRA - ne, CL_LO, CL_HI, 1);
    for (int i = 0; i < np; i++)
        extra[ne + i].va = pva[i], extra[ne + i].len = plen[i];
    if (ne + np >= CL_MAX_EXTRA)
        out("code area: the list of ranges to keep clear is full (%d) - any more are not "
            "(only bytes already there count)\n",
            CL_MAX_EXTRA);
    int bad = cl_place(area, pad, extra, ne + np, g_cl, 3);
    int psp_clear = np > 0; /* 1: clear of every line; 0 and non: clear of the switched-on ones */
    if (bad >= 0 && np) {
        psp_clear = 0;
        for (int i = 0; i < non; i++)
            extra[ne + i].va = ova[i], extra[ne + i].len = olen[i];
        bad = cl_place(area, pad, extra, ne + non, g_cl, 3);
        if (bad >= 0 && non && cl_place(area, pad, extra, ne, g_cl, 3) < 0) {
            /* only the switched-on entries are in the way: refuse - nothing is written, the game plays without frame
             * generation (before #2's fix our code went under them) */
            static char names[512];
            up_psp_on_names(names, sizeof(names), CL_LO, CL_HI);
            out("code area: NO ROOM for frame generation's code beside the PS Patch System's entries switched on with "
                "code in the game's padding (%d line(s)): %s. It writes them after frame generation's code goes in, "
                "over it, and the game would crash at its display registration. Switch them off in the PS Patch "
                "System and launch again: Field of view and the Story Mode Weather Fix are on the menu's Game "
                "patches page, and any other entry can go on its Your XML patches page instead (written before "
                "frame generation's code, which then goes around it).\n",
                non, names[0] ? names : "(names not read)");
            g_cl_ok = 0;
            return 0;
        }
        if (bad < 0 && non)
            out("code area: no room around all %d code line(s) of the PS Patch System's file in the padding: kept "
                "clear of the %d of the entries it writes at this launch (the others are switched off there)\n",
                np, non);
        else if (bad < 0)
            out("code area: no room around the %d code line(s) of the PS Patch System's file in the padding: it "
                "writes none of them at this launch (switched off in its settings), so frame generation's code may "
                "go there. Checked again at every launch.\n",
                np);
    }
    if (bad < 0 && (psp_clear || non))
        for (int i = 0; i < (psp_clear ? np : non); i++)
            out("code area: kept clear for the PS Patch System's file: %#x..%#x\n", extra[ne + i].va,
                extra[ne + i].va + extra[ne + i].len);
    if (bad >= 0) {
        out("code area: NO ROOM for frame generation's %s (%u bytes) between the other patches in the game's code "
            "padding. Turn one of them off (your XML patches page, or the mod that added it) and launch again.\n",
            g_cl[bad].name, g_cl[bad].len);
        g_cl_ok = 0;
        return 0;
    }
    for (int k = 0; k < 3; k++)
        if (g_cl[k].va != g_cl[k].pref || used)
            out("code area: %s at %#x..%#x%s\n", g_cl[k].name, g_cl[k].va, g_cl[k].va + g_cl[k].len,
                g_cl[k].va == g_cl[k].pref ? " (its usual place)" : " (moved: its usual place is taken)");
    g_cl_ok = 1;
    g_gt_va = 0;
    {
        const int n2 = ne + (psp_clear ? np : non); /* the switched-on lines stay clear for these too (#2) */
        struct cl_piece gt = {"the Graphics settings tab", GT_PREF, GT_LEN, 0};
        if (n2 + 3 <= CL_MAX_EXTRA && cl_place_one_more(area, pad, extra, n2, g_cl, 3, &gt))
            g_gt_va = gt.va;
    }
    g_gpb_va = 0;
    {
        const int n2 = ne + (psp_clear ? np : non); /* the switched-on lines stay clear for these too (#2) */
        const struct cl_piece placed[4] = {g_cl[0], g_cl[1], g_cl[2], {"the Graphics settings tab", g_gt_va, GT_LEN, g_gt_va}};
        const int npl = g_gt_va ? 4 : 3;
        struct cl_piece gp = {"the graphics settings probe", GPB_PREF, GPB_LEN, 0};
        if (n2 + npl <= CL_MAX_EXTRA && cl_place_one_more(area, pad, extra, n2, placed, npl, &gp))
            g_gpb_va = gp.va;
    }
    g_ss_va = 0;
    {
        int n2 = ne + (psp_clear ? np : non); /* the switched-on lines stay clear for these too (#2) */
        struct cl_piece placed[5] = {g_cl[0], g_cl[1], g_cl[2]};
        int npl = 3;
        if (g_gt_va && gt_wanted())
            placed[npl++] = (struct cl_piece){"the Graphics settings tab", g_gt_va, GT_LEN, g_gt_va};
        if (g_gpb_va && gpb_wanted())
            placed[npl++] = (struct cl_piece){"the graphics settings probe", g_gpb_va, GPB_LEN, g_gpb_va};
        struct cl_piece sp = {"the Series S settings", SS_PREF, SS_LEN, 0};
        if (n2 + npl <= CL_MAX_EXTRA && cl_place_one_more(area, pad, extra, n2, placed, npl, &sp))
            g_ss_va = sp.va;
        else if (psp_clear && non < np) { /* again, clear of only the lines it writes at this launch */
            for (int i = 0; i < non; i++)
                extra[ne + i].va = ova[i], extra[ne + i].len = olen[i];
            n2 = ne + non;
            sp.va = 0;
            if (n2 + npl <= CL_MAX_EXTRA && cl_place_one_more(area, pad, extra, n2, placed, npl, &sp)) {
                g_ss_va = sp.va;
                out("code area: the Series S settings at %#x, over a line of the PS Patch System's file that it does "
                    "not write at this launch (switched off there)\n", sp.va);
            }
        }
    }
    g_ssk_va = 0;
    {
        int64_t mib = 0;
        if (g_ss_va && ss_keyx_wanted(gp_model(&mib))) {
            struct cl_piece placed[6] = {g_cl[0], g_cl[1], g_cl[2]};
            int npl = 3;
            if (g_gt_va && gt_wanted())
                placed[npl++] = (struct cl_piece){"the Graphics settings tab", g_gt_va, GT_LEN, g_gt_va};
            if (g_gpb_va && gpb_wanted())
                placed[npl++] = (struct cl_piece){"the graphics settings probe", g_gpb_va, GPB_LEN, g_gpb_va};
            placed[npl++] = (struct cl_piece){"the Series S settings", g_ss_va, SS_LEN, g_ss_va};
            struct cl_piece kp = {"the Series X key's net", SSK_PREF, SSK_LEN, 0};
            /* clear of every line of the PS Patch System's file, else of the ones it writes at this launch */
            for (int pass = 0; pass < 2 && !g_ssk_va; pass++) {
                const int nl = pass ? non : np;
                if (pass && non >= np)
                    break;
                for (int i = 0; i < nl; i++)
                    extra[ne + i].va = pass ? ova[i] : pva[i], extra[ne + i].len = pass ? olen[i] : plen[i];
                kp.va = 0;
                if (ne + nl + npl <= CL_MAX_EXTRA && cl_place_one_more(area, pad, extra, ne + nl, placed, npl, &kp))
                    g_ssk_va = kp.va;
            }
        }
    }
    return 1;
}

/* part_m2inj.c / part_m3b3c.c (M2INJ_CAVE / M3B3C_CAVE): the runtime address, 0 = no room */
uintptr_t one_cave_reghook(int pid, uintptr_t base);
uintptr_t one_cave_reghook(int pid, uintptr_t base) {
    return one_cave_compute((pid_t)pid, base) ? base + g_cl[0].va : 0;
}
uintptr_t one_cave_thread(int pid, uintptr_t base);
uintptr_t one_cave_thread(int pid, uintptr_t base) {
    if (!one_cave_compute((pid_t)pid, base))
        return 0;
    /* written only now, at the world: make sure nothing landed there since the launch hook (still padding) */
    static uint8_t now[0x1000];
    const uint32_t n = g_cl[1].len < sizeof(now) ? g_cl[1].len : (uint32_t)sizeof(now);
    if (rd((pid_t)pid, base + g_cl[1].va, now, n) != 0)
        return 0;
    for (uint32_t i = 0; i < n; i++)
        if (now[i] != g_cl_pad) {
            out("code area: the module loader's place %#x is no longer empty (written since the launch hook)\n",
                g_cl[1].va);
            return 0;
        }
    return base + g_cl[1].va;
}
/* the world-wait counters (ps5fg.c wait_for_world): the first stub; the second follows at VA_STUB_PSSR - VA_STUB */
static uintptr_t one_cave_stubs(pid_t pid, uintptr_t base) {
    return one_cave_compute(pid, base) ? base + g_cl[2].va : 0;
}
