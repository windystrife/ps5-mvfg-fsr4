/* Host test of the F4z stats bar's layout (native/m3b3/menu_draw.h md_render_bar). Build with
 * -fsanitize=address,undefined: a cell's pieces past its arrays are an out-of-bounds index there.
 *
 * The console case (2026-12-10, F4z on the owner's base PS5): the bar switched on before the first sensor readings and
 * before rstat's first frame, so CPU / GPU / FAN / DRAW / PRIM / APU had no value. A field without a value is left out,
 * and the PERF fields around them (FRAME, REAL, GEN, RENDER, UPS, OUT) then joined one cell: 12 pieces in a cell of 8.
 * The 10th piece's width (UPS "OFF 1080p -> 1440p", 288.5 px) landed on the cell's count, and the next write went to
 * 0x318c103ac: SIGSEGV in menu_thread. This test draws the bar with every mix of fields present and absent (F5f: GPU %
 * too - three values in the GPU cell). */
#include <stdio.h>
#include <stdlib.h>

#include "../menu_draw.h"

static uint16_t g_cv[(size_t)MB_W * MB_H * 4u];
static int g_fail = 0;
static long g_checks = 0;

static void check(bool ok, const char *what, unsigned mask, int bottom)
{
    g_checks++;
    if (!ok)
    {
        if (g_fail < 20)
            printf("FAIL: %s (fields %#06x, bottom %d)\n", what, mask, bottom);
        g_fail++;
    }
}

enum
{
    B_FRAME = 1u << 0,
    B_REAL = 1u << 1,
    B_GEN0 = 1u << 2, /* GEN "0.0": the F4 numbers are fresh and frame generation is off */
    B_CPU_C = 1u << 3,
    B_CPU_PCT = 1u << 4,
    B_GPU_C = 1u << 5,
    B_GPU_MHZ = 1u << 6,
    B_FAN = 1u << 7,
    B_RENDER = 1u << 8,
    B_DRAW = 1u << 9,
    B_PRIM = 1u << 10,
    B_UPS = 1u << 11,
    B_APU = 1u << 12,
    B_OUT = 1u << 13,
    B_GPU_PCT = 1u << 14, /* F5f: GPU busy %, a second cont field under GPU */
    B_ALL = (1u << 15) - 1u
};

static md_stats_view view(unsigned m, int bottom)
{
    md_stats_view v = {};
    v.real_fps = v.total_fps = -1;
    v.cpu_c = v.gpu_c = v.cpu_pct = v.gpu_mhz = v.fan_pct = v.power_w = -1;
    v.f4 = true;
    v.fg_on = !(m & B_GEN0); /* fg on: GEN only from FRAME and REAL together */
    if (m & B_FRAME)
        v.frame_x100 = 11988;
    if (m & B_REAL)
        v.real_x100 = 3996;
    if (m & B_CPU_C)
        v.cpu_c = 66;
    if (m & B_CPU_PCT)
        v.cpu_pct = 26;
    if (m & B_GPU_C)
        v.gpu_c = 61;
    if (m & B_GPU_MHZ)
        v.gpu_mhz = 2230;
    if (m & B_FAN)
        v.fan_pct = 93; /* red: the level colour path too */
    if (m & B_RENDER)
        v.rin_w = 1920, v.rin_h = 1080;
    if (m & B_DRAW)
        v.draws = 7214, v.dapx = 6;
    if (m & B_PRIM)
        v.prims = 2354000, v.papx = 7;
    if (m & B_UPS)
        v.ups = 0, v.rout_w = 2560, v.rout_h = 1440, v.ul = 2; /* "OFF 1080p -> 1440p (NOT APPLIED)": the longest */
    if (m & B_APU)
        v.power_w = 131;
    if (m & B_OUT)
        v.hdr = 1;
    if (m & B_GPU_PCT)
        v.gpu_pct = 100; /* the widest */
    v.bottom = bottom != 0;
    return v;
}

int main()
{
    /* 1. the console's case first, by itself */
    {
        const unsigned m = B_FRAME | B_REAL | B_RENDER | B_UPS | B_OUT;
        md_stats_view v = view(m, 1);
        v.fg_on = false; /* GEN "0.0" as on the console (Frame gen off at that launch) */
        const int rows = md_render_bar(g_cv, v);
        check(rows >= 1 && rows <= 3, "the console's case (no sensors, no DRAW / PRIM / APU) draws 1-3 rows", m, 1);
    }
    /* F5f: GPU NN% alone (a cont field with no GPU label before it shows its own), and out-of-range values left out */
    {
        md_stats_view v = view(B_GPU_PCT, 0);
        check(md_render_bar(g_cv, v) == 1, "GPU % alone: one row", B_GPU_PCT, 0);
        v.gpu_pct = 101;
        check(md_render_bar(g_cv, v) == 0, "GPU % over 100: not shown", B_GPU_PCT, 0);
        v.gpu_pct = -1;
        check(md_render_bar(g_cv, v) == 0, "GPU % unknown: not shown", B_GPU_PCT, 0);
    }
    /* 2. every mix of fields, top and bottom */
    for (unsigned m = 0; m <= B_ALL; m++)
    {
        const int bottom = (int)(m & 1u) ^ (int)((m >> 7) & 1u);
        const md_stats_view v = view(m, bottom);
        const int rows = md_render_bar(g_cv, v);
        /* a bar with any value shows at least one row; the bar's tile row has room for three */
        const bool any = (m & ~(unsigned)B_GEN0) != 0 || !v.fg_on;
        check(any ? rows >= 1 : rows == 0, "rows when values are there (none when there is none)", m, bottom);
        check(rows <= 3, "at most three rows (one tile row, 42 px each)", m, bottom);
    }
    /* F5h: GEN with x4's fallback after it ("30.0 (X2/30)"), every mix again */
    for (unsigned m = 0; m <= B_ALL; m++)
    {
        const int bottom = (int)(m & 1u) ^ (int)((m >> 7) & 1u);
        md_stats_view v = view(m, bottom);
        v.f5h = true;
        const int rows = md_render_bar(g_cv, v);
        const bool any = (m & ~(unsigned)B_GEN0) != 0 || !v.fg_on;
        check(any ? rows >= 1 : rows == 0, "F5h: rows when values are there", m, bottom);
        check(rows <= 3, "F5h: at most three rows with GEN's (X2/30)", m, bottom);
    }
    if (g_fail)
    {
        printf("statbar_test: FAIL (%d of %ld checks)\n", g_fail, g_checks);
        return 1;
    }
    printf("statbar_test: PASS (%ld checks)\n", g_checks);
    return 0;
}
