/* fsr4_f1b.inc - F1b of the FSR4 fork: why F1's chain output is wrong on the PS5 (it is right on lavapipe).
 *
 * F1 showed FP16 is exact and packed, and the 13 student kernels compile and run in 1.82 ms, but the 1440p output
 * is a blocky mosaic (PSNR 7.5 dB against lavapipe). F1b finds where it goes wrong, in one run:
 *   2a. every image path the chain uses, against a known texel pattern that names its own position: the upload and
 *       a readback (CPU copies both ways), texelFetch, imageStore (rgba16f and rgba8) read back and fetched, and
 *       the linear sampler at texel centres and halfway between texels;
 *   2b. subgroup facts and the quad swaps/broadcasts pre_s5h uses (256 lanes, packed f16 and vec4);
 *   2c. shared memory + barrier the way the head kernel's colour tile uses them;
 *   2d. the chain's UBO read back through a shader;
 *   4.  the chain as in F1, with every kernel's output compared on the console with the lavapipe run of the same
 *       frame (files in /data/fsr4/f1b/ref/), and written to /data/fsr4/f1b/c_*.bin;
 *   5.  each kernel again on its own, fed the lavapipe run's own input for it, compared and written to i_*.bin -
 *       so a wrong kernel shows up even when an earlier one is wrong too.
 * Included by fsr4_f1.inc (its helpers), built with G6_FSR4_F1=1. */

#define F1B_DIR "/data/fsr4/f1b"
#define F1B_REF F1B_DIR "/ref/"
#define F1C_DIR "/data/fsr4/f1c" /* F1c: what this run writes (the F1b lavapipe references stay in F1B_REF) */

/* F1c: the wave-ID fix. The vendored compiler reads a compute wave's index in its workgroup from TG_SIZE bits
 * 20-24 (s_bfe_u32 sN, sN, 0x50014: GFX10.3's field), and on the PS5 those bits are 0 for every wave: F1b's
 * subgroup test read gl_SubgroupID 0 on the second wave, and gl_LocalInvocationIndex (lane + 32 x wave ID) gave
 * both waves of an 8x8 group the same 32 indices, so the head kernel's LDS colour tile was half unfilled.
 * PS5_Vulkan's docs/HARDWARE_FINDINGS.md (2026-09-27) measured the same thing and that bits 6-11 (Mesa's GFX6-10
 * field, the ordered wave ID, valid while ordered append is off, as the driver dispatches) are right.
 * build-lsfg.sh renames ps5vk_compute.o's ps5vk_flush_cpu_cache calls to this one (F1 builds only): the first
 * comes right after the driver copied a compute pipeline's machine code into its mapping, so the literal is
 * patched before the flush; the other flushes 12 bytes of indirect dispatch parameters, which the size and
 * alignment tests leave alone. */
extern "C" void ps5vk_flush_cpu_cache(const void *address, size_t bytes);
static uint32_t g_f1c_fix_sites, g_f1c_fix_codes, g_f1c_left, g_f1c_seen;
extern "C" __attribute__((used)) void fsr4_code_flush(const void *address, size_t bytes)
{
    if (address && bytes >= 64u && ((uintptr_t)address & 0xffu) == 0u)
    {
        uint32_t *w = (uint32_t *)(uintptr_t)address;
        const size_t n = bytes / 4u;
        uint32_t fixed = 0, left = 0;
        for (size_t i = 0; i + 1 < n; i++)
            if ((w[i] & 0xff80ff00u) == 0x9380ff00u && w[i + 1] == 0x00050014u)
            {
                w[i + 1] = 0x00060006u;
                fixed++;
                i++;
            }
        for (size_t i = 0; i < n; i++)
            left += w[i] == 0x00050014u;
        g_f1c_seen++;
        g_f1c_fix_sites += fixed;
        g_f1c_fix_codes += fixed != 0;
        g_f1c_left += left;
        if (fixed || left)
            F1L("    wave-id fix: code %p (%zu bytes): %u x s_bfe 0x50014 -> 0x60006%s\n", address, bytes, fixed,
                left ? ", other 0x50014 words LEFT" : "");
    }
    ps5vk_flush_cpu_cache(address, bytes);
}

static inline double f1b_abs(double v)
{
    return v < 0.0 ? -v : v;
}

/* ---------------------------------------------------------------- resources made and given back per test */
struct f1b_mark
{
    int nbuf, nimg;
};
static f1b_mark f1b_mark_now(void)
{
    f1b_mark m = {g_f1.nbuf, g_f1.nimg};
    return m;
}
static void f1b_release(f1b_mark m)
{
    vkDeviceWaitIdle(g_f1.dev);
    while (g_f1.nimg > m.nimg)
    {
        const int i = --g_f1.nimg;
        if (g_f1.view[i])
            vkDestroyImageView(g_f1.dev, g_f1.view[i], nullptr);
        vmaDestroyImage(g_f1.va, g_f1.img[i], g_f1.img_a[i]);
        g_f1.view[i] = VK_NULL_HANDLE;
    }
    while (g_f1.nbuf > m.nbuf)
    {
        const int i = --g_f1.nbuf;
        vmaDestroyBuffer(g_f1.va, g_f1.buf[i], g_f1.buf_a[i]);
    }
}

/* ---------------------------------------------------------------- files */
static bool f1b_write(const char *path, const void *p, uint64_t bytes)
{
    (void)mkdir("/data/fsr4", 0777);
    (void)mkdir(F1B_DIR, 0777);
    (void)mkdir(F1C_DIR, 0777);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0777);
    if (fd < 0)
        return false;
    uint64_t done = 0;
    while (done < bytes)
    {
        const uint64_t left = bytes - done;
        const ssize_t m = write(fd, (const uint8_t *)p + done, (size_t)(left > (1u << 24) ? (1u << 24) : left));
        if (m <= 0)
            break;
        done += (uint64_t)m;
    }
    close(fd);
    return done == bytes;
}
static bool f1b_read(const char *path, void *p, uint64_t bytes)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return false;
    uint64_t done = 0;
    while (done < bytes)
    {
        const uint64_t left = bytes - done;
        const ssize_t m = read(fd, (uint8_t *)p + done, (size_t)(left > (1u << 24) ? (1u << 24) : left));
        if (m <= 0)
            break;
        done += (uint64_t)m;
    }
    close(fd);
    return done == bytes;
}

/* ---------------------------------------------------------------- 2a. image paths */
/* A texel pattern that names its own position. mode 0 rgba16f: (x & 1023, y & 1023, x >> 10 | (y >> 10) << 2, -2);
 * 1 rg16f: (x, y); 2 r32f: y * 4096 + x; 3 rgba8: (x & 255, y & 255, x >> 8 | (y >> 8) << 4, 0xA5). var 1 is the
 * second pattern the imageStore checks write (alpha -3 / 0x5A), so a texel left from the upload cannot pass. */
static void f1b_pat(uint32_t mode, uint32_t x, uint32_t y, uint32_t var, uint32_t *w)
{
    switch (mode)
    {
    case 0:
    {
        const uint32_t h0 = f1_d2h((double)(x & 1023u), false), h1 = f1_d2h((double)(y & 1023u), false);
        const uint32_t h2 = f1_d2h((double)((x >> 10) | ((y >> 10) << 2)), false);
        const uint32_t h3 = f1_d2h(var ? -3.0 : -2.0, false);
        w[0] = h0 | (h1 << 16);
        w[1] = h2 | (h3 << 16);
        break;
    }
    case 1:
        w[0] = (uint32_t)f1_d2h((double)(x & 2047u), false) | ((uint32_t)f1_d2h((double)(y & 2047u), false) << 16);
        break;
    case 2:
    {
        const float f = (float)(y * 4096u + x);
        memcpy(&w[0], &f, 4);
        break;
    }
    default:
        w[0] = (x & 255u) | ((y & 255u) << 8) | ((((x >> 8) & 15u) | (((y >> 8) & 15u) << 4)) << 16) |
               ((var ? 0x5Au : 0xA5u) << 24);
        break;
    }
}
static bool f1b_whole(double v, double hi)
{
    return v >= 0.0 && v <= hi && v == (double)(uint32_t)v;
}
/* the position a texel of the pattern names, if it is one */
static bool f1b_decode(uint32_t mode, const uint32_t *w, uint32_t *x, uint32_t *y)
{
    switch (mode)
    {
    case 0:
    {
        const double a = f1_h2d((uint16_t)w[0]), b = f1_h2d((uint16_t)(w[0] >> 16));
        const double c = f1_h2d((uint16_t)w[1]), d = f1_h2d((uint16_t)(w[1] >> 16));
        if ((d != -2.0 && d != -3.0) || !f1b_whole(a, 1023) || !f1b_whole(b, 1023) || !f1b_whole(c, 15))
            return false;
        *x = (uint32_t)a + 1024u * ((uint32_t)c & 3u);
        *y = (uint32_t)b + 1024u * ((uint32_t)c >> 2);
        return true;
    }
    case 1:
    {
        const double a = f1_h2d((uint16_t)w[0]), b = f1_h2d((uint16_t)(w[0] >> 16));
        if (!f1b_whole(a, 2047) || !f1b_whole(b, 2047))
            return false;
        *x = (uint32_t)a;
        *y = (uint32_t)b;
        return true;
    }
    case 2:
    {
        float f;
        memcpy(&f, &w[0], 4);
        if (!(f >= 0.0f && f < 16777216.0f) || f != (float)(uint32_t)f)
            return false;
        const uint32_t v = (uint32_t)f;
        *x = v & 4095u;
        *y = v >> 12;
        return true;
    }
    default:
        if ((w[0] >> 24) != 0xA5u && (w[0] >> 24) != 0x5Au)
            return false;
        *x = (w[0] & 255u) | (((w[0] >> 16) & 15u) << 8);
        *y = ((w[0] >> 8) & 255u) | (((w[0] >> 20) & 15u) << 8);
        return true;
    }
}
/* the values a shader reads for the pattern (rgba16f as is, rgba8 normalised) */
static void f1b_value(uint32_t mode, uint32_t x, uint32_t y, double *v)
{
    if (mode == 0)
    {
        v[0] = (double)(x & 1023u);
        v[1] = (double)(y & 1023u);
        v[2] = (double)((x >> 10) | ((y >> 10) << 2));
        v[3] = -2.0;
    }
    else if (mode == 1)
    {
        v[0] = (double)x;
        v[1] = (double)y;
        v[2] = 0.0;
        v[3] = 1.0;
    }
    else if (mode == 2)
    {
        v[0] = (double)(y * 4096u + x);
        v[1] = 0.0;
        v[2] = 0.0;
        v[3] = 1.0;
    }
    else
    {
        v[0] = (double)(x & 255u) / 255.0;
        v[1] = (double)(y & 255u) / 255.0;
        v[2] = (double)(((x >> 8) & 15u) | (((y >> 8) & 15u) << 4)) / 255.0;
        v[3] = (double)0xA5u / 255.0;
    }
}
static void f1b_fill(uint32_t mode, uint32_t var, uint32_t *p, uint32_t W, uint32_t H)
{
    const uint32_t tw = mode == 0 ? 2u : 1u;
    for (uint32_t y = 0; y < H; y++)
        for (uint32_t x = 0; x < W; x++)
            f1b_pat(mode, x, y, var, p + ((size_t)y * W + x) * tw);
}
static uint32_t f1b_cmp(const char *what, uint32_t mode, uint32_t var, const uint32_t *got, uint32_t W, uint32_t H)
{
    const uint32_t tw = mode == 0 ? 2u : 1u;
    uint32_t bad = 0, mapped = 0, shown = 0, same = 0;
    int32_t ox = 0, oy = 0;
    bool have = false;
    for (uint32_t y = 0; y < H; y++)
        for (uint32_t x = 0; x < W; x++)
        {
            uint32_t want[2] = {0, 0};
            f1b_pat(mode, x, y, var, want);
            const uint32_t *g = got + ((size_t)y * W + x) * tw;
            if (g[0] == want[0] && (tw == 1 || g[1] == want[1]))
                continue;
            bad++;
            uint32_t sx = 0, sy = 0;
            const bool dec = f1b_decode(mode, g, &sx, &sy);
            if (dec)
            {
                mapped++;
                const int32_t dx = (int32_t)sx - (int32_t)x, dy = (int32_t)sy - (int32_t)y;
                if (!have)
                {
                    ox = dx;
                    oy = dy;
                    have = true;
                }
                if (dx == ox && dy == oy)
                    same++;
            }
            if (shown < 5)
            {
                shown++;
                char at[48] = "not a texel of the pattern";
                if (dec)
                    snprintf(at, sizeof(at), "= texel (%u,%u)", sx, sy);
                F1L("        (%u,%u): want %08x %08x, got %08x %08x %s\n", x, y, want[0], tw == 2 ? want[1] : 0u, g[0],
                    tw == 2 ? g[1] : 0u, at);
            }
        }
    if (bad == 0)
        F1L("    %-40s %4ux%-4u exact\n", what, W, H);
    else
        F1L("    %-40s %4ux%-4u %u of %u texels WRONG; %u are other texels of the pattern (first offset %d,%d, shared "
            "by %u)\n",
            what, W, H, bad, W * H, mapped, ox, oy, same);
    return bad;
}

static VkWriteDescriptorSet f1b_wbuf(uint32_t n, VkDescriptorType t, const VkDescriptorBufferInfo *bi)
{
    VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstBinding = n;
    w.descriptorCount = 1;
    w.descriptorType = t;
    w.pBufferInfo = bi;
    return w;
}
static VkWriteDescriptorSet f1b_wimg(uint32_t n, VkDescriptorType t, const VkDescriptorImageInfo *ii)
{
    VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstBinding = n;
    w.descriptorCount = 1;
    w.descriptorType = t;
    w.pImageInfo = ii;
    return w;
}

struct f1b_it
{
    const char *name;
    uint32_t w, h;
    VkFormat fmt;
    uint32_t mode, store; /* store: 0 none, 1 rgba16f, 2 rgba8 */
};
static const f1b_it k_f1b_it[] = {
    {"rgba16f 1920x1080 (colour)", 1920, 1080, VK_FORMAT_R16G16B16A16_SFLOAT, 0, 1},
    {"rg16f 1920x1080 (motion vectors)", 1920, 1080, VK_FORMAT_R16G16_SFLOAT, 1, 0},
    {"r32f 1920x1080 (depth)", 1920, 1080, VK_FORMAT_R32_SFLOAT, 2, 0},
    {"r32f 1x1 (exposure)", 1, 1, VK_FORMAT_R32_SFLOAT, 2, 0},
    {"rgba16f 2560x1440 (history, reproj, out)", 2560, 1440, VK_FORMAT_R16G16B16A16_SFLOAT, 0, 1},
    {"rgba8 2560x1440 (recurrent)", 2560, 1440, VK_FORMAT_R8G8B8A8_UNORM, 3, 2},
};
#define F1B_SX 1100u /* the sampler window: no wrap of x & 1023, y & 1023, x & 255, y & 255 inside it */
#define F1B_SY 700u
#define F1B_SN 64u

struct f1b_kernels
{
    int fetch, store16, store8, sample, quad, lds, ubo;
};

static bool f1b_copy_in(VkBuffer src, VkImage img, uint32_t w, uint32_t h)
{
    if (!f1_begin())
        return false;
    VkBufferImageCopy c = {};
    c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    c.imageExtent = {w, h, 1};
    vkCmdCopyBufferToImage(g_f1.cmd, src, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    return f1_submit("upload", nullptr);
}
static bool f1b_copy_out(VkImage img, uint32_t w, uint32_t h, VkBuffer dst, void *map, uint32_t bytes)
{
    if (!f1_begin())
        return false;
    VkBufferImageCopy c = {};
    c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    c.imageExtent = {w, h, 1};
    vkCmdCopyImageToBuffer(g_f1.cmd, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst, 1, &c);
    if (!f1_submit("readback", nullptr))
        return false;
    ps5vk_flush_cpu_cache(map, bytes);
    return true;
}
static bool f1b_run(int k, const VkWriteDescriptorSet *w, uint32_t nw, uint32_t gx, uint32_t gy, const char *what)
{
    const VkDescriptorSet set = f1_set(k, w, nw);
    if (!set || !f1_begin())
    {
        F1L("    %s: descriptor set / command buffer FAILED\n", what);
        return false;
    }
    f1_dispatch(k, set, gx, gy, 1);
    return f1_submit(what, nullptr);
}

static uint32_t f1b_sample_check(const f1b_it &t, const float *o)
{
    uint32_t bad = 0, shown = 0;
    double maxd = 0;
    for (uint32_t q = 0; q < F1B_SN * F1B_SN; q++)
    {
        const uint32_t x = F1B_SX + q % F1B_SN, y = F1B_SY + q / F1B_SN;
        double a[4], b[4];
        f1b_value(t.mode, x, y, a);
        f1b_value(t.mode, x + 1u, y, b);
        for (int s = 0; s < 2; s++)
            for (int c = 0; c < 4; c++)
            {
                const double want = s == 0 ? a[c] : 0.5 * (a[c] + b[c]);
                const double got = (double)o[8u * q + 4u * (uint32_t)s + (uint32_t)c];
                const double d = f1b_abs(got - want);
                const double tol = t.mode == 3 ? 1.0 / 512.0 : 1e-3 * (f1b_abs(want) > 1.0 ? f1b_abs(want) : 1.0);
                maxd = d > maxd ? d : maxd;
                if (!(d <= tol))
                {
                    if (shown++ < 4)
                        F1L("        (%u,%u) %s c%d: want %.5f got %.5f\n", x, y, s == 0 ? "centre" : "halfway", c, want,
                            got);
                    bad++;
                }
            }
    }
    F1L("    %-40s %ux%u at (%u,%u): %s (%u of %u values off, max diff %.5f)\n", "linear sampler, centre + halfway",
        F1B_SN, F1B_SN, F1B_SX, F1B_SY, bad ? "WRONG" : "right", bad, F1B_SN * F1B_SN * 8u, maxd);
    return bad;
}

static uint32_t f1b_image_test(const f1b_it &t, const f1b_kernels &K)
{
    const f1b_mark mk = f1b_mark_now();
    const uint32_t tw = t.mode == 0 ? 2u : 1u, bytes = t.w * t.h * tw * 4u;
    const uint32_t ob = bytes < F1B_SN * F1B_SN * 32u ? F1B_SN * F1B_SN * 32u : bytes;
    uint32_t wrong = 0;
    F1L("  %s\n", t.name);
    do
    {
        void *ma = nullptr, *mb = nullptr, *mp = nullptr;
        VkBuffer A = f1_buf(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &ma);
        VkBuffer B = A ? f1_buf(ob, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &mb) : VK_NULL_HANDLE;
        VkBuffer P = B ? f1_buf(64, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &mp) : VK_NULL_HANDLE;
        VkImage img = VK_NULL_HANDLE;
        VkImageView view = P ? f1_img(t.w, t.h, t.fmt, 4u | 8u, &img) : VK_NULL_HANDLE;
        if (!view)
        {
            F1L("    resources FAILED\n");
            wrong = 1;
            break;
        }
        uint32_t *pa = (uint32_t *)ma, *pb = (uint32_t *)mb;
        const uint32_t prm[8] = {t.w, t.h, t.mode, 0, F1B_SX, F1B_SY, F1B_SN, 0};
        memcpy(mp, prm, sizeof(prm));
        ps5vk_flush_cpu_cache(mp, 64);
        f1b_fill(t.mode, 0, pa, t.w, t.h);
        ps5vk_flush_cpu_cache(pa, bytes);
        const VkDescriptorBufferInfo bA = {A, 0, bytes}, bB = {B, 0, ob}, bP = {P, 0, 64};
        const VkDescriptorImageInfo iT = {VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorImageInfo iS = {VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_GENERAL};
        const VkDescriptorImageInfo iL = {g_f1.samp, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        const uint32_t gx = (t.w + 7u) / 8u, gy = (t.h + 7u) / 8u;
        /* upload, then the CPU copy back */
        if (!f1b_copy_in(A, img, t.w, t.h))
        {
            wrong = 1;
            break;
        }
        memset(pb, 0xcd, bytes);
        ps5vk_flush_cpu_cache(pb, bytes);
        if (!f1b_copy_out(img, t.w, t.h, B, pb, bytes))
        {
            wrong = 1;
            break;
        }
        wrong += f1b_cmp("upload -> readback (CPU both ways)", t.mode, 0, pb, t.w, t.h);
        /* texelFetch of the upload */
        memset(pb, 0xcd, bytes);
        ps5vk_flush_cpu_cache(pb, bytes);
        {
            const VkWriteDescriptorSet w[3] = {f1b_wimg(0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &iT),
                                               f1b_wbuf(1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &bB),
                                               f1b_wbuf(2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &bP)};
            if (!f1b_run(K.fetch, w, 3, gx, gy, "fetch"))
            {
                wrong = 1;
                break;
            }
        }
        ps5vk_flush_cpu_cache(pb, bytes);
        wrong += f1b_cmp("upload -> texelFetch", t.mode, 0, pb, t.w, t.h);
        /* the linear sampler, on the 2560x1440 images the chain samples */
        if (t.w >= F1B_SX + F1B_SN + 1u && t.h >= F1B_SY + F1B_SN)
        {
            memset(pb, 0, F1B_SN * F1B_SN * 32u);
            ps5vk_flush_cpu_cache(pb, F1B_SN * F1B_SN * 32u);
            const VkWriteDescriptorSet w[4] = {f1b_wimg(0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &iT),
                                               f1b_wbuf(1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &bB),
                                               f1b_wbuf(2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &bP),
                                               f1b_wimg(3, VK_DESCRIPTOR_TYPE_SAMPLER, &iL)};
            if (!f1b_run(K.sample, w, 4, F1B_SN / 8u, F1B_SN / 8u, "sample"))
            {
                wrong = 1;
                break;
            }
            ps5vk_flush_cpu_cache(pb, F1B_SN * F1B_SN * 32u);
            wrong += f1b_sample_check(t, (const float *)pb);
        }
        /* imageStore of the second pattern, read back by the CPU copy and by texelFetch */
        if (t.store)
        {
            f1b_fill(t.mode, 1, pa, t.w, t.h);
            ps5vk_flush_cpu_cache(pa, bytes);
            const VkWriteDescriptorSet w[3] = {f1b_wimg(0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, &iS),
                                               f1b_wbuf(1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &bA),
                                               f1b_wbuf(2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &bP)};
            if (!f1b_run(t.store == 1 ? K.store16 : K.store8, w, 3, gx, gy, "store"))
            {
                wrong = 1;
                break;
            }
            memset(pb, 0xcd, bytes);
            ps5vk_flush_cpu_cache(pb, bytes);
            if (!f1b_copy_out(img, t.w, t.h, B, pb, bytes))
            {
                wrong = 1;
                break;
            }
            wrong += f1b_cmp("imageStore -> readback", t.mode, 1, pb, t.w, t.h);
            memset(pb, 0xcd, bytes);
            ps5vk_flush_cpu_cache(pb, bytes);
            const VkWriteDescriptorSet w2[3] = {f1b_wimg(0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &iT),
                                                f1b_wbuf(1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &bB),
                                                f1b_wbuf(2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &bP)};
            if (!f1b_run(K.fetch, w2, 3, gx, gy, "fetch after store"))
            {
                wrong = 1;
                break;
            }
            ps5vk_flush_cpu_cache(pb, bytes);
            wrong += f1b_cmp("imageStore -> texelFetch", t.mode, 1, pb, t.w, t.h);
        }
    } while (0);
    f1b_release(mk);
    return wrong;
}

/* ---------------------------------------------------------------- 2b. subgroups and quads */
static uint32_t f1b_quad_test(int k)
{
    const f1b_mark mk = f1b_mark_now();
    uint32_t bad = 0;
    do
    {
        const uint32_t lanes = 512u, bytes = lanes * 64u;
        void *m = nullptr;
        VkBuffer O = f1_buf(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &m);
        if (!O)
        {
            bad = 1;
            break;
        }
        memset(m, 0xcd, bytes);
        ps5vk_flush_cpu_cache(m, bytes);
        const VkDescriptorBufferInfo bO = {O, 0, bytes};
        const VkWriteDescriptorSet w[1] = {f1b_wbuf(0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &bO)};
        if (!f1b_run(k, w, 1, 2, 1, "quad"))
        {
            bad = 1;
            break;
        }
        ps5vk_flush_cpu_cache(m, bytes);
        const uint32_t *o = (const uint32_t *)m;
        const uint32_t sgs = o[0];
        static const char *const field[16] = {"SubgroupSize", "SubgroupInvocationID", "LocalInvocationIndex",
                                              "QuadSwapHorizontal", "QuadSwapVertical", "QuadSwapDiagonal",
                                              "QuadBroadcast 0", "QuadBroadcast 1", "QuadBroadcast 2",
                                              "QuadBroadcast 3", "f16x2 swap horizontal", "f16x2 swap vertical",
                                              "vec4 swap horizontal .x", "vec4 swap horizontal .y",
                                              "vec4 swap vertical .z", "SubgroupID"};
        uint32_t wrong[16] = {}, first[16] = {}, got1[16] = {}, want1[16] = {};
        for (uint32_t i = 0; i < lanes; i++)
        {
            const uint32_t li = i % 256u, *r = o + 16u * i;
            uint32_t e[16];
            e[0] = sgs;
            e[1] = sgs ? li % sgs : 0u;
            e[2] = li;
            e[3] = li ^ 1u;
            e[4] = li ^ 2u;
            e[5] = li ^ 3u;
            for (uint32_t q = 0; q < 4; q++)
                e[6 + q] = (li & ~3u) | q;
            e[10] = (uint32_t)f1_d2h((double)(li ^ 1u), false) | ((uint32_t)f1_d2h(-(double)(li ^ 1u), false) << 16);
            e[11] = (uint32_t)f1_d2h((double)(li ^ 2u), false) | ((uint32_t)f1_d2h(-(double)(li ^ 2u), false) << 16);
            const float fx = (float)(li ^ 1u), fy = (float)(li ^ 1u) + 0.5f, fz = -(float)(li ^ 2u);
            memcpy(&e[12], &fx, 4);
            memcpy(&e[13], &fy, 4);
            memcpy(&e[14], &fz, 4);
            e[15] = sgs ? li / sgs : 0u;
            for (int f = 0; f < 16; f++)
                if (r[f] != e[f] && !(f == 10 && f1_heq((uint16_t)r[f], (uint16_t)e[f]) &&
                                      f1_heq((uint16_t)(r[f] >> 16), (uint16_t)(e[f] >> 16))))
                {
                    if (wrong[f]++ == 0)
                    {
                        first[f] = i;
                        got1[f] = r[f];
                        want1[f] = e[f];
                    }
                }
        }
        F1L("    subgroup size %u (lanes 0..3: id %u %u %u %u)\n", sgs, o[1], o[17], o[33], o[49]);
        for (int f = 1; f < 16; f++)
        {
            if (wrong[f])
                F1L("    %-26s WRONG on %u of %u lanes (first lane %u: got %08x want %08x)\n", field[f], wrong[f],
                    lanes, first[f], got1[f], want1[f]);
            bad += wrong[f];
        }
        if (!bad)
            F1L("    all quad swaps / broadcasts right (u32, packed f16, vec4) on %u lanes\n", lanes);
    } while (0);
    f1b_release(mk);
    return bad;
}

/* ---------------------------------------------------------------- 2c. shared memory + barrier */
static uint32_t f1b_lds_test(int k)
{
    const f1b_mark mk = f1b_mark_now();
    uint32_t bad = 0;
    do
    {
        const uint32_t groups = 8u, n = groups * 64u * 4u, bytes = n * 16u;
        void *m = nullptr;
        VkBuffer O = f1_buf(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &m);
        if (!O)
        {
            bad = 1;
            break;
        }
        memset(m, 0xcd, bytes);
        ps5vk_flush_cpu_cache(m, bytes);
        const VkDescriptorBufferInfo bO = {O, 0, bytes};
        const VkWriteDescriptorSet w[1] = {f1b_wbuf(0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &bO)};
        if (!f1b_run(k, w, 1, 4, 2, "lds"))
        {
            bad = 1;
            break;
        }
        ps5vk_flush_cpu_cache(m, bytes);
        const float *o = (const float *)m;
        uint32_t shown = 0;
        for (uint32_t g = 0; g < groups; g++)
            for (uint32_t li = 0; li < 64; li++)
                for (uint32_t j = 0; j < 4; j++)
                {
                    const uint32_t kk = (li * 7u + j * 131u) % 484u;
                    const float *v = o + ((g * 64u + li) * 4u + j) * 4u;
                    if (v[0] != (float)kk || v[1] != (float)g || v[2] != (float)kk * 0.25f || v[3] != 0.0f)
                    {
                        if (shown++ < 4)
                            F1L("        group %u lane %u read T[%u]: got (%g %g %g %g)\n", g, li, kk, (double)v[0],
                                (double)v[1], (double)v[2], (double)v[3]);
                        bad++;
                    }
                }
        F1L("    shared vec4 T[484] + barrier, 8 groups of 8x8: %s (%u of %u reads wrong)\n", bad ? "WRONG" : "right", bad,
            groups * 256u);
    } while (0);
    f1b_release(mk);
    return bad;
}

/* ---------------------------------------------------------------- 2d. the UBO */
static uint32_t f1b_ubo_test(int k)
{
    const f1_res *U = nullptr;
    for (int r = 0; r < F1_NRES; r++)
        if (f1_res_tab[r].type == F1R_BUF && (f1_res_tab[r].use & 2u) && f1_res_tab[r].data)
            U = &f1_res_tab[r];
    if (!U || U->bytes < 112u)
    {
        F1L("    no embedded UBO in the chain table\n");
        return 1;
    }
    const f1b_mark mk = f1b_mark_now();
    uint32_t bad = 0;
    do
    {
        void *mu = nullptr, *mo = nullptr;
        VkBuffer Ub = f1_buf(U->bytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, &mu);
        VkBuffer O = Ub ? f1_buf(128, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &mo) : VK_NULL_HANDLE;
        if (!O)
        {
            bad = 1;
            break;
        }
        memcpy(mu, U->data, U->bytes);
        ps5vk_flush_cpu_cache(mu, U->bytes);
        memset(mo, 0xcd, 128);
        ps5vk_flush_cpu_cache(mo, 128);
        const VkDescriptorBufferInfo bU = {Ub, 0, U->bytes}, bO = {O, 0, 128};
        const VkWriteDescriptorSet w[2] = {f1b_wbuf(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &bU),
                                           f1b_wbuf(1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &bO)};
        if (!f1b_run(k, w, 2, 1, 1, "ubo"))
        {
            bad = 1;
            break;
        }
        ps5vk_flush_cpu_cache(mo, 128);
        const uint32_t *g = (const uint32_t *)mo, *e = (const uint32_t *)U->data;
        for (uint32_t i = 0; i < 28; i++)
            if (g[i] != e[i])
            {
                if (bad++ < 4)
                    F1L("        word %u: got %08x want %08x\n", i, g[i], e[i]);
            }
        F1L("    UBO %s (%u bytes) through a shader: %s (%u of 28 words wrong)\n", U->name, U->bytes,
            bad ? "WRONG" : "right", bad);
    } while (0);
    f1b_release(mk);
    return bad;
}

static void f1b_tests(void)
{
    F1L("2. F1b checks: image paths, sampler, subgroup quads, shared memory, UBO\n");
    static const f1_bind b_tex[3] = {{0, F1K_TEX, 0}, {1, F1K_SSBO, 0}, {2, F1K_SSBO, 0}};
    static const f1_bind b_simg[3] = {{0, F1K_SIMG, 0}, {1, F1K_SSBO, 0}, {2, F1K_SSBO, 0}};
    static const f1_bind b_samp[4] = {{0, F1K_TEX, 0}, {1, F1K_SSBO, 0}, {2, F1K_SSBO, 0}, {3, F1K_SAMP, 0}};
    static const f1_bind b_one[1] = {{0, F1K_SSBO, 0}};
    static const f1_bind b_ubo[2] = {{0, F1K_UBO, 0}, {1, F1K_SSBO, 0}};
    f1b_kernels K = {-1, -1, -1, -1, -1, -1, -1};
    const bool ok =
        f1_pipeline("f1b_fetch", f1b_spv_fetch, sizeof(f1b_spv_fetch) / 4u, b_tex, 3, &K.fetch) &&
        f1_pipeline("f1b_store16", f1b_spv_store16, sizeof(f1b_spv_store16) / 4u, b_simg, 3, &K.store16) &&
        f1_pipeline("f1b_store8", f1b_spv_store8, sizeof(f1b_spv_store8) / 4u, b_simg, 3, &K.store8) &&
        f1_pipeline("f1b_sample", f1b_spv_sample, sizeof(f1b_spv_sample) / 4u, b_samp, 4, &K.sample) &&
        f1_pipeline("f1b_quad", f1b_spv_quad, sizeof(f1b_spv_quad) / 4u, b_one, 1, &K.quad) &&
        f1_pipeline("f1b_lds", f1b_spv_lds, sizeof(f1b_spv_lds) / 4u, b_one, 1, &K.lds) &&
        f1_pipeline("f1b_ubo", f1b_spv_ubo, sizeof(f1b_spv_ubo) / 4u, b_ubo, 2, &K.ubo);
    if (!ok)
    {
        F1L("  a check kernel did not compile - checks skipped\n");
        return;
    }
    uint32_t img_bad = 0;
    F1L("2a. image paths (a pattern whose texels name their own position)\n");
    for (size_t i = 0; i < sizeof(k_f1b_it) / sizeof(k_f1b_it[0]); i++)
        img_bad += f1b_image_test(k_f1b_it[i], K);
    F1L("2b. subgroup quads (256 lanes in x, as pre_s5h)\n");
    const uint32_t quad_bad = f1b_quad_test(K.quad);
    F1L("2c. shared memory (as the head kernel's colour tile)\n");
    const uint32_t lds_bad = f1b_lds_test(K.lds);
    F1L("2d. uniform buffer\n");
    const uint32_t ubo_bad = f1b_ubo_test(K.ubo);
    F1L("CHECKS: images %s, quads %s, shared memory %s, UBO %s\n", img_bad ? "WRONG" : "right",
        quad_bad ? "WRONG" : "right", lds_bad ? "WRONG" : "right", ubo_bad ? "WRONG" : "right");
    F1L("WAVE-ID FIX: %u code uploads seen, %u s_bfe sites patched in %u pipelines, %u other 0x50014 words left\n",
        g_f1c_seen, g_f1c_fix_sites, g_f1c_fix_codes, g_f1c_left);
}

/* ---------------------------------------------------------------- 4-5. the chain, kernel by kernel */
/* The scratch buffer's regions (m3/make_student_chain.py, chain S3_stuq: fp16 NHWC) and what each kernel reads and
 * writes. The lavapipe run's region after kernel k is ref/r_<region>_k<kk>.bin; kernel k's input is always the
 * region the kernel before it wrote. */
struct f1b_reg
{
    const char *name;
    uint32_t off, bytes, w, c;
};
static const f1b_reg k_f1b_reg[6] = {{"x1", 0u, 14745600u, 1280u, 8u},           {"y1", 14745600u, 14745600u, 1280u, 8u},
                                     {"L2a", 29491200u, 7372800u, 640u, 16u},    {"L2b", 36864000u, 7372800u, 640u, 16u},
                                     {"L3a", 44236800u, 3686400u, 320u, 32u},    {"L3b", 47923200u, 3686400u, 320u, 32u}};
enum { F1B_X1, F1B_Y1, F1B_L2A, F1B_L2B, F1B_L3A, F1B_L3B, F1B_NONE = -1 };
struct f1b_step
{
    const char *prefix;
    int in, out, skip, skip_k;
};
static const f1b_step k_f1b_step[13] = {
    {"pre_", F1B_NONE, F1B_X1, F1B_NONE, 0},  {"d1_", F1B_X1, F1B_L2A, F1B_NONE, 0},
    {"l2a0_", F1B_L2A, F1B_L2B, F1B_NONE, 0}, {"l2a1_", F1B_L2B, F1B_L2A, F1B_NONE, 0},
    {"d2_", F1B_L2A, F1B_L3A, F1B_NONE, 0},   {"l30_", F1B_L3A, F1B_L3B, F1B_NONE, 0},
    {"l31_", F1B_L3B, F1B_L3A, F1B_NONE, 0},  {"l32_", F1B_L3A, F1B_L3B, F1B_NONE, 0},
    {"u3_", F1B_L3B, F1B_L2B, F1B_L2A, 3},    {"l2b0_", F1B_L2B, F1B_L2A, F1B_NONE, 0},
    {"l2b1_", F1B_L2A, F1B_L2B, F1B_NONE, 0}, {"u2_", F1B_L2B, F1B_Y1, F1B_X1, 0},
    {"head_", F1B_Y1, F1B_NONE, F1B_NONE, 0}};

static bool f1b_steps_match(void)
{
    if (F1_NKERN != 13)
        return false;
    for (int k = 0; k < 13; k++)
        if (strncmp(f1_kern_tab[k].name, k_f1b_step[k].prefix, strlen(k_f1b_step[k].prefix)) != 0)
            return false;
    return true;
}
static void f1b_ref_path(char *p, size_t n, int reg, int k)
{
    snprintf(p, n, F1B_REF "r_%s_k%02d.bin", k_f1b_reg[reg].name, k);
}

/* fp16 arrays, GPU against lavapipe: exact share, off-tolerance share (|d| > 0.02 + 0.02 |ref|), mean |d| against
 * mean |ref|, the largest difference and where (x, y, channel), and non-finite values */
static uint64_t f1b_cmp16(const char *what, const uint16_t *g, const uint16_t *r, uint64_t n, uint32_t W, uint32_t C)
{
    uint64_t exact = 0, bad = 0, nf_g = 0, nf_r = 0, at = 0, shown = 0;
    double sad = 0, sar = 0, maxd = -1.0;
    char ex[3][112];
    for (uint64_t i = 0; i < n; i++)
    {
        const bool fr = (r[i] & 0x7c00u) != 0x7c00u, fg = (g[i] & 0x7c00u) != 0x7c00u;
        if (!fr)
        {
            nf_r++;
            continue;
        }
        const double b = f1_h2d(r[i]);
        sar += f1b_abs(b);
        if (g[i] == r[i])
        {
            exact++;
            continue;
        }
        const double a = fg ? f1_h2d(g[i]) : 1e30;
        const double d = f1b_abs(a - b);
        if (!fg)
            nf_g++;
        else
            sad += d;
        if (d > maxd)
        {
            maxd = d;
            at = i;
        }
        if (d > 0.02 + 0.02 * f1b_abs(b))
        {
            if (shown < 3)
            {
                const uint64_t px = i / C;
                snprintf(ex[shown], sizeof(ex[0]), "(%u,%u,c%u) gpu %.4g ref %.4g", (unsigned)(px % W),
                         (unsigned)(px / W), (unsigned)(i % C), a, b);
            }
            shown++;
            bad++;
        }
    }
    const uint64_t px = at / C;
    F1L("    %-22s exact %6.2f%%, off %7.3f%% (%llu), mean|d| %.5f vs mean|ref| %.5f, max|d| %.4g at (%u,%u,c%u), "
        "non-finite gpu %llu ref %llu\n",
        what, n ? 100.0 * (double)exact / (double)n : 0.0, n ? 100.0 * (double)bad / (double)n : 0.0,
        (unsigned long long)bad, n ? sad / (double)n : 0.0, n ? sar / (double)n : 0.0, maxd, (unsigned)(px % W),
        (unsigned)(px / W), (unsigned)(at % C), (unsigned long long)nf_g, (unsigned long long)nf_r);
    for (uint64_t s = 0; s < shown && s < 3; s++)
        F1L("        e.g. %s\n", ex[s]);
    return bad;
}
/* kernel k's output region in the scratch (mapped), against the lavapipe file, then written to <tag>_<region>_kNN */
static void f1b_check_region(const char *tag, int k, const uint8_t *scr, void *ref_map)
{
    const int reg = k_f1b_step[k].out;
    if (reg == F1B_NONE)
        return;
    const f1b_reg &R = k_f1b_reg[reg];
    ps5vk_flush_cpu_cache(scr + R.off, R.bytes);
    char path[160], what[48];
    f1b_ref_path(path, sizeof(path), reg, k);
    snprintf(what, sizeof(what), "%s %s -> %s", tag, f1_kern_tab[k].name, R.name);
    uint64_t bad = 1;
    if (f1b_read(path, ref_map, R.bytes))
        bad = f1b_cmp16(what, (const uint16_t *)(scr + R.off), (const uint16_t *)ref_map, R.bytes / 2u, R.w, R.c);
    else
        F1L("    %-22s (no reference %s)\n", what, path);
    if (!bad)
        return; /* F1c: only a region that differs from lavapipe is written */
    snprintf(path, sizeof(path), F1C_DIR "/%s_%s_k%02d.bin", tag, R.name, k);
    if (!f1b_write(path, scr + R.off, R.bytes))
        F1L("        could not write %s\n", path);
}
/* an image read back into the staging buffer, against a lavapipe file, then written */
static void f1b_check_image(const char *what, const char *ref, const char *dump, VkImage img, const f1_res &R,
                            VkBuffer stage, void *stage_map, void *ref_map)
{
    if (!f1b_copy_out(img, R.w, R.h, stage, stage_map, R.bytes))
        return;
    if (ref && f1b_read(ref, ref_map, R.bytes))
        f1b_cmp16(what, (const uint16_t *)stage_map, (const uint16_t *)ref_map, R.bytes / 2u, R.w, 4u);
    else if (ref)
        F1L("    %-22s (no reference %s)\n", what, ref);
    if (dump && !f1b_write(dump, stage_map, R.bytes))
        F1L("        could not write %s\n", dump);
}
/* 5: each kernel alone, fed the lavapipe run's input (the reproj image too, for the head) */
static void f1b_isolation(const int *kp, const VkDescriptorSet *set, uint8_t *scr, VkImage reproj, const f1_res *Rr,
                          VkImage out, const f1_res *Ro, VkBuffer stage, void *stage_map, void *ref_map)
{
    F1L("5. each kernel alone on the lavapipe run's own input\n");
    char path[160];
    for (int k = 1; k < F1_NKERN; k++)
    {
        const f1b_step &S = k_f1b_step[k];
        bool fed = true;
        const int regs[2] = {S.in, S.skip}, ks[2] = {k - 1, S.skip_k};
        for (int j = 0; j < 2; j++)
        {
            if (regs[j] == F1B_NONE)
                continue;
            const f1b_reg &R = k_f1b_reg[regs[j]];
            f1b_ref_path(path, sizeof(path), regs[j], ks[j]);
            if (!f1b_read(path, scr + R.off, R.bytes))
            {
                F1L("    %s: no input %s - skipped\n", f1_kern_tab[k].name, path);
                fed = false;
            }
            ps5vk_flush_cpu_cache(scr + R.off, R.bytes);
        }
        if (fed && k == F1_NKERN - 1)
        {
            if (!reproj || !Rr || !f1b_read(F1B_REF "r_reproj.bin", stage_map, Rr->bytes))
            {
                F1L("    head: no reference reproj image - skipped\n");
                fed = false;
            }
            else
            {
                ps5vk_flush_cpu_cache(stage_map, Rr->bytes);
                fed = f1b_copy_in(stage, reproj, Rr->w, Rr->h);
            }
        }
        if (!fed)
            continue;
        const f1_kern &K = f1_kern_tab[k];
        if (!f1_begin())
            return;
        f1_dispatch(kp[k], set[k], K.gx, K.gy, K.gz);
        if (!f1_submit(K.name, nullptr))
        {
            F1L("    %s did not complete alone - stop\n", K.name);
            return;
        }
        f1b_check_region("i", k, scr, ref_map);
        if (k == F1_NKERN - 1 && out && Ro)
            f1b_check_image("i head -> out", F1B_REF "r_out.bin", F1C_DIR "/i_out.bin", out, *Ro, stage, stage_map,
                            ref_map);
    }
}
