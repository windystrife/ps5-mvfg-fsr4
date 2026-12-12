/* fg_copy_lvp_test.cpp - F6g: native/m3b3/fg_copy.comp (the copy into P, mvfg.inc f4q_diet_end) on lavapipe.
 *
 *   fg_copy_lvp_test [neg]
 *
 * The shader as the module builds it (fg_copy_spv.h; set 0 = {combined image sampler: the game's frame through an
 * R8G8B8A8_UNORM view, storage image rgba8: P}, no push constants), dispatched as f4q_diet_end does it:
 * (w + 7) / 8 x (h + 7) / 8 groups. The source holds random 32-bit words - every byte value, so also the words of a
 * 2:10:10:10 display buffer (HDR) that the module's raw view reads as 8_8_8_8 - and P starts as a different pattern.
 * PASS: P = the source byte for byte, at 3840x2160 (FG_OW x FG_OH) and at 1001x67 (not a multiple of 8: the last
 * groups partly outside - every pixel inside still written; the shader's bounds test itself cannot fail here, lavapipe
 * drops a store outside the image). neg: the negative control - one group column fewer; P must then DIFFER (the last
 * columns keep the pattern), and the program says FAIL (rc 1), which shows the comparison can see a column the copy
 * missed.
 * Nothing about the PS5: its views, layouts and the module's set are not here. */
#include <vulkan/vulkan.h>

#include "../../native/m3b3/fg_copy_spv.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static int g_fail = 0;
#define FAIL(...)                                                                                                      \
    do                                                                                                                 \
    {                                                                                                                  \
        printf("FAIL " __VA_ARGS__);                                                                                   \
        printf("\n");                                                                                                  \
        g_fail++;                                                                                                      \
    } while (0)
#define VK(x)                                                                                                          \
    do                                                                                                                 \
    {                                                                                                                  \
        const VkResult r_ = (x);                                                                                       \
        if (r_ != VK_SUCCESS)                                                                                          \
        {                                                                                                              \
            printf("FAIL %s: VkResult %d\n", #x, (int)r_);                                                             \
            exit(2);                                                                                                   \
        }                                                                                                              \
    } while (0)

static VkInstance g_inst;
static VkPhysicalDevice g_pd;
static VkDevice g_dev;
static VkQueue g_q;
static uint32_t g_qf = 0;
static VkCommandPool g_pool;

static uint32_t memtype(uint32_t bits, VkMemoryPropertyFlags want)
{
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(g_pd, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want)
            return i;
    printf("FAIL no memory type\n");
    exit(2);
}
struct hbuf
{
    VkBuffer b;
    VkDeviceMemory m;
    void *map;
};
static hbuf make_buf(VkDeviceSize size, VkBufferUsageFlags use)
{
    hbuf h = {};
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = size;
    bi.usage = use;
    VK(vkCreateBuffer(g_dev, &bi, nullptr, &h.b));
    VkMemoryRequirements r;
    vkGetBufferMemoryRequirements(g_dev, h.b, &r);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = r.size;
    ai.memoryTypeIndex = memtype(r.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VK(vkAllocateMemory(g_dev, &ai, nullptr, &h.m));
    VK(vkBindBufferMemory(g_dev, h.b, h.m, 0));
    VK(vkMapMemory(g_dev, h.m, 0, VK_WHOLE_SIZE, 0, &h.map));
    return h;
}
struct himg
{
    VkImage i;
    VkDeviceMemory m;
    VkImageView v;
};
static himg make_img(uint32_t w, uint32_t h, VkImageUsageFlags use)
{
    himg x = {};
    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = VK_FORMAT_R8G8B8A8_UNORM;
    ci.extent = {w, h, 1};
    ci.mipLevels = 1;
    ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = use;
    VK(vkCreateImage(g_dev, &ci, nullptr, &x.i));
    VkMemoryRequirements r;
    vkGetImageMemoryRequirements(g_dev, x.i, &r);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = r.size;
    ai.memoryTypeIndex = memtype(r.memoryTypeBits, 0);
    VK(vkAllocateMemory(g_dev, &ai, nullptr, &x.m));
    VK(vkBindImageMemory(g_dev, x.i, x.m, 0));
    VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = x.i;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = VK_FORMAT_R8G8B8A8_UNORM;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VK(vkCreateImageView(g_dev, &vi, nullptr, &x.v));
    return x;
}
static void layout(VkCommandBuffer cb, VkImage i, VkImageLayout from, VkImageLayout to)
{
    VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = i;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0,
                         nullptr, 1, &b);
}

/* one size: 0 = P is the source byte for byte; else the bytes that differ */
static uint64_t run_size(uint32_t w, uint32_t h, bool neg, uint64_t *seed)
{
    const VkDeviceSize bytes = (VkDeviceSize)w * h * 4u;
    hbuf up = make_buf(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    hbuf pat = make_buf(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    hbuf rb = make_buf(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    uint32_t *src = (uint32_t *)up.map, *pp = (uint32_t *)pat.map;
    for (VkDeviceSize i = 0; i < bytes / 4u; i++)
    {
        uint64_t &s = *seed;
        s ^= s << 13, s ^= s >> 7, s ^= s << 17;
        src[i] = (uint32_t)(s >> 11);
        pp[i] = ~src[i]; /* P before the copy: every byte different from the source's */
    }
    /* a few words a 2:10:10:10 buffer has at its extremes, in the first row */
    static const uint32_t W10[6] = {0x00000000u, 0xffffffffu, 0xc0000000u, 0x3ff003ffu, 0x000ffc00u, 0x40100401u};
    for (uint32_t i = 0; i < 6 && i < w; i++)
        src[i] = W10[i], pp[i] = ~W10[i];
    himg s = make_img(w, h, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    himg d = make_img(w, h, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);

    VkSamplerCreateInfo sci = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sci.magFilter = sci.minFilter = VK_FILTER_NEAREST;
    sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VkSampler smp;
    VK(vkCreateSampler(g_dev, &sci, nullptr, &smp));
    VkDescriptorSetLayoutBinding lb[2] = {
        {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};
    VkDescriptorSetLayoutCreateInfo dl = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dl.bindingCount = 2;
    dl.pBindings = lb;
    VkDescriptorSetLayout dsl;
    VK(vkCreateDescriptorSetLayout(g_dev, &dl, nullptr, &dsl));
    VkPipelineLayoutCreateInfo pli = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &dsl;
    VkPipelineLayout pl;
    VK(vkCreatePipelineLayout(g_dev, &pli, nullptr, &pl));
    VkShaderModuleCreateInfo smi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smi.codeSize = g_fg_copy_spv_words * 4u;
    smi.pCode = g_fg_copy_spv;
    VkShaderModule sm;
    VK(vkCreateShaderModule(g_dev, &smi, nullptr, &sm));
    VkComputePipelineCreateInfo cpi = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    cpi.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, sm, "main",
                 nullptr};
    cpi.layout = pl;
    VkPipeline pipe;
    VK(vkCreateComputePipelines(g_dev, VK_NULL_HANDLE, 1, &cpi, nullptr, &pipe));
    VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1}};
    VkDescriptorPoolCreateInfo dpi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpi.maxSets = 1;
    dpi.poolSizeCount = 2;
    dpi.pPoolSizes = ps;
    VkDescriptorPool dp;
    VK(vkCreateDescriptorPool(g_dev, &dpi, nullptr, &dp));
    VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = dp;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &dsl;
    VkDescriptorSet set;
    VK(vkAllocateDescriptorSets(g_dev, &ai, &set));
    VkDescriptorImageInfo ii[2] = {{smp, s.v, VK_IMAGE_LAYOUT_GENERAL}, {VK_NULL_HANDLE, d.v, VK_IMAGE_LAYOUT_GENERAL}};
    VkWriteDescriptorSet wr[2] = {};
    for (int k = 0; k < 2; k++)
    {
        wr[k].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        wr[k].dstSet = set;
        wr[k].dstBinding = (uint32_t)k;
        wr[k].descriptorCount = 1;
        wr[k].descriptorType = k ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        wr[k].pImageInfo = &ii[k];
    }
    vkUpdateDescriptorSets(g_dev, 2, wr, 0, nullptr);

    VkCommandBufferAllocateInfo cai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cai.commandPool = g_pool;
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cai.commandBufferCount = 1;
    VkCommandBuffer cb;
    VK(vkAllocateCommandBuffers(g_dev, &cai, &cb));
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(cb, &bi));
    VkBufferImageCopy bc = {};
    bc.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    bc.imageExtent = {w, h, 1};
    layout(cb, s.i, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
    layout(cb, d.i, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
    vkCmdCopyBufferToImage(cb, up.b, s.i, VK_IMAGE_LAYOUT_GENERAL, 1, &bc);
    vkCmdCopyBufferToImage(cb, pat.b, d.i, VK_IMAGE_LAYOUT_GENERAL, 1, &bc);
    layout(cb, s.i, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
    layout(cb, d.i, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0, 1, &set, 0, nullptr);
    const uint32_t gx = (w + 7u) / 8u - (neg ? 1u : 0u), gy = (h + 7u) / 8u;
    vkCmdDispatch(cb, gx, gy, 1); /* mvfg.inc f4q_diet_end: (FG_OW + 7) / 8 x (FG_OH + 7) / 8 */
    layout(cb, d.i, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
    vkCmdCopyImageToBuffer(cb, d.i, VK_IMAGE_LAYOUT_GENERAL, rb.b, 1, &bc);
    VK(vkEndCommandBuffer(cb));
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cb;
    VK(vkQueueSubmit(g_q, 1, &si, VK_NULL_HANDLE));
    VK(vkQueueWaitIdle(g_q));
    const uint8_t *a = (const uint8_t *)up.map, *b = (const uint8_t *)rb.map;
    uint64_t diff = 0;
    for (VkDeviceSize i = 0; i < bytes; i++)
        diff += a[i] != b[i];
    printf("%s %ux%u: %llu of %llu bytes of P differ from the source (%u x %u groups)%s\n", diff ? "DIFF" : "SAME", w, h,
           (unsigned long long)diff, (unsigned long long)bytes, gx, gy, neg ? " - NEGATIVE CONTROL: one group column fewer" : "");
    vkFreeCommandBuffers(g_dev, g_pool, 1, &cb);
    vkDestroyDescriptorPool(g_dev, dp, nullptr);
    vkDestroyPipeline(g_dev, pipe, nullptr);
    vkDestroyShaderModule(g_dev, sm, nullptr);
    vkDestroyPipelineLayout(g_dev, pl, nullptr);
    vkDestroyDescriptorSetLayout(g_dev, dsl, nullptr);
    vkDestroySampler(g_dev, smp, nullptr);
    for (himg *x : {&s, &d})
    {
        vkDestroyImageView(g_dev, x->v, nullptr);
        vkDestroyImage(g_dev, x->i, nullptr);
        vkFreeMemory(g_dev, x->m, nullptr);
    }
    for (hbuf *x : {&up, &pat, &rb})
    {
        vkDestroyBuffer(g_dev, x->b, nullptr);
        vkFreeMemory(g_dev, x->m, nullptr);
    }
    return diff;
}

int main(int argc, char **argv)
{
    const bool neg = argc > 1 && strcmp(argv[1], "neg") == 0;
    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ici = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    VK(vkCreateInstance(&ici, nullptr, &g_inst));
    uint32_t n = 1;
    VkResult er = vkEnumeratePhysicalDevices(g_inst, &n, &g_pd);
    if ((er != VK_SUCCESS && er != VK_INCOMPLETE) || n == 0)
    {
        printf("FAIL no Vulkan device (lavapipe: VK_ICD_FILENAMES)\n");
        return 2;
    }
    VkPhysicalDeviceProperties pp;
    vkGetPhysicalDeviceProperties(g_pd, &pp);
    printf("device: %s; fg_copy.comp %u words (source %s)\n", pp.deviceName, g_fg_copy_spv_words, FG_COPY_SRC_HASH);
    uint32_t nq = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(g_pd, &nq, nullptr);
    std::vector<VkQueueFamilyProperties> qf(nq);
    vkGetPhysicalDeviceQueueFamilyProperties(g_pd, &nq, qf.data());
    for (uint32_t i = 0; i < nq; i++)
        if (qf[i].queueFlags & VK_QUEUE_COMPUTE_BIT)
        {
            g_qf = i;
            break;
        }
    const float pr = 1.0f;
    VkDeviceQueueCreateInfo qci = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueFamilyIndex = g_qf;
    qci.queueCount = 1;
    qci.pQueuePriorities = &pr;
    VkDeviceCreateInfo dci = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    VK(vkCreateDevice(g_pd, &dci, nullptr, &g_dev));
    vkGetDeviceQueue(g_dev, g_qf, 0, &g_q);
    VkCommandPoolCreateInfo cpi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cpi.queueFamilyIndex = g_qf;
    VK(vkCreateCommandPool(g_dev, &cpi, nullptr, &g_pool));

    uint64_t seed = 0x9e3779b97f4a7c15ull;
    const uint64_t d4k = run_size(3840u, 2160u, neg, &seed); /* FG_OW x FG_OH */
    const uint64_t dodd = run_size(1001u, 67u, neg, &seed);  /* not a multiple of 8: partial groups */
    if (d4k || dodd)
        FAIL("fg_copy: P differs from the source (3840x2160: %llu bytes, 1001x67: %llu)%s", (unsigned long long)d4k,
             (unsigned long long)dodd, neg ? " - the negative control's expected answer" : "");
    vkDestroyCommandPool(g_dev, g_pool, nullptr);
    vkDestroyDevice(g_dev, nullptr);
    vkDestroyInstance(g_inst, nullptr);
    printf("fg_copy_lvp_test: %s%s\n", g_fail ? "FAIL" : "PASS", neg ? " (NEGATIVE CONTROL: FAIL is the expected answer)" : "");
    return g_fail ? 1 : 0;
}
