/* fsr4_f4s.inc - FSR4 fork, F4s step 2 (ps5-fsr4-lite/THIET-KE-F4S-FSR31-FG.md 2.2, 3.3, 3.4, 4.1-4.4): AMD FidelityFX
 * FSR 3.1 frame interpolation (fsr3.inc, the AMD MIT port) built beside FSR4 on F4q's diet store and run DRY - its frames
 * are written into the output image but never shown - against MOTION, with GPU timestamps around the inline FG block of
 * both generators.
 *   - the timestamps (every F4 build with Frame gen; /data/ps5-fsr4-nots turns them off): four RELEASE_MEM timestamps in
 *     the worker's block - after its wait, in front of the 4K resolve, in front of the copy into P, at its end - written
 *     to one 64-byte line of the label page per block (seq % 8, label + 0x1200; FSR4's are at 0x1100..0x11FF). The
 *     worker reads a block's line 6 frames later. Without the switch below: one line a minute with MOTION's block ms.
 *     F6g: up to three more in the line's slots 4..6 (F4S_MARK_A..C, mvfg.inc), the steps of FSR3's shown block,
 *     one block in four - one more line a minute for each ("F4s: ... steps ms").
 *   - /data/ps5-fg-f4s-ms at launch: FSR3 is built on the worker right after Frame gen READY (before Output 4K's reset:
 *     the 4K gate waits for it), its own images and buffers placed inside the allocator's blocks held already (rung 1 of
 *     2.2: never a new block from the kernel), then measured once Frame gen has run 20 s without a stop, and again after
 *     each game reset: 60 warm-up + 300 active blocks each of MOTION, FSR3, FSR3 without optical flow, MOTION again. In
 *     FSR3's windows the present gets gens 0 (real frames only). At the last active FSR3 block Frame gen is held (bit 16
 *     of g_f4q_fg_hold) while the writer thread saves that block's generated frame and P (the real frame after it) to
 *     /data/ps5-fg-compare/<stamp>-f4s/.
 *   - /data/ps5-fg-f4s-off: FSR3 is never built. /data/ps5-fg-f4s-building is there only while FSR3 is being built: a
 *     launch that finds it (the last build did not finish) builds nothing and takes the Generator flag back to MOTION.
 *   - step 4 (design 4.3, 4.4; run A2 12-06: FSR3 1.45 / 2.45 ms against MOTION's 4.19 / 5.46 - GO at both outputs):
 *     the Generator row (main page) MOTION / FSR3, its flag /data/ps5-fg-fsr3. FSR3 is built once a session on the
 *     worker when the row picks it (at launch with the flag there: at once after Frame gen READY, Output 4K waiting for
 *     it) and then SHOWN - one generated frame a real one, as MOTION. Back to MOTION at once when the row says so, or
 *     whenever FSR3 cannot run a block (no build, g_fg_copy). The measure above stays, behind its switch only.
 *   - the freeze capture is also the frame gen set of the diet store (the menu's Capture frame gen set: the classic set
 *     wants display buffers from the kernel that the diet store's layout does not leave): the next generated frame
 *     shown, of either generator, and P after it -> /data/ps5-fg-compare/<stamp>-fgfz-<gen>/.
 * Included by loop_label_inline.inc after fsr4_f4k.inc. Everything here runs on the frame worker unless said otherwise. */

#if G6_FSR4_FG

#define F4S_FLAG_MS "/data/ps5-fg-f4s-ms"
#define F4S_FLAG_OFF "/data/ps5-fg-f4s-off"
#define F4S_BUILDING "/data/ps5-fg-f4s-building"
#define F4S_DRYRUN "/data/ps5-fg-f4s-dryrun" /* there while an FSR3 window of the measure runs (a crash there: no FSR3 next) */
#define F4S_FSR3_FLAG "/data/ps5-fg-fsr3" /* the Generator flag of the builds without FSR4 */
#define F4S_LOGW "/data/ps5-framegen-logs/ps5-worker.txt"
#define F4S_KFREE_NEED (24ull << 20) /* the kernel's free memory a build wants (the driver, while it makes pipelines) */

/* one line into the F4 log and, prefixed, into ps5-worker.txt */
static void f4s_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void f4s_log(const char *fmt, ...)
{
    char s[1000];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof(s), fmt, ap);
    va_end(ap);
    F4L("%s", s);
    flog(F4S_LOGW, "fsr4 %s", s);
}
static double f4s_mib(uint64_t v)
{
    return (double)v / 1048576.0;
}

/* ================================================================ the switches, FSR3's build */
static struct
{
    bool ms;              /* F4S_FLAG_MS at launch (and the last build finished) */
    bool want0;           /* step 4: the Generator row was FSR3 at launch - built at once, Output 4K waits for it */
    bool live;            /* step 4: the last block with a generated frame asked was FSR3's, shown (the "live:" lines) */
    bool off;             /* F4S_FLAG_OFF */
    bool crashed;         /* F4S_BUILDING was there at launch */
    int build;            /* 0 still to come, 1 built and placed, -1 unavailable (failed / placed NO), -2 not this session */
    bool started;         /* f4s_start has read the switches (atomic): f4s_poll does nothing before - run A 12-06 built
                           * FSR3 from a poll that came first (build 0 by default) and f4s_start took its marker for a crash */
    uint32_t resets_seen; /* g_ul_resets_done, as f4s_poll last saw it */
    bool reset_any;       /* a game reset since the launch */
    uint64_t reset_seq;   /* g_flip_seq when the last one was seen */
    uint64_t t_first;     /* the first poll that waited to build */
    bool gate_gave_up;    /* the 4K gate no longer waits for the build (60 s) */
    char wait_said[120];
    bool said_build;
    size_t arena0;
    /* the placement */
    uint32_t type, blocks0, ntypes;
    uint64_t kfree0, unused0;
} g_f4s = {};

/* step 4: the Generator row picks FSR3 (the menu's value, menu.inc: the row's press or the flag read at launch) */
static bool f4s_want(void)
{
    return g_ival[IT_GEN] == GEN_FSR3;
}
/* the Generator row's help (menu.inc menu_refresh -> md_state.f4s_gen): FSR3's state this session, F4S_MS_* */
static volatile int g_f4s_menu = F4S_MS_NONE;
static int f4s_menu_state(void)
{
    return __atomic_load_n(&g_f4s_menu, __ATOMIC_ACQUIRE);
}

#if G6_FSR3
/* the kernel's free direct memory (f4fg_free's sum) and the allocator's blocks (vmaGetHeapBudgets) */
static void f4s_kernel_blocks(uint64_t *kfree, uint32_t *blocks)
{
    uint64_t big = 0;
    *kfree = 0;
    f4fg_free(&big, kfree);
    VmaBudget bud[VK_MAX_MEMORY_HEAPS] = {};
    vmaGetHeapBudgets(g_f4.va, bud);
    *blocks = 0;
    for (uint32_t i = 0; i < VK_MAX_MEMORY_HEAPS; i++)
        *blocks += bud[i].statistics.blockCount;
}
static uint64_t f4s_pool_free(VmaPool p)
{
    if (p == VK_NULL_HANDLE)
        return 0;
    VmaDetailedStatistics st = {};
    vmaCalculatePoolStatistics(g_f4.va, p, &st);
    return st.statistics.blockBytes > st.statistics.allocationBytes ? st.statistics.blockBytes - st.statistics.allocationBytes
                                                                    : 0;
}
/* the unused bytes of the allocator's own (default) blocks, per memory type: vmaCalculateStatistics' blocks less
 * their allocations, less the free part of FSR4's pool and the Frame gen pool on their type */
static uint32_t f4s_default_unused(uint64_t unused[VK_MAX_MEMORY_TYPES])
{
    VmaTotalStatistics ts = {};
    vmaCalculateStatistics(g_f4.va, &ts);
    const VkPhysicalDeviceMemoryProperties *mp = nullptr;
    vmaGetMemoryProperties(g_f4.va, &mp);
    const uint32_t n = mp ? mp->memoryTypeCount : 0u;
    VmaAllocationCreateInfo aci = {};
    aci.usage = VMA_MEMORY_USAGE_CPU_TO_GPU; /* the pools' type (f4_defer, f4fg_build) */
    uint32_t pt = ~0u;
    if (vmaFindMemoryTypeIndex(g_f4.va, ~0u, &aci, &pt) != VK_SUCCESS)
        pt = ~0u;
    const uint64_t pf = f4s_pool_free(g_f4.pool) + f4s_pool_free(g_f4fg_pool);
    for (uint32_t t = 0; t < VK_MAX_MEMORY_TYPES; t++)
    {
        const VmaStatistics &s = ts.memoryType[t].statistics;
        uint64_t u = s.blockBytes > s.allocationBytes ? s.blockBytes - s.allocationBytes : 0;
        if (t == pt)
            u = u > pf ? u - pf : 0;
        unused[t] = t < n ? u : 0;
    }
    return n;
}
/* fsr3_init, its pipelines made: the build line, then the memory type with the most unused room in the blocks held */
static bool f4s_place_before(void)
{
    size_t a_size = 0, a_used = 0, a_live = 0, a_peak = 0;
    unsigned long long a_allocs = 0, a_full = 0;
    lsfg_heap_arena_stats(&a_size, &a_used, &a_live, &a_peak, &a_allocs, &a_full);
    /* every build's passes, + F5d's FSR3_X4 ones on the x4 store (0 elsewhere: the count is F5c's there) */
    const int npipes = FSR3_PASSES_BASE - (g_fsr3_snap_ok ? 0 : 1) + (int)g_fsr3_x4_pipes;
    f4s_log("F4s: FSR3 FG beside FSR4: field %ux%u (MOTION's level 1), %d pipelines ok%s (%llu ms), arena %zu -> %zu of %zu "
            "KiB\n",
            FSR3_MW, FSR3_MH, npipes,
            g_fsr3_snap_ok ? "" : " (the early-snapshot pass 17 FAILED: FSR3 reads the game's live images)",
            (unsigned long long)g_fsr3_pipes_ms, g_f4s.arena0 >> 10, a_used >> 10, a_size >> 10);
    g_f4s.said_build = true;
    uint64_t unused[VK_MAX_MEMORY_TYPES] = {};
    g_f4s.ntypes = f4s_default_unused(unused);
    /* one type for all of them: two of FSR3's buffers are mapped (CPU_TO_GPU needs HOST_VISIBLE) */
    const VkPhysicalDeviceMemoryProperties *mp = nullptr;
    vmaGetMemoryProperties(g_f4.va, &mp);
    uint32_t best = ~0u;
    for (uint32_t t = 0; t < g_f4s.ntypes && mp; t++)
        if (unused[t] > 0 && (mp->memoryTypes[t].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) &&
            (best == ~0u || unused[t] > unused[best]))
            best = t;
    f4s_kernel_blocks(&g_f4s.kfree0, &g_f4s.blocks0);
    if (best == ~0u)
    {
        f4s_log("F4s: FSR3 extras: placed in the module's own blocks: NO (no host-visible memory type has unused room in "
                "them, %u types; kernel free %.1f MiB, blocks %u) - FSR3 unavailable, MOTION stays\n",
                g_f4s.ntypes, f4s_mib(g_f4s.kfree0), g_f4s.blocks0);
        return false;
    }
    g_f4s.type = best;
    g_f4s.unused0 = unused[best];
    g_fsr3_place_type = best;
    g_fsr3_nmade = 0;
    g_fsr3_made_bytes = g_fsr3_made_dm_bytes = 0;
    return true;
}
/* fsr3_init, its images and buffers made (or refused): YES only when every one is there, the kernel's free memory has
 * not gone down and the allocator still has the same blocks; else fsr3_init gives everything back (fsr3_drop) */
static bool f4s_place_after(bool made)
{
    uint64_t k1 = 0;
    uint32_t b1 = 0;
    f4s_kernel_blocks(&k1, &b1);
    uint64_t unused[VK_MAX_MEMORY_TYPES] = {};
    (void)f4s_default_unused(unused);
    const uint64_t u1 = g_f4s.type < VK_MAX_MEMORY_TYPES ? unused[g_f4s.type] : 0;
    const uint64_t all = g_fsr3_made_bytes, dm = g_fsr3_made_dm_bytes;
    const bool placed = made && k1 >= g_f4s.kfree0 && b1 == g_f4s.blocks0;
    char why[160];
    if (!made)
        snprintf(why, sizeof(why), "%d image(s) / buffer(s) did not fit in the blocks, %d made", g_fsr3_nrefused, g_fsr3_nmade);
    else if (b1 != g_f4s.blocks0)
        snprintf(why, sizeof(why), "the allocator took a new block");
    else
        snprintf(why, sizeof(why), "the kernel's free memory went down %.1f MiB", f4s_mib(g_f4s.kfree0 - k1));
    if (placed)
        f4s_log("F4s: FSR3 extras %.1f MiB (dm 3 x %ux%u %.1f, optical flow %.1f) placed in the module's own blocks: YES "
                "(type %u, %.1f -> %.1f MiB unused; kernel free %.1f -> %.1f, blocks %u -> %u)\n",
                f4s_mib(all), FSR3_MW, FSR3_MH, f4s_mib(dm), f4s_mib(all - dm), g_f4s.type, f4s_mib(g_f4s.unused0),
                f4s_mib(u1), f4s_mib(g_f4s.kfree0), f4s_mib(k1), g_f4s.blocks0, b1);
    else
        f4s_log("F4s: FSR3 extras %.1f MiB (dm 3 x %ux%u %.1f, optical flow %.1f) placed in the module's own blocks: NO (%s; "
                "type %u, %.1f -> %.1f MiB unused; kernel free %.1f -> %.1f, blocks %u -> %u) - FSR3 unavailable, MOTION "
                "stays\n",
                f4s_mib(all), FSR3_MW, FSR3_MH, f4s_mib(dm), f4s_mib(all - dm), why, g_f4s.type, f4s_mib(g_f4s.unused0),
                f4s_mib(u1), f4s_mib(g_f4s.kfree0), f4s_mib(k1), g_f4s.blocks0, b1);
    return placed;
}
/* FSR3's build, once a session, on the worker (Frame gen pauses meanwhile: no block is recorded) */
static void f4s_build(void)
{
    g_f4s.build = -1;
    f4s_log("F4s: building FSR3 beside FSR4 on the frame worker (Frame gen pauses for it; " F4S_BUILDING
            " until it is done)\n");
    if (mkdir(F4S_BUILDING, 0777) != 0)
    {
        struct stat st;
        if (stat(F4S_BUILDING, &st) != 0)
        {
            f4s_log("F4s: could not make " F4S_BUILDING " (errno %d) - FSR3 is not built without its crash guard\n", errno);
            return;
        }
    }
    size_t a_size = 0, a_live = 0, a_peak = 0;
    unsigned long long a_allocs = 0, a_full = 0;
    lsfg_heap_arena_stats(&a_size, &g_f4s.arena0, &a_live, &a_peak, &a_allocs, &a_full);
    const uint64_t k0 = f4q_kfree();
    g_f4s.said_build = false;
    const uint64_t t0 = tsc();
    lsfg_heap_scope(1); /* the compiler's small blocks from our own arena, not the game's heap (heap.cpp) */
    fsr3_init(g_fsr3_dev, g_fsr3_alloc);
    lsfg_heap_scope(-1);
    const uint64_t ms = TSC_NS(t0, tsc()) / 1000000ull;
    if (rmdir(F4S_BUILDING) != 0)
        (void)unlink(F4S_BUILDING);
    if (!g_f4s.said_build)
        f4s_log("F4s: FSR3 FG beside FSR4: not built (ps5-worker.txt: the fsr3: lines) - FSR3 unavailable, MOTION stays\n");
    g_f4s.build = g_fsr3_fi_ready ? 1 : -1;
    f4s_log("F4s: FSR3 %s (%llu ms in all; kernel free %.1f -> %.1f MiB)\n",
            g_f4s.build == 1 ? (g_f4s.ms ? "READY - shown while the Generator row is FSR3; the measure runs it dry in its "
                                           "windows"
                                         : "READY - shown while the Generator row is FSR3")
                             : "unavailable - MOTION stays",
            (unsigned long long)ms, f4s_mib(k0), f4s_mib(f4q_kfree()));
}
#else
static bool f4s_place_before(void)
{
    return false;
}
static bool f4s_place_after(bool)
{
    return false;
}
#endif /* G6_FSR3 */

static void f4s_sched_reset(void);
/* module start (f4_defer), after Frame gen READY */
static void f4s_start(void)
{
    struct stat st;
    g_f4s.crashed = stat(F4S_BUILDING, &st) == 0;
    if (g_f4s.crashed)
    {
        if (rmdir(F4S_BUILDING) != 0)
            (void)unlink(F4S_BUILDING);
        sw_set(F4S_FSR3_FLAG, false);
        f4s_log("F4s: FSR3 build did not finish last session - Generator back to MOTION\n");
    }
    if (stat(F4S_DRYRUN, &st) == 0)
    {
        /* the last session stopped inside an FSR3 window (a crash, a hang, or the game closed there): not again */
        if (rmdir(F4S_DRYRUN) != 0)
            (void)unlink(F4S_DRYRUN);
        g_f4s.crashed = true;
        f4s_log("F4s: the last session stopped inside an FSR3 dry window - no FSR3 this session (MOTION's timestamps "
                "only); it comes back the session after\n");
    }
    g_f4s.off = sw_on(F4S_FLAG_OFF);
    g_f4s.ms = sw_on(F4S_FLAG_MS) && !g_f4s.crashed;
    if (g_f4s.crashed && f4s_want())
    {
        /* the menu read the flag before it was taken away: the row shows MOTION now (the switch is gone already) */
        g_ival[IT_GEN] = GEN_MOTION;
        __atomic_add_fetch(&g_menu_change, 1u, __ATOMIC_RELEASE);
    }
    g_f4s.want0 = f4s_want();
    g_f4s.resets_seen = __atomic_load_n(&g_ul_resets_done, __ATOMIC_ACQUIRE);
    const bool fg = __atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE);
    const char *why = !G6_FSR3       ? "no FSR3 in this build (G6_FSR3=0)"
                      : g_f4s.off     ? F4S_FLAG_OFF " is there"
                      : g_f4s.crashed ? "the last build did not finish"
                      : !fg           ? "Frame gen was not built"
                      : !g_f4q_diet   ? "not on the diet store (F4n's layout)"
                                      : nullptr;
    g_f4s.build = why ? -2 : 0;
    __atomic_store_n(&g_f4s_menu, why ? (f4s_want() ? F4S_MS_OFF : F4S_MS_NONE) : (f4s_want() ? F4S_MS_WAIT : F4S_MS_NONE),
                     __ATOMIC_RELEASE);
    __atomic_store_n(&g_f4s.started, true, __ATOMIC_RELEASE); /* the worker's f4s_poll may build from now on */
    if (!why)
        f4s_log("F4s: FSR3 %s; GPU timestamps around the FG block (label + 0x1200)%s\n",
                g_f4s.want0 ? "(the Generator row is FSR3) is built on the worker now that Frame gen is READY - Output 4K "
                              "waits for it - and shown"
                : g_f4s.ms ? "is built on the worker now that Frame gen is READY (" F4S_FLAG_MS "; Output 4K waits for it)"
                           : "is built when the Generator row picks it (at Output 1440P: at 4K the kernel has no room)",
                g_f4s.ms ? "; " F4S_FLAG_MS ": measured dry against MOTION after 20 s of Frame gen, and again after each "
                           "game reset"
                         : "");
    else
        f4s_log("F4s: GPU timestamps around the FG block (label + 0x1200%s); FSR3 not built this session: %s%s\n",
                __atomic_load_n(&g_f4_nots, __ATOMIC_ACQUIRE) ? ", off now: " F4_FLAG_NOTS : "", why,
                g_f4s.ms ? " - the measure runs MOTION's windows only" : "");
}
/* twice a second (f4_poll), before the 4K gate */
static void f4s_poll(void)
{
    const uint32_t rs = __atomic_load_n(&g_ul_resets_done, __ATOMIC_ACQUIRE);
    if (rs != g_f4s.resets_seen)
    {
        g_f4s.resets_seen = rs;
        g_f4s.reset_any = true;
        g_f4s.reset_seq = __atomic_load_n(&g_flip_seq, __ATOMIC_ACQUIRE);
        f4s_sched_reset();
    }
#if G6_FSR3
    if (!__atomic_load_n(&g_f4s.started, __ATOMIC_ACQUIRE))
        return;
    if (g_f4s.build == 1)
    {
        /* F6e: the car bumper fix's and #145's opt-outs here too (fsr3_poll returns at once in this build) */
        fsr3_poll_fillfix();
        fsr3_poll_5s();
    }
    const bool want = f4s_want();
    if (g_f4s.build != 0 || (!g_f4s.ms && !want))
    {
        /* the Generator row's help */
        const int st = !want ? F4S_MS_NONE
                       : g_f4s.build == 1 && g_fsr3_fi_ready ? F4S_MS_LIVE
                       : g_f4s.build == -2                  ? F4S_MS_OFF
                       : g_f4s.build == 0                   ? F4S_MS_WAIT
                                                            : F4S_MS_FAILED;
        __atomic_store_n(&g_f4s_menu, st, __ATOMIC_RELEASE);
        return;
    }
    const uint64_t now = tsc();
    if (g_f4s.t_first == 0)
        g_f4s.t_first = now;
    if (!g_f4s.gate_gave_up && TSC_NS(g_f4s.t_first, now) > 60000000000ull)
    {
        g_f4s.gate_gave_up = true;
        f4s_log("F4s: the FSR3 build still waits after 60 s - Output 4K no longer waits for it\n");
    }
    char why[120] = "";
    const uint64_t since = __atomic_load_n(&g_flip_seq, __ATOMIC_ACQUIRE) - g_f4s.reset_seq;
    if (!__atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE) || !g_fg_ready)
        snprintf(why, sizeof(why), "Frame gen is not running");
    else if (g_f4.phase == F4P_BUILDING)
        snprintf(why, sizeof(why), "an FSR4 chain is being built");
    else if (__atomic_load_n(&g_f4q_fg_hold, __ATOMIC_ACQUIRE) != 0u)
        snprintf(why, sizeof(why), "Frame gen is held (%#x: a reset, the odd shape or a capture)",
                 __atomic_load_n(&g_f4q_fg_hold, __ATOMIC_ACQUIRE));
    else if (g_f4s.reset_any && since < 120u)
        snprintf(why, sizeof(why), "%llu of 120 real frames since the game's last reset", (unsigned long long)since);
    bool short_k = false;
    if (!why[0])
    {
        const uint64_t k = f4q_kfree();
        short_k = k < F4S_KFREE_NEED;
        if (short_k)
            snprintf(why, sizeof(why), "the kernel has %.1f MiB free, %.0f wanted (at Output 1440P it has more)",
                     f4s_mib(k), f4s_mib(F4S_KFREE_NEED));
    }
    __atomic_store_n(&g_f4s_menu, !want ? F4S_MS_NONE : short_k ? F4S_MS_WAIT4K : F4S_MS_WAIT, __ATOMIC_RELEASE);
    if (why[0])
    {
        /* the reason once each time it changes (numbers left out of the comparison) */
        if (strncmp(why, g_f4s.wait_said, 12) != 0)
        {
            snprintf(g_f4s.wait_said, sizeof(g_f4s.wait_said), "%s", why);
            f4s_log("F4s: the FSR3 build waits: %s\n", why);
        }
        return;
    }
    f4s_build();
    const int st = !f4s_want() ? F4S_MS_NONE : g_f4s.build == 1 ? F4S_MS_LIVE : F4S_MS_FAILED;
    __atomic_store_n(&g_f4s_menu, st, __ATOMIC_RELEASE);
#endif
}
static bool f4s_holds_4k(void)
{
    if (!G6_FSR3)
        return false;
    /* f4_defer reaches f4s_start a moment after Frame gen READY, and the worker polls in between: hold the gate there too
     * when the switch or the Generator flag is on (run A 12-06 opened it before f4s_start) */
    if (!__atomic_load_n(&g_f4s.started, __ATOMIC_ACQUIRE))
        return sw_on(F4S_FLAG_MS) || sw_on(F4S_FSR3_FLAG);
    /* design 4.4, Keep after restart: FSR3 picked at launch is built before the 4K reset (the kernel keeps 84 at 1440P,
     * ~8.6 at 4K) - not for a pick made later in the session (then: "pick it at Output 1440P once, or restart") */
    return (g_f4s.ms || g_f4s.want0) && g_f4s.build == 0 && !g_f4s.gate_gave_up;
}

/* ================================================================ the timestamps */
#define F4S_TS_BASE 0x1200u  /* the label page (16 KiB): 0x1200.. 8 lines of 64 bytes */
#define F4S_TS_RING 8u
#define F4S_TS_ROOM 64u      /* the words kept free in the block for the packets (F6g: up to seven, 8 words each) */
#define F4S_WAIT_WORDS 9u    /* ps5vk_ps5_build_inline: the WAIT_REG_MEM in front of the recorded words */
#define F4S_END_WORDS 16u    /* and its two RELEASE_MEM (PS5VK_STREAM_END_WORDS) after them */
#define F4S_LAG 6u           /* a block's line is read this many frames after it was built */
#define F4S_HDR_WAIT 0xc0079300u
static inline volatile uint64_t *f4s_ts(uint64_t seq, uint32_t which)
{
    return (volatile uint64_t *)((volatile uint8_t *)g_label + F4S_TS_BASE + (uint32_t)(seq % F4S_TS_RING) * 64u +
                                 which * 8u);
}
enum
{
    F4S_GEN_MOTION = 0,
    F4S_GEN_FSR3 = 1,      /* the measure's FSR3 window: dry */
    F4S_GEN_FSR3_NOOF = 2, /* the measure's FSR3 window without optical flow: dry */
    F4S_GEN_FSR3_LIVE = 3  /* step 4: the Generator row's FSR3, shown */
};
/* what the worker knows of each block whose stamps are on the page */
struct f4s_blk
{
    uint64_t seq;
    uint32_t words;
    int8_t gen; /* F4S_GEN_*; -1: no block with stamps */
    int8_t win; /* the measure window it counts for; -1: none */
    bool active, mid, copy, noted, called, harvested;
    uint8_t steps; /* F6g: bit k - slot 4 + k has a stamp */
};
static f4s_blk g_f4s_blk[F4S_TS_RING] = {};
/* the block being recorded */
static struct
{
    bool on;
    int gen;
    uint32_t *scratch; /* the slot's own buffer (the block's final words overwrite it) */
    uint32_t at[5];    /* words recorded in front of the 4K resolve / the copy into P / F6g: steps A..C (0: none) */
    bool active;
    bool steps; /* F6g: this block takes the step marks (A..C): FSR3 shown, one block in four */
} g_f4s_rec = {};
static uint32_t g_f4s_step_n = 0;
static uint64_t g_f4s_ts_bad = 0, g_f4s_late = 0;

/* the generator's mark (mvfg.inc, fsr3.inc): how many words are recorded by now - the words the driver would give for
 * this much of the recording, less its end packets */
static void f4s_mark(VkCommandBuffer cmd, int which, bool active)
{
    if (!g_f4s_rec.on || which < 0 || which > 4 || !g_f4s_rec.scratch || (which >= 2 && !g_f4s_rec.steps))
        return;
    const uint32_t n = ps5vk_ps5_build_inline(cmd, g_f4s_rec.scratch, INLINE_MAX_WORDS, nullptr, 0,
                                              (uint32_t *)g_chain_marker, 0u);
    uint32_t at = 0;
    if (n > F4S_END_WORDS && g_f4s_rec.scratch[n - 16u] == k_f4_ts_packet[0] && g_f4s_rec.scratch[n - 8u] == k_f4_ts_packet[0])
        at = n - F4S_END_WORDS;
    g_f4s_rec.at[which] = at;
    if (which == F4S_MARK_RES)
        g_f4s_rec.active = active;
}
/* the worker, before recording a block: stamps in it? (room: F4S_TS_ROOM words less for the driver) */
static void f4s_rec_begin(uint32_t *scratch, int gen)
{
    g_f4s_rec.on = g_label != nullptr && !__atomic_load_n(&g_f4_nots, __ATOMIC_ACQUIRE) &&
                   __atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE);
    g_f4s_rec.gen = gen;
    g_f4s_rec.scratch = scratch;
    for (int k = 0; k < 5; k++)
        g_f4s_rec.at[k] = 0;
    /* F6g: each mark builds the block's words once more on the worker - the steps only in the shown FSR3 blocks,
     * one in four (the minute's line still has hundreds); none in the measure's dry FSR3 windows */
    g_f4s_rec.steps = g_f4s_rec.on && gen == F4S_GEN_FSR3_LIVE && (g_f4s_step_n++ & 3u) == 0u;
    g_f4s_rec.active = false;
}
static uint32_t f4s_room(void)
{
    return g_f4s_rec.on ? F4S_TS_ROOM : 0u;
}

/* ================================================================ the measure (F4S_FLAG_MS) */
#define F4S_WARM 60u
#define F4S_ACTIVE 300u
#define F4S_NWIN 4
#define F4S_STREAK_NS 20000000000ull /* Frame gen without a stop before a run */
#define F4S_WIN_NS 120000000000ull   /* a window that takes longer stops the run (a menu, a pause) */
#define F4S_TRIES 3                  /* runs stopped that way, before it waits for the next game reset */
#define F4S_HOLD_FREEZE 16u          /* g_f4q_fg_hold: the freeze capture's bit */
static const int k_f4s_gen[F4S_NWIN] = {F4S_GEN_MOTION, F4S_GEN_FSR3, F4S_GEN_FSR3_NOOF, F4S_GEN_MOTION};
static const char *const k_f4s_name[F4S_NWIN] = {"MOTION", "FSR3", "FSR3 no OF", "MOTION again"};
struct f4s_win
{
    float ms[F4S_ACTIVE]; /* the active blocks' ms, start -> end */
    uint32_t n, nsplit, ncopy;
    double sum, minv, field, res, copy;
    uint64_t words;
    uint32_t built_active, nonactive, late, missed;
    uint64_t t0, t1, f0, f1, corrupt0, corrupt1, fails0, fails1, miss0, miss1;
    bool skipped, measuring, done;
};
enum
{
    F4S_IDLE,
    F4S_RUN,
    F4S_FREEZE,
    F4S_FINISH,
    F4S_DONE
};
static struct
{
    int state, win, runs, tries;
    uint32_t warm, finish_left;
    uint64_t streak_t0, win_t0;
    bool out4k, froze;
    char where[160];
    f4s_win w[F4S_NWIN];
    /* the shown generator's block ms outside the measure's windows, [0] MOTION, [1] FSR3 (one line a minute each) */
    struct
    {
        float v[2048];
        uint32_t n, nsplit, ncopy;
        double sum, minv, f, r, c;
        uint64_t words;
        double seg[8];   /* F6g: [slot] the ms from the stamp before it in the line's order to its own */
        uint32_t nseg[8];
    } bg[2];
    uint64_t bg_t0;
} g_f4s_ms = {};
/* the freeze capture's results (the writer thread fills them) */
static volatile int g_f4s_fz_failed = 0;
static unsigned long long g_f4s_fz_ms[2] = {};
static long long g_f4s_fz_bytes[2] = {};
/* the freeze capture (below) */
static struct
{
    bool on;     /* a freeze runs */
    bool manual; /* the menu's set (else the measure's) */
    bool asked;  /* the menu asked: the next generated frame shown */
    int gen;     /* F4S_GEN_* of the frozen block */
    int step;
    uint64_t t_ask, seq, t0, t1;
    char dir[96], stamp[32], name0[40];
} g_f4s_fz = {};

static void f4s_sort(float *v, uint32_t n)
{
    for (uint32_t gap = n / 2u; gap > 0; gap /= 2u)
        for (uint32_t i = gap; i < n; i++)
        {
            const float x = v[i];
            uint32_t j = i;
            for (; j >= gap && v[j - gap] > x; j -= gap)
                v[j] = v[j - gap];
            v[j] = x;
        }
}
static double f4s_p95(const float *v, uint32_t n)
{
    if (n == 0)
        return 0.0;
    static float t[2048];
    const uint32_t m = n < 2048u ? n : 2048u;
    memcpy(t, v, m * sizeof(float));
    f4s_sort(t, m);
    uint32_t k = (uint32_t)(0.95 * (double)m);
    return t[k < m ? k : m - 1u];
}
static bool f4s_fsr3_ok(void)
{
#if G6_FSR3
    return g_f4s.build == 1 && g_fsr3_fi_ready;
#else
    return false;
#endif
}
/* F5 (THIET-KE-F5-X3-FSR3.md S4): the generated frames a real one may carry now - f5_pick.h's rule on this session's
 * state. 2: the x3 store is up, FSR3 has its second generation's sets, the Generator row is FSR3 and the Mode row is
 * 40->120, or (F5c) UNLOCK 120HZ, where the live switches then pick one or two by the frame rate (f5d_poll). Read by
 * the live switches (the limiter's vblanks), the worker and the status line.
 * F5d S6 (THIET-KE-F5D-X4.md): 3 in UNLOCK 120HZ on the x4 layout once FSR3 has its third generation's sets
 * (g_f5_x4_ready), unless /data/ps5-fg-x3cap (g_f5_x3cap, the live switches); f5d_poll then picks one, two or three.
 * And never more than one while FSR4's chain outputs 4K (f5_out_4k: Output 4K is x2 only - the x3 / x4 layouts leave
 * the 4K pairs out, so this never meets them) */
static bool f5_out_4k(void)
{
    const int lv = __atomic_load_n(&g_f4_live_var, __ATOMIC_ACQUIRE);
    return lv >= 0 && lv < F4_NVAR && f4_var_tab[lv].oh == 2160u;
}
static uint32_t f5_gens_cap(void)
{
    return f5_gens_max(__atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE), __atomic_load_n(&g_f5_x3_ready, __ATOMIC_ACQUIRE),
                       __atomic_load_n(&g_f5_x4_ready, __ATOMIC_ACQUIRE), f4s_want() && f4s_fsr3_ok(),
                       g_ival[IT_MODE] == MODE_40_120, g_ival[IT_MODE] == MODE_60_120, f5_out_4k(),
                       __atomic_load_n(&g_f5_x3cap, __ATOMIC_ACQUIRE));
}
/* FSR3 can record this block (g_fg_copy: the real frame written through - MOTION's path) */
static bool f4s_fsr3_can(void)
{
    return f4s_fsr3_ok() && g_f4q_diet && g_fg_on && g_fg_ready && !g_fg_copy;
}
/* the generator of the block about to be recorded: the measure's window while it runs, else the Generator row's */
static int f4s_block_gen(uint32_t gens)
{
    const auto &S = g_f4s_ms;
    if (gens == 0u)
        return F4S_GEN_MOTION;
    int g = F4S_GEN_MOTION;
    if (S.state == F4S_RUN && S.win >= 0)
        g = k_f4s_gen[S.win] != F4S_GEN_MOTION && f4s_fsr3_can() ? k_f4s_gen[S.win] : F4S_GEN_MOTION;
    else if (S.state != F4S_FREEZE && f4s_want() && f4s_fsr3_can())
        g = F4S_GEN_FSR3_LIVE;
    /* the status line's eng= and the "live:" lines: what the shown frames come from */
    const bool live = g == F4S_GEN_FSR3_LIVE;
    __atomic_store_n(&g_f4s_eng, live ? 1 : 0, __ATOMIC_RELEASE);
    if (live != g_f4s.live && (live || S.state != F4S_RUN))
    {
        g_f4s.live = live;
        f4s_log("F4s: live: FSR3 %s\n", live                ? "ON (the Generator row is FSR3)"
                                        : f4s_want()          ? "off - MOTION (FSR3 cannot run this block: no build, or "
                                                                "the real frame is written through)"
                                                              : "off - MOTION (the Generator row is MOTION)");
    }
    return g;
}
static void f4s_hold_release(void)
{
    if (__atomic_load_n(&g_f4q_fg_hold, __ATOMIC_ACQUIRE) & F4S_HOLD_FREEZE)
        __atomic_and_fetch(&g_f4q_fg_hold, ~F4S_HOLD_FREEZE, __ATOMIC_ACQ_REL);
}
static void f4s_win_mark(f4s_win &W, bool end)
{
    const uint64_t t = tsc();
    if (!end)
    {
        W.measuring = true;
        W.t0 = t;
        W.f0 = g_flips;
        W.corrupt0 = g_fg_mv_corrupt_blocks;
        W.fails0 = g_build_fails;
        W.miss0 = g_inline_misses;
    }
    else
    {
        W.done = true;
        W.t1 = t;
        W.f1 = g_flips;
        W.corrupt1 = g_fg_mv_corrupt_blocks;
        W.fails1 = g_build_fails;
        W.miss1 = g_inline_misses;
    }
}
/* F4S_DRYRUN there while an FSR3 window runs (f4s_start reads it at the next launch) */
static void f4s_dry_mark(bool on)
{
    static bool there = false;
    if (on == there)
        return;
    there = on;
    if (on)
        (void)mkdir(F4S_DRYRUN, 0777);
    else if (rmdir(F4S_DRYRUN) != 0)
        (void)unlink(F4S_DRYRUN);
}
static void f4s_next_window(uint64_t now)
{
    auto &S = g_f4s_ms;
    int w = S.win + 1;
    while (w < F4S_NWIN && k_f4s_gen[w] != F4S_GEN_MOTION && !f4s_fsr3_ok())
        S.w[w++].skipped = true;
#if G6_FSR3
    g_fsr3_noof = w < F4S_NWIN && k_f4s_gen[w] == F4S_GEN_FSR3_NOOF;
    if (w < F4S_NWIN && k_f4s_gen[w] != F4S_GEN_MOTION)
        g_fsr3_last_seq = ~0ull; /* its first block primes dm + luma (the history is another generator's) */
#endif
    f4s_dry_mark(w < F4S_NWIN && k_f4s_gen[w] != F4S_GEN_MOTION);
    if (w >= F4S_NWIN)
    {
        S.state = F4S_FINISH;
        S.finish_left = F4S_LAG + 2u; /* the last blocks' stamps */
        return;
    }
    S.win = w;
    S.warm = 0;
    S.win_t0 = now;
}
static void f4s_run_stop(const char *why, bool counts)
{
    auto &S = g_f4s_ms;
    f4s_hold_release();
    f4s_dry_mark(false);
#if G6_FSR3
    g_fsr3_noof = false;
#endif
    if (counts)
        S.tries++;
    if (g_f4s_fz.on && !g_f4s_fz.manual)
    {
        /* the measure's freeze, given up: Frame gen goes on (what the writer still writes may be torn) */
        g_f4s_fz.on = false;
        f4s_log("F4s: freeze capture of FSR3 block %llu given up with the run\n", (unsigned long long)g_f4s_fz.seq);
    }
    f4s_log("F4s ms: run %d stopped in window %s: %s - %s\n", S.runs, S.win >= 0 ? k_f4s_name[S.win] : "-", why,
            counts && S.tries >= F4S_TRIES ? "no new run before the next game reset"
                                           : "a new run after 20 s of Frame gen without a stop");
    S.state = counts && S.tries >= F4S_TRIES ? F4S_DONE : F4S_IDLE;
}
/* a game reset (an Output or Render pick): a run on its way stops, a finished one may run again */
static void f4s_sched_reset(void)
{
    auto &S = g_f4s_ms;
    if (S.state == F4S_RUN || S.state == F4S_FREEZE)
        f4s_run_stop("the game's reset", false);
    S.state = F4S_IDLE;
    S.tries = 0;
}
static void f4s_run_start(uint64_t now)
{
    auto &S = g_f4s_ms;
    S.runs++;
    for (int i = 0; i < F4S_NWIN; i++)
        S.w[i] = f4s_win{};
    S.froze = false;
    S.out4k = (__atomic_load_n(&g_ul_applied, __ATOMIC_ACQUIRE) & UL_OUT4K) != 0u;
    const char *chain = g_f4.phase == F4P_READY && g_f4.var >= 0 ? f4_var_tab[g_f4.var].name : "none (GAME TAA)";
    snprintf(S.where, sizeof(S.where), "Output %s, chain %s, render %ux%u, %s", S.out4k ? "4K" : "1440P", chain, g_fg_rw,
             g_fg_rh, g_fg_hdr ? "10-bit sw" : "8-bit");
    f4s_log("F4s ms: run %d starts (%s): MOTION, FSR3, FSR3 without optical flow, MOTION again - %u warm-up + %u active "
            "blocks each%s\n",
            S.runs, S.where, F4S_WARM, F4S_ACTIVE,
            f4s_fsr3_ok() ? "; in FSR3's windows its frames are written, never shown (real frames only, ~15 s)"
                          : "; FSR3 unavailable - MOTION's windows only");
    S.state = F4S_RUN;
    S.win = -1;
    f4s_next_window(now);
}

/* the freeze capture: the writer thread (mvview.inc) or the worker when there is none. Two callers: the measure (its last
 * active FSR3 block, dry) and the menu's Capture frame gen set on the diet store (the next generated frame shown, of the
 * generator that runs). Either way Frame gen is held (bit 16 of g_f4q_fg_hold) from that block on, so no block after it
 * touches the output image or P while the two are written; then Frame gen goes on. */
static const char *f4s_gen_name(int gen)
{
    return gen == F4S_GEN_MOTION ? "MOTION" : "FSR3";
}
static void f4s_mf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void f4s_mf(const char *fmt, ...)
{
    char path[128], line[600];
    snprintf(path, sizeof(path), "%s/manifest.txt", g_f4s_fz.dir);
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof(line) - 1u, fmt, ap);
    va_end(ap);
    if (n < 0)
        return;
    if (n > (int)sizeof(line) - 2)
        n = (int)sizeof(line) - 2;
    line[n++] = '\n';
    const int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0777);
    if (fd < 0)
        return;
    (void)!write(fd, line, (size_t)n);
    close(fd);
}
static void f4s_write_now(void)
{
    const void *const src[2] = {g_backend ? g_backend->OutputMapped(0, 0) : nullptr,
                                g_backend ? g_backend->FrameMapped() : nullptr};
    const char *const names[2] = {g_f4s_fz.name0, "01-p-real-next.raw"};
    int failed = 0;
    for (int i = 0; i < 2; i++)
    {
        char path[160];
        snprintf(path, sizeof(path), "%s/%s", g_f4s_fz.dir, names[i]);
        const uint64_t t0 = tsc();
        int64_t written = -1;
        const int fd = src[i] ? open(path, O_WRONLY | O_CREAT | O_TRUNC, 0777) : -1;
        if (fd >= 0)
        {
            written = 0;
            const uint8_t *p = (const uint8_t *)src[i];
            size_t left = (size_t)g_buf_bytes;
            while (left > 0)
            {
                const size_t chunk = left < (4u << 20) ? left : (4u << 20);
                ps5vk_flush_cpu_cache(p, chunk); /* GPU-written: the lines from memory, not an old cached copy */
                const ssize_t w = write(fd, p, chunk);
                if (w <= 0)
                    break;
                written += w;
                p += w;
                left -= (size_t)w;
            }
            close(fd);
        }
        g_f4s_fz_ms[i] = (unsigned long long)(TSC_NS(t0, tsc()) / 1000000ull);
        g_f4s_fz_bytes[i] = (long long)written;
        failed += written != (int64_t)g_buf_bytes;
        f4s_mf("img=%02d file=%s kind=%s fg=1 gens=1 seq=%llu gen=%s bytes=%lld write_ms=%llu%s", i, names[i],
               i == 0 ? "gen" : "real", (unsigned long long)(g_f4s_fz.seq + (uint64_t)i), f4s_gen_name(g_f4s_fz.gen),
               (long long)written, g_f4s_fz_ms[i], written == (int64_t)g_buf_bytes ? "" : " FAILED=short");
    }
    f4s_mf("done=1 images=2 failed=%d", failed);
    __atomic_store_n(&g_f4s_fz_failed, failed, __ATOMIC_RELEASE);
}
/* block seq (gen) was just built: keep its frame and P on hold and save them? */
static bool f4s_freeze_begin(uint64_t seq, int gen, bool manual)
{
    auto &S = g_f4s_ms;
    auto &Z = g_f4s_fz;
    if (Z.on)
        return false;
    if (!manual && S.froze)
        return false; /* the measure: one a run */
    if (!manual)
        S.froze = true;
    const char *why = nullptr;
    if (!g_backend || !g_backend->OutputMapped(0, 0) || !g_backend->FrameMapped() ||
        g_buf_bytes != 3840ull * 2176ull * 4ull)
        why = "the output and P are not the 4K store this code writes";
    char stamp[32] = "", dir[96] = "";
    if (!why)
    {
        f4k_make_stamp(stamp, sizeof(stamp));
        snprintf(dir, sizeof(dir), "%s/%s-%s", F4K_DIR, stamp,
                 manual ? (gen == F4S_GEN_MOTION ? "fgfz-motion" : "fgfz-fsr3") : "f4s");
        mkdir(F4K_DIR, 0777);
        struct stat st;
        if (mkdir(dir, 0777) != 0 && stat(dir, &st) != 0)
            why = "could not make its folder in /data";
    }
    if (why)
    {
        f4s_log("F4s: freeze capture skipped: %s (%llu bytes)\n", why, (unsigned long long)g_buf_bytes);
        if (manual)
            f4k_last(1, "Last: refused - %s.\nWait a moment, then press again.", why);
        return false;
    }
    Z = {};
    Z.on = true;
    Z.manual = manual;
    Z.gen = gen;
    Z.seq = seq;
    Z.t0 = tsc();
    snprintf(Z.stamp, sizeof(Z.stamp), "%s", stamp);
    snprintf(Z.dir, sizeof(Z.dir), "%s", dir);
    snprintf(Z.name0, sizeof(Z.name0), "00-%s-generated.raw", gen == F4S_GEN_MOTION ? "motion" : "fsr3");
    __atomic_or_fetch(&g_f4q_fg_hold, F4S_HOLD_FREEZE, __ATOMIC_ACQ_REL); /* no block after it: P and the output stay */
    const bool out4k = (__atomic_load_n(&g_ul_applied, __ATOMIC_ACQUIRE) & UL_OUT4K) != 0u;
    const char *chain = g_f4.phase == F4P_READY && g_f4.var >= 0 ? f4_var_tab[g_f4.var].name : "none";
    f4s_mf("f4k=1 build=F4s stamp=%s set=%s hdr=%d w=3840 h=2160 alloc_h=2176 bytes=%llu tile=64KB_R_X gen=%s field=%ux%u "
           "seq=%llu out=%s render=%ux%u chain=%s shown=%d",
           Z.stamp, manual ? "fgfz" : "fg", g_fg_hdr ? 1 : 0, (unsigned long long)g_buf_bytes, f4s_gen_name(gen),
#if G6_FSR3
           gen == F4S_GEN_MOTION ? FG_RW : FSR3_MW, gen == F4S_GEN_MOTION ? FG_RH : FSR3_MH,
#else
           FG_RW, FG_RH,
#endif
           (unsigned long long)seq, out4k ? "4K" : "1440P", g_fg_rw, g_fg_rh, chain,
           gen == F4S_GEN_FSR3 || gen == F4S_GEN_FSR3_NOOF ? 0 : 1);
    if (!manual)
        S.state = F4S_FREEZE;
    return true;
}
static void f4s_freeze_end(uint64_t now, const char *how)
{
    auto &Z = g_f4s_fz;
    Z.on = false;
    f4s_hold_release();
    const char *g = f4s_gen_name(Z.gen);
    if (how)
        f4s_log("F4s: freeze capture of %s block %llu skipped: %s\n", g, (unsigned long long)Z.seq, how);
    else
        f4s_log("F4s: freeze capture: %s's generated frame (block %llu) and P (real frame %llu) -> %s (%lld + %lld bytes, "
                "%llu + %llu ms, %s); Frame gen held %.1f s\n",
                g, (unsigned long long)Z.seq, (unsigned long long)Z.seq, Z.dir, g_f4s_fz_bytes[0], g_f4s_fz_bytes[1],
                g_f4s_fz_ms[0], g_f4s_fz_ms[1], __atomic_load_n(&g_f4s_fz_failed, __ATOMIC_ACQUIRE) ? "FAILED" : "ok",
                (double)TSC_NS(Z.t0, now) / 1e9);
    if (Z.manual)
    {
        if (how)
            f4k_last(1, "Last: not saved - %s.\nPress again (keep the camera moving).", how);
        else
            f4k_last(1, "Last: %s frame + the real one after it saved:\n%s%s", g, Z.stamp,
                     __atomic_load_n(&g_f4s_fz_failed, __ATOMIC_ACQUIRE) ? " (a file is short)" : "");
        return;
    }
    g_f4s_ms.state = F4S_RUN;
    f4s_next_window(now);
}
static void f4s_freeze_step(uint64_t seq, uint64_t now)
{
    auto &Z = g_f4s_fz;
    if (Z.step == 0)
    {
        if (seq <= Z.seq + 1u)
            return; /* whether the hook took it is known from frame seq + 1 on */
        const f4s_blk &b = g_f4s_blk[Z.seq % F4S_TS_RING];
        if (b.seq != Z.seq || !b.noted || !b.called)
        {
            f4s_freeze_end(now, "the block was not inserted (a miss)");
            return;
        }
        ps5vk_flush_cpu_cache((const void *)g_chain_marker, 4);
        if ((int32_t)(*g_chain_marker - (uint32_t)Z.seq) < 0)
        {
            if (TSC_NS(Z.t0, now) > 2000000000ull)
                f4s_freeze_end(now, "the block did not finish in 2 s");
            return;
        }
        Z.t1 = now;
        if (g_mv_writer_ok)
        {
            __atomic_store_n(&g_f4s_write_req, true, __ATOMIC_RELEASE);
            Z.step = 1;
            return;
        }
        f4s_write_now(); /* no writer thread: here (the game waits for it) */
        f4s_freeze_end(now, nullptr);
        return;
    }
    if (__atomic_load_n(&g_f4s_write_req, __ATOMIC_ACQUIRE))
    {
        if (TSC_NS(Z.t1, now) > 20000000000ull)
        {
            /* the writer is stuck: let Frame gen go (what it still writes may be torn) */
            f4s_freeze_end(now, "the writer took more than 20 s (the files may be torn)");
        }
        return;
    }
    f4s_freeze_end(now, nullptr);
}
/* fsr4_f4k.inc f4k_arm_fg on the diet store: the next generated frame shown is frozen and saved; nullptr, or why not */
static const char *f4s_fz_ask(void)
{
    if (g_f4s_fz.on || g_f4s_fz.asked)
        return "a frame gen set is being saved";
    if (f4v_busy())
        return "a screenshot is being taken";
    if (g_f4s_ms.state == F4S_RUN || g_f4s_ms.state == F4S_FREEZE)
        return "the FSR3 measure runs (/data/ps5-fg-f4s-ms)";
    if (!g_f4q_diet)
        return "not on the diet store";
    g_f4s_fz.asked = true;
    g_f4s_fz.t_ask = tsc();
    f4s_log("F4s: frame gen set (freeze): the next generated frame shown (%s now) and P after it\n",
            __atomic_load_n(&g_f4s_eng, __ATOMIC_ACQUIRE) ? "FSR3" : "MOTION");
    return nullptr;
}

/* the stamps of block q, read F4S_LAG frames after it was built */
static void f4s_harvest(uint64_t q)
{
    f4s_blk &b = g_f4s_blk[q % F4S_TS_RING];
    if (b.gen < 0 || b.seq != q || b.harvested)
        return;
    b.harvested = true;
    auto &S = g_f4s_ms;
    f4s_win *const W = b.win >= 0 ? &S.w[b.win] : nullptr;
    if (!b.noted || !b.called)
    {
        if (W)
            W->missed++;
        return;
    }
    volatile uint64_t *const t = f4s_ts(q, 0);
    ps5vk_flush_cpu_cache((const void *)t, 64);
    const uint64_t a = t[0], m = t[1], c = t[2], e = t[3];
    if (a == 0 || e <= a || e - a >= 100000000ull)
    {
        if (W)
            W->late++;
        else
            g_f4s_late++;
        return;
    }
    if (!b.active)
        return;
    const double ms = (double)(e - a) / 100000.0; /* the timestamps' clock: 100 MHz */
    double fm = -1.0, rm = -1.0, cm = -1.0;
    const bool cok = b.copy && c > a && c < e;
    if (b.mid && m > a && m < e && (!cok || c >= m))
    {
        fm = (double)(m - a) / 100000.0;
        rm = (double)((cok ? c : e) - m) / 100000.0;
    }
    if (cok)
        cm = (double)(e - c) / 100000.0;
    if (W)
    {
        if (W->n < F4S_ACTIVE)
            W->ms[W->n] = (float)ms;
        W->minv = W->n == 0 || ms < W->minv ? ms : W->minv;
        W->n++;
        W->sum += ms;
        if (fm >= 0.0)
        {
            W->field += fm;
            W->res += rm;
            W->nsplit++;
        }
        if (cm >= 0.0)
        {
            W->copy += cm;
            W->ncopy++;
        }
    }
    else if (b.gen == F4S_GEN_MOTION || b.gen == F4S_GEN_FSR3_LIVE)
    {
        auto &G = S.bg[b.gen == F4S_GEN_FSR3_LIVE ? 1 : 0];
        if (G.n < 2048u)
            G.v[G.n] = (float)ms;
        G.minv = G.n == 0 || ms < G.minv ? ms : G.minv;
        G.n++;
        G.sum += ms;
        G.words += b.words;
        if (fm >= 0.0)
        {
            G.f += fm;
            G.r += rm;
            G.nsplit++;
        }
        if (cm >= 0.0)
        {
            G.c += cm;
            G.ncopy++;
        }
        /* F6g: the steps - each stamp of the line's order (0, A, RES, B, C, COPY, end) the block has, less the one
         * before it; none from a block whose stamps are not in that order */
        if (b.steps)
        {
            static const int ORDER[7] = {0, 4, 1, 5, 6, 2, 3};
            double seg[8] = {};
            uint8_t got = 0;
            uint64_t prev = a;
            bool ok = true;
            for (int i = 1; i < 7 && ok; i++)
            {
                const int k = ORDER[i];
                const bool on = k == 3 || (k == 1 && b.mid) || (k == 2 && b.copy) || (k >= 4 && ((b.steps >> (k - 4)) & 1u));
                if (!on)
                    continue;
                const uint64_t v = k == 3 ? e : t[k];
                if (v < prev || v > e)
                {
                    ok = false;
                    break;
                }
                seg[k] = (double)(v - prev) / 100000.0;
                got = (uint8_t)(got | (1u << k));
                prev = v;
            }
            for (int k = 0; k < 8 && ok; k++)
                if ((got >> k) & 1u)
                {
                    G.seg[k] += seg[k];
                    G.nseg[k]++;
                }
        }
    }
}
static double f4s_avg(double s, uint32_t n)
{
    return n ? s / (double)n : 0.0;
}
static double f4s_fps(const f4s_win &W)
{
    const double s = (double)TSC_NS(W.t0, W.t1) / 1e9;
    return W.done && s > 0.0 ? (double)(W.f1 - W.f0) / s : 0.0;
}
static void f4s_report(void)
{
    const auto &S = g_f4s_ms;
    const f4s_win &M = S.w[0], &F = S.w[1], &N = S.w[2], &M2 = S.w[3];
    const uint32_t mn = M.n < F4S_ACTIVE ? M.n : F4S_ACTIVE, fn = F.n < F4S_ACTIVE ? F.n : F4S_ACTIVE;
    const uint32_t nn = N.n < F4S_ACTIVE ? N.n : F4S_ACTIVE, m2n = M2.n < F4S_ACTIVE ? M2.n : F4S_ACTIVE;
    const double ma = f4s_avg(M.sum, M.n), fa = f4s_avg(F.sum, F.n), na = f4s_avg(N.sum, N.n), m2a = f4s_avg(M2.sum, M2.n);
    const double ff = f4s_avg(F.field, F.nsplit), fr = f4s_avg(F.res, F.nsplit), fc = f4s_avg(F.copy, F.ncopy);
    char fsr3[200], noof[120], verdict[160];
    if (F.skipped || F.n == 0)
    {
        snprintf(fsr3, sizeof(fsr3), "FSR3 n/a (%s)", F.skipped ? "unavailable" : "no active block measured");
        snprintf(verdict, sizeof(verdict), "n/a (FSR3 not measured)");
    }
    else
    {
        snprintf(fsr3, sizeof(fsr3), "FSR3 %.2f avg / %.2f min / %.2f p95 (field + OF %.2f, resolve %.2f, copy %.2f)", fa,
                 F.minv, f4s_p95(F.ms, fn), ff, fr, fc);
        /* design 3.4, for this Output */
        const char *v = fa <= 4.0 ? "GO both" : fa <= 7.0 ? "1440P only" : "STOP";
        const double fps = f4s_fps(F);
        const bool fps_low = S.out4k && fa <= 4.0 && fps > 0.0 && fps < 30.5;
        const bool res_heavy = M.n > 0 && fa - ma > 1.0 && fr > ff + fc;
        snprintf(verdict, sizeof(verdict), "%s%s%s", fps_low ? "1440P only" : v,
                 fps_low ? " (4K: FSR3's real fps under 30.5)" : "",
                 res_heavy ? " - the resolve is most of FSR3 - MOTION: step 5a (hardware 10-bit) first" : "");
    }
    if (N.skipped || N.n == 0)
        snprintf(noof, sizeof(noof), "FSR3 no OF n/a");
    else
        snprintf(noof, sizeof(noof), "FSR3 no OF %.2f (%.2f min / %.2f p95)", na, N.minv, f4s_p95(N.ms, nn));
    f4s_log("F4s ms (%s): MOTION %.2f avg / %.2f min / %.2f p95 (%u blocks) | %s | %s | MOTION again %.2f (%u blocks) | real "
            "fps MOTION %.1f, FSR3 (dry) %.1f | words avg MOTION %llu, FSR3 %llu | verdict: %s\n",
            S.where, ma, M.minv, f4s_p95(M.ms, mn), M.n, fsr3, noof, m2a, m2n, f4s_fps(M), f4s_fps(F),
            (unsigned long long)(M.built_active ? M.words / M.built_active : 0),
            (unsigned long long)(F.built_active ? F.words / F.built_active : 0), verdict);
    /* the run's counters: from the first window measured to the last */
    const f4s_win *first = nullptr, *last = nullptr;
    for (int i = 0; i < F4S_NWIN; i++)
        if (S.w[i].done)
        {
            first = first ? first : &S.w[i];
            last = &S.w[i];
        }
    const unsigned long long corrupt = first ? last->corrupt1 - first->corrupt0 : 0,
                             fails = first ? last->fails1 - first->fails0 : 0, miss = first ? last->miss1 - first->miss0 : 0;
    f4s_log("F4s ms counts (run %d, %u warm-up + %u active blocks a window): mv_corrupt +%llu | non-active blocks MOTION %u, "
            "FSR3 %u, FSR3 no OF %u, MOTION again %u | blocks not inserted (misses) %u/%u/%u/%u, stamps not written %u/%u/%u/%u "
            "| build fails +%llu, misses +%llu | MOTION: field %.2f, resolve %.2f, copy %.2f; MOTION again %.2f min / %.2f "
            "p95 | real fps FSR3 no OF %.1f, MOTION again %.1f\n",
            S.runs, F4S_WARM, F4S_ACTIVE, corrupt, M.nonactive, F.nonactive, N.nonactive, M2.nonactive, M.missed, F.missed,
            N.missed, M2.missed, M.late, F.late, N.late, M2.late, fails, miss, f4s_avg(M.field, M.nsplit),
            f4s_avg(M.res, M.nsplit), f4s_avg(M.copy, M.ncopy), M2.minv, f4s_p95(M2.ms, m2n), f4s_fps(N), f4s_fps(M2));
}
/* the shown generator's block ms outside the measure: one line a minute for each generator that ran */
static void f4s_bg_line(uint64_t now)
{
    auto &S = g_f4s_ms;
    if (S.bg_t0 == 0)
    {
        S.bg_t0 = now;
        return;
    }
    if (TSC_NS(S.bg_t0, now) < 60000000000ull)
        return;
    for (int i = 0; i < 2; i++)
    {
        auto &G = S.bg[i];
        if (G.n == 0)
            continue;
        const uint32_t n = G.n < 2048u ? G.n : 2048u;
        F4L("F4s: FG block ms (%s, the last %.0f s, %u active blocks): %.2f avg / %.2f min / %.2f p95 (%s %.2f, %s "
            "%.2f, copy %.2f) | words avg %llu%s\n",
            i ? "FSR3" : "MOTION", (double)TSC_NS(S.bg_t0, now) / 1e9, G.n, f4s_avg(G.sum, G.n), G.minv,
            f4s_p95(G.v, n), i ? "field + OF" : "field", f4s_avg(G.f, G.nsplit),
            "resolve", f4s_avg(G.r, G.nsplit), f4s_avg(G.c, G.ncopy),
            (unsigned long long)(G.words / G.n), g_f4s_ts_bad ? " (some blocks without stamps: their words unknown)" : "");
        /* F6g: FSR3's steps (A after group 5, B after the first 4K resolve, C after the last) - each the ms since the
         * stamp before it */
        if (i == 1 && (G.nseg[4] || G.nseg[5] || G.nseg[6]))
            F4L("F4s: FSR3 steps ms (the last %.0f s, 1 block in 4): start (sharpening, MV, OF to L2, HUD) %.2f "
                "(%u), pyramid up + OF %.2f (%u) | "
                "resolve 1st %.2f (%u), the rest %.2f (%u), HUD mask %.2f (%u), copy %.2f (%u)\n",
                (double)TSC_NS(S.bg_t0, now) / 1e9, f4s_avg(G.seg[4], G.nseg[4]), G.nseg[4],
                f4s_avg(G.seg[1], G.nseg[1]), G.nseg[1], f4s_avg(G.seg[5], G.nseg[5]), G.nseg[5],
                f4s_avg(G.seg[6], G.nseg[6]), G.nseg[6], f4s_avg(G.seg[2], G.nseg[2]), G.nseg[2],
                f4s_avg(G.seg[3], G.nseg[3]), G.nseg[3]);
        for (int k = 0; k < 8; k++)
            G.seg[k] = 0.0, G.nseg[k] = 0;
        G.n = G.nsplit = G.ncopy = 0;
        G.sum = G.minv = G.f = G.r = G.c = 0.0;
        G.words = 0;
    }
    S.bg_t0 = now;
}
/* the worker, at the top of every frame (every path) */
static void f4s_frame_begin(uint64_t seq, uint32_t gens)
{
    /* whether the hook of seq took block seq - 1 (it has decided by now) */
    f4s_blk &p = g_f4s_blk[(seq - 1u) % F4S_TS_RING];
    if (p.gen >= 0 && p.seq == seq - 1u && !p.noted)
    {
        const chain_slot &ps = g_slots[(seq - 1u) % 3u];
        p.called = ps.seq == seq - 1u && __atomic_load_n(&ps.state, __ATOMIC_ACQUIRE) == SLOT_CALLED;
        p.noted = true;
    }
    if (seq >= F4S_LAG)
        f4s_harvest(seq - F4S_LAG);
    f4s_blk &b = g_f4s_blk[seq % F4S_TS_RING];
    b = f4s_blk{};
    b.seq = seq;
    b.gen = -1;
    b.win = -1;

    auto &S = g_f4s_ms;
    const uint64_t now = tsc();
    const bool fg = gens != 0u && __atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE);
    if (!fg)
        S.streak_t0 = 0;
    else if (S.streak_t0 == 0)
        S.streak_t0 = now;
    f4s_bg_line(now);
    /* step 4: the menu's frame gen set (freeze) - its wait for a generated frame, its writing */
    if (g_f4s_fz.asked && TSC_NS(g_f4s_fz.t_ask, now) > 10000000000ull)
    {
        g_f4s_fz.asked = false;
        f4s_log("F4s: frame gen set (freeze): no generated frame shown in 10 s - not saved\n");
        f4k_last(1, "Last: no generated frame in 10 s (Frame gen held,\na menu or Mode OFF?). Press again.");
    }
    if (g_f4s_fz.on && g_f4s_fz.manual)
        f4s_freeze_step(seq, now);
    if (!g_f4s_fz.on)
        f4s_hold_release(); /* the freeze's bit, should another holder's load + store have brought it back */
    if (!g_f4s.ms)
        return;
    switch (S.state)
    {
    case F4S_IDLE:
        if (g_f4s.build == 0)
            return; /* FSR3's build first */
        if (fg && TSC_NS(S.streak_t0, now) >= F4S_STREAK_NS)
            f4s_run_start(now);
        return;
    case F4S_RUN:
        if (!fg)
        {
            f4s_run_stop("Frame gen held or off (a reset, the odd shape, a capture)", false);
            return;
        }
        if (S.win >= 0 && S.w[S.win].done)
        {
            f4s_next_window(now);
            return;
        }
        if (TSC_NS(S.win_t0, now) > F4S_WIN_NS)
        {
            char why[120];
            snprintf(why, sizeof(why), "%u of %u active blocks in %.0f s (a menu or a pause?)",
                     S.win >= 0 ? S.w[S.win].built_active : 0u, F4S_ACTIVE, (double)F4S_WIN_NS / 1e9);
            f4s_run_stop(why, true);
        }
        return;
    case F4S_FREEZE:
        f4s_freeze_step(seq, now);
        return;
    case F4S_FINISH:
        if (S.finish_left > 0u && --S.finish_left == 0u)
        {
            f4s_report();
            S.state = F4S_DONE;
        }
        return;
    default:
        return;
    }
}
/* step 4: the menu's frame gen set waits for a generated frame shown (an active block when the stamps say) */
static void f4s_fz_take(uint64_t seq, int gen, bool shown, bool active)
{
    if (!g_f4s_fz.asked || g_f4s_fz.on || !shown || !active || (gen != F4S_GEN_MOTION && gen != F4S_GEN_FSR3_LIVE))
        return;
    g_f4s_fz.asked = false;
    (void)f4s_freeze_begin(seq, gen, true);
}
/* the worker, the block built (n words in buf: the wait, the recorded words, the end packets): the stamps into it,
 * what the block was for the measure; the block's words with them. shown: it has a generated frame for the present */
static uint32_t f4s_rec_end(uint32_t *buf, uint32_t n, uint64_t seq, bool shown)
{
    f4s_blk &b = g_f4s_blk[seq % F4S_TS_RING];
    b = f4s_blk{};
    b.seq = seq;
    b.gen = -1;
    b.win = -1;
    if (!g_f4s_rec.on)
    {
        f4s_fz_take(seq, g_f4s_rec.gen, shown, true); /* no stamps (/data/ps5-fsr4-nots): any block shown */
        return n;
    }
    g_f4s_rec.on = false;
    if (n < F4S_WAIT_WORDS + F4S_END_WORDS || buf[0] != F4S_HDR_WAIT || buf[n - 16u] != k_f4_ts_packet[0] ||
        buf[n - 8u] != k_f4_ts_packet[0])
    {
        if (g_f4s_ts_bad++ == 0)
            f4s_log("F4s: block %llu: not the words the timestamps expect (%u words, %08x .. %08x %08x) - none in it "
                    "(counted)\n",
                    (unsigned long long)seq, n, n ? buf[0] : 0u, n >= 16u ? buf[n - 16u] : 0u, n >= 8u ? buf[n - 8u] : 0u);
        f4s_fz_take(seq, g_f4s_rec.gen, shown, true);
        return n;
    }
    const uint32_t count = n - F4S_WAIT_WORDS - F4S_END_WORDS;
    /* the line's slots: 0 after the wait, 1 RES, 2 COPY, 3 the end; F6g: 4..6 the steps A..C */
    uint32_t pos[8] = {F4S_WAIT_WORDS, 0u, 0u, n - F4S_END_WORDS, 0u, 0u, 0u, 0u};
    bool use[8] = {true, false, false, true, false, false, false, false};
    for (int k = 0; k < 5; k++)
    {
        const uint32_t at = g_f4s_rec.at[k];
        if (at == 0u || at > count)
            continue;
        const uint32_t p = F4S_WAIT_WORDS + at;
        const int slot = k < 2 ? 1 + k : 2 + k;
        if (p == n - F4S_END_WORDS || (buf[p] >> 30) == 3u) /* a type-3 packet starts there */
        {
            pos[slot] = p;
            use[slot] = true;
        }
    }
    if (use[1] && use[2] && pos[1] > pos[2])
        use[1] = use[2] = false;
    /* this block's line: zeroed before the block can run (block seq - 8 had it, read long ago) */
    volatile uint64_t *const t = f4s_ts(seq, 0);
    for (int i = 0; i < 8; i++)
        t[i] = 0;
    ps5vk_flush_cpu_cache((const void *)t, 64);
    /* the packets in from the last position up (one put in moves only the words after it); at one position, the slot
     * later in the line's order (0, A, RES, B, C, COPY, end) first, so it ends up after the others */
    static const int RANK[8] = {0, 2, 5, 6, 1, 3, 4, 7};
    bool put[8] = {};
    for (;;)
    {
        int k = -1;
        for (int j = 0; j < 8; j++)
            if (use[j] && !put[j] && (k < 0 || pos[j] > pos[k] || (pos[j] == pos[k] && RANK[j] > RANK[k])))
                k = j;
        if (k < 0)
            break;
        put[k] = true;
        uint32_t *const q = buf + pos[k];
        memmove(q + 8, q, (size_t)(n - pos[k]) * 4u);
        const uint64_t at = (uint64_t)(uintptr_t)f4s_ts(seq, (uint32_t)k);
        q[0] = k_f4_ts_packet[0];
        q[1] = k_f4_ts_packet[1];
        q[2] = k_f4_ts_packet[2];
        q[3] = (uint32_t)at;
        q[4] = (uint32_t)(at >> 32);
        q[5] = q[6] = q[7] = 0u;
        n += 8u;
    }
    b.gen = (int8_t)g_f4s_rec.gen;
    b.words = n;
    b.mid = use[1];
    b.copy = use[2];
    b.steps = (uint8_t)((use[4] ? 1u : 0u) | (use[5] ? 2u : 0u) | (use[6] ? 4u : 0u));
    b.active = use[1] && g_f4s_rec.active;
    f4s_fz_take(seq, b.gen, shown, b.active);
    /* the measure: warm-up blocks, then the window's blocks */
    auto &S = g_f4s_ms;
    if (S.state != F4S_RUN || S.win < 0 || S.w[S.win].done || b.gen != k_f4s_gen[S.win])
        return n;
    f4s_win &W = S.w[S.win];
    if (S.warm < F4S_WARM)
    {
        if (++S.warm == F4S_WARM)
            f4s_win_mark(W, false);
        return n;
    }
    b.win = (int8_t)S.win;
    if (!b.active)
    {
        W.nonactive++;
        return n;
    }
    W.built_active++;
    W.words += n;
    if (W.built_active >= F4S_ACTIVE)
    {
        f4s_win_mark(W, true);
        if (k_f4s_gen[S.win] == F4S_GEN_FSR3)
            (void)f4s_freeze_begin(seq, F4S_GEN_FSR3, false); /* else the next frame moves to the next window */
    }
    return n;
}

#if G6_FSR3
/* FSR3's block: the diet store's head and tail around fsr3_record (one generated frame, output 0). The measure's (dry):
 * nothing for the present (gens 0) - the frame is written and not shown. The Generator row's (F4S_GEN_FSR3_LIVE): shown
 * when fsr3_record made one (false on the block that primes its history: that frame goes out real-only).
 * F5: two generated frames (outputs [0][0] at t 1/3, [0][1] at 2/3) for a live block on the x3 store - the worker hands
 * 2 only then (f5_block_gens); checked again here, for the sets must exist.
 * F5d (THIET-KE-F5D-X4.md S4): three (t 1/4, 2/4, 3/4, outputs [0][0..2]) for a live block on the x4 store with FSR3's
 * third generation built (g_f5_x4_ready); asked for three without it, two as on the x3 store. The worker asks for three
 * from S6 on: UNLOCK 120HZ on the x4 layout (f5_gens_cap, f5d_poll), the block's count from f5_block_gens - the same
 * test as here, so the present thread shows exactly the outputs written */
static bool f4s_fsr3_block(VkCommandBuffer cmd, uint64_t seq, uint32_t gens, int gen)
{
    f4q_diet_begin(seq);
    uint32_t n = gens >= 2u && gen == F4S_GEN_FSR3_LIVE && __atomic_load_n(&g_f5_x3_ready, __ATOMIC_ACQUIRE) ? 2u : 1u;
    if (n == 2u && gens == 3u && __atomic_load_n(&g_f5_x4_ready, __ATOMIC_ACQUIRE))
        n = 3u;
    static bool said = false, said4 = false;
    if (n == 2u && !said)
    {
        said = true;
        f4s_log("F5: live: FSR3 x3 - frame %llu is the first block with two generated frames (t 1/3 and 2/3, outputs "
                "[0][0] and [0][1])\n",
                (unsigned long long)seq);
    }
    if (n == 3u && !said4)
    {
        said4 = true;
        f4s_log("F5: live: FSR3 x4 - frame %llu is the first block with three generated frames (t 1/4, 2/4 and 3/4, "
                "outputs [0][0], [0][1] and [0][2])\n",
                (unsigned long long)seq);
    }
    const bool made = fsr3_record(cmd, seq, n, 0u);
    f4q_diet_end(cmd, seq);
    return gen == F4S_GEN_FSR3_LIVE && made;
}
#endif

#else /* !G6_FSR4_FG: no Frame gen beside FSR4 - no FG block */
static uint32_t f5_gens_cap(void)
{
    return 0u;
}
static void f4s_mark(VkCommandBuffer, int, bool)
{
}
static void f4s_write_now(void)
{
}
#endif /* G6_FSR4_FG */
