/* fsr4_f1.inc - F1 of the FSR4 fork (THIET-KE-FSR4-MVFG.md): FP16 through this driver's compiler (libpsbc = Mesa
 * spirv_to_nir + NIR + ACO), and the cost of the student chain S3_stuq, off screen, inside the running game.
 *
 * Built only with G6_FSR4_F1=1 (toolchain/fsr4/build-f1-wsl.sh). module_start creates the Vulkan device and the
 * allocator as always, hands them to fsr4_f1_start and returns: no LSFG, no frame generation, no flip hook, no menu
 * (the owner's rule: frame generation stays off in FSR4 builds until FSR4 upscales). The test runs once, on its own
 * thread, while the game plays:
 *   1. device facts;
 *   2. f1_num16: f32->f16 conversion, chains of fused multiply-adds, an unfused (precise) multiply then add, and
 *      denormal results, bit for bit against the CPU - each property checked from the GPU's own converted value, so a
 *      conversion difference does not hide the others;
 *   3. f1_tput16 / f1_tput32: the same number of instructions as packed FP16 and as FP32 (equal times = packed math);
 *   4. the student chain (13 kernels, 1080p in -> 1440p out): each compiled (time, VkResult, compile arena), the
 *      resources, one run kernel by kernel (a fence each: a hang names its kernel), the 1440p output written to
 *      /data/fsr4/f1/out.bin (compared offline with the lavapipe run of the same frame), then 9 timed runs.
 * The three 1080p inputs are read from /data/fsr4/f1/ (zeros when a file is missing: the timing still holds).
 * Log: /data/ps5-framegen-logs/ps5-fsr4-f1.txt, a line before every step that can hang or crash. */

#if G6_FSR4_F2
#define F1_LOG "/data/ps5-framegen-logs/ps5-fsr4-f2b.txt" /* F2b/F3 (fsr4_f2.inc; F2's run 12-04 kept its own log) */
#else
#define F1_LOG "/data/ps5-framegen-logs/ps5-fsr4-f1c.txt" /* F1c (fsr4_f1b.inc + the wave-ID fix) */
#endif
#define F1_DIR "/data/fsr4/f1"

enum { F1K_SSBO, F1K_UBO, F1K_SIMG, F1K_TEX, F1K_SAMP };
enum { F1R_BUF, F1R_IMG, F1R_SAMP };
enum { F1I_NONE, F1I_ZERO, F1I_EMBED, F1I_FILE };
struct f1_res
{
    const char *name;
    uint8_t type, init;
    uint32_t use, w, h;
    VkFormat fmt;
    uint32_t bytes;
    const uint8_t *data;
    const char *path, *dump;
};
struct f1_bind
{
    uint16_t n;
    uint8_t kind, res;
};
struct f1_kern
{
    const char *name;
    const uint32_t *spv;
    uint32_t words, gx, gy, gz, nb;
    f1_bind b[12];
};
#include "fsr4_f1_data.h"

#define F1L(...) flog(F1_LOG, __VA_ARGS__)

static struct
{
    VkPhysicalDevice pd;
    VkDevice dev;
    VmaAllocator va;
    uint32_t qf;
    VkQueue q;
    VkCommandPool cpool;
    VkCommandBuffer cmd;
    VkFence fence;
    VkQueryPool qp;
    double ts_ns; /* ns per timestamp tick */
    VkDescriptorPool dpool;
    /* what was made, freed at the end */
    VkBuffer buf[96];
    VmaAllocation buf_a[96];
    int nbuf;
    VkImage img[48];
    VmaAllocation img_a[48];
    VkImageView view[48];
    int nimg;
    VkPipeline pipe[32];
    VkPipelineLayout pl[32];
    VkDescriptorSetLayout dsl[32];
    VkShaderModule sm[32];
    int npipe;
    VkSampler samp;
} g_f1;

/* ---------------------------------------------------------------- fp16 on the CPU (exact, no libm) */
/* double -> half, round-to-nearest-even or toward zero. Every double passed here is exact (the products and sums
 * below stay within 53 bits), so this single rounding is the correctly rounded result. */
static uint16_t f1_d2h(double x, bool rtz)
{
    uint64_t b;
    memcpy(&b, &x, 8);
    const uint16_t s = (uint16_t)((b >> 48) & 0x8000u);
    b &= 0x7fffffffffffffffull;
    if (b > 0x7ff0000000000000ull)
        return 0x7e00;
    if (b == 0x7ff0000000000000ull)
        return s | 0x7c00;
    if (b == 0)
        return s;
    const int E = (int)(b >> 52) - 1023;
    if (E >= 16)
        return s | (rtz ? 0x7bff : 0x7c00);
    if (E < -14)
    {
        double a;
        memcpy(&a, &b, 8);
        const double q = a * 16777216.0; /* units of 2^-24, exact, < 1024 */
        uint64_t ip = (uint64_t)q;
        const double fr = q - (double)ip;
        if (!rtz && (fr > 0.5 || (fr == 0.5 && (ip & 1))))
            ip++;
        return s | (uint16_t)ip; /* 1024 is 0x0400, the smallest normal: the right encoding */
    }
    uint64_t q = ((b & 0xfffffffffffffull) | 0x10000000000000ull) >> 42;
    const uint64_t rem = b & 0x3ffffffffffull, half = 0x20000000000ull;
    int e = E;
    if (!rtz && (rem > half || (rem == half && (q & 1))))
        q++;
    if (q == 0x800)
    {
        q = 0x400;
        e++;
    }
    if (e >= 16)
        return s | (rtz ? 0x7bff : 0x7c00);
    return s | (uint16_t)(((e + 15) << 10) | (q & 0x3ff));
}
static double f1_h2d(uint16_t h)
{
    const uint64_t s = (uint64_t)(h & 0x8000u) << 48;
    const int e = (h >> 10) & 31, m = h & 1023;
    uint64_t b;
    if (e == 31)
        b = s | 0x7ff0000000000000ull | (m ? 0x8000000000000ull : 0);
    else if (e == 0)
    {
        double v = (double)m * 5.9604644775390625e-08; /* 2^-24 */
        memcpy(&b, &v, 8);
        b |= s;
    }
    else
        b = s | ((uint64_t)(e - 15 + 1023) << 52) | ((uint64_t)m << 42);
    double v;
    memcpy(&v, &b, 8);
    return v;
}
static bool f1_heq(uint16_t a, uint16_t b)
{
    const bool na = (a & 0x7c00) == 0x7c00 && (a & 0x3ff), nb = (b & 0x7c00) == 0x7c00 && (b & 0x3ff);
    return a == b || (na && nb);
}
static uint16_t f1_ftz(uint16_t h) /* a denormal flushed to a signed zero */
{
    return (h & 0x7c00) == 0 ? (uint16_t)(h & 0x8000) : h;
}

/* ---------------------------------------------------------------- Vulkan helpers */
static VkBuffer f1_buf(uint32_t bytes, VkBufferUsageFlags usage, void **map)
{
    if (g_f1.nbuf == 96)
        return VK_NULL_HANDLE;
    VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = bytes ? bytes : 16;
    bci.usage = usage | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VmaAllocationCreateInfo aci = {};
    aci.usage = VMA_MEMORY_USAGE_CPU_TO_GPU; /* the driver has one memory type: device-local, host-visible, coherent */
    aci.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo info = {};
    VkBuffer b = VK_NULL_HANDLE;
    VmaAllocation a = VK_NULL_HANDLE;
    const VkResult r = vmaCreateBuffer(g_f1.va, &bci, &aci, &b, &a, &info);
    if (r != VK_SUCCESS || !info.pMappedData)
    {
        F1L("  buffer %u bytes: FAILED %d\n", bytes, (int)r);
        return VK_NULL_HANDLE;
    }
    g_f1.buf[g_f1.nbuf] = b;
    g_f1.buf_a[g_f1.nbuf++] = a;
    *map = info.pMappedData;
    return b;
}
static VkImageView f1_img(uint32_t w, uint32_t h, VkFormat fmt, uint32_t use, VkImage *out)
{
    if (g_f1.nimg == 48)
        return VK_NULL_HANDLE;
    VkImageCreateInfo ici = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = fmt;
    ici.extent = {w, h, 1};
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (use & 4)
        ici.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    if (use & 8)
        ici.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VmaAllocationCreateInfo aci = {};
    aci.usage = VMA_MEMORY_USAGE_GPU_ONLY;
    VkImage img = VK_NULL_HANDLE;
    VmaAllocation a = VK_NULL_HANDLE;
    VkResult r = vmaCreateImage(g_f1.va, &ici, &aci, &img, &a, nullptr);
    if (r == VK_ERROR_OUT_OF_DEVICE_MEMORY)
    {
        aci.flags |= VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
        r = vmaCreateImage(g_f1.va, &ici, &aci, &img, &a, nullptr);
    }
    if (r != VK_SUCCESS)
    {
        F1L("  image %ux%u fmt %d: FAILED %d\n", w, h, (int)fmt, (int)r);
        return VK_NULL_HANDLE;
    }
    VkImageViewCreateInfo vci = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = img;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = fmt;
    vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView v = VK_NULL_HANDLE;
    r = vkCreateImageView(g_f1.dev, &vci, nullptr, &v);
    g_f1.img[g_f1.nimg] = img;
    g_f1.img_a[g_f1.nimg] = a;
    g_f1.view[g_f1.nimg++] = v;
    if (r != VK_SUCCESS)
    {
        F1L("  image view: FAILED %d\n", (int)r);
        return VK_NULL_HANDLE;
    }
    *out = img;
    return v;
}
static bool f1_begin(void)
{
    if (vkResetCommandBuffer(g_f1.cmd, 0) != VK_SUCCESS)
        return false;
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    return vkBeginCommandBuffer(g_f1.cmd, &bi) == VK_SUCCESS;
}
/* end, submit, wait (5 s); the caller's line before it names what is on the GPU */
static bool f1_submit(const char *what, uint64_t *us)
{
    VkResult r = vkEndCommandBuffer(g_f1.cmd);
    if (r == VK_SUCCESS)
        r = vkResetFences(g_f1.dev, 1, &g_f1.fence);
    const uint64_t t0 = tsc();
    if (r == VK_SUCCESS)
    {
        VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &g_f1.cmd;
        r = vkQueueSubmit(g_f1.q, 1, &si, g_f1.fence);
    }
    if (r == VK_SUCCESS)
        r = vkWaitForFences(g_f1.dev, 1, &g_f1.fence, VK_TRUE, 5000000000ull);
    const uint64_t t1 = tsc();
    if (us)
        *us = TSC_NS(t0, t1) / 1000ull;
    if (r != VK_SUCCESS)
    {
        F1L("  %s: submit/wait FAILED %d after %llu ms%s\n", what, (int)r,
            (unsigned long long)(TSC_NS(t0, t1) / 1000000ull),
            r == VK_TIMEOUT ? " (TIMEOUT: the GPU did not finish - stop here)" : "");
        return false;
    }
    return true;
}
static bool f1_pipeline(const char *name, const uint32_t *spv, uint32_t words, const f1_bind *b, uint32_t nb, int *idx)
{
    if (g_f1.npipe == 32)
        return false;
    const int k = g_f1.npipe;
    VkDescriptorSetLayoutBinding lb[16] = {};
    static const VkDescriptorType T[5] = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                                          VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                                          VK_DESCRIPTOR_TYPE_SAMPLER};
    for (uint32_t i = 0; i < nb && i < 16; i++)
    {
        lb[i].binding = b[i].n;
        lb[i].descriptorType = T[b[i].kind];
        lb[i].descriptorCount = 1;
        lb[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    }
    VkDescriptorSetLayoutCreateInfo lci = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    lci.bindingCount = nb;
    lci.pBindings = lb;
    VkResult r = vkCreateDescriptorSetLayout(g_f1.dev, &lci, nullptr, &g_f1.dsl[k]);
    if (r == VK_SUCCESS)
    {
        VkPipelineLayoutCreateInfo pci = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pci.setLayoutCount = 1;
        pci.pSetLayouts = &g_f1.dsl[k];
        r = vkCreatePipelineLayout(g_f1.dev, &pci, nullptr, &g_f1.pl[k]);
    }
    if (r == VK_SUCCESS)
    {
        VkShaderModuleCreateInfo smi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        smi.codeSize = (size_t)words * 4u;
        smi.pCode = spv;
        r = vkCreateShaderModule(g_f1.dev, &smi, nullptr, &g_f1.sm[k]);
    }
    if (r != VK_SUCCESS)
    {
        F1L("  %s: layout/module FAILED %d\n", name, (int)r);
        return false;
    }
    F1L("  compile %-18s (%6u bytes SPIR-V) ...\n", name, words * 4u);
    VkComputePipelineCreateInfo ci = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    ci.stage.module = g_f1.sm[k];
    ci.stage.pName = "main";
    ci.layout = g_f1.pl[k];
    const uint64_t t0 = tsc();
    lsfg_heap_scope(1); /* the compiler's small blocks from the compile arena (heap.cpp), not the game's nearly full heap */
    r = vkCreateComputePipelines(g_f1.dev, VK_NULL_HANDLE, 1, &ci, nullptr, &g_f1.pipe[k]);
    lsfg_heap_scope(-1);
    const uint64_t t1 = tsc();
    size_t a_size = 0, a_used = 0, a_live = 0, a_peak = 0, a_miss_max = 0;
    unsigned long long a_allocs = 0, a_full = 0, a_miss_bytes = 0;
    lsfg_heap_arena_stats(&a_size, &a_used, &a_live, &a_peak, &a_allocs, &a_full);
    lsfg_heap_arena_misses(&a_miss_bytes, &a_miss_max);
    F1L("  compile %-18s -> %d in %llu ms | arena used %zu/%zu KiB, live peak %zu KiB, %llu misses (%llu KiB, "
        "largest %zu)\n",
        name, (int)r, (unsigned long long)(TSC_NS(t0, t1) / 1000000ull), a_used >> 10, a_size >> 10, a_peak >> 10,
        a_full, a_miss_bytes >> 10, a_miss_max);
    if (r != VK_SUCCESS)
        return false;
    g_f1.npipe++;
    *idx = k;
    return true;
}
static VkDescriptorSet f1_set(int k, const VkWriteDescriptorSet *w, uint32_t n)
{
    VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = g_f1.dpool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &g_f1.dsl[k];
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (vkAllocateDescriptorSets(g_f1.dev, &ai, &set) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    VkWriteDescriptorSet ws[16];
    for (uint32_t i = 0; i < n && i < 16; i++)
    {
        ws[i] = w[i];
        ws[i].dstSet = set;
    }
    vkUpdateDescriptorSets(g_f1.dev, n, ws, 0, nullptr);
    return set;
}
static void f1_dispatch(int k, VkDescriptorSet set, uint32_t gx, uint32_t gy, uint32_t gz)
{
    vkCmdBindPipeline(g_f1.cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_f1.pipe[k]);
    vkCmdBindDescriptorSets(g_f1.cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_f1.pl[k], 0, 1, &set, 0, nullptr);
    vkCmdDispatch(g_f1.cmd, gx, gy, gz); /* the driver ends every dispatch with a full barrier (fsr3.inc: flag 2 unset) */
}
static bool f1_ts(uint32_t n, uint64_t *t)
{
    return vkGetQueryPoolResults(g_f1.dev, g_f1.qp, 0, n, (size_t)n * 8u, t, 8,
                                 VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT) == VK_SUCCESS;
}
static double f1_us(uint64_t a, uint64_t b)
{
    return (double)(b - a) * g_f1.ts_ns / 1000.0;
}

/* ---------------------------------------------------------------- 2. numerics */
static const double k_f1_A[16] = {0.9375, 1.0625, 0.96875, 1.03125, 0.984375, 1.015625, 0.9921875, 1.0078125,
                                  0.875, 1.125, 0.9375, 1.0625, 0.96875, 1.03125, 0.75, 1.25};
static const double k_f1_B[16] = {0.0009765625, -0.001953125, 0.00048828125, 0.25, -0.125, 0.0625, -0.03125, 0.015625,
                                  0.5, -0.5, 0.0078125, -0.0078125, 0.001953125, -0.0009765625, 0.1875, -0.1875};
#define F1_PAIRS 65536u
static uint32_t f1_rng(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *s = x;
}
static float f1_input(uint32_t i, uint32_t *s)
{
    const uint32_t r = f1_rng(s), sign = (r & 1u) << 31;
    uint32_t bits;
    switch (i & 3u)
    {
    case 0: /* any float from 2^-27 to 2^16: denormal, normal and overflowing halves, most needing a rounding */
        bits = sign | ((uint32_t)(127 - 27 + (int)(f1_rng(s) % 44u)) << 23);
        bits |= f1_rng(s) & 0x7fffffu;
        break;
    case 1: /* an exact half (finite) */
    {
        const uint32_t e = f1_rng(s) % 31u, m = f1_rng(s) & 0x3ffu;
        const float f = (float)f1_h2d((uint16_t)((e << 10) | m));
        memcpy(&bits, &f, 4);
        bits |= sign;
        break;
    }
    case 2: /* exactly halfway between two normal halves: the tie rule decides */
        bits = sign | ((uint32_t)(127 - 14 + (int)(f1_rng(s) % 29u)) << 23);
        bits |= ((f1_rng(s) & 0x3ffu) << 13) | 0x1000u;
        break;
    default: /* the half denormal range */
        bits = sign | ((uint32_t)(127 - 25 + (int)(f1_rng(s) % 11u)) << 23);
        bits |= f1_rng(s) & 0x7fffffu;
        break;
    }
    float f;
    memcpy(&f, &bits, 4);
    return f;
}
struct f1_count
{
    const char *what;
    uint32_t ok, alt; /* matches of the expected result, and of the alternative behaviour */
    const char *alt_name;
    int shown;
};
static void f1_miss(f1_count &c, uint32_t lane, float in, uint16_t gpu, uint16_t want, uint16_t alt)
{
    if (c.shown++ >= 4)
        return;
    uint32_t u;
    memcpy(&u, &in, 4);
    F1L("    %s lane %u: in %.9g (0x%08x) gpu 0x%04x want 0x%04x %s 0x%04x\n", c.what, lane, (double)in, u, gpu, want,
        c.alt_name, alt);
}
static bool f1_numerics(int k_num)
{
    void *mx = nullptr, *my = nullptr;
    VkBuffer bx = f1_buf(F1_PAIRS * 8u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &mx);
    VkBuffer by = f1_buf(F1_PAIRS * 16u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &my);
    if (!bx || !by)
        return false;
    float *x = (float *)mx;
    uint32_t *y = (uint32_t *)my;
    uint32_t seed = 0x1234567u;
    for (uint32_t i = 0; i < 2u * F1_PAIRS; i++)
        x[i] = f1_input(i, &seed);
    memset(y, 0xee, F1_PAIRS * 16u);
    ps5vk_flush_cpu_cache(x, F1_PAIRS * 8u);
    ps5vk_flush_cpu_cache(y, F1_PAIRS * 16u);
    VkDescriptorBufferInfo di[2] = {{bx, 0, F1_PAIRS * 8u}, {by, 0, F1_PAIRS * 16u}};
    VkWriteDescriptorSet w[2] = {};
    for (int i = 0; i < 2; i++)
    {
        w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w[i].dstBinding = (uint32_t)i;
        w[i].descriptorCount = 1;
        w[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        w[i].pBufferInfo = &di[i];
    }
    VkDescriptorSet set = f1_set(k_num, w, 2);
    if (!set || !f1_begin())
        return false;
    f1_dispatch(k_num, set, F1_PAIRS / 64u, 1, 1);
    F1L("  num16: dispatch %u groups ...\n", F1_PAIRS / 64u);
    uint64_t us = 0;
    if (!f1_submit("num16", &us))
        return false;
    ps5vk_flush_cpu_cache(y, F1_PAIRS * 16u);
    uint16_t hA[16], hB[16];
    for (int k = 0; k < 16; k++)
    {
        hA[k] = f1_d2h(k_f1_A[k], false);
        hB[k] = f1_d2h(k_f1_B[k], false);
    }
    f1_count conv = {"convert", 0, 0, "rtz", 0}, fma = {"fma16", 0, 0, "unfused", 0},
             mad = {"mul+add", 0, 0, "fused", 0}, den = {"denorm", 0, 0, "ftz", 0};
    uint32_t untouched = 0;
    for (uint32_t i = 0; i < F1_PAIRS; i++)
    {
        const uint32_t *o = y + 4u * i;
        if (o[0] == 0xeeeeeeeeu && o[1] == 0xeeeeeeeeu)
            untouched++;
        for (uint32_t l = 0; l < 2; l++)
        {
            const float in = x[2u * i + l];
            const uint16_t v = (uint16_t)(o[0] >> (16u * l)), g_fma = (uint16_t)(o[1] >> (16u * l)),
                           g_mad = (uint16_t)(o[2] >> (16u * l)), g_den = (uint16_t)(o[3] >> (16u * l));
            /* conversion */
            const uint16_t c_rne = f1_d2h((double)in, false), c_rtz = f1_d2h((double)in, true);
            if (f1_heq(v, c_rne))
                conv.ok++;
            else
                f1_miss(conv, l, in, v, c_rne, c_rtz);
            if (f1_heq(v, c_rtz))
                conv.alt++;
            /* 16 fused multiply-adds, from the GPU's own v */
            uint16_t a = v, au = v;
            for (int k = 0; k < 16; k++)
            {
                a = f1_d2h(f1_h2d(a) * f1_h2d(hA[k]) + f1_h2d(hB[k]), false);
                au = f1_d2h(f1_h2d(f1_d2h(f1_h2d(au) * f1_h2d(hA[k]), false)) + f1_h2d(hB[k]), false);
            }
            if (f1_heq(g_fma, a))
                fma.ok++;
            else
                f1_miss(fma, l, in, g_fma, a, au);
            if (f1_heq(g_fma, au))
                fma.alt++;
            /* precise multiply then add: two roundings */
            const double m = l ? 0.8125 : 1.1875, c = l ? -0.6875 : 0.3125;
            const uint16_t two = f1_d2h(f1_h2d(f1_d2h(f1_h2d(v) * m, false)) + c, false),
                           one = f1_d2h(f1_h2d(v) * m + c, false);
            if (f1_heq(g_mad, two))
                mad.ok++;
            else
                f1_miss(mad, l, in, g_mad, two, one);
            if (f1_heq(g_mad, one))
                mad.alt++;
            /* v * 2^-14: denormal results kept, or flushed (inputs and results) */
            const uint16_t d = f1_d2h(f1_h2d(v) * 0.00006103515625, false),
                           dz = f1_ftz(f1_d2h(f1_h2d(f1_ftz(v)) * 0.00006103515625, false));
            if (f1_heq(g_den, d))
                den.ok++;
            else
                f1_miss(den, l, in, g_den, d, dz);
            if (f1_heq(g_den, dz))
                den.alt++;
        }
    }
    const uint32_t n = 2u * F1_PAIRS;
    F1L("  num16: %llu us, %u of %u pairs untouched (0 = the shader ran everywhere)\n", (unsigned long long)us, untouched,
        F1_PAIRS);
    const f1_count *all[4] = {&conv, &fma, &mad, &den};
    for (const f1_count *c : all)
        F1L("  NUM16 %-8s exact %6u/%u%s | as %-7s %6u/%u\n", c->what, c->ok, n, c->ok == n ? " (BIT-EXACT)" : "",
            c->alt_name, c->alt, n);
    F1L("  NUM16 verdict: conversion %s, fma %s, precise mul+add %s, denormals %s\n",
        conv.ok == n ? "round-to-nearest-even" : conv.alt == n ? "ROUND-TOWARD-ZERO" : "MIXED",
        fma.ok == n ? "fused (one rounding)" : fma.alt == n ? "UNFUSED (two roundings)" : "MIXED",
        mad.ok == n ? "kept separate" : mad.alt == n ? "FUSED despite precise" : "MIXED",
        den.ok == n ? "kept" : den.alt == n ? "FLUSHED TO ZERO" : "MIXED");
    return untouched == 0;
}

/* ---------------------------------------------------------------- 3. throughput */
static void f1_throughput(int k16, int k32)
{
    const uint32_t threads = 2560u * 1440u;
    void *m = nullptr;
    VkBuffer b = f1_buf(threads * 4u, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &m);
    if (!b)
        return;
    VkDescriptorBufferInfo di = {b, 0, threads * 4u};
    VkWriteDescriptorSet w = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    w.dstBinding = 0;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    w.pBufferInfo = &di;
    VkDescriptorSet s16 = f1_set(k16, &w, 1), s32 = f1_set(k32, &w, 1);
    if (!s16 || !s32 || !f1_begin())
        return;
    /* a warm-up pair, then 5 pairs, each dispatch between two timestamps */
    vkCmdResetQueryPool(g_f1.cmd, g_f1.qp, 0, 128);
    uint32_t q = 0;
    for (int rep = 0; rep < 6; rep++)
    {
        vkCmdWriteTimestamp(g_f1.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, g_f1.qp, q++);
        f1_dispatch(k16, s16, threads / 64u, 1, 1);
        vkCmdWriteTimestamp(g_f1.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, g_f1.qp, q++);
        f1_dispatch(k32, s32, threads / 64u, 1, 1);
        vkCmdWriteTimestamp(g_f1.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, g_f1.qp, q++);
    }
    F1L("  tput: 12 dispatches of %u threads x 2048 fma ...\n", threads);
    uint64_t us = 0;
    if (!f1_submit("tput", &us))
        return;
    uint64_t t[18];
    if (!f1_ts(q, t))
    {
        F1L("  tput: timestamps FAILED\n");
        return;
    }
    double b16 = 1e30, b32 = 1e30;
    char line[400];
    int o = 0;
    for (int rep = 0; rep < 6; rep++)
    {
        const double a16 = f1_us(t[3 * rep], t[3 * rep + 1]), a32 = f1_us(t[3 * rep + 1], t[3 * rep + 2]);
        o += snprintf(line + o, sizeof(line) - (size_t)o, " %.0f/%.0f", a16, a32);
        if (rep > 0)
        {
            b16 = a16 < b16 ? a16 : b16;
            b32 = a32 < b32 ? a32 : b32;
        }
    }
    const double flops = (double)threads * 2048.0 * 2.0; /* per lane: fma = 2 flops */
    F1L("  tput: f16/f32 us per run:%s (submit %llu us)\n", line, (unsigned long long)us);
    F1L("  TPUT best: f16vec2 %.0f us (%.2f TFLOPS fp16), float %.0f us (%.2f TFLOPS fp32), ratio f16/f32 %.2f -> %s\n",
        b16, 2.0 * flops / (b16 * 1e6), b32, flops / (b32 * 1e6), b16 / b32,
        b16 / b32 < 0.75  ? "PACKED FP16 and faster"
        : b16 / b32 < 1.4 ? "PACKED FP16 (2 lanes per instruction, same time as fp32)"
                          : "NOT PACKED (fp16 at half rate)");
}

/* ---------------------------------------------------------------- 4. the student chain */
static bool f1_upload_image(int r, VkImage img, void *stage_map, VkBuffer stage, uint32_t stage_bytes)
{
    const f1_res &R = f1_res_tab[r];
    if (R.bytes > stage_bytes)
        return false;
    const char *how = "zeros";
    if (R.init == F1I_EMBED)
    {
        memcpy(stage_map, R.data, R.bytes);
        how = "embedded";
    }
    else if (R.init == F1I_FILE)
    {
        memset(stage_map, 0, R.bytes);
        int fd = open(R.path, O_RDONLY);
        int64_t got = 0;
        if (fd >= 0)
        {
            while ((uint64_t)got < R.bytes)
            {
                const ssize_t n = read(fd, (uint8_t *)stage_map + got, R.bytes - (size_t)got);
                if (n <= 0)
                    break;
                got += n;
            }
            close(fd);
        }
        how = (uint64_t)got == R.bytes ? "file" : fd < 0 ? "MISSING file -> zeros" : "SHORT file -> rest zeros";
    }
    else
        memset(stage_map, 0, R.bytes);
    ps5vk_flush_cpu_cache(stage_map, R.bytes);
    if (!f1_begin())
        return false;
    VkBufferImageCopy c = {};
    c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    c.imageExtent = {R.w, R.h, 1};
    vkCmdCopyBufferToImage(g_f1.cmd, stage, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    uint64_t us = 0;
    const bool ok = f1_submit(R.name, &us);
    F1L("  upload %-26s %ux%u %u bytes (%s): %s, %llu us\n", R.name, R.w, R.h, R.bytes, how, ok ? "ok" : "FAILED",
        (unsigned long long)us);
    return ok;
}
#include "fsr4_f1b.inc"
#if G6_FSR4_F2
#include "fsr4_f2.inc"
#endif

static void f1_chain(void)
{
    F1L("4. student chain S3_stuq: %d kernels, %d resources\n", F1_NKERN, F1_NRES);
    int kp[F1_NKERN];
    for (int k = 0; k < F1_NKERN; k++)
    {
        const f1_kern &K = f1_kern_tab[k];
        if (!f1_pipeline(K.name, K.spv, K.words, K.b, K.nb, &kp[k]))
        {
            F1L("CHAIN: kernel %s did not compile - stop\n", K.name);
            return;
        }
    }
    F1L("  all %d kernels compiled\n", F1_NKERN);
    /* resources */
    VkBuffer rb[F1_NRES] = {};
    void *rmap[F1_NRES] = {};
    VkImage ri[F1_NRES] = {};
    VkImageView rv[F1_NRES] = {};
    uint64_t total = 0;
    uint32_t stage_bytes = 0;
    for (int r = 0; r < F1_NRES; r++)
        if (f1_res_tab[r].type == F1R_IMG && f1_res_tab[r].bytes > stage_bytes)
            stage_bytes = f1_res_tab[r].bytes;
    void *stage_map = nullptr;
    VkBuffer stage = f1_buf(stage_bytes, 0, &stage_map);
    if (!stage)
        return;
    /* F1b: the lavapipe run's region or image beside the GPU's, for the comparisons */
    void *ref_map = nullptr;
    VkBuffer refb = f1_buf(stage_bytes, 0, &ref_map);
    if (!refb)
        return;
    int i_scr = -1, i_reproj = -1, i_out = -1;
    for (int r = 0; r < F1_NRES; r++)
    {
        if (!strcmp(f1_res_tab[r].name, "st/S3_stuq.scr"))
            i_scr = r;
        else if (!strcmp(f1_res_tab[r].name, "st/S3_stuq_reproj.bin"))
            i_reproj = r;
        else if (!strcmp(f1_res_tab[r].name, "st/S3_stuq_out.bin"))
            i_out = r;
    }
    const bool checks = f1b_steps_match() && i_scr >= 0 && i_reproj >= 0 && i_out >= 0;
    F1L("  F1b per-kernel checks: %s (scratch %d, reproj %d, out %d)\n", checks ? "on" : "OFF (the chain table is not "
        "the one F1b knows)", i_scr, i_reproj, i_out);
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
            rb[r] = f1_buf(R.bytes, u, &rmap[r]);
            if (!rb[r])
                return;
            if (R.init == F1I_EMBED)
                memcpy(rmap[r], R.data, R.bytes);
            else
                memset(rmap[r], 0, R.bytes);
            ps5vk_flush_cpu_cache(rmap[r], R.bytes);
        }
        else if (R.type == F1R_IMG)
        {
            rv[r] = f1_img(R.w, R.h, R.fmt, R.use, &ri[r]);
            if (!rv[r])
                return;
            if (R.init != F1I_NONE && !f1_upload_image(r, ri[r], stage_map, stage, stage_bytes))
                return;
        }
        total += R.bytes;
    }
    F1L("  resources: %.1f MB + %.1f MB staging\n", (double)total / 1e6, (double)stage_bytes / 1e6);
    /* descriptor sets */
    VkDescriptorSet set[F1_NKERN];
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
                bi[i] = {rb[B.res], 0, f1_res_tab[B.res].bytes};
                w[i].pBufferInfo = &bi[i];
                break;
            case F1K_SIMG:
                w[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
                ii[i] = {VK_NULL_HANDLE, rv[B.res], VK_IMAGE_LAYOUT_GENERAL};
                w[i].pImageInfo = &ii[i];
                break;
            case F1K_TEX:
                w[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
                ii[i] = {VK_NULL_HANDLE, rv[B.res], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
                w[i].pImageInfo = &ii[i];
                break;
            default:
                w[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
                ii[i] = {g_f1.samp, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
                w[i].pImageInfo = &ii[i];
                break;
            }
        }
        set[k] = f1_set(kp[k], w, K.nb);
        if (!set[k])
        {
            F1L("  descriptor set %s: FAILED\n", K.name);
            return;
        }
    }
    /* one run, kernel by kernel, a fence each */
    double first[F1_NKERN];
    for (int k = 0; k < F1_NKERN; k++)
    {
        const f1_kern &K = f1_kern_tab[k];
        if (!f1_begin())
            return;
        vkCmdResetQueryPool(g_f1.cmd, g_f1.qp, 0, 2);
        vkCmdWriteTimestamp(g_f1.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, g_f1.qp, 0);
        f1_dispatch(kp[k], set[k], K.gx, K.gy, K.gz);
        vkCmdWriteTimestamp(g_f1.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, g_f1.qp, 1);
        F1L("  run %-18s %ux%ux%u groups ...\n", K.name, K.gx, K.gy, K.gz);
        if (!f1_submit(K.name, nullptr))
        {
            F1L("CHAIN: kernel %s did not complete - stop\n", K.name);
            return;
        }
        uint64_t t[2] = {0, 0};
        first[k] = f1_ts(2, t) ? f1_us(t[0], t[1]) : -1.0;
        if (checks)
        {
            f1b_check_region("c", k, (const uint8_t *)rmap[i_scr], ref_map);
            if (k == 0)
                f1b_check_image("c pre -> reproj", F1B_REF "r_reproj.bin", F1C_DIR "/c_reproj.bin", ri[i_reproj],
                                f1_res_tab[i_reproj], stage, stage_map, ref_map);
        }
    }
    {
        char line[700];
        int o = 0;
        double sum = 0;
        for (int k = 0; k < F1_NKERN; k++)
        {
            o += snprintf(line + o, sizeof(line) - (size_t)o, " %s=%.0f", f1_kern_tab[k].name, first[k]);
            sum += first[k];
        }
        F1L("  first run (us, cold):%s | sum %.0f us\n", line, sum);
    }
    /* the output, to compare offline with the lavapipe run of the same frame */
    for (int r = 0; r < F1_NRES; r++)
    {
        const f1_res &R = f1_res_tab[r];
        if (!R.dump || R.type != F1R_IMG)
            continue;
        if (!f1_begin())
            return;
        VkBufferImageCopy c = {};
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageExtent = {R.w, R.h, 1};
        vkCmdCopyImageToBuffer(g_f1.cmd, ri[r], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, stage, 1, &c);
        if (!f1_submit("readback", nullptr))
            return;
        ps5vk_flush_cpu_cache(stage_map, R.bytes);
        const uint16_t *h = (const uint16_t *)stage_map;
        const uint32_t n = R.bytes / 2u;
        uint32_t bad = 0, zero = 0;
        double sum[4] = {0, 0, 0, 0};
        for (uint32_t i = 0; i < n; i++)
        {
            if ((h[i] & 0x7c00) == 0x7c00)
                bad++;
            else
            {
                if ((h[i] & 0x7fff) == 0)
                    zero++;
                sum[i & 3] += f1_h2d(h[i]);
            }
        }
        (void)mkdir("/data/fsr4", 0777);
        (void)mkdir(F1_DIR, 0777);
        int fd = open(R.dump, O_WRONLY | O_CREAT | O_TRUNC, 0777);
        int64_t wrote = 0;
        if (fd >= 0)
        {
            while ((uint64_t)wrote < R.bytes)
            {
                const ssize_t m = write(fd, (const uint8_t *)stage_map + wrote, R.bytes - (size_t)wrote);
                if (m <= 0)
                    break;
                wrote += m;
            }
            close(fd);
        }
        const double px = (double)R.w * R.h;
        if (R.fmt == VK_FORMAT_R8G8B8A8_UNORM)
            F1L("  OUTPUT %s (rgba8) -> %s (%lld bytes)\n", R.name, R.dump, (long long)wrote);
        else
            F1L("  OUTPUT %s: mean rgba %.4f %.4f %.4f %.4f, %u inf/nan, %u zeros of %u halves -> %s (%lld bytes)\n",
                R.name, sum[0] / px, sum[1] / px, sum[2] / px, sum[3] / px, bad, zero, n, R.dump, (long long)wrote);
        if (checks && (r == i_out || !strcmp(R.name, "st/S3_stuq_history.bin")))
        {
            const char *ref = r == i_out ? F1B_REF "r_out.bin" : F1B_REF "r_history.bin";
            if (f1b_read(ref, ref_map, R.bytes))
                f1b_cmp16(r == i_out ? "c head -> out" : "c head -> history", (const uint16_t *)stage_map,
                          (const uint16_t *)ref_map, R.bytes / 2u, R.w, 4u);
            else
                F1L("    (no reference %s)\n", ref);
        }
    }
    if (checks)
        f1b_isolation(kp, set, (uint8_t *)rmap[i_scr], ri[i_reproj], &f1_res_tab[i_reproj], ri[i_out],
                      &f1_res_tab[i_out], stage, stage_map, ref_map);
    /* 9 timed runs, one submission each (one long submission would hold the game's frame) */
    double best[F1_NKERN], tot[9];
    for (int k = 0; k < F1_NKERN; k++)
        best[k] = 1e30;
    for (int run = 0; run < 9; run++)
    {
        if (!f1_begin())
            return;
        vkCmdResetQueryPool(g_f1.cmd, g_f1.qp, 0, F1_NKERN + 1);
        vkCmdWriteTimestamp(g_f1.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, g_f1.qp, 0);
        for (int k = 0; k < F1_NKERN; k++)
        {
            const f1_kern &K = f1_kern_tab[k];
            f1_dispatch(kp[k], set[k], K.gx, K.gy, K.gz);
            vkCmdWriteTimestamp(g_f1.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, g_f1.qp, (uint32_t)k + 1);
        }
        if (!f1_submit("chain", nullptr))
            return;
        uint64_t t[F1_NKERN + 1];
        if (!f1_ts(F1_NKERN + 1, t))
            return;
        tot[run] = f1_us(t[0], t[F1_NKERN]);
        for (int k = 0; k < F1_NKERN; k++)
        {
            const double d = f1_us(t[k], t[k + 1]);
            best[k] = d < best[k] ? d : best[k];
        }
        usleep(30000); /* the game gets its frames between runs */
    }
    double s[9];
    memcpy(s, tot, sizeof(s));
    for (int i = 1; i < 9; i++)
        for (int j = i; j > 0 && s[j] < s[j - 1]; j--)
        {
            const double v = s[j];
            s[j] = s[j - 1];
            s[j - 1] = v;
        }
    char line[700];
    int o = 0;
    double sum = 0;
    for (int k = 0; k < F1_NKERN; k++)
    {
        o += snprintf(line + o, sizeof(line) - (size_t)o, " %s=%.0f", f1_kern_tab[k].name, best[k]);
        sum += best[k];
    }
    F1L("  per-kernel best (us):%s | sum of bests %.0f us\n", line, sum);
    F1L("CHAIN 1080p->1440p: median %.2f ms, min %.2f ms, max %.2f ms over 9 runs (game rendering alongside)\n",
        s[4] / 1000.0, s[0] / 1000.0, s[8] / 1000.0);
}

/* ---------------------------------------------------------------- the thread */
static void *f1_thread(void *)
{
    usleep(2000000); /* module_start returned and the loader read its verdict; the game is playing */
    const uint64_t t_start = tsc();
    VkPhysicalDeviceProperties p = {};
    vkGetPhysicalDeviceProperties(g_f1.pd, &p);
    g_f1.ts_ns = p.limits.timestampPeriod > 0.0f ? p.limits.timestampPeriod : 10.0;
    VkPhysicalDeviceFeatures f = {};
    vkGetPhysicalDeviceFeatures(g_f1.pd, &f);
    F1L("1. device %s api %u.%u.%u driver %#x | timestampPeriod %.2f ns, compute+graphics ts %u | shared mem %u, "
        "group invocations %u | shaderInt16 %u shaderFloat64 %u\n",
        p.deviceName, VK_VERSION_MAJOR(p.apiVersion), VK_VERSION_MINOR(p.apiVersion), VK_VERSION_PATCH(p.apiVersion),
        p.driverVersion, (double)p.limits.timestampPeriod, p.limits.timestampComputeAndGraphics,
        p.limits.maxComputeSharedMemorySize, p.limits.maxComputeWorkGroupInvocations, f.shaderInt16, f.shaderFloat64);
    vkGetDeviceQueue(g_f1.dev, g_f1.qf, 0, &g_f1.q);
    VkCommandPoolCreateInfo pci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = g_f1.qf;
    VkResult r = vkCreateCommandPool(g_f1.dev, &pci, nullptr, &g_f1.cpool);
    if (r == VK_SUCCESS)
    {
        VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = g_f1.cpool;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        r = vkAllocateCommandBuffers(g_f1.dev, &ai, &g_f1.cmd);
    }
    if (r == VK_SUCCESS)
    {
        VkFenceCreateInfo fci = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        r = vkCreateFence(g_f1.dev, &fci, nullptr, &g_f1.fence);
    }
    if (r == VK_SUCCESS)
    {
        VkQueryPoolCreateInfo qci = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qci.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qci.queryCount = 128;
        r = vkCreateQueryPool(g_f1.dev, &qci, nullptr, &g_f1.qp);
    }
    if (r == VK_SUCCESS)
    {
        VkDescriptorPoolSize ps[5] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 192}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 32},
                                      {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 64}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 64},
                                      {VK_DESCRIPTOR_TYPE_SAMPLER, 16}};
        VkDescriptorPoolCreateInfo dci = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dci.maxSets = 80;
        dci.poolSizeCount = 5;
        dci.pPoolSizes = ps;
        r = vkCreateDescriptorPool(g_f1.dev, &dci, nullptr, &g_f1.dpool);
    }
    if (r == VK_SUCCESS)
    {
        VkSamplerCreateInfo sci = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sci.magFilter = sci.minFilter = VK_FILTER_LINEAR;
        sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sci.maxLod = 0.0f;
        r = vkCreateSampler(g_f1.dev, &sci, nullptr, &g_f1.samp);
    }
    F1L("   queue %p; command pool, buffer, fence, query pool, descriptor pool, sampler: %d\n", (void *)g_f1.q, (int)r);
    if (r != VK_SUCCESS || !g_f1.q)
        return nullptr;

    /* F1b: the FP16 toys proved their point in F1 (exact, packed); the image/subgroup/shared-memory/UBO checks and
     * the per-kernel chain comparison run instead */
    (void)&f1_numerics;
    (void)&f1_throughput;
#if G6_FSR4_F2
    (void)&f1b_tests;
    (void)&f1_chain;
    f2_main(); /* F2/F3: the chain on the game's own frames, the comparison captures, the TAA log */
    if (g_f2_gpu_dead)
    {
        /* a lost submission may still reference our memory: free nothing, ask nothing more of the GPU */
        F1L("END: F2b stopped after a failed GPU step in %llu s; resources KEPT (not freed). Please quit the game "
            "normally.\n",
            (unsigned long long)(TSC_NS(t_start, tsc()) / 1000000000ull));
        return nullptr;
    }
#else
    f1b_tests();
    f1_chain();
#endif

    /* give everything back (otherwise the game keeps it unused for the rest of the session) */
    vkDeviceWaitIdle(g_f1.dev);
    for (int i = 0; i < g_f1.npipe; i++)
    {
        vkDestroyPipeline(g_f1.dev, g_f1.pipe[i], nullptr);
        vkDestroyShaderModule(g_f1.dev, g_f1.sm[i], nullptr);
        vkDestroyPipelineLayout(g_f1.dev, g_f1.pl[i], nullptr);
        vkDestroyDescriptorSetLayout(g_f1.dev, g_f1.dsl[i], nullptr);
    }
    vkDestroyDescriptorPool(g_f1.dev, g_f1.dpool, nullptr);
    for (int i = 0; i < g_f1.nimg; i++)
    {
        if (g_f1.view[i])
            vkDestroyImageView(g_f1.dev, g_f1.view[i], nullptr);
        vmaDestroyImage(g_f1.va, g_f1.img[i], g_f1.img_a[i]);
    }
    for (int i = 0; i < g_f1.nbuf; i++)
        vmaDestroyBuffer(g_f1.va, g_f1.buf[i], g_f1.buf_a[i]);
    F1L("END: %s done in %llu s, resources freed. The game keeps running without frame generation.\n",
        G6_FSR4_F2 ? "F2b" : "F1c", (unsigned long long)(TSC_NS(t_start, tsc()) / 1000000000ull));
#if G6_FSR4_F2
    f2_status_forever(); /* /data/ps5-fg-status.txt for the OnionHEN Mod overlay, once a second, for the session */
#endif
    return nullptr;
}

/* module_start, right after the allocator: start the test and return (no LSFG, no frame loop, no flip hook) */
static int fsr4_f1_start(VkPhysicalDevice pd, VkDevice device, VmaAllocator allocator, uint32_t qf)
{
    ftrunc(F1_LOG);
#if G6_FSR4_F2
    F1L("F2b (FSR4 fork): the student chain on the game's own frames, nothing held (native 1440p, then GAME TAA at render 1080p), "
        "the game's colour / motion / TAA output beside FSR4's for the comparison images, and the TAA log (F3). "
        "Frame generation is OFF in this build.\n");
#else
    F1L("F1c (FSR4 fork): the wave-ID fix (TG_SIZE bits 6-11, not 20-24) - F1b's image/subgroup/shared-memory/UBO "
        "checks again, then every kernel against lavapipe. Frame generation is OFF in this build.\n");
#endif
    g_f1.pd = pd;
    g_f1.dev = device;
    g_f1.va = allocator;
    g_f1.qf = qf;
    const size_t stack_bytes = 8u * 1024u * 1024u;
    void *stk = malloc(stack_bytes); /* >= 256 KiB: direct memory (heap.cpp), page-aligned */
    pthread_attr_t attr;
    int rc = -99;
    pthread_t th = {};
    if (stk && pthread_attr_init(&attr) == 0)
    {
        rc = pthread_attr_setstack(&attr, stk, stack_bytes);
        if (rc == 0)
            rc = pthread_create(&th, &attr, f1_thread, nullptr);
        pthread_attr_destroy(&attr);
    }
    F1L("   test thread: stack %p, create %d\n", stk, rc);
    (void)write_marker(rc == 0 ? (G6_FSR4_F2 ? "FSR4 F2b test started inside the game (no frame generation)\n"
                                             : "FSR4 F1c test started inside the game (no frame generation)\n")
                               : "FSR4 F1c/F2: the test thread could not start\n");
    return rc == 0 ? 0 : 30;
}
