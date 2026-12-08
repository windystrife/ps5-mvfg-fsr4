/* F4k (FSR4 fork, owner 12-05: "tool comparison ... post bài lên x.com với facebook reddit"): the comparison capture.
 * Designed by Fable (ps5-fsr4-lite/THIET-KE-F4K-SO-SANH.md), coded by Opus. Included after fsr4_f4.inc (F4 builds).
 *
 * Upscaling > "Capture comparison" (or the switch /data/ps5-fg-compare-go appearing): with the camera still, the
 * display picture the game made (its post chain, tonemap and HUD, before our menu - the game's own buffer, or the ring
 * image on the frame-generation path) is saved once per upscaler: the player's pick first (A), then the others of
 * GAME TAA / FSR4-SOLIZ / FSR4, then the pick again (A' - the PC script compares A with A' to tell a scene
 * that moved). Each step: the Upscaler set exactly as a menu press does (g_ival + g_menu_values: the worker writes the
 * switches, upscale_live.inc / fsr4_f4.inc follow), then the pick must be live for 4 checks of 30 frames in a row
 * (120 frames: FSR4's history and exposure settle; a chain switch is F4c's free-then-build inside the reservation -
 * nothing here comes from it), then the next frame is copied into ONE staging buffer (33 MB, VMA, made at the press,
 * freed at the end) and written to /data/ps5-fg-compare/<stamp>/ by mvview's writer thread before the next step.
 * Upscaling > "Capture frame gen set" (or /data/ps5-fg-compare-fg-go): with Frame gen running and the camera moving,
 * the old /data/ps5-fg-capture set (real, generated, real) into a folder of its own; its staging is freed after.
 * Everything runs on the frame worker and the writer thread; the game's render thread is not touched. Files: raw
 * 64KB_R_X tiles as shown + manifest.txt, its last line "done=1"; ps5-fsr4-lite/tools/f4k_compare.py makes the
 * pictures.
 * s8.83 (F4m, owner 12-05: 720p = FSR4 Performance, set against GAME TAA 1440p and 1080p; THIET-KE-F4M-NATIVE-AA-FSR3.md
 * 7.3): at a launch with a Render row and Output 1440P the set also walks the Render row - 1440 (GAME TAA native, FSR4
 * native AA), 1080 (GAME TAA, FSR4-SOLIZ + its Sharpness sweep, FSR4), 720 (FSR4-SOLIZ, FSR4: Performance) -
 * the render set with the Upscaler in one menu write (g_render_size: upscale_live.inc asks for the game's reset), a
 * step live only once the sizes running are the wanted ones; a render that does not come drops its group; the
 * player's render and pick come back for A'. Output 4K or no Render row: the single-render set of s8.82.
 * s8.84 (F4q, THIET-KE-F4Q-4K-FG-KIT.md 7): the multi-render set at Output 4K too - 1440 / 1080 / 720 -> 4K, GAME TAA
 * in every render (the 4K baseline of each pair), FSR4 at 720 -> 4K marked untrained (3.0x: outside what the student
 * learnt); 40 s a step at 4K (each switch frees and builds a 4K chain). Frame gen is held for the whole set (real frames
 * of a still scene; a render switch stops it anyway). The staging buffer comes from the allocator's own blocks first (no
 * kernel memory); a new allocation only when the kernel keeps 64 MiB beside it, else the set is refused.
 * s8.85 (F4r, THIET-KE-F4R-RENDER-SWITCH.md 3, owner 12-06: the wires break into dots after a live Render switch, never
 * at the launch render): Upscaling > "Capture render-switch test" (or /data/ps5-fg-f4r-kit-go) - eight states, FSR4-SOLIZ
 * and GAME TAA in each: the launch render (clean); a same-size reset; 720 (FSR4-SOLIZ also with the motion factor at
 * 2/3, 3/2, 0, -1: g_f4r_mvk_force); a same-size reset; the launch render again (the factor again); three same-size
 * resets (FSR4-SOLIZ only in the last two); then the player's pick and render. A same-size reset is the game's own
 * reset with the mode unchanged (ul_same_size_reset), asked before its step and waited for (F4K_RESET). Files
 * NN-<ups>-<rh>[-k<n>][-rs<m>].raw; every image line of every set now says rswitch= (the session's live render
 * switches), mvk= and rs= (same-size resets so far in this set). */
#define F4K_DIR "/data/ps5-fg-compare"
#define F4K_GO "/data/ps5-fg-compare-go"
#define F4K_FG_GO "/data/ps5-fg-compare-fg-go"
#define F4K_ARM_FRAMES 45u      /* after the menu closed: the player's hands off the pad */
#define F4K_CHECK_FRAMES 30u    /* a "live" check every 30 frames ... */
#define F4K_SETTLE_CHECKS 4u    /* ... and 4 of them in a row (120 frames) before the shot */
#define F4K_SWITCH_TIMEOUT_S 25ull
#define F4K_RENDER_TIMEOUT_S 40ull /* s8.83: a step that changes the render (the game's reset: 3 quick asks + slow ones) */
#define F4K_RGIVEUP_S 3ull         /* ... "given up" counts only after this (an older mode's state before ul_poll reads) */
#define F4K_MAX_STEPS 32 /* s8.85: the render-switch set is 23 */
#define F4K_GRAB_TIMEOUT_S 5ull
#define F4K_FG_DELAY_FRAMES 90u /* the frame gen set: time to start moving the camera */
#define F4K_FG_TIMEOUT_S 30ull
#define F4K_SWITCH_TIMEOUT_4K_S 40ull /* s8.84: at Output 4K */
#define F4K_BUILD "s8.105" /* F4y: UI masks borrowed when a frame has none, TEST 5N rescan (F4x: walk budget 8 ms) */
#define F4R_KIT_GO "/data/ps5-fg-f4r-kit-go" /* s8.85: the render-switch set, as the menu row */
#define F4R_RESET_TIMEOUT_S 40ull           /* s8.85: a same-size reset asked and run */

enum
{
    F4K_IDLE = 0,
    F4K_ARMING,  /* the menu closed, F4K_ARM_FRAMES to go */
    F4K_WAIT,    /* a step: switched, waiting for the pick to be live and settled */
    F4K_GRAB,    /* the next frame goes into the staging buffer (f4k_grab) */
    F4K_WRITE,   /* the writer thread writes it */
    F4K_FG_WAIT, /* the frame gen set: the delay */
    F4K_FG_RUN,  /* ... the old capture runs into our folder */
    F4K_RESET    /* s8.85: the render-switch set's same-size reset, asked and waited for before its step */
};
static struct
{
    int st;
    uint32_t req_seen, req_fg_seen;
    bool go_init, go_seen, go_fg_seen;
    int saved;               /* the player's Upscaler pick at the press: the first shot and the last */
    int picks[F4K_MAX_STEPS], npicks, step;
    /* F4l: the step that is A' (the pick again), the image it became, the player's Sharpness level at the press.
     * s8.82: the Sharpness sweep - right after the first shot of an FSR4 pick (the player's if FSR4 / FSR4-SOLIZ, else
     * FSR4-SOLIZ) three more shots of it at LOW, MED, HIGH: sharp_step = the first of them (-1: none),
     * sharp_lv[step] = 1..3 on them (0: Sharpness OFF), sweep_base_img = the OFF shot they are set against */
    int again_step, sharp_step, again_img, sharp_user;
    int sharp_lv[F4K_MAX_STEPS], sweep_base_img;
    /* F4u: the Color sweep - right after the Sharpness sweep, three more shots of the same pick at SUBTLE, VIVID,
     * CINEMA (Sharpness OFF), set against the same OFF shot: color_step = the first of them (-1: none),
     * color_lv[step] = 1..3 on them (0: Color OFF); color_user = the player's Color level at the press */
    int color_step, color_user;
    int color_lv[F4K_MAX_STEPS];
    /* s8.83: the multi-render set - rsz[step] the render (MD_RENDER_VALS' index; -1: the single-render set, the render
     * left alone); saved_rsz the player's g_render_size at the press, saved_eff the render it runs at (never above the
     * launch render, ltop); bad_rsz a render whose switch failed (its group is dropped); want_* the step's render size,
     * out_* the output at the press (kept), launch_* the launch render */
    int rsz[F4K_MAX_STEPS], saved_rsz, saved_eff, ltop, bad_rsz;
    bool multi, rchange, restore_fail;
    bool out4k, fg_held; /* s8.84: the set at Output 4K; Frame gen held by the set (g_f4q_fg_hold bit 2) */
    /* s8.85 (F4r): which menu row's result this set writes (0 comparison, 2 render-switch test), the render-switch set;
     * per step the motion factor (F4R_MVK_NONE: not forced) and a same-size reset before it; the resets done in this
     * set, the step whose reset has run, the reset asked / its counters at the ask */
    int which;
    bool rswitch;
    uint32_t req_rs_seen;
    bool go_rs_seen;
    int mvk[F4K_MAX_STEPS];
    bool rs_before[F4K_MAX_STEPS];
    int rs_done, rs_step_done;
    bool rs_asked, rs_said;
    uint64_t rs_gen0, rs_t_ask;
    uint32_t rs_done0;
    int stage_kind;      /* s8.84: 1 inside the allocator's blocks, 2 a new allocation, -1 refused (kernel) */
    uint32_t want_w, want_h, out_w, out_h, launch_w, launch_h;
    uint64_t t0, t_step, t_grab, f_mark, f_check;
    uint64_t chk_calls, chk_ins, chk_tsc; /* the last check's counters */
    uint32_t good;                        /* live checks in a row */
    bool shape_odd;                       /* F4q: the upscaler's shape was odd at some point of this step */
    uint64_t set_calls, set_tsc;          /* the settle window's start (its frame rate) */
    double live_s;                        /* the switch to the first live check */
    VkBuffer buf;
    VmaAllocation mem;
    void *stage;
    char dir[64], stamp[24];
    int nimg, nfail, first_img; /* first_img: the image A' repeats */
    volatile int grab;          /* 0 nothing, 1 the next frame please (tick), 2 taken (f4k_grab) */
    uint64_t grab_seq, copy_ns;
    char file[96], line[640];   /* the image the writer writes, and its manifest line (write_ms appended) */
} g_f4k;
/* F4y Y3 (declared in mvfg.inc): a capture runs - the UI layer's 10 s rescan waits (it takes ~0.3 ms of one flip) */
static bool f4k_busy(void) { return g_f4k.st != F4K_IDLE; }

static const char *f4k_ups_key(int u)
{
    return u == UPS_TAA ? "taa" : u == UPS_FSR4 ? "fsr4" : u == UPS_FSR4FULL ? "fsr4full" : "off";
}
static const char *f4k_ups_label(int u)
{
    return u == UPS_TAA ? "GAME TAA" : u == UPS_FSR4 ? "FSR4-SOLIZ" : u == UPS_FSR4FULL ? "FSR4" : "OFF";
}
/* one raw line appended to the set's manifest (no time prefix: the PC parses key=value words) */
static void f4k_mf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void f4k_mf(const char *fmt, ...)
{
    char path[96], line[600];
    snprintf(path, sizeof(path), "%s/manifest.txt", g_f4k.dir);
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
/* the menu's "Last: ..." help of the row (0 the comparison, 1 the frame gen set) */
static void f4k_last(int which, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void f4k_last(int which, const char *fmt, ...)
{
    char t[sizeof(g_f4k_last[0])];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(t, sizeof(t), fmt, ap);
    va_end(ap);
    mpad_lock();
    memcpy(g_f4k_last[which >= 0 && which <= 2 ? which : 0], t, sizeof(t));
    mpad_unlock();
    __atomic_add_fetch(&g_f4k_last_seq, 1u, __ATOMIC_RELEASE);
}
/* the folder's name: the console's UTC date and time (days from the epoch to a civil date), or a counter when the
 * clock is not set */
static void f4k_make_stamp(char *s, size_t n)
{
    const long long t = (long long)time(nullptr);
    if (t < 1767225600ll) /* before 2026-01-01: the clock is not set */
    {
        static unsigned k = 0;
        snprintf(s, n, "set-%04u", ++k);
        return;
    }
    long long days = t / 86400ll;
    const long long sec = t % 86400ll;
    days += 719468ll;
    const long long era = days / 146097ll;
    const unsigned doe = (unsigned)(days - era * 146097ll);
    const unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    long long y = (long long)yoe + era * 400ll;
    const unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const unsigned mp = (5u * doy + 2u) / 153u;
    const unsigned d = doy - (153u * mp + 2u) / 5u + 1u;
    const unsigned m = mp < 10u ? mp + 3u : mp - 9u;
    if (m <= 2u)
        y++;
    snprintf(s, n, "%04lld%02u%02u-%02lld%02lld%02lld", y, m, d, sec / 3600ll, (sec / 60ll) % 60ll, sec % 60ll);
}
/* the GPU time of FSR4's last blocks and of the game's TAA in front of them (fsr4_f4.inc's 15 s line, the same
 * timestamps); -1: none */
static void f4k_gpu_ms(double *chain, double *taa, double *rcas)
{
    *chain = -1.0;
    *taa = -1.0;
    *rcas = -1.0;
    if (g_label == nullptr)
        return;
    ps5vk_flush_cpu_cache((const void *)f4_ts(0, 0), F4_RING * 32u); /* + F4l's RCAS stamps */
    double cs = 0.0, ts = 0.0, rs = 0.0;
    int cn = 0, tn = 0, rn = 0;
    for (uint32_t i = 0; i < F4_RING; i++)
    {
        const uint64_t a = *f4_ts(i, 0), b = *f4_ts(i, 1);
        if (a == 0 || b <= a || b - a >= 100000000ull)
            continue;
        cs += (double)(b - a) / 100000.0;
        cn++;
        const uint64_t t0 = *f4_ts_taa(i);
        if (t0 != 0 && a > t0 && a - t0 < 5000000ull)
        {
            ts += (double)(a - t0) / 100000.0;
            tn++;
        }
        const uint64_t m = *f4_ts_rcas(i); /* F4l: only a stamp inside this block's pair is this block's */
        if (m > a && m < b)
        {
            rs += (double)(b - m) / 100000.0;
            rn++;
        }
    }
    if (cn)
        *chain = cs / cn;
    if (tn)
        *taa = ts / tn;
    if (rn)
        *rcas = rs / rn;
}
/* the pick runs now, judged over the last check's window (dcalls upscaler calls, dins FSR4 blocks inserted) */
static bool f4k_live(int pick, uint64_t dcalls, uint64_t dins)
{
    const int st = ul_menu_state();
    const int lv = __atomic_load_n(&g_f4_live_var, __ATOMIC_ACQUIRE);
    switch (pick)
    {
    case UPS_OFF: /* the hook out (or kept in until a later reset: OFF as far as the menu can go) */
        return (st == 0 || st == 2) && dins == 0u && lv < 0;
    case UPS_TAA:
        return st == 0 && __atomic_load_n(&g_ul_on, __ATOMIC_ACQUIRE) && dins == 0u && lv < 0 && dcalls > 0u;
    case UPS_FSR4:
    case UPS_FSR4FULL:
    {
        const int fam = pick == UPS_FSR4FULL ? 1 : 0;
        /* F4q: and the game's upscaler in its plain shape (in its Focus no block goes in: GAME TAA shows) */
        return st == 0 && lv >= 0 && lv < F4_NVAR && f4_var_tab[lv].family == fam && dcalls >= 10u &&
               dins * 10u >= dcalls * 9u && !f4q_shape_odd_now();
    }
    default:
        return false;
    }
}
/* the Upscaler (and, s8.83, the Render row's pick: rsz >= 0) set as a press does, in one write */
static void f4k_set_step(int pick, int rsz)
{
    mpad_lock();
    g_ival[IT_UPSCALER] = pick;
    if (rsz >= 0)
        g_render_size = rsz; /* menu_render_write: the switches render-1080 / render-720 -> ul_poll asks for a reset */
    mpad_unlock();
    __atomic_add_fetch(&g_menu_values, 1u, __ATOMIC_RELEASE); /* menu_poll writes the switches (this worker, the next poll) */
}
/* s8.83: a Render row value (MD_RENDER_VALS' index) as the size it renders at Output 1440P (upscale_live.inc: 1080 =
 * 1/2 of the 3840-wide display, 720 = 1/3; the QUALITY launch renders 2560x1440) */
static void f4k_rdim(int r, uint32_t *w, uint32_t *h)
{
    *w = r <= 0 ? 2560u : r == 1 ? 1920u : 1280u;
    *h = r <= 0 ? 1440u : r == 1 ? 1080u : 720u;
}
/* the render a g_render_size value runs at: never above the launch render (a PERF 1080P launch with 0 runs 1080) */
static int f4k_eff(int raw)
{
    return raw > g_f4k.ltop ? raw : g_f4k.ltop;
}
/* s8.83: the game runs the step's render (its reset took it) at the output of the press; for FSR4 the chain running is
 * the new pair's, not the last render's (it keeps running until F4c's own switch) */
static bool f4k_render_ok(int pick)
{
    uint32_t sz[4];
    if (!menu_ups_sizes(sz) || sz[0] != g_f4k.want_w || sz[1] != g_f4k.want_h || sz[2] != g_f4k.out_w ||
        sz[3] != g_f4k.out_h)
        return false;
    if (pick != UPS_FSR4 && pick != UPS_FSR4FULL)
        return true;
    const int lv = __atomic_load_n(&g_f4_live_var, __ATOMIC_ACQUIRE);
    return lv >= 0 && lv < F4_NVAR && f4_var_tab[lv].lw == g_f4k.want_w && f4_var_tab[lv].lh == g_f4k.want_h;
}
/* the step list: one shot; right after the sweep's base shot (sweep_u at sweep_r) its LOW / MED / HIGH shots */
static void f4k_add(int u, int r, int lv)
{
    if (g_f4k.npicks >= F4K_MAX_STEPS)
        return;
    g_f4k.picks[g_f4k.npicks] = u;
    g_f4k.rsz[g_f4k.npicks] = r;
    g_f4k.sharp_lv[g_f4k.npicks] = lv;
    g_f4k.color_lv[g_f4k.npicks] = 0;
    g_f4k.npicks++;
}
/* F4u: a shot of the Color sweep (Sharpness OFF) */
static void f4k_add_color(int u, int r, int clv)
{
    if (g_f4k.npicks >= F4K_MAX_STEPS)
        return;
    f4k_add(u, r, 0);
    g_f4k.color_lv[g_f4k.npicks - 1] = clv;
}
/* s8.85 (F4r): a step of the render-switch set - the motion factor it is shot at, a same-size reset before it */
static void f4k_add_rs(int u, int r, int mvk, bool rs)
{
    if (g_f4k.npicks >= F4K_MAX_STEPS)
        return;
    g_f4k.mvk[g_f4k.npicks] = mvk;
    g_f4k.rs_before[g_f4k.npicks] = rs;
    f4k_add(u, r, 0);
}
static void f4k_add_shot(int u, int r, int sweep_u, int sweep_r)
{
    f4k_add(u, r, 0);
    if (u == sweep_u && r == sweep_r && g_f4k.sharp_step < 0 && g_f4k.npicks + 4 <= F4K_MAX_STEPS)
    {
        g_f4k.sharp_step = g_f4k.npicks;
        for (int lv = 1; lv <= 3; lv++)
            f4k_add(u, r, lv);
        /* F4u: then the Color sweep of the same pick (the same kernel: only with the Sharpness sweep) */
        if (g_f4k.color_step < 0 && g_f4k.npicks + 4 <= F4K_MAX_STEPS)
        {
            g_f4k.color_step = g_f4k.npicks;
            for (int clv = 1; clv <= 3; clv++)
                f4k_add_color(u, r, clv);
        }
    }
}
static bool f4k_stage_alloc(void)
{
    g_f4k.stage_kind = 0;
    if (g_cal_allocator == VK_NULL_HANDLE)
        return false;
    VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = (VkDeviceSize)g_buf_bytes;
    bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    VmaAllocationCreateInfo aci = {};
    aci.usage = VMA_MEMORY_USAGE_CPU_TO_GPU;
    /* s8.84 (THIET-KE-F4Q 7.2): first inside the blocks the allocator already holds - no kernel memory */
    aci.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_NEVER_ALLOCATE_BIT;
    VmaAllocationInfo info = {};
    uint64_t big = 0, k0 = 0, k1 = 0;
    f4fg_free(&big, &k0);
    VkResult r = vmaCreateBuffer(g_cal_allocator, &bci, &aci, &g_f4k.buf, &g_f4k.mem, &info);
    int kind = 1;
    if (r != VK_SUCCESS || !info.pMappedData)
    {
        if (r == VK_SUCCESS)
            vmaDestroyBuffer(g_cal_allocator, g_f4k.buf, g_f4k.mem);
        g_f4k.buf = VK_NULL_HANDLE;
        g_f4k.mem = VK_NULL_HANDLE;
        kind = 2;
        /* a new allocation only when the game keeps 64 MiB beside it (its next reset; the set makes up to three) */
        if (k0 < (uint64_t)g_buf_bytes + (64ull << 20))
        {
            g_f4k.stage_kind = -1;
            g_f4k.stage = nullptr;
            F4L("F4k: staging %.1f MiB: REFUSED; the kernel has %.1f MiB free before, %.1f after (%.0f wanted: the "
                "buffer + 64 for the game), nothing free inside the allocator's blocks\n",
                (double)g_buf_bytes / 1048576.0, (double)k0 / 1048576.0, (double)k0 / 1048576.0,
                (double)((uint64_t)g_buf_bytes + (64ull << 20)) / 1048576.0);
            return false;
        }
        aci.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
        info = {};
        r = vmaCreateBuffer(g_cal_allocator, &bci, &aci, &g_f4k.buf, &g_f4k.mem, &info);
    }
    if (r != VK_SUCCESS || !info.pMappedData)
    {
        if (r == VK_SUCCESS)
            vmaDestroyBuffer(g_cal_allocator, g_f4k.buf, g_f4k.mem);
        g_f4k.buf = VK_NULL_HANDLE;
        g_f4k.mem = VK_NULL_HANDLE;
        g_f4k.stage = nullptr;
        F4L("F4k: staging buffer of %llu bytes: FAILED %d\n", (unsigned long long)g_buf_bytes, (int)r);
        return false;
    }
    g_f4k.stage = info.pMappedData;
    g_f4k.stage_kind = kind;
    f4fg_free(&big, &k1);
    F4L("F4k: staging %.1f MiB: %s; the kernel has %.1f MiB free before, %.1f after\n", (double)g_buf_bytes / 1048576.0,
        kind == 1 ? "inside the allocator's blocks (no kernel memory)" : "a new allocation", (double)k0 / 1048576.0,
        (double)k1 / 1048576.0);
    return true;
}
static void f4k_stage_free(void)
{
    if (g_f4k.buf != VK_NULL_HANDLE)
        vmaDestroyBuffer(g_cal_allocator, g_f4k.buf, g_f4k.mem);
    g_f4k.buf = VK_NULL_HANDLE;
    g_f4k.mem = VK_NULL_HANDLE;
    g_f4k.stage = nullptr;
}
/* the old capture's staging (mvcalib.inc cap_alloc keeps it for good): freed after a frame gen set, its memory back */
static void f4k_cap_free(void)
{
    for (int i = 0; i < CAP_IMGS; i++)
    {
        if (g_cap_buf[i] != VK_NULL_HANDLE)
            vmaDestroyBuffer(g_cal_allocator, g_cap_buf[i], g_cap_mem[i]);
        g_cap_buf[i] = VK_NULL_HANDLE;
        g_cap_mem[i] = VK_NULL_HANDLE;
        g_cap_img[i] = nullptr;
    }
    g_cap_n = 0;
}
/* the set's folder and the manifest's first line */
static bool f4k_open_set(bool fg)
{
    f4k_make_stamp(g_f4k.stamp, sizeof(g_f4k.stamp));
    snprintf(g_f4k.dir, sizeof(g_f4k.dir), "%s/%s%s", F4K_DIR, g_f4k.stamp, fg ? "-fg" : "");
    mkdir(F4K_DIR, 0777);
    if (mkdir(g_f4k.dir, 0777) != 0)
    {
        struct stat st;
        if (stat(g_f4k.dir, &st) != 0)
            return false;
    }
    const bool std4k = g_buf_bytes == 3840ull * 2176ull * 4ull;
    f4k_mf("f4k=1 build=%s stamp=%s set=%s hdr=%d w=%u h=%u alloc_h=%u bytes=%llu tile=64KB_R_X settle=%u%s",
           F4K_BUILD, g_f4k.stamp, fg ? "fg" : "upscalers", __atomic_load_n(&g_fg_hdr, __ATOMIC_ACQUIRE) ? 1 : 0,
           std4k ? 3840u : 0u, std4k ? 2160u : 0u, std4k ? 2176u : 0u, (unsigned long long)g_buf_bytes,
           F4K_CHECK_FRAMES * F4K_SETTLE_CHECKS, fg ? "" : " sharp_forced=1 color_forced=1");
    return true;
}
static void f4k_refuse(int which, const char *why)
{
    F4L("F4k: refused: %s\n", why);
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "F4k: %s refused: %s\n",
         which == 1 ? "frame gen set" : which == 2 ? "render-switch test" : "comparison", why);
    f4k_last(which, "Last: refused - %s.\nWait a moment, then press again.", why);
}

/* ---- the frame worker's side ---- */
/* the frame about to be shown, once a shot is asked for (direct_frame: the game's buffer after its label, GPU-written;
 * the frame generation path: the ring image just filled, CPU memory) */
static void f4k_grab(const void *src, bool gpu_src, uint64_t seq)
{
    if (g_f4k.grab != 1 || !g_f4k.stage || !src)
        return;
    const uint64_t t0 = tsc();
    frame_copy(g_f4k.stage, src, (size_t)g_buf_bytes, gpu_src);
    g_f4k.copy_ns = TSC_NS(t0, tsc());
    g_f4k.grab_seq = seq;
    g_f4k.grab = 2;
}
/* the writer thread (mvview.inc), or the worker when there is none: the staged frame to its file, then its line */
static void f4k_write_now(void)
{
    const uint64_t t0 = tsc();
    int64_t written = -1;
    const int fd = open(g_f4k.file, O_WRONLY | O_CREAT | O_TRUNC, 0777);
    if (fd >= 0)
    {
        written = 0;
        const uint8_t *p = (const uint8_t *)g_f4k.stage;
        size_t left = (size_t)g_buf_bytes;
        while (left > 0)
        {
            const size_t chunk = left < (4u << 20) ? left : (4u << 20);
            const ssize_t w = write(fd, p, chunk);
            if (w <= 0)
                break;
            written += w;
            p += w;
            left -= (size_t)w;
        }
        close(fd);
    }
    const unsigned long long ms = (unsigned long long)(TSC_NS(t0, tsc()) / 1000000ull);
    if (written == (int64_t)g_buf_bytes)
        f4k_mf("%s write_ms=%llu", g_f4k.line, ms);
    else
        f4k_mf("%s write_ms=%llu FAILED=written-%lld", g_f4k.line, ms, (long long)written);
}
/* the frame gen set's images (loop_label_inline.inc capture_image, while g_cap_f4k_dir is set): their lines */
static void f4k_fg_image_written(const char *file, uint64_t seq, const char *kind, uint32_t gens, int64_t bytes,
                                 unsigned long long ms)
{
    const char *base = strrchr(file, '/');
    f4k_mf("img=%02llu file=%s kind=%s fg=1 gens=%u seq=%llu bytes=%lld write_ms=%llu",
           (unsigned long long)g_capture_index, base ? base + 1 : file, strncmp(kind, "gen", 3) == 0 ? "gen" : "real",
           gens, (unsigned long long)seq, (long long)bytes, ms);
}

static void f4k_fg_release(void)
{
    if (!g_f4k.fg_held)
        return;
    g_f4k.fg_held = false;
    __atomic_and_fetch(&g_f4q_fg_hold, ~2u, __ATOMIC_ACQ_REL); /* s8.84: Frame gen again (its history starts over) */
}
static void f4k_finish(const char *how)
{
    __atomic_store_n(&g_f4_sharp_force, -1, __ATOMIC_RELEASE); /* F4l: the player's Sharpness again */
    __atomic_store_n(&g_f4_color_force, -1, __ATOMIC_RELEASE); /* F4u: the player's Color again */
    __atomic_store_n(&g_f4r_mvk_force, F4R_MVK_NONE, __ATOMIC_RELEASE); /* s8.85: the motion factor as before */
    f4k_fg_release();
    const unsigned long long s = (unsigned long long)(TSC_NS(g_f4k.t0, tsc()) / 1000000000ull);
    f4k_stage_free();
    f4k_mf("done=1 images=%d failed=%d total_s=%llu%s%s", g_f4k.nimg, g_f4k.nfail, s, how ? " note=" : "",
           how ? how : "");
    f4_mem_report("F4k: staging freed", 0, true);
    F4L("F4k: done - %d images, %d steps failed, %llu s, staging freed; folder %s\n", g_f4k.nimg, g_f4k.nfail, s,
        g_f4k.dir);
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "F4k: comparison done - %d images, %d failed, %llu s: %s\n",
         g_f4k.nimg, g_f4k.nfail, s, g_f4k.dir);
    if (g_f4k.restore_fail)
        f4k_last(g_f4k.which, "Last: %d images in %llu s. Your render did NOT come back:\nset the Render row again. Files in\n%s",
                 g_f4k.nimg, s, g_f4k.dir);
    else
        f4k_last(g_f4k.which, "Last: %d images in %llu s%s. Files in\n%s", g_f4k.nimg, s, g_f4k.nfail ? " (some failed)" : "",
                 g_f4k.dir);
    g_f4k.st = F4K_IDLE;
}
/* the next step: the pick set as a press would, the "live" checks from scratch */
static void f4k_next_step(void)
{
    for (;;)
    {
        g_f4k.step++;
        if (g_f4k.step >= g_f4k.npicks)
        {
            f4k_finish(nullptr);
            return;
        }
        const int pick = g_f4k.picks[g_f4k.step];
        const bool again = g_f4k.step == g_f4k.again_step;
        const int lvl = g_f4k.sharp_lv[g_f4k.step];
        const int clv = g_f4k.color_lv[g_f4k.step];
        const int r = g_f4k.rsz[g_f4k.step];
        if (r >= 0 && !again && r == g_f4k.bad_rsz)
        {
            uint32_t rw, rh;
            f4k_rdim(r, &rw, &rh);
            F4L("F4k: step %d/%d %s at %up skipped - that render did not come\n", g_f4k.step + 1, g_f4k.npicks,
                f4k_ups_key(pick), rh);
            continue;
        }
        if (g_f4k.rs_before[g_f4k.step] && g_f4k.rs_step_done != g_f4k.step)
        {
            /* s8.85 (F4r P2): the game's reset with the mode unchanged first (the step before's pick and render stay
             * while it runs); F4K_RESET comes back here for this step once it has run */
            g_f4k.rs_asked = false;
            g_f4k.rs_said = false;
            g_f4k.t_step = tsc();
            g_f4k.st = F4K_RESET;
            F4L("F4k: step %d/%d %s: a same-size reset of the game's first (F4r; %d done in this set)\n", g_f4k.step + 1,
                g_f4k.npicks, f4k_ups_key(pick), g_f4k.rs_done);
            return;
        }
        /* s8.85 (F4r P3): the step's motion factor (not forced outside the render-switch set's k shots) */
        __atomic_store_n(&g_f4r_mvk_force, g_f4k.mvk[g_f4k.step], __ATOMIC_RELEASE);
        if (g_f4k.mvk[g_f4k.step] != F4R_MVK_NONE)
            F4L("F4k: step %d/%d %s: the motion's scale in the UBO x %.3f (F4r test)\n", g_f4k.step + 1, g_f4k.npicks,
                f4k_ups_key(pick), (double)g_f4k.mvk[g_f4k.step] / 1000.0);
        if (lvl > 0)
        {
            /* s8.82: the sweep - the same pick at LOW / MED / HIGH (no chain rebuild: only the UBO's s and the block's
             * last dispatch change); without its OFF shot there is nothing to set it against */
            if (g_f4k.sweep_base_img < 0)
            {
                F4L("F4k: %s at Sharpness %s skipped - its shot at Sharpness OFF is missing\n", f4k_ups_key(pick),
                    k_f4_sharp_name[lvl]);
                continue;
            }
            __atomic_store_n(&g_f4_sharp_force, lvl, __ATOMIC_RELEASE);
            __atomic_store_n(&g_f4_color_force, 0, __ATOMIC_RELEASE);
            F4L("F4k: Sharpness %s for one more shot of %s (sweep %d/3)\n", k_f4_sharp_name[lvl], f4k_ups_key(pick), lvl);
        }
        else if (clv > 0)
        {
            /* F4u: the Color sweep - the same pick at SUBTLE / VIVID / CINEMA, Sharpness OFF (only the UBO's byte 100
             * and the block's last dispatch change), set against the same OFF shot as the Sharpness sweep */
            if (g_f4k.sweep_base_img < 0)
            {
                F4L("F4k: %s at Color %s skipped - its shot at Color OFF is missing\n", f4k_ups_key(pick),
                    k_f4_color_name[clv]);
                continue;
            }
            __atomic_store_n(&g_f4_sharp_force, 0, __ATOMIC_RELEASE);
            __atomic_store_n(&g_f4_color_force, clv, __ATOMIC_RELEASE);
            F4L("F4k: Color %s for one more shot of %s (colour sweep %d/3)\n", k_f4_color_name[clv], f4k_ups_key(pick),
                clv);
        }
        else
        {
            __atomic_store_n(&g_f4_sharp_force, 0, __ATOMIC_RELEASE); /* the upscaler shots: OFF, as F4l */
            __atomic_store_n(&g_f4_color_force, 0, __ATOMIC_RELEASE); /* F4u: and Color OFF (GAME TAA has none) */
        }
        /* a chain for the pair running now (known only while a live pick runs: OFF at a post = render launch is
         * below the post chain FSR4 needs - the GAME TAA step before raises it); s8.83: for the step's render */
        if (pick == UPS_FSR4 || pick == UPS_FSR4FULL)
        {
            uint32_t sz[4];
            bool known = false;
            if (r >= 0)
            {
                f4k_rdim(r, &sz[0], &sz[1]);
                sz[2] = g_f4k.out_w;
                sz[3] = g_f4k.out_h;
                known = true;
            }
            else if (MENU_UPS_LIVE(g_ival[IT_UPSCALER]))
                known = menu_ups_sizes(sz);
            if (known && !f4_has_pair(pick == UPS_FSR4FULL ? 1 : 0, sz[0], sz[1], sz[2], sz[3]))
            {
                F4L("F4k: step %d/%d %s: no chain for %ux%u -> %ux%u - skipped\n", g_f4k.step + 1, g_f4k.npicks,
                    f4k_ups_key(pick), sz[0], sz[1], sz[2], sz[3]);
                f4k_mf("step ups=%s skipped=no-chain rin=%ux%u rout=%ux%u", f4k_ups_key(pick), sz[0], sz[1], sz[2],
                       sz[3]);
                if (!again)
                    continue;
            }
        }
        /* s8.83: the step's render with its Upscaler, one write (A and A': the player's own g_render_size back) */
        int want_raw = -1;
        g_f4k.rchange = false;
        if (r >= 0)
        {
            f4k_rdim(r, &g_f4k.want_w, &g_f4k.want_h);
            want_raw = r == g_f4k.saved_eff ? g_f4k.saved_rsz : r;
            g_f4k.rchange = f4k_eff(g_render_size) != r;
        }
        if (g_ival[IT_UPSCALER] != pick || (want_raw >= 0 && g_render_size != want_raw))
            f4k_set_step(pick, want_raw);
        g_f4k.t_step = tsc();
        g_f4k.f_check = g_flips;
        g_f4k.chk_calls = __atomic_load_n(&g_f4c.calls, __ATOMIC_ACQUIRE);
        g_f4k.chk_ins = __atomic_load_n(&g_f4c.inserted, __ATOMIC_ACQUIRE);
        g_f4k.chk_tsc = g_f4k.t_step;
        g_f4k.good = 0;
        g_f4k.shape_odd = false;
        g_f4k.live_s = -1.0;
        g_f4k.st = F4K_WAIT;
        char at[64] = "";
        if (r >= 0)
            snprintf(at, sizeof(at), " at %ux%u%s", g_f4k.want_w, g_f4k.want_h,
                     g_f4k.rchange ? " (render switch: the game resets)" : "");
        F4L("F4k: step %d/%d %s%s%s: switch asked\n", g_f4k.step + 1, g_f4k.npicks, f4k_ups_key(pick),
            again             ? " (your pick again)"
            : lvl == 1        ? " (Sharpness LOW)"
            : lvl == 2        ? " (Sharpness MED)"
            : lvl == 3        ? " (Sharpness HIGH)"
            : g_f4k.step == 0 ? " (yours)"
                              : "",
            at);
        return;
    }
}
static void f4k_arm(bool rswitch)
{
    const int which = rswitch ? 2 : 0; /* s8.85: the row whose help shows the result */
    if (g_f4k.st != F4K_IDLE)
    {
        F4L("F4k: a press while a set is being made - ignored\n");
        return;
    }
    uint32_t sz[4];
    const int saved = g_ival[IT_UPSCALER];
    if (g_mv_pssr || saved == UPS_PSSR)
        return f4k_refuse(which, "PSSR runs");
    if (!menu_ul_ready())
        return f4k_refuse(which, "the game's upscaler is not hooked");
    if (ul_menu_state() != 0)
        return f4k_refuse(which, "the upscaler is switching");
    if (g_f4.phase == F4P_BUILDING || g_f4.phase == F4P_DRAINING)
        return f4k_refuse(which, "an FSR4 chain is being built");
    if (f4v_busy())
        return f4k_refuse(which, "a screenshot is being taken");
    if (__atomic_load_n(&g_capture_left, __ATOMIC_ACQUIRE) > 0 || g_cap_write_req)
        return f4k_refuse(which, "a frame capture runs");
    if (__atomic_load_n(&g_cal_state, __ATOMIC_ACQUIRE) != CAL_OFF)
        return f4k_refuse(which, "a calibration capture runs");
    if (!menu_ups_sizes(sz))
        return f4k_refuse(which, "the upscaler's sizes are not known yet");
    if (rswitch)
    {
        /* s8.85 (F4r): the Render row, and FSR4-SOLIZ's chains at the launch render and at 720 for this output */
        const int lt = menu_render_launch_top();
        uint32_t bw, bh, w7, h7;
        f4k_rdim(lt, &bw, &bh);
        f4k_rdim(2, &w7, &h7);
        if (lt < 0)
            return f4k_refuse(which, "no Render row at this launch");
        if (!f4_has_pair(0, bw, bh, sz[2], sz[3]) || !f4_has_pair(0, w7, h7, sz[2], sz[3]))
            return f4k_refuse(which, "no FSR4-SOLIZ chain at the launch render or 720p");
    }
    const uint64_t t0 = tsc();
    f4_mem_report("F4k: before the staging buffer", g_buf_bytes, true);
    if (!f4k_stage_alloc())
        return f4k_refuse(which, g_f4k.stage_kind < 0 ? "not enough memory beside Frame gen" : "no memory for the staging buffer");
    if (!f4k_open_set(false))
    {
        f4k_stage_free();
        return f4k_refuse(which, "cannot make the folder in /data");
    }
    g_f4k.t0 = t0;
    g_f4k.saved = saved;
    g_f4k.npicks = 0;
    g_f4k.which = which;
    g_f4k.rswitch = rswitch;
    g_f4k.rs_done = 0;
    g_f4k.rs_step_done = -1;
    g_f4k.rs_asked = false;
    /* F4l: the upscaler shots at Sharpness OFF (GAME TAA has no sharpening in this build: the same footing for all).
     * s8.82: right after the first shot of the sweep's pick, three more of it at LOW, MED, HIGH (the shot before them
     * is the OFF one they are set against, the nearest in time); A' stays the last step (the stillness check spans the
     * whole set, and the player's pick comes back) */
    g_f4k.sharp_user = __atomic_load_n(&g_f4_sharp, __ATOMIC_ACQUIRE) & 3;
    g_f4k.sharp_step = -1;
    g_f4k.color_user = __atomic_load_n(&g_f4_color, __ATOMIC_ACQUIRE) & 3;
    g_f4k.color_step = -1;
    g_f4k.again_img = -1;
    g_f4k.sweep_base_img = -1;
    for (int i = 0; i < F4K_MAX_STEPS; i++)
        g_f4k.sharp_lv[i] = 0, g_f4k.color_lv[i] = 0, g_f4k.rsz[i] = -1, g_f4k.mvk[i] = F4R_MVK_NONE,
        g_f4k.rs_before[i] = false;
    const int sweep = !g_f4.rcas_ok ? -1 : (saved == UPS_FSR4 || saved == UPS_FSR4FULL) ? saved : UPS_FSR4;
    static const int k_order[3] = {UPS_TAA, UPS_FSR4, UPS_FSR4FULL};
    /* s8.83: the multi-render set needs the Render row (a 1440p or 1080p launch) and Output 1440P (720 -> 2160 is
     * outside what the student learnt); the sizes at the press are the player's pick's */
    g_f4k.ltop = menu_render_launch_top();
    g_f4k.out_w = sz[2];
    g_f4k.out_h = sz[3];
    g_f4k.out4k = sz[2] == 3840u && sz[3] == 2160u;
    g_f4k.multi = g_f4k.ltop >= 0 && ((sz[2] == 2560u && sz[3] == 1440u) || g_f4k.out4k); /* s8.84: and 4K */
    g_f4k.saved_rsz = g_render_size;
    g_f4k.saved_eff = g_f4k.ltop >= 0 ? f4k_eff(g_render_size) : -1;
    g_f4k.bad_rsz = -1;
    g_f4k.restore_fail = false;
    f4k_rdim(g_f4k.ltop, &g_f4k.launch_w, &g_f4k.launch_h);
    char renders[24] = "single", native[40] = "", nochain[96] = "";
    size_t nl = 0, cl = 0;
    if (rswitch)
    {
        /* s8.85 (F4r, THIET-KE-F4R 3): the eight states - 1 the launch render (clean), 2 a same-size reset, 3 720 (the
         * motion factor at 2/3, 3/2, 0, -1 too), 4 a same-size reset, 5 the launch render again (the factor again), 6-8
         * same-size resets; FSR4-SOLIZ then GAME TAA in each (FSR4-SOLIZ alone in 7 and 8); the player's pick and render
         * last (A'). Each reset is asked before the step it heads */
        g_f4k.multi = true;
        const int b = g_f4k.ltop, lo = 2;
        uint32_t bw, bh;
        f4k_rdim(b, &bw, &bh);
        snprintf(renders, sizeof(renders), "%u,720", bh);
        static const int k_mvk[4] = {667, 1500, 0, -1000};
        f4k_add_rs(UPS_FSR4, b, F4R_MVK_NONE, false); /* 1 */
        f4k_add_rs(UPS_TAA, b, F4R_MVK_NONE, false);
        f4k_add_rs(UPS_FSR4, b, F4R_MVK_NONE, true); /* 2 */
        f4k_add_rs(UPS_TAA, b, F4R_MVK_NONE, false);
        for (int pass = 0; pass < 2; pass++) /* 3 (720), then 5 (the launch render again) */
        {
            const int r = pass == 0 ? lo : b;
            f4k_add_rs(UPS_FSR4, r, F4R_MVK_NONE, false);
            f4k_add_rs(UPS_TAA, r, F4R_MVK_NONE, false);
            for (int k = 0; k < 4; k++)
                f4k_add_rs(UPS_FSR4, r, k_mvk[k], false);
            if (pass == 0) /* 4 */
            {
                f4k_add_rs(UPS_FSR4, lo, F4R_MVK_NONE, true);
                f4k_add_rs(UPS_TAA, lo, F4R_MVK_NONE, false);
            }
        }
        f4k_add_rs(UPS_FSR4, b, F4R_MVK_NONE, true); /* 6 */
        f4k_add_rs(UPS_TAA, b, F4R_MVK_NONE, false);
        f4k_add_rs(UPS_FSR4, b, F4R_MVK_NONE, true); /* 7 */
        f4k_add_rs(UPS_FSR4, b, F4R_MVK_NONE, true); /* 8 */
        f4k_add(saved, g_f4k.saved_eff, 0);          /* A': the player's pick and render back */
        if (g_f4k.saved_eff != b || __atomic_load_n(&g_ul_render_switches, __ATOMIC_ACQUIRE) != 0u)
            F4L("F4k: render-switch test: NOT a clean start - %s; live render switches so far %u (rswitch= in each "
                "line)\n",
                g_f4k.saved_eff != b ? "your render is not the launch render (the first state comes after a switch)"
                                     : "the render was switched live earlier this session",
                __atomic_load_n(&g_ul_render_switches, __ATOMIC_ACQUIRE));
    }
    else if (g_f4k.multi)
    {
        /* A, then by render (1440 -> 1080 -> 720: 3 resets at most), GAME TAA first in each; no GAME TAA at 720; a
         * shot equal to A dropped; the sweep on FSR4-SOLIZ (or the player's FSR4) at 1080 */
        const int sweep_r = 1;
        f4k_add_shot(saved, g_f4k.saved_eff, sweep, sweep_r);
        size_t rl = 0;
        renders[0] = 0;
        for (int r = g_f4k.ltop; r <= 2; r++)
        {
            uint32_t rw, rh;
            f4k_rdim(r, &rw, &rh);
            f4_cat(renders, sizeof(renders), &rl, "%s%u", r > g_f4k.ltop ? "," : "", rh);
            for (int i = 0; i < 3; i++)
            {
                const int u = k_order[i];
                if (u == UPS_TAA && r == 2 && !g_f4k.out4k) /* s8.84: at 4K, GAME TAA 720 -> 4K as the baseline */
                    continue;
                if (u != UPS_TAA && !f4_has_pair(u == UPS_FSR4FULL ? 1 : 0, rw, rh, sz[2], sz[3]))
                {
                    f4_cat(nochain, sizeof(nochain), &cl, "%s%s-%u", cl ? "," : "", f4k_ups_key(u), rh);
                    continue;
                }
                if (r == 0)
                    f4_cat(native, sizeof(native), &nl, "%s%s", nl ? "," : "", f4k_ups_key(u));
                if (u == saved && r == g_f4k.saved_eff)
                    continue;
                f4k_add_shot(u, r, sweep, sweep_r);
            }
        }
        f4k_add(saved, g_f4k.saved_eff, 0); /* A': the scene still the same? (and the pick and render restored) */
    }
    else
    {
        f4k_add_shot(saved, -1, sweep, -1);
        for (int i = 0; i < 3; i++)
            if (k_order[i] != saved)
                f4k_add_shot(k_order[i], -1, sweep, -1);
        f4k_add(saved, -1, 0); /* A': the scene still the same? (and the pick restored) */
        if (g_f4k.ltop < 0)
            F4L("F4k: no Render row at this launch - shooting the single-render set\n");
        else
            F4L("F4k: the multi-render set needs Output 1440P or 4K (now %ux%u) - shooting the single-render set\n",
                sz[2], sz[3]);
    }
    g_f4k.again_step = g_f4k.npicks - 1;
    /* s8.84: Frame gen held for the whole set (bit 2 of g_f4q_fg_hold; f4k_finish lets it go) */
    g_f4k.fg_held = __atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE);
    if (g_f4k.fg_held)
        __atomic_or_fetch(&g_f4q_fg_hold, 2u, __ATOMIC_ACQ_REL);
    f4k_mf("set kit=%s set=%s rswitch=%u launch=%ux%u out=%ux%u renders=%s native=%s nochain=%s yours=%s-%u fg=%s stage=%s",
           F4K_BUILD, rswitch ? "render-switch" : "upscalers", __atomic_load_n(&g_ul_render_switches, __ATOMIC_ACQUIRE),
           g_f4k.ltop >= 0 ? g_f4k.launch_w : 0u, g_f4k.ltop >= 0 ? g_f4k.launch_h : 0u, sz[2], sz[3], renders,
           !g_f4k.multi ? "-" : nl ? native : "none", cl ? nochain : "-", f4k_ups_key(saved), sz[1],
           g_f4k.fg_held ? "held" : "off", g_f4k.stage_kind == 1 ? "blocks" : "new");
    __atomic_store_n(&g_f4_sharp_force, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&g_f4_color_force, 0, __ATOMIC_RELEASE);
    F4L("F4k: Sharpness forced OFF for the upscaler shots (yours: %s)%s%s\n", k_f4_sharp_name[g_f4k.sharp_user],
        g_f4k.sharp_step >= 0 ? "; then LOW, MED, HIGH of " : "; no Sharpness sweep (RCAS not ready)",
        g_f4k.sharp_step >= 0 ? f4k_ups_key(sweep) : "");
    F4L("F4k: Color forced OFF for the upscaler shots (yours: %s)%s%s\n", k_f4_color_name[g_f4k.color_user],
        g_f4k.color_step >= 0 ? "; then SUBTLE, VIVID, CINEMA of " : "; no Color sweep (RCAS not ready or no room)",
        g_f4k.color_step >= 0 ? f4k_ups_key(sweep) : "");
    g_f4k.step = -1;
    g_f4k.nimg = 0;
    g_f4k.nfail = 0;
    g_f4k.first_img = -1;
    g_f4k.grab = 0;
    g_f4k.f_mark = g_flips;
    g_f4k.st = F4K_ARMING;
    g_menu_open = false; /* the menu goes; the shots start F4K_ARM_FRAMES later */
    __atomic_add_fetch(&g_menu_change, 1u, __ATOMIC_RELEASE);
    char list[640] = "";
    size_t ln = 0;
    for (int i = 0; i < g_f4k.npicks; i++)
    {
        uint32_t rw = 0, rh = 0;
        if (g_f4k.rsz[i] >= 0)
            f4k_rdim(g_f4k.rsz[i], &rw, &rh);
        char rt[32] = "";
        if (rh)
            snprintf(rt, sizeof(rt), "-%u", rh);
        if (g_f4k.mvk[i] != F4R_MVK_NONE) /* s8.85 */
        {
            const size_t l = strlen(rt);
            snprintf(rt + l, sizeof(rt) - l, "@k%d", g_f4k.mvk[i]);
        }
        f4_cat(list, sizeof(list), &ln, "%s%s%s%s%s%s", i ? ", " : "", g_f4k.rs_before[i] ? "reset+" : "",
               f4k_ups_key(g_f4k.picks[i]), rt,
               g_f4k.sharp_lv[i] == 1 ? "@low" : g_f4k.sharp_lv[i] == 2 ? "@med" : g_f4k.sharp_lv[i] == 3 ? "@high" : "",
               g_f4k.color_lv[i] == 1   ? "@subtle"
               : g_f4k.color_lv[i] == 2 ? "@vivid"
               : g_f4k.color_lv[i] == 3 ? "@cinema"
                                        : "");
    }
    F4L("F4k: armed - picks to shoot: %s (the first and the last are yours); render %ux%u -> %ux%u; staging %llu "
        "bytes; folder %s; %s\n",
        list, sz[0], sz[1], sz[2], sz[3], (unsigned long long)g_buf_bytes, g_f4k.dir,
        __atomic_load_n(&g_fg_hdr, __ATOMIC_ACQUIRE) ? "HDR 10-bit" : "SDR 8-bit");
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "F4k: comparison armed (%s): %s\n", list, g_f4k.dir);
    /* about 6 s a shot (s8.82) + ~5 s a render switch (s8.83: not measured yet - the first set's live_s says) */
    const int secs = ((g_f4k.npicks * (g_f4k.out4k ? 13 : 6) + (g_f4k.multi ? 15 : 0) + (rswitch ? 40 : 0)) + 4) / 5 * 5;
    f4k_last(which, "Running: stand still for about %d s.\nYour %s back at the end.", secs,
             g_f4k.multi ? "pick and render come" : "pick comes");
}
static void f4k_arm_fg(void)
{
    if (g_f4k.st != F4K_IDLE)
    {
        F4L("F4k: a frame gen set press while a set is being made - ignored\n");
        return;
    }
    if (!__atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE))
        return f4k_refuse(1, "Frame gen is not running this session");
    if (f4v_busy())
        return f4k_refuse(1, "a screenshot is being taken");
    if (__atomic_load_n(&g_capture_left, __ATOMIC_ACQUIRE) > 0 || g_cap_write_req)
        return f4k_refuse(1, "a frame capture runs");
    if (__atomic_load_n(&g_cal_state, __ATOMIC_ACQUIRE) != CAL_OFF)
        return f4k_refuse(1, "a calibration capture runs");
    if (g_cal_allocator == VK_NULL_HANDLE)
        return f4k_refuse(1, "no allocator yet");
    {
        /* s8.84 (THIET-KE-F4Q 7.2 point 3): mvcalib.inc cap_alloc takes CAP_IMGS display buffers from the kernel -
         * only with 64 MiB left beside them for the game (with Frame gen built the kernel stands at ~84) */
        uint64_t big = 0, k = 0;
        f4fg_free(&big, &k);
        const uint64_t need = (uint64_t)CAP_IMGS * (uint64_t)g_buf_bytes + (64ull << 20);
        if (k < need)
        {
            F4L("F4k: frame gen set: the kernel has %.1f MiB free, %.0f wanted (%d display buffers + 64 for the game)%s\n",
                (double)k / 1048576.0, (double)need / 1048576.0, CAP_IMGS,
                g_f4q_diet ? " - the diet store's set: the freeze capture (fsr4_f4s.inc)" : "");
#if G6_FSR4_FG
            /* F4s step 4 (design 5 row 4): on the diet store the set is frozen in place - the next generated frame
             * shown and P after it, no staging memory */
            if (g_f4q_diet)
            {
                const char *why = f4s_fz_ask();
                if (why)
                    return f4k_refuse(1, why);
                g_menu_open = false;
                __atomic_add_fetch(&g_menu_change, 1u, __ATOMIC_RELEASE);
                f4k_last(1, "Running: keep moving the camera. The next\ngenerated frame + the real one after it.");
                return;
            }
#endif
            return f4k_refuse(1, "not enough memory beside Frame gen");
        }
    }
    if (!f4k_open_set(true))
        return f4k_refuse(1, "cannot make the folder in /data");
    g_f4k.t0 = tsc();
    g_f4k.nimg = 0;
    g_f4k.nfail = 0;
    g_f4k.f_mark = g_flips;
    g_f4k.st = F4K_FG_WAIT;
    g_menu_open = false;
    __atomic_add_fetch(&g_menu_change, 1u, __ATOMIC_RELEASE);
    F4L("F4k: frame gen set armed - folder %s; keep the camera moving\n", g_f4k.dir);
    f4k_last(1, "Running: keep moving the camera.\nReal, generated, real are saved in a few seconds.");
}
static void f4k_fg_finish(const char *why)
{
    snprintf(g_cap_f4k_dir, sizeof(g_cap_f4k_dir), "%s", "");
    const unsigned long long s = (unsigned long long)(TSC_NS(g_f4k.t0, tsc()) / 1000000000ull);
    const int n = (int)g_capture_index;
    f4k_cap_free();
    f4k_mf("done=1 images=%d failed=%d total_s=%llu%s%s", n, why ? 1 : 0, s, why ? " note=" : "", why ? why : "");
    f4_mem_report("F4k: frame gen set staging freed", 0, true);
    if (why)
    {
        F4L("F4k: frame gen set: %s\n", why);
        f4k_last(1, "Last: no set - %s.\nKeep moving and press again.", why);
    }
    else
    {
        F4L("F4k: frame gen set: %d images written to %s, staging freed\n", n, g_f4k.dir);
        f4k_last(1, "Last: %d images (real, generated, real) in\n%s", n, g_f4k.dir);
    }
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "F4k: frame gen set %s: %s\n", why ? why : "done", g_f4k.dir);
    g_f4k.st = F4K_IDLE;
}

/* twice a second with the other switches (poll_live_switches): the remote switches, seen when they APPEAR */
static void f4k_poll(void)
{
    const bool go = sw_on(F4K_GO), fg = sw_on(F4K_FG_GO), rs = sw_on(F4R_KIT_GO);
    if (!g_f4k.go_init)
    {
        g_f4k.go_init = true;
        g_f4k.go_seen = go;
        g_f4k.go_fg_seen = fg;
        g_f4k.go_rs_seen = rs;
        return;
    }
    if (go && !g_f4k.go_seen)
        __atomic_add_fetch(&g_f4k_req, 1u, __ATOMIC_RELEASE);
    if (fg && !g_f4k.go_fg_seen)
        __atomic_add_fetch(&g_f4k_req_fg, 1u, __ATOMIC_RELEASE);
    if (rs && !g_f4k.go_rs_seen) /* s8.85 */
        __atomic_add_fetch(&g_f4r_kit_req, 1u, __ATOMIC_RELEASE);
    g_f4k.go_seen = go;
    g_f4k.go_fg_seen = fg;
    g_f4k.go_rs_seen = rs;
}
/* every loop of the frame worker (beside f4_tick) */
static void f4k_tick(void)
{
    const uint32_t req = __atomic_load_n(&g_f4k_req, __ATOMIC_ACQUIRE);
    if (req != g_f4k.req_seen)
    {
        g_f4k.req_seen = req;
        f4k_arm(false);
    }
    const uint32_t rrs = __atomic_load_n(&g_f4r_kit_req, __ATOMIC_ACQUIRE); /* s8.85: the render-switch test */
    if (rrs != g_f4k.req_rs_seen)
    {
        g_f4k.req_rs_seen = rrs;
        f4k_arm(true);
    }
    const uint32_t rfg = __atomic_load_n(&g_f4k_req_fg, __ATOMIC_ACQUIRE);
    if (rfg != g_f4k.req_fg_seen)
    {
        g_f4k.req_fg_seen = rfg;
        f4k_arm_fg();
    }
    const uint64_t now = tsc();
    switch (g_f4k.st)
    {
    case F4K_ARMING:
        if (g_flips - g_f4k.f_mark >= F4K_ARM_FRAMES)
            f4k_next_step();
        break;
    case F4K_RESET:
    {
        /* s8.85 (F4r P2): ask until upscale_live takes it (no reset open, the mode as applied, the game ready for one),
         * then wait until it has run - a reset closed by ul_poll or a slot-10 call inside one, both bytes clear */
        const uint64_t waited = TSC_NS(g_f4k.t_step, now);
        if (!g_f4k.rs_asked)
        {
            const uint64_t gen = __atomic_load_n(&g_ul_s10_reset_calls, __ATOMIC_ACQUIRE);
            const uint32_t done0 = __atomic_load_n(&g_ul_resets_done, __ATOMIC_ACQUIRE);
            if (ul_same_size_reset("F4r kit: same-size reset before a step", !g_f4k.rs_said))
            {
                g_f4k.rs_asked = true;
                g_f4k.rs_gen0 = gen;
                g_f4k.rs_done0 = done0;
                g_f4k.rs_t_ask = now;
            }
            g_f4k.rs_said = true;
        }
        else if ((__atomic_load_n(&g_ul_resets_done, __ATOMIC_ACQUIRE) != g_f4k.rs_done0 ||
                  __atomic_load_n(&g_ul_s10_reset_calls, __ATOMIC_ACQUIRE) != g_f4k.rs_gen0) &&
                 *(volatile uint8_t *)(uintptr_t)UL_RESET_PENDING == 0 && *(volatile uint8_t *)(uintptr_t)UL_IN_RESET == 0)
        {
            g_f4k.rs_done++;
            g_f4k.rs_step_done = g_f4k.step;
            const double ran_s = (double)TSC_NS(g_f4k.rs_t_ask, now) / 1e9;
            F4L("F4k: step %d/%d: the same-size reset ran %.1f s after the ask (%d in this set; live render switches %u, "
                "same-size resets %u)\n",
                g_f4k.step + 1, g_f4k.npicks, ran_s, g_f4k.rs_done, __atomic_load_n(&g_ul_render_switches, __ATOMIC_ACQUIRE),
                __atomic_load_n(&g_ul_same_resets, __ATOMIC_ACQUIRE));
            f4k_mf("reset rs=%d ran_s=%.1f slot10_in_resets=%llu", g_f4k.rs_done, ran_s,
                   (unsigned long long)__atomic_load_n(&g_ul_s10_reset_calls, __ATOMIC_ACQUIRE));
            g_f4k.step--; /* f4k_next_step comes back to this step, its reset done */
            f4k_next_step();
            break;
        }
        if (waited > F4R_RESET_TIMEOUT_S * 1000000000ull)
        {
            F4L("F4k: step %d/%d %s: FAILED - the same-size reset %s in %llu s - skipped\n", g_f4k.step + 1, g_f4k.npicks,
                f4k_ups_key(g_f4k.picks[g_f4k.step]), g_f4k.rs_asked ? "did not run" : "could not be asked",
                F4R_RESET_TIMEOUT_S);
            f4k_mf("step ups=%s failed=same-size-reset asked=%d", f4k_ups_key(g_f4k.picks[g_f4k.step]),
                   g_f4k.rs_asked ? 1 : 0);
            g_f4k.nfail++;
            f4k_next_step();
        }
        break;
    }
    case F4K_WAIT:
    {
        const int pick = g_f4k.picks[g_f4k.step];
        const int rstep = g_f4k.rsz[g_f4k.step];
        const uint64_t waited = TSC_NS(g_f4k.t_step, now);
        const int ust = ul_menu_state();
        /* s8.83: a render switch the game gave up on (after F4K_RGIVEUP_S: before ul_poll reads the new switches the
         * state is the older mode's), or a step past its time */
        const bool gave_up = g_f4k.rchange && ust == 2 && waited > F4K_RGIVEUP_S * 1000000000ull;
        if (gave_up ||
            waited > (g_f4k.rchange || g_f4k.out4k ? (g_f4k.out4k ? F4K_SWITCH_TIMEOUT_4K_S : F4K_RENDER_TIMEOUT_S)
                                                     : F4K_SWITCH_TIMEOUT_S) * 1000000000ull)
        {
            const bool again = g_f4k.step == g_f4k.again_step;
            uint32_t rs[4] = {};
            const bool rfail = rstep >= 0 && pick != UPS_OFF &&
                               (gave_up || !menu_ups_sizes(rs) || rs[0] != g_f4k.want_w || rs[1] != g_f4k.want_h);
            if (rfail)
            {
                if (again)
                {
                    g_f4k.restore_fail = true;
                    F4L("F4k: your render %ux%u did NOT come back (state %d) - set the Render row again\n",
                        g_f4k.want_w, g_f4k.want_h, ust);
                }
                else
                {
                    g_f4k.bad_rsz = rstep;
                    F4L("F4k: step %d/%d %s: FAILED - the render %ux%u did not come in %.1f s (state %d, running "
                        "%ux%u); the %up group is dropped\n",
                        g_f4k.step + 1, g_f4k.npicks, f4k_ups_key(pick), g_f4k.want_w, g_f4k.want_h,
                        (double)waited / 1e9, ust, rs[0], rs[1], g_f4k.want_h);
                }
                f4k_mf("step render=%u failed=render-switch state=%d ups=%s%s", g_f4k.want_h, ust, f4k_ups_key(pick),
                       again ? " again=1" : "");
            }
            else if (g_f4k.shape_odd && (pick == UPS_FSR4 || pick == UPS_FSR4FULL))
            {
                F4L("F4k: step %d/%d %s: the game's upscaler runs an extra pass (Focus?) - not shot\n", g_f4k.step + 1,
                    g_f4k.npicks, f4k_ups_key(pick));
                f4k_mf("step ups=%s failed=shape good=%u", f4k_ups_key(pick), g_f4k.good);
            }
            else
            {
                F4L("F4k: step %d/%d %s: FAILED - not live and settled after %.0f s (%u good checks); %s\n",
                    g_f4k.step + 1, g_f4k.npicks, f4k_ups_key(pick), (double)waited / 1e9, g_f4k.good,
                    again ? "your pick is set, the repeat shot is missing" : "skipped");
                f4k_mf("step ups=%s failed=timeout good=%u", f4k_ups_key(pick), g_f4k.good);
            }
            g_f4k.nfail++;
            f4k_next_step();
            break;
        }
        if (f4q_shape_odd_now())
            g_f4k.shape_odd = true;
        if (g_flips - g_f4k.f_check < F4K_CHECK_FRAMES)
            break;
        const uint64_t calls = __atomic_load_n(&g_f4c.calls, __ATOMIC_ACQUIRE),
                       ins = __atomic_load_n(&g_f4c.inserted, __ATOMIC_ACQUIRE);
        /* s8.83: and the step's render is the one running (OFF runs the launch render whatever the row says) */
        const bool live = f4k_live(pick, calls - g_f4k.chk_calls, ins - g_f4k.chk_ins) &&
                          (rstep < 0 || pick == UPS_OFF || f4k_render_ok(pick));
        if (live)
        {
            if (g_f4k.good == 0)
            {
                g_f4k.set_calls = g_f4k.chk_calls; /* the settle window starts at the window just judged */
                g_f4k.set_tsc = g_f4k.chk_tsc;
                if (g_f4k.live_s < 0.0)
                    g_f4k.live_s = (double)TSC_NS(g_f4k.t_step, now) / 1e9;
            }
            g_f4k.good++;
        }
        else
            g_f4k.good = 0; /* one window off: the 120 frames start again */
        g_f4k.f_check = g_flips;
        g_f4k.chk_calls = calls;
        g_f4k.chk_ins = ins;
        g_f4k.chk_tsc = now;
        if (g_f4k.good < F4K_SETTLE_CHECKS)
            break;
        /* settled: what this window measured goes into the image's line; the next frame is the shot */
        const double secs = (double)TSC_NS(g_f4k.set_tsc, now) / 1e9;
        const double fps = secs > 0.0 ? (double)(calls - g_f4k.set_calls) / secs : 0.0;
        double cms = -1.0, tms = -1.0, rms = -1.0;
        if (pick == UPS_FSR4 || pick == UPS_FSR4FULL)
            f4k_gpu_ms(&cms, &tms, &rms);
        f4_key K = {};
        uint64_t kc = 0, kt = 0;
        const bool have = f4_pub_read(&K, &kc, &kt);
        const int lv = __atomic_load_n(&g_f4_live_var, __ATOMIC_ACQUIRE);
        const bool again = g_f4k.step == g_f4k.again_step;
        const int slv = g_f4k.sharp_lv[g_f4k.step];
        const int clv = g_f4k.color_lv[g_f4k.step];
        const bool sharp = slv > 0, colour = clv > 0;
        const char *const sfx = again      ? "-again"
                                : slv == 1 ? "-sharp-low"
                                : slv == 2 ? "-sharp-med"
                                : slv == 3 ? "-sharp-high"
                                : clv == 1 ? "-color-subtle"
                                : clv == 2 ? "-color-vivid"
                                : clv == 3 ? "-color-cinema"
                                           : "";
        const int img = g_f4k.nimg;
        /* s8.83: NN-<ups>-<rh>[-sharp-<lv>|-again].raw in the multi-render set (OFF: the launch render) */
        char rht[40] = "";
        const uint32_t rh_shot = rstep < 0 ? 0u : pick == UPS_OFF ? g_f4k.launch_h : g_f4k.want_h;
        if (rh_shot)
            snprintf(rht, sizeof(rht), "-%u", rh_shot);
        {
            /* s8.85 (F4r): -k<n> the motion factor of the shot, -rs<m> the same-size resets so far in the set */
            const int smk = g_f4k.mvk[g_f4k.step];
            size_t rl = strlen(rht);
            if (smk != F4R_MVK_NONE)
                snprintf(rht + rl, sizeof(rht) - rl, "-k%d", smk);
            rl = strlen(rht);
            if (g_f4k.rswitch && g_f4k.rs_done > 0)
                snprintf(rht + rl, sizeof(rht) - rl, "-rs%d", g_f4k.rs_done);
        }
        snprintf(g_f4k.file, sizeof(g_f4k.file), "%s/%02d-%s%s%s.raw", g_f4k.dir, img, f4k_ups_key(pick), rht, sfx);
        char again_of[288] = "";
        if (again && g_f4k.first_img >= 0)
            snprintf(again_of, sizeof(again_of), " again_of=%02d", g_f4k.first_img);
        else if (sharp && g_f4k.sweep_base_img >= 0)
            snprintf(again_of, sizeof(again_of), " sharp_of=%02d", g_f4k.sweep_base_img);
        else if (colour && g_f4k.sweep_base_img >= 0)
            snprintf(again_of, sizeof(again_of), " color_of=%02d", g_f4k.sweep_base_img);
        /* F4l: the Sharpness this shot was taken at (only FSR4 picks have it), the player's, RCAS's GPU time */
        const int shn = (pick == UPS_FSR4 || pick == UPS_FSR4FULL) && g_f4.rcas_ok ? f4_sharp_now() : 0;
        const size_t aol = strlen(again_of);
        snprintf(again_of + aol, sizeof(again_of) - aol, " sharp=%s s=%.2f sharp_user=%s rcas_ms=%.2f",
                 shn == 0 ? "off" : shn == 1 ? "low" : shn == 2 ? "med" : "high", (double)k_f4_sharp_s[shn],
                 g_f4k.sharp_user == 0 ? "off" : g_f4k.sharp_user == 1 ? "low" : g_f4k.sharp_user == 2 ? "med" : "high",
                 shn ? rms : -1.0);
        {
            /* F4u: the Color this shot was taken at (only FSR4 picks have it) and the player's */
            static const char *const cn[4] = {"off", "subtle", "vivid", "cinema"};
            const int con = (pick == UPS_FSR4 || pick == UPS_FSR4FULL) && g_f4.rcas_ok ? f4_color_now() : 0;
            const size_t lc = strlen(again_of);
            snprintf(again_of + lc, sizeof(again_of) - lc, " color=%s color_user=%s grade=0x%08x", cn[con & 3],
                     cn[g_f4k.color_user & 3], con ? f4_grade_word() : 0u);
        }
        if (rh_shot)
        {
            const size_t l2 = strlen(again_of);
            snprintf(again_of + l2, sizeof(again_of) - l2, " rh=%u", rh_shot);
        }
        {
            /* s8.85 (F4r P5): how dirty the picture is - the session's live render switches; the motion factor; the
             * same-size resets so far in this set */
            const size_t l3 = strlen(again_of);
            snprintf(again_of + l3, sizeof(again_of) - l3, " rswitch=%u mvk=%d rs=%d",
                     __atomic_load_n(&g_ul_render_switches, __ATOMIC_ACQUIRE), f4r_mvk_now(), g_f4k.rs_done);
        }
        const int mode = g_ival[IT_MODE];
        snprintf(g_f4k.line, sizeof(g_f4k.line),
                 "img=%02d file=%02d-%s%s%s.raw kind=real ups=%s chain=%s rin=%ux%u rout=%ux%u mode=%d fg=%d gens=%u "
                 "fps=%.2f chain_ms=%.2f taa_ms=%.2f skip=%d shape=%u hdr=%d live_s=%.1f out=%u%s%s",
                 img, img, f4k_ups_key(pick), rht, sfx, f4k_ups_key(pick),
                 (pick == UPS_FSR4 || pick == UPS_FSR4FULL) && lv >= 0 && lv < F4_NVAR ? f4_var_tab[lv].name : "-",
                 have ? K.lw : 0u, have ? K.lh : 0u, have ? K.ow : 0u, have ? K.oh : 0u, mode,
                 __atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE) ? 1 : 0, (unsigned)g_gens, fps, cms, tms,
                 __atomic_load_n(&g_f4_skiptaa, __ATOMIC_ACQUIRE), __atomic_load_n(&g_f4q_shape_nd, __ATOMIC_ACQUIRE),
                 __atomic_load_n(&g_fg_hdr, __ATOMIC_ACQUIRE) ? 1 : 0,
                 g_f4k.live_s, have ? K.oh : 0u,
                 pick == UPS_FSR4 && have && K.ow * 10u >= K.lw * 25u ? " untrained=1" : "", again_of);
        F4L("F4k: step %d/%d %s: live after %.1f s; settled %u frames (%.1f fps%s); grabbing the next frame\n",
            g_f4k.step + 1, g_f4k.npicks, f4k_ups_key(pick), g_f4k.live_s, F4K_CHECK_FRAMES * F4K_SETTLE_CHECKS, fps,
            cms >= 0.0 ? ", chain GPU timed" : "");
        g_f4k.grab = 1;
        g_f4k.t_grab = now;
        g_f4k.st = F4K_GRAB;
        break;
    }
    case F4K_GRAB:
        if (g_f4k.grab == 2)
        {
            /* the seq and the copy time go on the line now that the frame is in */
            const size_t ln = strlen(g_f4k.line);
            snprintf(g_f4k.line + ln, sizeof(g_f4k.line) - ln, " seq=%llu copy_ms=%llu",
                     (unsigned long long)g_f4k.grab_seq, (unsigned long long)(g_f4k.copy_ns / 1000000ull));
            g_f4k.grab = 0;
            if (g_f4k.first_img < 0)
                g_f4k.first_img = g_f4k.nimg;
            if (g_f4k.step == g_f4k.again_step)
                g_f4k.again_img = g_f4k.nimg;
            if (g_f4k.sharp_step > 0 && g_f4k.step == g_f4k.sharp_step - 1)
                g_f4k.sweep_base_img = g_f4k.nimg; /* s8.82: the sweep's shots are set against it */
            g_f4k.nimg++;
            F4L("F4k: step %d/%d %s: grabbed frame %llu (copy %llu ms) -> %s\n", g_f4k.step + 1, g_f4k.npicks,
                f4k_ups_key(g_f4k.picks[g_f4k.step]), (unsigned long long)g_f4k.grab_seq,
                (unsigned long long)(g_f4k.copy_ns / 1000000ull), g_f4k.file);
            if (g_mv_writer_ok)
            {
                __atomic_store_n(&g_f4k_write_req, true, __ATOMIC_RELEASE);
                g_f4k.st = F4K_WRITE;
            }
            else
            {
                f4k_write_now(); /* no writer thread: here (the game waits for it) */
                f4k_next_step();
            }
        }
        else if (TSC_NS(g_f4k.t_grab, now) > F4K_GRAB_TIMEOUT_S * 1000000000ull)
        {
            g_f4k.grab = 0;
            F4L("F4k: step %d/%d: FAILED - no frame came in %llu s\n", g_f4k.step + 1, g_f4k.npicks,
                F4K_GRAB_TIMEOUT_S);
            f4k_mf("step ups=%s failed=no-frame", f4k_ups_key(g_f4k.picks[g_f4k.step]));
            g_f4k.nfail++;
            f4k_next_step();
        }
        break;
    case F4K_WRITE:
        if (!__atomic_load_n(&g_f4k_write_req, __ATOMIC_ACQUIRE))
            f4k_next_step();
        break;
    case F4K_FG_WAIT:
        if (g_flips - g_f4k.f_mark < F4K_FG_DELAY_FRAMES)
            break;
        if (g_gens < 1u)
        {
            f4k_fg_finish("no generated frames now (Mode)");
            break;
        }
        if (__atomic_load_n(&g_capture_left, __ATOMIC_ACQUIRE) > 0 || g_cap_write_req)
        {
            f4k_fg_finish("a frame capture runs");
            break;
        }
        f4_mem_report("F4k: before the frame gen set's staging", 3ull * g_buf_bytes, true);
        g_capture_index = 0;
        snprintf(g_cap_f4k_dir, sizeof(g_cap_f4k_dir), "%s", g_f4k.dir);
        if (!cap_alloc())
        {
            f4k_fg_finish("no memory for its staging (~100 MB)");
            break;
        }
        g_cap_have = 0;
        __atomic_store_n(&g_capture_left, CAPTURE_TRIES, __ATOMIC_RELEASE);
        F4L("F4k: frame gen set: capture armed (%d staging images)\n", g_cap_n);
        g_f4k.t_step = now;
        g_f4k.f_check = 0; /* F4K_FG_RUN: when both "over" signs were first seen */
        g_f4k.st = F4K_FG_RUN;
        break;
    case F4K_FG_RUN:
        /* the present thread ends a complete set with g_capture_left = 0 and THEN g_cap_write_req = true: over only
         * when both have said so for 200 ms (never freeing the staging under a set about to be written) */
        if (__atomic_load_n(&g_capture_left, __ATOMIC_ACQUIRE) == 0 && !g_cap_write_req)
        {
            if (g_f4k.f_check == 0)
                g_f4k.f_check = now;
            else if (TSC_NS(g_f4k.f_check, now) > 200000000ull && !g_cap_write_req)
                f4k_fg_finish(g_capture_index >= 3u ? nullptr : "no complete real-gen-real block");
        }
        else
        {
            g_f4k.f_check = 0;
            if (TSC_NS(g_f4k.t_step, now) > F4K_FG_TIMEOUT_S * 1000000000ull && !g_cap_write_req)
                __atomic_store_n(&g_capture_left, 0, __ATOMIC_RELEASE); /* given up: over after the 200 ms above */
        }
        break;
    default:
        break;
    }
}
