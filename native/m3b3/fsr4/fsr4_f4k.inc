/* F4k (FSR4 fork, owner 12-05: "tool comparison ... post bài lên x.com với facebook reddit"): the comparison capture.
 * Designed by Fable (ps5-fsr4-lite/THIET-KE-F4K-SO-SANH.md), coded by Opus. Included after fsr4_f4.inc (F4 builds).
 *
 * Upscaling > "Capture comparison" (or the switch /data/ps5-fg-compare-go appearing): with the camera still, the
 * display picture the game made (its post chain, tonemap and HUD, before our menu - the game's own buffer, or the ring
 * image on the frame-generation path) is saved once per upscaler: the player's pick first (A), then the others of
 * GAME TAA / FSR4-SOLIZ LITE / FSR 4.1.2, then the pick again (A' - the PC script compares A with A' to tell a scene
 * that moved). Each step: the Upscaler set exactly as a menu press does (g_ival + g_menu_values: the worker writes the
 * switches, upscale_live.inc / fsr4_f4.inc follow), then the pick must be live for 4 checks of 30 frames in a row
 * (120 frames: FSR4's history and exposure settle; a chain switch is F4c's free-then-build inside the reservation -
 * nothing here comes from it), then the next frame is copied into ONE staging buffer (33 MB, VMA, made at the press,
 * freed at the end) and written to /data/ps5-fg-compare/<stamp>/ by mvview's writer thread before the next step.
 * Upscaling > "Capture frame gen set" (or /data/ps5-fg-compare-fg-go): with Frame gen running and the camera moving,
 * the old /data/ps5-fg-capture set (real, generated, real) into a folder of its own; its staging is freed after.
 * Everything runs on the frame worker and the writer thread; the game's render thread is not touched. Files: raw
 * 64KB_R_X tiles as shown + manifest.txt, its last line "done=1"; ps5-fsr4-lite/tools/f4k_compare.py makes the
 * pictures. */
#define F4K_DIR "/data/ps5-fg-compare"
#define F4K_GO "/data/ps5-fg-compare-go"
#define F4K_FG_GO "/data/ps5-fg-compare-fg-go"
#define F4K_ARM_FRAMES 45u      /* after the menu closed: the player's hands off the pad */
#define F4K_CHECK_FRAMES 30u    /* a "live" check every 30 frames ... */
#define F4K_SETTLE_CHECKS 4u    /* ... and 4 of them in a row (120 frames) before the shot */
#define F4K_SWITCH_TIMEOUT_S 25ull
#define F4K_GRAB_TIMEOUT_S 5ull
#define F4K_FG_DELAY_FRAMES 90u /* the frame gen set: time to start moving the camera */
#define F4K_FG_TIMEOUT_S 30ull
#define F4K_BUILD "s8.82"

enum
{
    F4K_IDLE = 0,
    F4K_ARMING,  /* the menu closed, F4K_ARM_FRAMES to go */
    F4K_WAIT,    /* a step: switched, waiting for the pick to be live and settled */
    F4K_GRAB,    /* the next frame goes into the staging buffer (f4k_grab) */
    F4K_WRITE,   /* the writer thread writes it */
    F4K_FG_WAIT, /* the frame gen set: the delay */
    F4K_FG_RUN   /* ... the old capture runs into our folder */
};
static struct
{
    int st;
    uint32_t req_seen, req_fg_seen;
    bool go_init, go_seen, go_fg_seen;
    int saved;               /* the player's Upscaler pick at the press: the first shot and the last */
    int picks[10], npicks, step;
    /* F4l: the step that is A' (the pick again), the image it became, the player's Sharpness level at the press.
     * s8.82: the Sharpness sweep - right after the first shot of an FSR4 pick (the player's if FSR4 / FSR 4.1.2, else
     * FSR4-SOLIZ LITE) three more shots of it at LOW, MED, HIGH: sharp_step = the first of them (-1: none),
     * sharp_lv[step] = 1..3 on them (0: Sharpness OFF), sweep_base_img = the OFF shot they are set against */
    int again_step, sharp_step, again_img, sharp_user;
    int sharp_lv[10], sweep_base_img;
    uint64_t t0, t_step, t_grab, f_mark, f_check;
    uint64_t chk_calls, chk_ins, chk_tsc; /* the last check's counters */
    uint32_t good;                        /* live checks in a row */
    uint64_t set_calls, set_tsc;          /* the settle window's start (its frame rate) */
    double live_s;                        /* the switch to the first live check */
    VkBuffer buf;
    VmaAllocation mem;
    void *stage;
    char dir[64], stamp[24];
    int nimg, nfail, first_img; /* first_img: the image A' repeats */
    volatile int grab;          /* 0 nothing, 1 the next frame please (tick), 2 taken (f4k_grab) */
    uint64_t grab_seq, copy_ns;
    char file[96], line[512];   /* the image the writer writes, and its manifest line (write_ms appended) */
} g_f4k;

static const char *f4k_ups_key(int u)
{
    return u == UPS_TAA ? "taa" : u == UPS_FSR4 ? "fsr4" : u == UPS_FSR4FULL ? "fsr4full" : "off";
}
static const char *f4k_ups_label(int u)
{
    return u == UPS_TAA ? "GAME TAA" : u == UPS_FSR4 ? "FSR4-SOLIZ LITE" : u == UPS_FSR4FULL ? "FSR 4.1.2" : "OFF";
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
    memcpy(g_f4k_last[which & 1], t, sizeof(t));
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
        return st == 0 && lv >= 0 && lv < F4_NVAR && f4_var_tab[lv].family == fam && dcalls >= 10u &&
               dins * 10u >= dcalls * 9u;
    }
    default:
        return false;
    }
}
static void f4k_set_upscaler(int pick)
{
    mpad_lock();
    g_ival[IT_UPSCALER] = pick;
    mpad_unlock();
    __atomic_add_fetch(&g_menu_values, 1u, __ATOMIC_RELEASE); /* menu_poll writes the switches (this worker, the next poll) */
}
static bool f4k_stage_alloc(void)
{
    if (g_cal_allocator == VK_NULL_HANDLE)
        return false;
    VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = (VkDeviceSize)g_buf_bytes;
    bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    VmaAllocationCreateInfo aci = {};
    aci.usage = VMA_MEMORY_USAGE_CPU_TO_GPU;
    aci.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo info = {};
    const VkResult r = vmaCreateBuffer(g_cal_allocator, &bci, &aci, &g_f4k.buf, &g_f4k.mem, &info);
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
           F4K_CHECK_FRAMES * F4K_SETTLE_CHECKS, fg ? "" : " sharp_forced=1");
    return true;
}
static void f4k_refuse(int which, const char *why)
{
    F4L("F4k: refused: %s\n", why);
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "F4k: %s refused: %s\n", which ? "frame gen set" : "comparison", why);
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

static void f4k_finish(const char *how)
{
    __atomic_store_n(&g_f4_sharp_force, -1, __ATOMIC_RELEASE); /* F4l: the player's Sharpness again */
    const unsigned long long s = (unsigned long long)(TSC_NS(g_f4k.t0, tsc()) / 1000000000ull);
    f4k_stage_free();
    f4k_mf("done=1 images=%d failed=%d total_s=%llu%s%s", g_f4k.nimg, g_f4k.nfail, s, how ? " note=" : "",
           how ? how : "");
    f4_mem_report("F4k: staging freed", 0, true);
    F4L("F4k: done - %d images, %d steps failed, %llu s, staging freed; folder %s\n", g_f4k.nimg, g_f4k.nfail, s,
        g_f4k.dir);
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "F4k: comparison done - %d images, %d failed, %llu s: %s\n",
         g_f4k.nimg, g_f4k.nfail, s, g_f4k.dir);
    f4k_last(0, "Last: %d images in %llu s%s. Files in\n%s", g_f4k.nimg, s,
             g_f4k.nfail ? " (some failed)" : "", g_f4k.dir);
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
            F4L("F4k: Sharpness %s for one more shot of %s (sweep %d/3)\n", k_f4_sharp_name[lvl], f4k_ups_key(pick), lvl);
        }
        else
            __atomic_store_n(&g_f4_sharp_force, 0, __ATOMIC_RELEASE); /* the upscaler shots: OFF, as F4l */
        /* a chain for the pair running now (known only while a live pick runs: OFF at a post = render launch is
         * below the post chain FSR4 needs - the GAME TAA step before raises it) */
        if ((pick == UPS_FSR4 || pick == UPS_FSR4FULL) && MENU_UPS_LIVE(g_ival[IT_UPSCALER]))
        {
            uint32_t sz[4];
            if (menu_ups_sizes(sz) && !f4_has_pair(pick == UPS_FSR4FULL ? 1 : 0, sz[0], sz[1], sz[2], sz[3]))
            {
                F4L("F4k: step %d/%d %s: no chain for %ux%u -> %ux%u - skipped\n", g_f4k.step + 1, g_f4k.npicks,
                    f4k_ups_key(pick), sz[0], sz[1], sz[2], sz[3]);
                f4k_mf("step ups=%s skipped=no-chain rin=%ux%u rout=%ux%u", f4k_ups_key(pick), sz[0], sz[1], sz[2],
                       sz[3]);
                if (!again)
                    continue;
            }
        }
        if (g_ival[IT_UPSCALER] != pick)
            f4k_set_upscaler(pick);
        g_f4k.t_step = tsc();
        g_f4k.f_check = g_flips;
        g_f4k.chk_calls = __atomic_load_n(&g_f4c.calls, __ATOMIC_ACQUIRE);
        g_f4k.chk_ins = __atomic_load_n(&g_f4c.inserted, __ATOMIC_ACQUIRE);
        g_f4k.chk_tsc = g_f4k.t_step;
        g_f4k.good = 0;
        g_f4k.live_s = -1.0;
        g_f4k.st = F4K_WAIT;
        F4L("F4k: step %d/%d %s%s: switch asked\n", g_f4k.step + 1, g_f4k.npicks, f4k_ups_key(pick),
            again                            ? " (your pick again)"
            : lvl == 1                       ? " (Sharpness LOW)"
            : lvl == 2                       ? " (Sharpness MED)"
            : lvl == 3                       ? " (Sharpness HIGH)"
            : g_f4k.step == 0                ? " (yours)"
                                             : "");
        return;
    }
}
static void f4k_arm(void)
{
    if (g_f4k.st != F4K_IDLE)
    {
        F4L("F4k: a press while a set is being made - ignored\n");
        return;
    }
    uint32_t sz[4];
    const int saved = g_ival[IT_UPSCALER];
    if (g_mv_pssr || saved == UPS_PSSR)
        return f4k_refuse(0, "PSSR runs");
    if (!menu_ul_ready())
        return f4k_refuse(0, "the game's upscaler is not hooked");
    if (ul_menu_state() != 0)
        return f4k_refuse(0, "the upscaler is switching");
    if (g_f4.phase == F4P_BUILDING || g_f4.phase == F4P_DRAINING)
        return f4k_refuse(0, "an FSR4 chain is being built");
    if (__atomic_load_n(&g_capture_left, __ATOMIC_ACQUIRE) > 0 || g_cap_write_req)
        return f4k_refuse(0, "a frame capture runs");
    if (__atomic_load_n(&g_cal_state, __ATOMIC_ACQUIRE) != CAL_OFF)
        return f4k_refuse(0, "a calibration capture runs");
    if (!menu_ups_sizes(sz))
        return f4k_refuse(0, "the upscaler's sizes are not known yet");
    const uint64_t t0 = tsc();
    f4_mem_report("F4k: before the staging buffer", g_buf_bytes, true);
    if (!f4k_stage_alloc())
        return f4k_refuse(0, "no memory for the staging buffer");
    if (!f4k_open_set(false))
    {
        f4k_stage_free();
        return f4k_refuse(0, "cannot make the folder in /data");
    }
    g_f4k.t0 = t0;
    g_f4k.saved = saved;
    g_f4k.npicks = 0;
    /* F4l: the upscaler shots at Sharpness OFF (GAME TAA has no sharpening in this build: the same footing for all).
     * s8.82: right after the first shot of the sweep's pick, three more of it at LOW, MED, HIGH (the shot before them
     * is the OFF one they are set against, the nearest in time); A' stays the last step (the stillness check spans the
     * whole set, and the player's pick comes back) */
    g_f4k.sharp_user = __atomic_load_n(&g_f4_sharp, __ATOMIC_ACQUIRE) & 3;
    g_f4k.sharp_step = -1;
    g_f4k.again_img = -1;
    g_f4k.sweep_base_img = -1;
    for (int i = 0; i < 10; i++)
        g_f4k.sharp_lv[i] = 0;
    const int sweep = !g_f4.rcas_ok ? -1 : (saved == UPS_FSR4 || saved == UPS_FSR4FULL) ? saved : UPS_FSR4;
    static const int k_order[3] = {UPS_TAA, UPS_FSR4, UPS_FSR4FULL};
    for (int i = -1; i < 3; i++)
    {
        const int u = i < 0 ? saved : k_order[i];
        if (i >= 0 && u == saved)
            continue;
        g_f4k.picks[g_f4k.npicks++] = u;
        if (u == sweep && g_f4k.sharp_step < 0)
        {
            g_f4k.sharp_step = g_f4k.npicks;
            for (int lv = 1; lv <= 3; lv++)
            {
                g_f4k.sharp_lv[g_f4k.npicks] = lv;
                g_f4k.picks[g_f4k.npicks++] = u;
            }
        }
    }
    g_f4k.picks[g_f4k.npicks++] = saved; /* A': the scene still the same? (and the pick restored) */
    g_f4k.again_step = g_f4k.npicks - 1;
    __atomic_store_n(&g_f4_sharp_force, 0, __ATOMIC_RELEASE);
    F4L("F4k: Sharpness forced OFF for the upscaler shots (yours: %s)%s%s\n", k_f4_sharp_name[g_f4k.sharp_user],
        g_f4k.sharp_step >= 0 ? "; then LOW, MED, HIGH of " : "; no Sharpness sweep (RCAS not ready)",
        g_f4k.sharp_step >= 0 ? f4k_ups_key(sweep) : "");
    g_f4k.step = -1;
    g_f4k.nimg = 0;
    g_f4k.nfail = 0;
    g_f4k.first_img = -1;
    g_f4k.grab = 0;
    g_f4k.f_mark = g_flips;
    g_f4k.st = F4K_ARMING;
    g_menu_open = false; /* the menu goes; the shots start F4K_ARM_FRAMES later */
    __atomic_add_fetch(&g_menu_change, 1u, __ATOMIC_RELEASE);
    char list[160] = "";
    size_t ln = 0;
    for (int i = 0; i < g_f4k.npicks; i++)
        f4_cat(list, sizeof(list), &ln, "%s%s%s", i ? ", " : "", f4k_ups_key(g_f4k.picks[i]),
               g_f4k.sharp_lv[i] == 1 ? "@low" : g_f4k.sharp_lv[i] == 2 ? "@med" : g_f4k.sharp_lv[i] == 3 ? "@high" : "");
    F4L("F4k: armed - picks to shoot: %s (the first and the last are yours); render %ux%u -> %ux%u; staging %llu "
        "bytes; folder %s; %s\n",
        list, sz[0], sz[1], sz[2], sz[3], (unsigned long long)g_buf_bytes, g_f4k.dir,
        __atomic_load_n(&g_fg_hdr, __ATOMIC_ACQUIRE) ? "HDR 10-bit" : "SDR 8-bit");
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "F4k: comparison armed (%s): %s\n", list, g_f4k.dir);
    f4k_last(0, g_f4k.sharp_step >= 0 ? "Running: stand still for about 50 s.\nYour pick comes back at the end."
                                       : "Running: stand still for about 30 s.\nYour pick comes back at the end.");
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
    if (__atomic_load_n(&g_capture_left, __ATOMIC_ACQUIRE) > 0 || g_cap_write_req)
        return f4k_refuse(1, "a frame capture runs");
    if (__atomic_load_n(&g_cal_state, __ATOMIC_ACQUIRE) != CAL_OFF)
        return f4k_refuse(1, "a calibration capture runs");
    if (g_cal_allocator == VK_NULL_HANDLE)
        return f4k_refuse(1, "no allocator yet");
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
    const bool go = sw_on(F4K_GO), fg = sw_on(F4K_FG_GO);
    if (!g_f4k.go_init)
    {
        g_f4k.go_init = true;
        g_f4k.go_seen = go;
        g_f4k.go_fg_seen = fg;
        return;
    }
    if (go && !g_f4k.go_seen)
        __atomic_add_fetch(&g_f4k_req, 1u, __ATOMIC_RELEASE);
    if (fg && !g_f4k.go_fg_seen)
        __atomic_add_fetch(&g_f4k_req_fg, 1u, __ATOMIC_RELEASE);
    g_f4k.go_seen = go;
    g_f4k.go_fg_seen = fg;
}
/* every loop of the frame worker (beside f4_tick) */
static void f4k_tick(void)
{
    const uint32_t req = __atomic_load_n(&g_f4k_req, __ATOMIC_ACQUIRE);
    if (req != g_f4k.req_seen)
    {
        g_f4k.req_seen = req;
        f4k_arm();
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
    case F4K_WAIT:
    {
        const int pick = g_f4k.picks[g_f4k.step];
        if (TSC_NS(g_f4k.t_step, now) > F4K_SWITCH_TIMEOUT_S * 1000000000ull)
        {
            const bool again = g_f4k.step == g_f4k.again_step;
            F4L("F4k: step %d/%d %s: FAILED - not live and settled after %llu s (%u good checks); %s\n",
                g_f4k.step + 1, g_f4k.npicks, f4k_ups_key(pick), F4K_SWITCH_TIMEOUT_S, g_f4k.good,
                again ? "your pick is set, the repeat shot is missing" : "skipped");
            f4k_mf("step ups=%s failed=timeout good=%u", f4k_ups_key(pick), g_f4k.good);
            g_f4k.nfail++;
            f4k_next_step();
            break;
        }
        if (g_flips - g_f4k.f_check < F4K_CHECK_FRAMES)
            break;
        const uint64_t calls = __atomic_load_n(&g_f4c.calls, __ATOMIC_ACQUIRE),
                       ins = __atomic_load_n(&g_f4c.inserted, __ATOMIC_ACQUIRE);
        const bool live = f4k_live(pick, calls - g_f4k.chk_calls, ins - g_f4k.chk_ins);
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
        const bool sharp = slv > 0;
        const char *const sfx = again      ? "-again"
                                : slv == 1 ? "-sharp-low"
                                : slv == 2 ? "-sharp-med"
                                : slv == 3 ? "-sharp-high"
                                           : "";
        const int img = g_f4k.nimg;
        snprintf(g_f4k.file, sizeof(g_f4k.file), "%s/%02d-%s%s.raw", g_f4k.dir, img, f4k_ups_key(pick), sfx);
        char again_of[96] = "";
        if (again && g_f4k.first_img >= 0)
            snprintf(again_of, sizeof(again_of), " again_of=%02d", g_f4k.first_img);
        else if (sharp && g_f4k.sweep_base_img >= 0)
            snprintf(again_of, sizeof(again_of), " sharp_of=%02d", g_f4k.sweep_base_img);
        /* F4l: the Sharpness this shot was taken at (only FSR4 picks have it), the player's, RCAS's GPU time */
        const int shn = (pick == UPS_FSR4 || pick == UPS_FSR4FULL) && g_f4.rcas_ok ? f4_sharp_now() : 0;
        const size_t aol = strlen(again_of);
        snprintf(again_of + aol, sizeof(again_of) - aol, " sharp=%s s=%.2f sharp_user=%s rcas_ms=%.2f",
                 shn == 0 ? "off" : shn == 1 ? "low" : shn == 2 ? "med" : "high", (double)k_f4_sharp_s[shn],
                 g_f4k.sharp_user == 0 ? "off" : g_f4k.sharp_user == 1 ? "low" : g_f4k.sharp_user == 2 ? "med" : "high",
                 shn ? rms : -1.0);
        const int mode = g_ival[IT_MODE];
        snprintf(g_f4k.line, sizeof(g_f4k.line),
                 "img=%02d file=%02d-%s%s.raw kind=real ups=%s chain=%s rin=%ux%u rout=%ux%u mode=%d fg=%d gens=%u "
                 "fps=%.2f chain_ms=%.2f taa_ms=%.2f skip=%d hdr=%d live_s=%.1f%s",
                 img, img, f4k_ups_key(pick), sfx, f4k_ups_key(pick),
                 (pick == UPS_FSR4 || pick == UPS_FSR4FULL) && lv >= 0 && lv < F4_NVAR ? f4_var_tab[lv].name : "-",
                 have ? K.lw : 0u, have ? K.lh : 0u, have ? K.ow : 0u, have ? K.oh : 0u, mode,
                 __atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE) ? 1 : 0, (unsigned)g_gens, fps, cms, tms,
                 __atomic_load_n(&g_f4_skiptaa, __ATOMIC_ACQUIRE), __atomic_load_n(&g_fg_hdr, __ATOMIC_ACQUIRE) ? 1 : 0,
                 g_f4k.live_s, again_of);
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
