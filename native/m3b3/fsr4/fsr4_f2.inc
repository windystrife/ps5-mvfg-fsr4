/* fsr4_f2.inc - F2 + F3 of the FSR4 fork (THIET-KE-FSR4-MVFG.md section 7), included by fsr4_f1.inc (its helpers and
 * the chain tables) when G6_FSR4_F2=1. Frame generation stays off (the owner's rule until FSR4 upscales in game).
 *
 * F2: the student chain (S3_stuq, 13 kernels) on the game's OWN frames, its inputs read through the game's own
 *     descriptors (raw views, as mvview.inc does), its output and the game's images written to /data/fsr4/f2/ for the
 *     comparison images, and timed on real input:
 *       a. native: the game as launched (render 2560x1440, its TAA at 1440p) - colour, motion, the TAA's output
 *          and FSR4 on the 1440p colour (scale 1);
 *       b. GAME TAA at render 1080p, through mvfg's own live render switch (upscale_live.inc: the game's reset): 8
 *          caught frames, FSR4 with its history carried (the first one resets it); frames 0 and 7 written;
 *       c. back to native (the switch off; the slot-10 hook out).
 *     How a frame is caught (F2b): right after a fresh apply call, the test thread submits its copies of the game's
 *     images on its own queue, nothing held. The GPU runs submissions in order, so the copies run after the game's
 *     work submitted before them (the frame before that apply: its descriptors and jitter are the ones used), and
 *     the game is not stopped. F2 (12-04) held the render thread instead: the game's queued GPU work then waited on
 *     that very thread, the copies queued behind it never ran (DEVICE_LOST after 2.2 s) and the console went down
 *     later. Each copy is its own submission with a log line before it; the first failure stops every GPU step and
 *     keeps every resource (f2_gpu_dead: a lost submission may still reference them).
 * F3: the TAA's data, logged: every apply call goes into a 64-frame ring (the 22 input words, the 7 returned
 *     pointers, the upscaler's +0x58..+0x88 before the call, +0x40..+0x1ff after it). From the game's code
 *     (0x62eae60): the apply rotates the 7 image slots +0x58..+0x88 and copies them to returned[0..6] at its end;
 *     returned[0] is the image the post chain reads (upscale_live.inc measures its size), the jitter is +0xf8 (2
 *     floats, from the 16-byte table at +0x190, index by frame), sizes +0x44..+0x50, scales +0x90/+0x94, the frame
 *     counter +0x1c8 (mod +0x1c0). Only the descriptors already known to be image objects are followed (inputs
 *     +0x00 / +0x08 / +0x28 and returned[0]): a guessed pointer that is not mapped would fault inside the game.
 * Also: /data/ps5-fg-status.txt once a second for the OnionHEN Mod overlay (fg=0 in this build; see
 * feedback-fg-on-onionhen-overlay), from its own thread, for the whole session. */

#define F2_DIR "/data/fsr4/f2"
#define F2_STATUS "/data/ps5-fg-status.txt"
#define F2_RING 64u
#define F2_SEQ 8 /* caught frames in a row at render 1080p */
#define F2L F1L

struct f2_frame
{
    volatile uint64_t call; /* written last; 0 while the hook writes the slot */
    uint64_t tsc, a, b;
    uint64_t in[22];         /* inputs +0x00..+0xa8 */
    uint64_t pre[7], res[7]; /* upscaler +0x58..+0x88 before the call; returned[0..6] after it */
    uint32_t words[3][8];    /* colour (in+0x00), depth (in+0x08), motion (in+0x28) descriptors */
    uint32_t outw[8];        /* returned[0]'s descriptor */
    uint32_t bf[112];        /* upscaler +0x40..+0x1ff after the call */
};
static f2_frame g_f2_ring[F2_RING];
static volatile uint64_t g_f2_calls = 0;
static uint64_t g_f2_orig = 0;
static bool g_f2_gpu_dead = false; /* a submission failed: no more GPU work, nothing freed (fsr4_f1.inc's END) */
static uint32_t g_f2_catches = 0, g_f2_copy_fail = 0, g_f2_stale = 0, g_f2_late = 0;
static const char *g_f2_why = "";     /* why g_f2_gpu_dead was set (the SUMMARY line) */
static bool g_f2_probed = false;       /* the control + probe steps ran (the first caught frame) */
static bool g_f2_copied = false;       /* full copies of the game's images worked once, alone in their submissions */
static uint32_t g_f2_barrier0 = 0;     /* ps5vk's per-dispatch barrier at setup (1 = on) */
static bool g_f2_barrier_lost = false; /* a late step made ps5vk drop it: later chain results are not trusted */
extern "C" uint32_t ps5vk_debug_compute_barrier(VkDevice device);

/* an image object's 8-word descriptor (obj -> +8 -> +0x28 -> +0x18), zeros when a link is missing */
static inline void f2_desc(uint64_t obj, uint32_t w[8])
{
    const uint64_t desc = mv_ld(mv_ld(mv_ld(obj, 8), 0x28), 0x18);
    for (int j = 0; j < 4; j++)
    {
        const uint64_t q = mv_ld(desc, (uint64_t)j * 8u);
        w[2 * j] = (uint32_t)q;
        w[2 * j + 1] = (uint32_t)(q >> 32);
    }
}
static inline float f2_f(uint32_t bits)
{
    float v;
    memcpy(&v, &bits, 4);
    return v;
}

/* in place of the fallback upscaler's apply (slot 13): the ring and mvfg's size tracking (never waits) */
static uint64_t f2_apply_hook(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f)
{
    const uint64_t call = g_f2_calls + 1u; /* one render thread calls this */
    f2_frame &F = g_f2_ring[call % F2_RING];
    F.call = 0;
    __atomic_thread_fence(__ATOMIC_RELEASE);
    F.tsc = tsc();
    F.a = a;
    F.b = b;
    const bool okc = mv_plausible(c);
    for (int i = 0; i < 22; i++)
        F.in[i] = okc ? ((const volatile uint64_t *)(uintptr_t)c)[i] : 0u;
    for (int k = 0; k < 7; k++)
        F.pre[k] = mv_ld(b, 0x58u + 8u * (uint64_t)k);
    f2_desc(F.in[0], F.words[0]);
    f2_desc(F.in[1], F.words[1]);
    f2_desc(F.in[5], F.words[2]);
    (void)ul_apply_before(b);
    const uint64_t r = ((mv_fn6_t)g_f2_orig)(a, b, c, d, e, f);
    ul_apply_after(a, b);
    for (int k = 0; k < 7; k++)
        F.res[k] = mv_ld(a, 8u * (uint64_t)k);
    f2_desc(F.res[0], F.outw);
    for (int i = 0; i < 112; i++)
        F.bf[i] = ul_ld32(b, 0x40u + 4u * (uint64_t)i);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    F.call = call;
    __atomic_store_n(&g_f2_calls, call, __ATOMIC_RELEASE);
    g_mv_calls = call; /* upscale_live.inc's lines count apply calls */
    return r;
}

/* slot 13 of the fallback upscaler's vtable -> f2_apply_hook (as mv_install_hook; the RELRO page lifted for the store) */
static bool f2_install_hook(bool say)
{
    const uint64_t active = *(volatile uint64_t *)(uintptr_t)MV_ACTIVE_ADDR;
    const uint64_t vptr = mv_plausible(active) ? *(volatile uint64_t *)(uintptr_t)active : 0;
    const uint64_t cur = *(volatile uint64_t *)(uintptr_t)MV_APPLY_SLOT;
    if (vptr != MV_VT_FALLBACK || cur != MV_APPLY_ORIG)
    {
        if (say)
            F2L("  apply hook: not yet (active upscaler %#llx, vptr %#llx, slot 13 %#llx; want vptr %#llx, slot %#llx)\n",
                (unsigned long long)active, (unsigned long long)vptr, (unsigned long long)cur,
                (unsigned long long)MV_VT_FALLBACK, (unsigned long long)MV_APPLY_ORIG);
        return false;
    }
    g_f2_orig = cur;
    const uint64_t page = MV_APPLY_SLOT & ~0x3fffull;
    if (mprotect((void *)(uintptr_t)page, 0x4000, 0x3) != 0)
    {
        F2L("  apply hook: mprotect refused the vtable page\n");
        return false;
    }
    *(volatile uint64_t *)(uintptr_t)MV_APPLY_SLOT = (uint64_t)(uintptr_t)&f2_apply_hook;
    const int back = mprotect((void *)(uintptr_t)page, 0x4000, 0x1);
    F2L("  apply hook in: slot 13 %#llx -> %#llx (RELRO back rc %d)\n", (unsigned long long)MV_APPLY_SLOT,
        (unsigned long long)*(volatile uint64_t *)(uintptr_t)MV_APPLY_SLOT, back);
    return true;
}

/* a consistent copy of the ring slot of call n (false: overwritten or never written) */
static bool f2_get(uint64_t n, f2_frame *out)
{
    if (n == 0)
        return false;
    const f2_frame &F = g_f2_ring[n % F2_RING];
    if (F.call != n)
        return false;
    memcpy((void *)out, (const void *)&F, sizeof(*out));
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    return F.call == n && out->call == n;
}
static uint64_t f2_calls(void)
{
    return __atomic_load_n(&g_f2_calls, __ATOMIC_ACQUIRE);
}

/* ---------------------------------------------------------------- F3: the log */
static void f2_desc_str(const uint32_t w[8], char *s, size_t n)
{
    uint32_t dw = 0, dh = 0;
    if (w[1] | w[2])
        mv_desc_size(w[1], w[2], &dw, &dh);
    snprintf(s, n, "%ux%u fmt %u", dw, dh, (w[1] >> 20) & 0x1ffu);
}
static void f3_log_ring(const char *what, uint32_t frames)
{
    const uint64_t last = f2_calls();
    F2L("F3 ring (%s): the last %u apply calls - call, ms since the one before, render, post, scales +0x90/+0x94, "
        "jitter +0xf8, frame counter +0x1c8 mod +0x1c0, returned[0] and its descriptor, the base words (dword 0) of "
        "returned[0] / colour / motion / depth (do they alternate?)\n",
        what, frames);
    uint64_t prev_tsc = 0;
    for (uint64_t n = last >= frames ? last - frames + 1u : 1u; n <= last; n++)
    {
        f2_frame F;
        if (!f2_get(n, &F))
            continue;
        char d0[48];
        f2_desc_str(F.outw, d0, sizeof(d0));
        F2L("  %llu %6.2f | %ux%u %ux%u | %.6f %.6f | %+.6f %+.6f | %u %u | %#llx %s | %08x %08x %08x %08x\n",
            (unsigned long long)n, prev_tsc ? (double)TSC_NS(prev_tsc, F.tsc) / 1e6 : 0.0, F.bf[1], F.bf[2], F.bf[3],
            F.bf[4], (double)f2_f(F.bf[20]), (double)f2_f(F.bf[21]), (double)f2_f(F.bf[46]), (double)f2_f(F.bf[47]),
            F.bf[98], F.bf[96], (unsigned long long)F.res[0], d0, F.outw[0], F.words[0][0], F.words[2][0],
            F.words[1][0]);
        prev_tsc = F.tsc;
    }
}
static void f3_log_frame(const char *what, const f2_frame &F)
{
    F2L("F3 frame %llu (%s): result %#llx, upscaler %#llx\n", (unsigned long long)F.call, what, (unsigned long long)F.a,
        (unsigned long long)F.b);
    for (int i = 0; i < 22; i++)
        F2L("  in+0x%02x %016llx  as floats %+g %+g\n", i * 8, (unsigned long long)F.in[i],
            (double)f2_f((uint32_t)F.in[i]), (double)f2_f((uint32_t)(F.in[i] >> 32)));
    for (int k = 0; k < 7; k++)
        F2L("  slot +0x%02x before %#llx | returned[%d] %#llx\n", 0x58 + 8 * k, (unsigned long long)F.pre[k], k,
            (unsigned long long)F.res[k]);
    const uint32_t *ws[4] = {F.words[0], F.words[1], F.words[2], F.outw};
    static const char *const wn[4] = {"input colour", "input depth ", "input motion", "returned[0] "};
    for (int t = 0; t < 4; t++)
    {
        char d[48];
        f2_desc_str(ws[t], d, sizeof(d));
        F2L("  %s: %s | words %08x %08x %08x %08x %08x %08x %08x %08x\n", wn[t], d, ws[t][0], ws[t][1], ws[t][2],
            ws[t][3], ws[t][4], ws[t][5], ws[t][6], ws[t][7]);
    }
    for (int i = 0; i < 112; i += 8)
        F2L("  up+0x%03x %08x %08x %08x %08x %08x %08x %08x %08x\n", 0x40 + 4 * i, F.bf[i], F.bf[i + 1], F.bf[i + 2],
            F.bf[i + 3], F.bf[i + 4], F.bf[i + 5], F.bf[i + 6], F.bf[i + 7]);
}

/* ---------------------------------------------------------------- the status file (OnionHEN Mod overlay) */
static void *f2_status_thread(void *)
{
    uint64_t seq = 0, last_calls = f2_calls(), last_tsc = tsc();
    for (;;)
    {
        usleep(1000000);
        const uint64_t now = tsc(), calls = f2_calls();
        const double s = (double)TSC_NS(last_tsc, now) / 1e9;
        const double fps = s > 0.0 ? (double)(calls - last_calls) / s : 0.0;
        last_calls = calls;
        last_tsc = now;
        uint32_t rw = 0, rh = 0, pw = 0, ph = 0;
        f2_frame F;
        if (f2_get(calls, &F))
        {
            rw = F.bf[1];
            rh = F.bf[2];
            pw = F.bf[3];
            ph = F.bf[4];
        }
        const unsigned c100 = (unsigned)(fps * 100.0 + 0.5);
        char line[256];
        const int n = snprintf(line, sizeof(line),
                               "v=1 seq=%llu fg=0 eng=- gens=0 base=%u out=%u hz=- ups=%s rin=%ux%u rout=%ux%u\n",
                               (unsigned long long)++seq, c100, c100,
                               __atomic_load_n(&g_ul_on, __ATOMIC_ACQUIRE) ? "taa" : "off", rw, rh, pw, ph);
        const int fd = open(F2_STATUS ".tmp", O_WRONLY | O_CREAT | O_TRUNC, 0777);
        if (fd >= 0)
        {
            (void)!write(fd, line, (size_t)n);
            close(fd);
            (void)rename(F2_STATUS ".tmp", F2_STATUS);
        }
    }
    return nullptr;
}
static void f2_status_start(void)
{
    const size_t bytes = 256u * 1024u;
    void *stk = malloc(bytes); /* >= 256 KiB: direct memory (heap.cpp), page-aligned */
    pthread_attr_t attr;
    pthread_t th = {};
    int rc = -99;
    if (stk && pthread_attr_init(&attr) == 0)
    {
        rc = pthread_attr_setstack(&attr, stk, bytes);
        if (rc == 0)
            rc = pthread_create(&th, &attr, f2_status_thread, nullptr);
        pthread_attr_destroy(&attr);
    }
    F2L("  status file %s for the overlay: thread %d\n", F2_STATUS, rc);
}
static void f2_status_forever(void)
{
    /* the status thread (f2_status_start) runs on its own for the session; the test thread just ends */
}

/* ---------------------------------------------------------------- F2: the chain on the game's frames */
static struct
{
    int kp[F1_NKERN], kc;
    VkDescriptorSet set[F1_NKERN], set_col, set_mv, set_taa, set_ctl; /* set_ctl: our capture 1 -> capture 0 */
    VkBuffer rb[F1_NRES];
    void *rmap[F1_NRES];
    VkImage ri[F1_NRES];
    VkImageView rv[F1_NRES];
    int i_col, i_dep, i_vel, i_ubo, i_exp, i_out;
    VkImage cap_img[3]; /* colour, motion, the TAA's output (rgba16f 2560x1440) */
    VkImageView cap_view[3], v_taa;
    VkBuffer stage;
    void *stage_map;
    uint32_t stage_bytes;
    float exp_tex;
    double runs_us[16];
    int nruns;
} g_f2;

static bool f2_setup(void)
{
    F2L("2. the chain S3_stuq (%d kernels) + the copy kernel\n", F1_NKERN);
    for (int k = 0; k < F1_NKERN; k++)
    {
        const f1_kern &K = f1_kern_tab[k];
        if (!f1_pipeline(K.name, K.spv, K.words, K.b, K.nb, &g_f2.kp[k]))
            return false;
    }
    static const f1_bind cb[2] = {{0, F1K_TEX, 0}, {1, F1K_SIMG, 0}};
    if (!f1_pipeline("f2_copy", f2_spv_copy, (uint32_t)(sizeof(f2_spv_copy) / 4u), cb, 2, &g_f2.kc))
        return false;
    g_f2.i_col = g_f2.i_dep = g_f2.i_vel = g_f2.i_ubo = g_f2.i_exp = g_f2.i_out = -1;
    g_f2.stage_bytes = 2560u * 1440u * 8u;
    for (int r = 0; r < F1_NRES; r++)
    {
        const char *nm = f1_res_tab[r].name;
        if (!strcmp(nm, "in/q0/seq_color.bin"))
            g_f2.i_col = r;
        else if (!strcmp(nm, "in/q0/seq_depth.bin"))
            g_f2.i_dep = r;
        else if (!strcmp(nm, "in/q0/seq_velocity.bin"))
            g_f2.i_vel = r;
        else if (!strcmp(nm, "in/q0/seq_ubo.bin"))
            g_f2.i_ubo = r;
        else if (!strcmp(nm, "in/seq_exp.bin"))
            g_f2.i_exp = r;
        else if (!strcmp(nm, "st/S3_stuq_out.bin"))
            g_f2.i_out = r;
        if (f1_res_tab[r].type == F1R_IMG && f1_res_tab[r].bytes > g_f2.stage_bytes)
            g_f2.stage_bytes = f1_res_tab[r].bytes;
    }
    if (g_f2.i_col < 0 || g_f2.i_dep < 0 || g_f2.i_vel < 0 || g_f2.i_ubo < 0 || g_f2.i_exp < 0 || g_f2.i_out < 0 ||
        f1_res_tab[g_f2.i_ubo].bytes != 112u || f1_res_tab[g_f2.i_exp].bytes != 4u)
    {
        F2L("  the chain table is not the one F2 knows (colour %d depth %d motion %d ubo %d exposure %d out %d)\n",
            g_f2.i_col, g_f2.i_dep, g_f2.i_vel, g_f2.i_ubo, g_f2.i_exp, g_f2.i_out);
        return false;
    }
    memcpy(&g_f2.exp_tex, f1_res_tab[g_f2.i_exp].data, 4);
    g_f2.stage = f1_buf(g_f2.stage_bytes, 0, &g_f2.stage_map);
    if (!g_f2.stage)
        return false;
    uint64_t total = 0;
    for (int r = 0; r < F1_NRES; r++)
    {
        const f1_res &R = f1_res_tab[r];
        if (R.type == F1R_BUF)
        {
            VkBufferUsageFlags u = 0;
            if (R.use & 1)
                u |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
            if (R.use & 2)
                u |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
            g_f2.rb[r] = f1_buf(R.bytes, u, &g_f2.rmap[r]);
            if (!g_f2.rb[r])
                return false;
            if (R.init == F1I_EMBED)
                memcpy(g_f2.rmap[r], R.data, R.bytes);
            else
                memset(g_f2.rmap[r], 0, R.bytes);
            ps5vk_flush_cpu_cache(g_f2.rmap[r], R.bytes);
            total += R.bytes;
        }
        else if (R.type == F1R_IMG)
        {
            /* the three game inputs: an 8x8 image each, only a view for the game's descriptor (raw view) */
            const bool game = r == g_f2.i_col || r == g_f2.i_dep || r == g_f2.i_vel;
            g_f2.rv[r] = f1_img(game ? 8u : R.w, game ? 8u : R.h, R.fmt, R.use, &g_f2.ri[r]);
            if (!g_f2.rv[r])
                return false;
            if (!game && R.init != F1I_NONE &&
                !f1_upload_image(r, g_f2.ri[r], g_f2.stage_map, g_f2.stage, g_f2.stage_bytes))
            {
                /* an upload with words is a GPU step: a failed one may be a lost submission still holding our memory */
                g_f2_gpu_dead = true;
                g_f2_why = "an upload at setup failed";
                return false;
            }
            total += game ? 0u : R.bytes;
        }
    }
    for (int i = 0; i < 3; i++)
    {
        g_f2.cap_view[i] = f1_img(2560, 1440, VK_FORMAT_R16G16B16A16_SFLOAT, 12u, &g_f2.cap_img[i]);
        if (!g_f2.cap_view[i])
            return false;
    }
    VkImage dummy = VK_NULL_HANDLE;
    g_f2.v_taa = f1_img(8, 8, VK_FORMAT_R16G16B16A16_SFLOAT, 8u, &dummy);
    if (!g_f2.v_taa)
        return false;
    F2L("  resources: %.1f MB chain + %.1f MB captures + %.1f MB staging (exposure texture %.3f)\n", (double)total / 1e6,
        3.0 * 2560.0 * 1440.0 * 8.0 / 1e6, (double)g_f2.stage_bytes / 1e6, (double)g_f2.exp_tex);
    /* descriptor sets: the chain's (as F1) and the three copies */
    for (int k = 0; k < F1_NKERN; k++)
    {
        const f1_kern &K = f1_kern_tab[k];
        VkWriteDescriptorSet w[12] = {};
        VkDescriptorBufferInfo bi[12] = {};
        VkDescriptorImageInfo ii[12] = {};
        for (uint32_t i = 0; i < K.nb; i++)
        {
            const f1_bind &B = K.b[i];
            w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w[i].dstBinding = B.n;
            w[i].descriptorCount = 1;
            switch (B.kind)
            {
            case F1K_SSBO:
            case F1K_UBO:
                w[i].descriptorType =
                    B.kind == F1K_UBO ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                bi[i] = {g_f2.rb[B.res], 0, f1_res_tab[B.res].bytes};
                w[i].pBufferInfo = &bi[i];
                break;
            case F1K_SIMG:
                w[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
                ii[i] = {VK_NULL_HANDLE, g_f2.rv[B.res], VK_IMAGE_LAYOUT_GENERAL};
                w[i].pImageInfo = &ii[i];
                break;
            case F1K_TEX:
                w[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
                ii[i] = {VK_NULL_HANDLE, g_f2.rv[B.res], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
                w[i].pImageInfo = &ii[i];
                break;
            default:
                w[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
                ii[i] = {g_f1.samp, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
                w[i].pImageInfo = &ii[i];
                break;
            }
        }
        g_f2.set[k] = f1_set(g_f2.kp[k], w, K.nb);
        if (!g_f2.set[k])
        {
            F2L("  descriptor set %s: FAILED\n", K.name);
            return false;
        }
    }
    const VkImageView src[4] = {g_f2.rv[g_f2.i_col], g_f2.rv[g_f2.i_vel], g_f2.v_taa, g_f2.cap_view[1]};
    VkDescriptorSet *dst[4] = {&g_f2.set_col, &g_f2.set_mv, &g_f2.set_taa, &g_f2.set_ctl};
    const int to[4] = {0, 1, 2, 0};
    for (int i = 0; i < 4; i++)
    {
        VkWriteDescriptorSet w[2] = {};
        VkDescriptorImageInfo ii[2] = {{VK_NULL_HANDLE, src[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                       {VK_NULL_HANDLE, g_f2.cap_view[to[i]], VK_IMAGE_LAYOUT_GENERAL}};
        for (int j = 0; j < 2; j++)
        {
            w[j].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w[j].dstBinding = (uint32_t)j;
            w[j].descriptorCount = 1;
            w[j].descriptorType = j == 0 ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
            w[j].pImageInfo = &ii[j];
        }
        *dst[i] = f1_set(g_f2.kc, w, 2);
        if (!*dst[i])
        {
            F2L("  descriptor set copy %d: FAILED\n", i);
            return false;
        }
    }
    return true;
}

static bool f2_go(const char *what, uint64_t *us);

/* an rgba16f 2560x1440 image of ours -> the staging buffer (false: the GPU did not do it) */
static bool f2_readback(VkImage img)
{
    if (g_f2_gpu_dead || !f1_begin())
        return false;
    VkBufferImageCopy c = {};
    c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    c.imageExtent = {2560, 1440, 1};
    vkCmdCopyImageToBuffer(g_f1.cmd, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, g_f2.stage, 1, &c);
    if (!f2_go("readback", nullptr))
        return false;
    ps5vk_flush_cpu_cache(g_f2.stage_map, 2560u * 1440u * 8u);
    return true;
}

/* one image -> /data/fsr4/f2/<name>.bin (the whole 2560x1440 rgba16f), with the mean of its first w x h texels */
static void f2_save(VkImage img, const char *name, uint32_t w, uint32_t h)
{
    const uint32_t bytes = 2560u * 1440u * 8u;
    if (!f2_readback(img))
        return;
    const uint16_t *hp = (const uint16_t *)g_f2.stage_map;
    double sum[4] = {0, 0, 0, 0};
    uint32_t bad = 0;
    for (uint32_t y = 0; y < h && y < 1440u; y += 2)
        for (uint32_t x = 0; x < w && x < 2560u; x += 2)
            for (int ch = 0; ch < 4; ch++)
            {
                const uint16_t v = hp[((size_t)y * 2560u + x) * 4u + (size_t)ch];
                if ((v & 0x7c00) == 0x7c00)
                    bad++;
                else
                    sum[ch] += f1_h2d(v);
            }
    const double px = (double)((w + 1) / 2) * (double)((h + 1) / 2);
    char path[96];
    snprintf(path, sizeof(path), F2_DIR "/%s.bin", name);
    const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0777);
    int64_t wrote = 0;
    if (fd >= 0)
    {
        while ((uint64_t)wrote < bytes)
        {
            const ssize_t m = write(fd, (const uint8_t *)g_f2.stage_map + wrote, bytes - (size_t)wrote);
            if (m <= 0)
                break;
            wrote += m;
        }
        close(fd);
    }
    F2L("    %-18s %ux%u of 2560x1440 rgba16f: mean %.4f %.4f %.4f %.4f, %u inf/nan -> %s (%lld bytes)\n", name, w, h,
        px > 0 ? sum[0] / px : 0.0, px > 0 ? sum[1] / px : 0.0, px > 0 ? sum[2] / px : 0.0, px > 0 ? sum[3] / px : 0.0,
        bad, path, (long long)wrote);
}

/* mean luminance of the captured colour (render size, every 4th texel): for the exposure */
static double f2_colour_stats(uint32_t w, uint32_t h, double *lmax, uint32_t *bad)
{
    *lmax = 0.0;
    *bad = 0;
    if (!f2_readback(g_f2.cap_img[0]))
        return -1.0;
    const uint16_t *hp = (const uint16_t *)g_f2.stage_map;
    double sum = 0.0, mx = 0.0;
    uint64_t n = 0;
    for (uint32_t y = 0; y < h && y < 1440u; y += 4)
        for (uint32_t x = 0; x < w && x < 2560u; x += 4)
        {
            const uint16_t *t = hp + ((size_t)y * 2560u + x) * 4u;
            if ((t[0] & 0x7c00) == 0x7c00 || (t[1] & 0x7c00) == 0x7c00 || (t[2] & 0x7c00) == 0x7c00)
            {
                (*bad)++;
                continue;
            }
            double l = 0.2126 * f1_h2d(t[0]) + 0.7152 * f1_h2d(t[1]) + 0.0722 * f1_h2d(t[2]);
            l = l < 0.0 ? 0.0 : l;
            sum += l;
            mx = l > mx ? l : mx;
            n++;
        }
    *lmax = mx;
    return n ? sum / (double)n : 0.0;
}

/* one GPU step of ours (recorded since f1_begin), submitted and waited for; a failure ends all GPU work of the run */
static bool f2_go(const char *what, uint64_t *us)
{
    if (g_f2_gpu_dead)
        return false;
    if (f1_submit(what, us))
    {
        /* a step later than ps5vk's rescue time (~0.2 s) makes it drop the per-dispatch barrier for good: the chain's
         * kernels may then overlap, so its later results are not trusted (logged once, and in the SUMMARY) */
        if (g_f2_barrier0 && !g_f2_barrier_lost && !ps5vk_debug_compute_barrier(g_f1.dev))
        {
            g_f2_barrier_lost = true;
            F2L("  NOTE: ps5vk dropped its per-dispatch barrier after the late step '%s': chain results from here on are "
                "not trusted (not timed; their files are listed as such)\n",
                what);
        }
        return true;
    }
    g_f2_gpu_dead = true;
    g_f2_why = "a GPU step failed";
    F2L("  GPU step '%s' FAILED: no more GPU work in this run, and nothing is freed at the end\n", what);
    return false;
}

/* a fresh apply call (within 2 s) while no game reset is asked for or running; returns it (0: none) */
static uint64_t f2_fresh(void)
{
    const uint64_t c0 = f2_calls(), t0 = tsc();
    for (;;)
    {
        const uint64_t c = f2_calls();
        if (c > c0 && *(volatile uint8_t *)(uintptr_t)UL_RESET_PENDING == 0 &&
            *(volatile uint8_t *)(uintptr_t)UL_IN_RESET == 0)
            return c;
        if (TSC_NS(t0, tsc()) > 2000000000ull)
            return 0;
        usleep(200);
    }
}

/* one game image (raw view already installed on src's view) into one of our captures, alone in its submission */
static bool f2_copy(const char *what, VkDescriptorSet set, uint32_t gx, uint32_t gy, uint64_t *us)
{
    F2L("    copy %s ...\n", what); /* written before the GPU step: if the console goes down, the log says where */
    if (g_f2_gpu_dead || !f1_begin())
        return false;
    f1_dispatch(g_f2.kc, set, gx, gy, 1);
    return f2_go(what, us);
}

/* the game still runs frame F's set-up: no reset asked for or running, and the newest apply has F's output object and
 * sizes (a reset changes them: returned[0] is a fixed object per render mode). The image bases are NOT compared: the
 * game may alternate two history buffers frame to frame, and frame F's buffer stays intact until two frames later.
 * Checked right before each of our submissions that reads the game's memory. */
static bool f2_still(const f2_frame &F)
{
    if (*(volatile uint8_t *)(uintptr_t)UL_RESET_PENDING != 0 || *(volatile uint8_t *)(uintptr_t)UL_IN_RESET != 0)
        return false;
    f2_frame L;
    if (!f2_get(f2_calls(), &L))
        return false; /* the newest entry was being written: counts as changed */
    return L.res[0] == F.res[0] && L.bf[1] == F.bf[1] && L.bf[2] == F.bf[2] && L.bf[3] == F.bf[3] && L.bf[4] == F.bf[4];
}

/* the game draws steadily: s seconds in a row with 20+ apply calls each, within max_s seconds */
static bool f2_steady(int s, int max_s)
{
    int good = 0;
    uint64_t last = f2_calls();
    for (int i = 0; i < max_s && good < s; i++)
    {
        usleep(1000000);
        const uint64_t n = f2_calls();
        good = (n - last >= 20u) ? good + 1 : 0;
        last = n;
    }
    return good >= s;
}

/* one caught frame: the game's images (copies), the chain on them; save: write the files under tag. ev_io: the
 * exposure, measured on this frame's colour when <= 0.
 * - frame now-1's images are used only when frame now shows the same image objects, bases and sizes, close in time,
 *   and each descriptor has the format and size the F3 log measured; f2_still is checked again before each submission
 * - the first caught frame of the run: a control step (our own image) and a 1-group probe of the game's colour, each
 *   alone in its submission, before any full read of the game's memory; over 150 ms = stop all GPU work
 * - while the exposure is unknown or full copies have not worked yet: the three copies one submission each, then the
 *   chain. After that: the three copies and the chain in ONE submission, so they all read the same state */
static bool f2_frame_run(const char *tag, bool reset, bool save, double *ev_io)
{
    if (g_f2_gpu_dead)
        return false;
    const uint64_t now = f2_fresh();
    if (!now)
    {
        F2L("  %s: no apply call within 2 s, or a game reset is on (a menu?) - skipped\n", tag);
        return false;
    }
    const uint64_t th0 = tsc();
    /* the frame before this apply: all its work is submitted, so the copies (queued after it) see it */
    f2_frame F, Fn;
    const bool have = f2_get(now - 1u, &F);
    const bool have_n = f2_get(now, &Fn);
    if (!have)
    {
        F2L("  %s: apply %llu, but the frame before it is not in the ring - skipped\n", tag, (unsigned long long)now);
        return false;
    }
    g_f2_catches++;
    const uint32_t LW = F.bf[1], LH = F.bf[2], OW = F.bf[3], OH = F.bf[4];
    /* the four descriptors: set, the format the F3 log measured, the render (colour, depth, motion) / output size */
    const uint32_t *w4[4] = {F.words[0], F.words[1], F.words[2], F.outw};
    const uint32_t want_fmt[4] = {71u, 22u, 29u, 71u};
    uint32_t dw[4] = {0, 0, 0, 0}, dh[4] = {0, 0, 0, 0}, dfmt[4] = {0, 0, 0, 0};
    bool desc_ok = true;
    for (int i = 0; i < 4; i++)
    {
        const uint32_t *w = w4[i];
        dfmt[i] = (w[1] >> 20) & 0x1ffu;
        if ((w[1] | w[2]) != 0u)
            mv_desc_size(w[1], w[2], &dw[i], &dh[i]);
        if (w[0] == 0u || (w[1] | w[2]) == 0u || dfmt[i] != want_fmt[i] || dw[i] != (i == 3 ? OW : LW) ||
            dh[i] != (i == 3 ? OH : LH))
            desc_ok = false;
    }
    const bool sizes_ok = OW == 2560u && OH == 1440u && LW >= 640u && LW <= 2560u && LH >= 360u && LH <= 1440u;
    /* frame now must run the same set-up (output object, sizes), close in time (a reset leaves ~1 s without an apply).
     * The bases may differ (alternating buffers): logged, not required. */
    const bool same = have_n && Fn.res[0] == F.res[0] && Fn.bf[1] == F.bf[1] && Fn.bf[2] == F.bf[2] &&
                      Fn.bf[3] == F.bf[3] && Fn.bf[4] == F.bf[4] && TSC_NS(F.tsc, Fn.tsc) < 150000000ull;
    const bool bases_same = have_n && Fn.outw[0] == F.outw[0] && Fn.words[0][0] == F.words[0][0] &&
                            Fn.words[1][0] == F.words[1][0] && Fn.words[2][0] == F.words[2][0];
    if (!desc_ok)
    {
        const char *nm[4] = {"colour", "depth", "motion", "TAA out"};
        F2L("  %s: frame %llu's descriptors are not what the F3 log measured (render %ux%u post %ux%u) - skipped\n", tag,
            (unsigned long long)F.call, LW, LH, OW, OH);
        for (int i = 0; i < 4; i++)
            F2L("    %-7s %ux%u fmt %u (want %u) | %08x %08x %08x %08x %08x %08x %08x %08x\n", nm[i], dw[i], dh[i],
                dfmt[i], want_fmt[i], w4[i][0], w4[i][1], w4[i][2], w4[i][3], w4[i][4], w4[i][5], w4[i][6],
                w4[i][7]);
    }
    else if (!same)
        F2L("  %s: apply %llu does not run frame %llu's set-up (output object %#llx/%#llx, render %ux%u/%ux%u), or came "
            "over 150 ms later (a reset?) - skipped\n",
            tag, (unsigned long long)now, (unsigned long long)F.call, (unsigned long long)F.res[0],
            (unsigned long long)(have_n ? Fn.res[0] : 0ull), LW, LH, have_n ? Fn.bf[1] : 0u, have_n ? Fn.bf[2] : 0u);
    if (have_n && !bases_same)
        F2L("    image bases frame %llu / %llu: colour %08x/%08x depth %08x/%08x motion %08x/%08x TAA out %08x/%08x "
            "(frame %llu's are used)\n",
            (unsigned long long)F.call, (unsigned long long)Fn.call, F.words[0][0], Fn.words[0][0], F.words[1][0],
            Fn.words[1][0], F.words[2][0], Fn.words[2][0], F.outw[0], Fn.outw[0], (unsigned long long)F.call);
    else if (!sizes_ok)
        F2L("  %s: render %ux%u post %ux%u is not what the chain is made for - skipped\n", tag, LW, LH, OW, OH);
    bool ok = desc_ok && same && sizes_ok;
    bool stale = !ok, late = false, split = false;
    double chain_us = -1.0, lmean = -1.0, lmax = 0.0;
    uint32_t cbad = 0;
    float jx = 0.0f, jy = 0.0f;
    uint64_t c_sub = 0, c_done = 0;
    const char *const cname[3] = {"TAA output", "colour", "motion"};
    const VkDescriptorSet cset[3] = {g_f2.set_taa, g_f2.set_col, g_f2.set_mv};
    if (ok)
    {
        ps5vk_ps5_set_raw_view(g_f2.rv[g_f2.i_col], F.words[0]);
        ps5vk_ps5_set_raw_view(g_f2.rv[g_f2.i_dep], F.words[1]);
        ps5vk_ps5_set_raw_view(g_f2.rv[g_f2.i_vel], F.words[2]);
        ps5vk_ps5_set_raw_view(g_f2.v_taa, F.outw);
        /* the first caught frame: a control step on our own image, then 1 group of the game's colour */
        if (!g_f2_probed)
        {
            uint64_t pu[2] = {0, 0};
            const bool c_ok = f2_copy("control (our own image, 1 group)", g_f2.set_ctl, 1, 1, &pu[0]);
            const bool c_slow = c_ok && pu[0] > 150000u; /* our own queue waits on something: no read of the game */
            const bool still = c_ok && !c_slow && f2_still(F);
            const bool p_ok = still && f2_copy("probe (the game's colour, 1 group)", g_f2.set_col, 1, 1, &pu[1]);
            F2L("    control %s %llu us, probe %s %llu us submit-to-done\n", c_ok ? "done" : "FAILED",
                (unsigned long long)pu[0],
                p_ok ? "done" : !c_ok ? "not run" : c_slow ? "not run (control slow)" : still ? "FAILED" : "not run (images changed)",
                (unsigned long long)pu[1]);
            if (c_ok && !c_slow && !still)
            {
                stale = true; /* not a GPU fault: probe again on the next caught frame */
                ok = false;
            }
            else
            {
                g_f2_probed = c_ok && p_ok;
                ok = c_ok && p_ok;
                if (c_ok && (c_slow || (p_ok && pu[1] > 150000u)))
                {
                    g_f2_gpu_dead = true;
                    g_f2_why = "the control or probe step took over 150 ms";
                    F2L("    a step took over 150 ms: something waits on the queue - no more GPU work in this run, "
                        "nothing freed\n");
                    ok = false;
                }
            }
        }
        /* the copies alone, one submission each (first time, or the exposure is still to be measured) */
        split = ok && (!g_f2_copied || *ev_io <= 0.0);
        uint64_t us[3] = {0, 0, 0};
        if (split)
        {
            bool failed = false;
            for (int i = 0; i < 3 && ok; i++)
            {
                if (!f2_still(F))
                {
                    stale = true;
                    ok = false;
                    break;
                }
                ok = f2_copy(cname[i], cset[i], 320, 180, &us[i]);
                failed = !ok;
            }
            if (ok)
                g_f2_copied = true;
            if (failed)
                g_f2_copy_fail++;
            F2L("    copies %s: %llu / %llu / %llu us submit-to-done\n",
                ok ? "done" : failed ? "FAILED" : "stopped (the game changed its images)", (unsigned long long)us[0],
                (unsigned long long)us[1], (unsigned long long)us[2]);
            if (ok && *ev_io <= 0.0)
            {
                lmean = f2_colour_stats(LW, LH, &lmax, &cbad);
                if (lmean < 0.0)
                    ok = false; /* the readback did not run (or the GPU is gone): the exposure stays unknown */
                else
                    *ev_io = (lmean > 0.02 && lmean < 2.0) ? 1.0 : lmean > 0.0 ? 0.18 / lmean : 1.0;
            }
        }
        /* the UBO as make_student_chain.py's ue_frame writes it (motion in render pixels: mv_scale 1/LW, 1/LH; the
         * jitter in render pixels, only when it looks like it) */
        jx = f2_f(F.bf[46]);
        jy = f2_f(F.bf[47]);
        const float jxu = (jx == jx && jx > -1.0f && jx < 1.0f) ? jx : 0.0f;
        const float jyu = (jy == jy && jy > -1.0f && jy < 1.0f) ? jy : 0.0f;
        const float sx = (float)OW / (float)LW, sy = (float)OH / (float)LH;
        const float u16[16] = {1.0f / (float)OW, 1.0f / (float)OH, sx, sy, 1.0f / sx, 1.0f / sy, jxu, jyu,
                               1.0f / (float)LW, 1.0f / (float)LH, (float)OW, (float)OH, (float)LW, (float)LH, 0.0f, 0.0f};
        uint8_t *u = (uint8_t *)g_f2.rmap[g_f2.i_ubo];
        memcpy(u, u16, 64);
        const uint32_t ui[5] = {OW, OH, reset ? 1u : 0u, LW, LH};
        memcpy(u + 64, ui, 20);
        const float pe[2] = {(float)((double)g_f2.exp_tex / (*ev_io > 0.0 ? *ev_io : 1.0)), 1.0f};
        memcpy(u + 84, pe, 8);
        memset(u + 92, 0, 20);
        ps5vk_flush_cpu_cache(u, 112);
        /* the chain, timed; after the first good copies the copies ride in the same submission */
        if (ok && !f2_still(F))
        {
            stale = true;
            ok = false;
        }
        if (ok)
            F2L(split ? "    chain ...\n" : "    copies + chain (one submission) ...\n");
        if (ok && !g_f2_gpu_dead && f1_begin())
        {
            vkCmdResetQueryPool(g_f1.cmd, g_f1.qp, 0, F1_NKERN + 1);
            if (!split)
                for (int i = 0; i < 3; i++)
                    f1_dispatch(g_f2.kc, cset[i], 320, 180, 1);
            vkCmdWriteTimestamp(g_f1.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, g_f1.qp, 0);
            for (int k = 0; k < F1_NKERN; k++)
            {
                const f1_kern &K = f1_kern_tab[k];
                f1_dispatch(g_f2.kp[k], g_f2.set[k], K.gx, K.gy, K.gz);
                vkCmdWriteTimestamp(g_f1.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, g_f1.qp, (uint32_t)k + 1);
            }
            c_sub = f2_calls();
            late = c_sub != now; /* another apply came first: the game may have queued frame now's work before ours */
            if (late)
                g_f2_late++;
            ok = f2_go(split ? "chain" : "copies + chain", nullptr);
            c_done = f2_calls();
            uint64_t t[F1_NKERN + 1];
            if (ok && f1_ts(F1_NKERN + 1, t))
                chain_us = f1_us(t[0], t[F1_NKERN]);
            if (!ok && !split)
                g_f2_copy_fail++;
        }
        else if (ok)
            ok = false;
    }
    if (stale)
        g_f2_stale++;
    const uint64_t took_ms = TSC_NS(th0, tsc()) / 1000000ull;
    const float jnx = have_n ? f2_f(Fn.bf[46]) : 0.0f, jny = have_n ? f2_f(Fn.bf[47]) : 0.0f;
    F2L("  %s: after apply %llu, %llu ms; frame %llu: render %ux%u post %ux%u, colour %ux%u fmt %u, TAA out %ux%u fmt "
        "%u, jitter %+.5f %+.5f (apply %llu: %+.5f %+.5f)%s | chain %s %.0f us%s | applies at submit %llu, at done "
        "%llu%s%s",
        tag, (unsigned long long)now, (unsigned long long)took_ms, (unsigned long long)F.call, LW, LH, OW, OH, dw[0],
        dh[0], dfmt[0], dw[3], dh[3], dfmt[3], (double)jx, (double)jy, (unsigned long long)now, (double)jnx,
        (double)jny, reset ? ", history reset" : "", ok ? "ran" : "NOT run", chain_us,
        ok ? (split ? " (copies alone)" : " (copies in the same submission)") : "", (unsigned long long)c_sub,
        (unsigned long long)c_done, late ? " LATE (frame now's work may be in)" : "",
        (ok && g_f2_barrier_lost) ? " | barrier dropped: NOT trusted" : "");
    if (lmean >= 0.0)
        F2L(" | colour mean luminance %.4f max %.2f, %u non-finite -> exposure %.4f", lmean, lmax, cbad, *ev_io);
    F2L("\n");
    if (ok && chain_us > 0.0 && !g_f2_barrier_lost && g_f2.nruns < 16)
        g_f2.runs_us[g_f2.nruns++] = chain_us;
    if (ok && save)
    {
        char n[48];
        snprintf(n, sizeof(n), "%s_color", tag);
        f2_save(g_f2.cap_img[0], n, LW, LH);
        snprintf(n, sizeof(n), "%s_mv", tag);
        f2_save(g_f2.cap_img[1], n, LW, LH);
        snprintf(n, sizeof(n), "%s_taa", tag);
        f2_save(g_f2.cap_img[2], n, OW, OH);
        snprintf(n, sizeof(n), "%s_fsr4", tag);
        f2_save(g_f2.ri[g_f2.i_out], n, OW, OH);
        if (g_f2_barrier_lost)
            F2L("    (%s_*: saved after the barrier was dropped - not trusted)\n", tag);
    }
    return ok && !g_f2_gpu_dead;
}

/* wait until the game's render size is w x h (the apply ring), at most s seconds; poll_ul: drive mvfg's switch */
static bool f2_wait_size(uint32_t w, uint32_t h, int s, bool poll_ul)
{
    for (int i = 0; i < s * 2; i++)
    {
        if (poll_ul)
            ul_poll();
        f2_frame F;
        if (f2_get(f2_calls(), &F) && F.bf[1] == w && F.bf[2] == h)
            return true;
        usleep(500000);
    }
    return false;
}

static void f2_main(void)
{
    (void)mkdir("/data/fsr4", 0777);
    (void)mkdir(F2_DIR, 0777);
    f2_status_start(); /* the overlay sees fg=0 from now on, whatever happens below */
    if (!f2_setup())
    {
        F2L("F2: setup FAILED - stop%s\n", g_f2_gpu_dead ? " (an upload failed: nothing is freed)" : "");
        return;
    }
    g_f2_barrier0 = ps5vk_debug_compute_barrier(g_f1.dev);
    F2L("  ps5vk per-dispatch barrier: %s\n", g_f2_barrier0 ? "on" : "off (chain runs are not checked for it)");
    F2L("3. the game: the fallback upscaler's apply hook (slot 13), then mvfg's live render switch (slot 10)\n");
    bool in = false;
    for (int i = 0; i < 1800 && !in; i++) /* 30 minutes */
    {
        in = f2_install_hook(i % 30 == 0);
        if (!in)
            usleep(1000000);
    }
    if (!in)
    {
        F2L("F2: the game's upscaler never came up - stop\n");
        return;
    }
    ul_install();
    F2L("  live render switch: %s\n",
        __atomic_load_n(&g_ul_ready, __ATOMIC_ACQUIRE) ? "ready" : "NOT ready (native only)");
    /* gameplay: at least 20 apply calls a second for 60 s in a row (menus stop the TAA) */
    F2L("4. waiting for 60 s of gameplay in a row (20+ frames a second) - stand still in the game from now on\n");
    int good = 0;
    uint64_t last = f2_calls();
    for (int i = 0; i < 3600 && good < 60; i++)
    {
        usleep(1000000);
        const uint64_t n = f2_calls();
        good = (n - last >= 20u) ? good + 1 : 0;
        last = n;
        if (i % 30 == 29)
            F2L("  %d s: %llu apply calls so far, %d s of gameplay in a row\n", i + 1, (unsigned long long)n, good);
    }
    if (good < 60)
    {
        F2L("F2: no minute of gameplay within an hour - stop\n");
        return;
    }
    f3_log_ring("native, as launched", 48);
    f2_frame F0;
    uint32_t nat_w = 0, nat_h = 0;
    if (f2_get(f2_calls(), &F0))
    {
        f3_log_frame("native", F0);
        nat_w = F0.bf[1];
        nat_h = F0.bf[2];
    }
    F2L("5. a. native (render as launched): the game's colour, motion, TAA output and FSR4 on the same frame\n");
    double ev = 0.0;
    for (int t = 0; t < 5 && !g_f2_gpu_dead; t++)
        if (f2_frame_run("nat", true, true, &ev))
            break;
    const double ev_nat = ev;
    if (g_f2_gpu_dead)
        F2L("5. b. skipped: the GPU step failed at native (nothing more is asked of the GPU or the game)\n");
    else if (__atomic_load_n(&g_ul_ready, __ATOMIC_ACQUIRE))
    {
        F2L("5. b. GAME TAA at render 1080p (mvfg's switch, the game's own reset)\n");
        sw_set(UL_FLAG_TAA, true);
        sw_set(UL_FLAG_1080, true);
        if (!f2_wait_size(1920, 1080, 60, true))
            F2L("  the render did not become 1920x1080 within 60 s - the 1080p frames are skipped\n");
        else
        {
            for (int i = 0; i < 6; i++) /* the TAA's history settles */
            {
                ul_poll();
                usleep(500000);
            }
            f3_log_ring("GAME TAA, render 1080p", 48);
            {
                f2_frame F;
                if (f2_get(f2_calls(), &F))
                    f3_log_frame("render 1080p", F);
            }
            ev = 0.0;
            bool first = true;
            for (int k = 0; k < F2_SEQ; k++)
            {
                char tag[16];
                snprintf(tag, sizeof(tag), "r1080_f%d", k);
                const bool ran = f2_frame_run(tag, first, first || k == F2_SEQ - 1, &ev);
                if (ran)
                    first = false;
                else
                {
                    if (g_f2_gpu_dead)
                        break;
                    F2L("  (frame %d of the row did not run: the row goes on, its history may be off)\n", k);
                }
            }
        }
        bool go_back = true;
        if (g_f2_gpu_dead)
        {
            /* a lost step may still be queued: the game drawing steadily again means the queue ran past it */
            F2L("5. c. a GPU step failed in the 1080p row: back to native only once the game draws steadily again\n");
            go_back = f2_steady(5, 30);
            if (!go_back)
                F2L("5. c. skipped: the game did not draw steadily within 30 s - the render stays 1080p; please quit the "
                    "game normally\n");
        }
        if (go_back)
        {
            F2L("5. c. back to native\n");
            sw_set(UL_FLAG_1080, false);
            sw_set(UL_FLAG_TAA, false);
            for (int i = 0; i < 180 && __atomic_load_n(&g_ul_on, __ATOMIC_ACQUIRE); i++)
            {
                ul_poll();
                usleep(500000);
            }
            const bool back = f2_wait_size(nat_w, nat_h, 10, false);
            F2L("  slot-10 hook %s; render now %s\n", __atomic_load_n(&g_ul_on, __ATOMIC_ACQUIRE) ? "STILL IN" : "out",
                back ? "as launched" : "NOT as launched yet");
        }
    }
    /* the chain on real input: the times */
    double s[16];
    const int n = g_f2.nruns;
    memcpy(s, g_f2.runs_us, sizeof(double) * (size_t)n);
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && s[j] < s[j - 1]; j--)
        {
            const double v = s[j];
            s[j] = s[j - 1];
            s[j - 1] = v;
        }
    if (n)
        F2L("CHAIN on the game's frames: %d runs, median %.2f ms, min %.2f, max %.2f (GPU timestamps of its own "
            "submission, the game running)\n",
            n, s[n / 2] / 1000.0, s[0] / 1000.0, s[n - 1] / 1000.0);
    f3_log_ring("at the end", 8);
    F2L("F2b SUMMARY: native exposure %.4f, %u frames caught, %u skipped (images changed / not as measured), %u late, "
        "%u copy failures, GPU %s%s%s, barrier %s, wave-id fix %u sites in %u pipelines (%u code uploads, %u other "
        "0x50014 words left)\n",
        ev_nat, g_f2_catches, g_f2_stale, g_f2_late, g_f2_copy_fail, g_f2_gpu_dead ? "STOPPED (nothing freed): " : "fine",
        g_f2_gpu_dead ? g_f2_why : "", g_f2_probed ? "" : " (probe never ran)",
        !g_f2_barrier0 ? "off from the start" : g_f2_barrier_lost ? "DROPPED (later chain results not trusted)" : "kept",
        g_wf_sites, g_wf_codes, g_wf_seen, g_wf_left);
    ps5vk_ps5_set_raw_view(g_f2.rv[g_f2.i_col], nullptr);
    ps5vk_ps5_set_raw_view(g_f2.rv[g_f2.i_dep], nullptr);
    ps5vk_ps5_set_raw_view(g_f2.rv[g_f2.i_vel], nullptr);
    ps5vk_ps5_set_raw_view(g_f2.v_taa, nullptr);
}
