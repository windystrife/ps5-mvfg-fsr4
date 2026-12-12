/* fsr3.inc - AMD FidelityFX FSR 3.1 Frame Interpolation + Optical Flow v5 for PS5 (ps5vk).
 * Adapted from AMD FidelityFX SDK (MIT) to run inline inside the game's DCB alongside mvfg.inc and LSFG.
 * Included by loop_label_inline.inc after mvfg.inc (when G6_FSR3=1).
 *
 * Phase 2 (when mvfg/mvview is ready): Ultra-fast, barrier-batched FSR 3.1 Frame Interpolation fusing:
 *   - Hardware-tiled 1280x720 RGBA16F dual-depth (z_near, z_far) + exact nearest-occluder MV history ring
 *   - 4-level LDS Single-Pass Pyramid Downsampler + barrier-batched 1280x720 scatter/inpaint (58 -> 14 GPU barriers)
 *   - Streamlined 3-level 1-dir AMD Optical Flow v5 (480x270 -> 120x68, B->A) + dual-frame OpticalFlowVectorField
 *   - Single-pass 4K resolve with Frame A & Frame B dual-depth visibility, foliage/pole de-dilation, 2D HUD/horizon
 *     protection, silhouette-safe OF fusion, and hardware 2_10_10_10_UNORM HDR / 8-bit SDR.
 * Fallback (only when mvview hook is unavailable): Phase 1 standalone bidirectional Optical Flow (of_warp). */

#include "fsr3_spv.h"

/* F4s (THIET-KE-F4S-FSR31-FG.md 4.1): in an FSR4 build with Frame gen (F4i) FSR3 runs on F4q's diet store - built and
 * measured by fsr4/fsr4_f4s.inc (/data/ps5-fg-f4s-ms), never from the Generator flag */
#define FSR3_F4S (G6_FSR4_F4 && G6_FSR4_FG)

#define FSR3_OW 3840u
#define FSR3_OH 2160u
/* the vector field: the size the passes were compiled for (fsr3_spv.h 1280x720; F4s: fsr3_spv_f4s.h 960x540, which
 * setup.sh takes as fsr3_spv.h when G6_FSR4_FG=1). It is MOTION's pyramid level 1 (fsr3_init checks it) */
#define FSR3_MW FSR3_SPV_MW
#define FSR3_MH FSR3_SPV_MH
/* pass 17 reads MOTION's snapshot buffer with MOTION's ring as its stride (fi_mv_prep.comp FROM_SNAP) */
static_assert(FSR3_SPV_SRW == FG_RW && FSR3_SPV_SRH == FG_RH,
              "fsr3_spv.h was built for another MOTION ring (gen_fsr3_spv_h.sh FSR3_SRW / FSR3_SRH)");
/* F5h: UI motion's PASS 13 (mvfg.comp, g_fsr3_set_uimo) reads this field - the MOTION header must be compiled for it
 * (gen_mvfg_spv_h.sh: 960x540 with the 1920x1080 ring, else 1280x720) */
static_assert(MVFG_SPV_UIMO_DMW == FSR3_SPV_MW && MVFG_SPV_UIMO_DMH == FSR3_SPV_MH,
              "mvfg_spv.h's PASS 13 was compiled for another FSR3 vector field (gen_mvfg_spv_h.sh UIMO_DMW / UIMO_DMH)");
#define FSR3_LW 480u
#define FSR3_LH 270u
#define FSR3_LEVELS 3

enum
{
    FSR3_P_LUMA = 0,
    FSR3_P_DOWN = 1,
    FSR3_P_SCD = 2,
    FSR3_P_SCD_FIN = 3,
    FSR3_P_SEARCH = 4,
    FSR3_P_FILTER = 5,
    FSR3_P_SCALE = 6,
    FSR3_P_WARP = 7,
    FSR3_P_FI_OF_CLEAR = 8,
    FSR3_P_FI_OF_SCATTER = 9,
    FSR3_P_FI_OF_RESOLVE = 10,
    FSR3_P_MV_PREP = 11,
    FSR3_P_MV_SKEYS = 12,
    FSR3_P_MV_SWRITE = 13,
    FSR3_P_MV_DOWN4 = 14,
    FSR3_P_FI_RESOLVE_HW = 15,
    FSR3_P_FI_RESOLVE_SW = 16,
    FSR3_P_MV_PREP_SNAP = 17, /* pass 11 reading MOTION's early snapshot (PSSR): fi_mv_prep.comp -DFROM_SNAP=1 */
    /* F5d (THIET-KE-F5D-X4.md S4): the passes that write per generated frame, built again with -DFSR3_X4=1 for a block
     * with three (t 1/4, 2/4, 3/4): a third optical-flow field, key slot and pyramid level 1 each (gen_fsr3_spv_h.sh).
     * Made on the x4 store only (fsr3_init); a block with one or two runs passes 8..13 / 17 as before */
    FSR3_P_FI_OF_CLEAR_X4 = 18,
    FSR3_P_FI_OF_SCATTER_X4 = 19,
    FSR3_P_FI_OF_RESOLVE_X4 = 20,
    FSR3_P_MV_PREP_X4 = 21,
    FSR3_P_MV_SKEYS_X4 = 22,
    FSR3_P_MV_SWRITE_X4 = 23,
    FSR3_P_MV_PREP_SNAP_X4 = 24,
    FSR3_PASSES_BASE = 18, /* every build's: 0..17 */
    FSR3_PASSES = 25
};
#if FSR3_F4S
static_assert(FSR3_PASS_COUNT == FSR3_PASSES, "fsr3_spv.h holds every pass (fsr3/gen_fsr3_spv_h.sh)");
#else
/* the lanes without FSR4 Frame gen take fsr3_spv.h, which keeps the build toolchain's 18 passes (glslang 16.2; it is
 * never regenerated from WSL). They never make the FSR3_X4 passes (fsr3_init makes them under FSR3_F4S only) */
static_assert(FSR3_PASS_COUNT == FSR3_PASSES_BASE || FSR3_PASS_COUNT == FSR3_PASSES,
              "fsr3_spv.h holds passes 0..17, or every pass (fsr3/gen_fsr3_spv_h.sh)");
#endif

struct fsr3_push
{
    uint32_t flags;      /* bit 0 = SW HDR, bit 1 = copy, bit 2 = hud_mask, bit 3 = cut/stale,
                            bit 4 = first_frame, bit 5 = hud_extra, bit 6 = hud_always, bit 7 = 10bit,
                            bit 8 = no_of, bit 9 = mv_prep_clear, bit 10 = is_cut */
    uint32_t level;
    uint32_t num_levels;
    uint32_t dir;        /* OF: 0 = B->A, 1 = A->B | MV/OF_FI: gens (1 or 2; 3: the FSR3_X4 passes) | Resolve: gen index
                            (0 or 1; 2 on the x4 store) */
    float t;
    uint32_t w;
    uint32_t h;
    uint32_t seq;
    uint32_t rw, rh; /* the render size (fi_mv_prep.comp): from the motion texture's descriptor */
};

static bool g_fsr3_ready = false;
static bool g_fsr3_fi_ready = false;
static bool g_fsr3_hw_hdr = false; /* true when lsfg_hdr.inc installed HW 2_10_10_10_UNORM descriptors for this block */
static volatile bool g_fsr3_on = false;
static volatile bool g_fsr3_noof = false;        /* live diagnostic /data/ps5-fg-fsr3-noof: skip OF passes */
static volatile bool g_fsr3_allbarriers = false; /* live diagnostic /data/ps5-fg-fsr3-allbarriers: barrier every dispatch */
static volatile bool g_fsr3_dbg = false;         /* live diagnostic /data/ps5-fg-fsr3-dbg: fi_resolve tints each pixel by branch */
/* live A/B /data/ps5-fg-fsr3-shadowmove (2026-12-03): fi_resolve bit 17 - where a screen-stationary shadow lies on
 * moving ground (the player's car's), the ground's texture is warped and the shadow kept at its screen place, in place
 * of holding the pixel at the real frame (the road behind and under the car at 30 fps). Compiled out of the
 * console's resolve (fi_resolve.comp FSR3_SHADOW_MOVE, #182 review): the switch changes nothing there; the PC replay
 * has it */
static volatile bool g_fsr3_shmove = false;
/* fi_resolve bit 18 (#182 fill_fix, 2026-12-03; ON by default since F6e - upstream 91036c2, Swordpdf, V0.10 TEST 3: the
 * car bumper fix, as in hadobedo's base-ps5-test31; live opt-out /data/ps5-fg-fsr3-nofillfix, the old opt-in
 * /data/ps5-fg-fsr3-fillfix is no longer read) - (1) holes (content only frame A shows: off the screen or hidden in B)
 * warped by A's own vectors, solved for the A pixel that lands here, in place of the filled-in vector (seams at the
 * screen edges, objects doubled across them); (2) a sample whose own motion is not the motion used is another object's -
 * thrown out (a second exhaust, a sign pasted on the background beside it). Starts true: the diet store (F4s) records
 * FSR3 before its first poll; fsr3_poll_fillfix logs the state once, then each change */
static volatile bool g_fsr3_fillfix = true;
static bool g_fsr3_fillfix_said = false;
/* F4y Y5 (TEST 5S still_ui, Aznracer PR #145): fi_resolve bit 15 - screen-still text (subtitles) where a one-warp path drew
 * the road is held; /data/ps5-fg-fsr3-nostilltext turns it off (live) */
static volatile bool g_fsr3_stilltext = true;
/* F6e (upstream 02a1aaf, Swordpdf: Aznracer's PR #145 on TEST 5R): fi_resolve bits 27..29, each on by default and turned
 * off live by its switch - /data/ps5-fg-fsr3-noshadowhold (MOTION's r17 / r18 in this resolve), /data/ps5-fg-fsr3-
 * nocarrelight (the blend re-lit around the car, in a car only), /data/ps5-fg-fsr3-nocarroad (the road behind the car
 * at speed, the one-warp bands re-lit). #145's bit 30 (the HUD panel rules) is not ported. Start true, as the bumper
 * fix: the diet store records before its first poll; fsr3_poll_5s logs their state once, then each change */
static volatile bool g_fsr3_shold = true, g_fsr3_crl = true, g_fsr3_croad = true;
static bool g_fsr3_5s_said = false;
static uint64_t g_fsr3_last_seq = ~0ull;
static uint64_t g_fsr3_blocks = 0, g_fsr3_gen_blocks = 0, g_fsr3_switches = 0;

static VkPipeline g_fsr3_pipe[FSR3_PASSES] = {};
static VkPipelineLayout g_fsr3_playout[FSR3_PASSES] = {};
static VkDescriptorSetLayout g_fsr3_dsl[FSR3_PASSES] = {};
static VkDescriptorPool g_fsr3_pool = VK_NULL_HANDLE;
static VkSampler g_fsr3_sampler = VK_NULL_HANDLE;

static uint32_t g_fsr3_lw[FSR3_LEVELS], g_fsr3_lh[FSR3_LEVELS];
static uint32_t g_fsr3_fw[FSR3_LEVELS], g_fsr3_fh[FSR3_LEVELS];

static VkImageView g_fsr3_luma[2][FSR3_LEVELS] = {};
static VkImageView g_fsr3_of_raw[FSR3_LEVELS] = {};
static VkImageView g_fsr3_of_filt[FSR3_LEVELS] = {};
static VkImageView g_fsr3_of_pred[FSR3_LEVELS] = {};
static VkImageView g_fsr3_of_ba = VK_NULL_HANDLE;
static VkImageView g_fsr3_of_ab = VK_NULL_HANDLE;         /* Phase 1: A->B flow | Phase 2: gen 0 forward-projected OF */
static VkImageView g_fsr3_of_ab1 = VK_NULL_HANDLE;        /* Phase 2: gen 1 forward-projected OF (allows parallel 4K resolves!) */
static uint32_t g_fsr3_of_keys_n = 2u;                    /* F5d: of_keys' slots - 3 on the x4 store */
static VkImageView g_fsr3_dm[3] = {};                     /* Phase 2: 3-slot FSR3_MW x FSR3_MH tiled RGBA16F (mv4K, near_near, near_far) */
static VkBuffer g_fsr3_prev_hist = VK_NULL_HANDLE;
static VkBuffer g_fsr3_scd = VK_NULL_HANDLE;
static VkBuffer g_fsr3_of_keys = VK_NULL_HANDLE;

static VkDescriptorSet g_fsr3_set_luma[3][2] = {};
static VkDescriptorSet g_fsr3_set_down[2][FSR3_LEVELS - 1] = {};
static VkDescriptorSet g_fsr3_set_scd[2] = {};
static VkDescriptorSet g_fsr3_set_scd_fin = VK_NULL_HANDLE;
static VkDescriptorSet g_fsr3_set_search[2][2][FSR3_LEVELS] = {};
static VkDescriptorSet g_fsr3_set_filter[2][FSR3_LEVELS] = {};
static VkDescriptorSet g_fsr3_set_scale[2][2][FSR3_LEVELS - 1] = {};
static VkDescriptorSet g_fsr3_set_scale_fast[2][FSR3_LEVELS - 1] = {};
static VkDescriptorSet g_fsr3_set_warp[3][2][2] = {};

/* Phase 2 FI + Half-Res Tiled MV descriptor sets */
static VkDescriptorSet g_fsr3_set_of_clear = VK_NULL_HANDLE;
static VkDescriptorSet g_fsr3_set_of_scatter[2] = {};
static VkDescriptorSet g_fsr3_set_of_resolve = VK_NULL_HANDLE;
static VkDescriptorSet g_fsr3_set_mv_prep[3] = {};
/* with PSSR the game's motion + depth images are reused by PSSR and the frames after it long before this block runs:
 * pass 17 reads them from MOTION's early snapshot (mvfg.inc es_record, in the game's stream before PSSR) instead.
 * g_fsr3_snap_ok = its pipeline + sets exist; without them pass 11 reads the live images as before */
static VkDescriptorSet g_fsr3_set_mv_prep_snap[3] = {};
static bool g_fsr3_snap_ok = false;
static uint64_t g_fsr3_snap_blocks = 0, g_fsr3_live_blocks = 0;
static VkDescriptorSet g_fsr3_set_mv_skeys[3] = {};
static VkDescriptorSet g_fsr3_set_mv_swrite[3] = {};
/* UI motion's tile passes on this ring's vectors (mvfg.comp PASS 12, mvfg's layout): [s] reads dm[s] */
static VkDescriptorSet g_fsr3_set_uimo[3] = {};
static VkDescriptorSet g_fsr3_set_mv_down4[3][2] = {};    /* [gen 0..2][stage 0: l1->2..5, stage 1: l5->6..9] */
static VkDescriptorSet g_fsr3_set_fi_resolve[3][3][3][2] = {}; /* [frame r 0..2][dm_slot 0..2][gen 0..2][target 0..1] */
/* the same with the sharpened real frames in place of the ring's (post_rcas.inc, "sharpened once"; gens 0..1) */
static VkDescriptorSet g_fsr3_set_fi_resolve_post[3][3][3][2] = {};
/* F5d (THIET-KE-F5D-X4.md S4): the FSR3_X4 passes' sets (a block with three generated frames, the x4 store): of_ab2 /
 * MOTION's pyramid 2 level 1 beside the others, the key buffers with a third slot */
static VkDescriptorSet g_fsr3_set_of_clear_x4 = VK_NULL_HANDLE;
static VkDescriptorSet g_fsr3_set_of_scatter_x4[2] = {};
static VkDescriptorSet g_fsr3_set_of_resolve_x4 = VK_NULL_HANDLE;
static VkDescriptorSet g_fsr3_set_mv_prep_x4[3] = {};
static VkDescriptorSet g_fsr3_set_mv_prep_snap_x4[3] = {};
static VkDescriptorSet g_fsr3_set_mv_skeys_x4[3] = {};
static VkDescriptorSet g_fsr3_set_mv_swrite_x4[3] = {};
static bool g_fsr3_post_sets = false; /* they exist */
static bool g_fsr3_post_pre = false;  /* this block's resolves read them */
/* lsfg_hdr.inc: with hardware 10-bit, the two pictures the resolve reads carry the 2_10_10_10 words in place of the
 * ring's (false: nothing installed - resolve in software) */
static bool fsr3_post_hw_views(uint32_t r, uint32_t gens, uint32_t target);
static inline VkDescriptorSet fsr3_fi_set(uint32_t r, uint32_t dms, uint32_t g, uint32_t t)
{
    return g_fsr3_post_pre ? g_fsr3_set_fi_resolve_post[r][dms][g][t] : g_fsr3_set_fi_resolve[r][dms][g][t];
}

#if FSR3_F4S
/* F4s (design 2.2, rung 1): FSR3's own images and buffers go inside the blocks the allocator already holds - one memory
 * type, VMA_ALLOCATION_CREATE_NEVER_ALLOCATE_BIT, no dedicated retry - and never take a new block from the kernel (it
 * has 8.6 MiB left after the game's reset to 4K). Each one made is listed, so a refused placement gives all of them back
 * (fsr3_drop). fsr4/fsr4_f4s.inc picks the type and judges the placement (f4s_place_before / f4s_place_after). */
static uint32_t g_fsr3_place_type = ~0u; /* ~0u: allocate as before */
struct fsr3_made
{
    VkImage image;
    VkImageView view;
    VkBuffer buffer;
    VmaAllocation alloc;
};
static fsr3_made g_fsr3_made[40];
static int g_fsr3_nmade = 0, g_fsr3_nrefused = 0;
static VmaAllocator g_fsr3_made_va = VK_NULL_HANDLE;
static uint64_t g_fsr3_made_bytes = 0, g_fsr3_made_dm_bytes = 0; /* all of them; the three dm images' */
static uint64_t g_fsr3_pipes_ms = 0; /* the pipelines' build time (the F4s build line) */
static bool g_fsr3_x3_sets = false;  /* F5: the second generated frame's resolve sets exist (the x3 store) */
static bool g_fsr3_x4_sets = false;  /* F5d: the third generated frame's passes, images and sets exist (the x4 store) */
static VkImageView g_fsr3_of_ab2 = VK_NULL_HANDLE; /* F5d: gen 2's forward-projected OF (the x4 store only) */
static uint32_t g_fsr3_x4_pipes = 0; /* F5d: the FSR3_X4 pipelines made (the F4s build line counts them) */
static bool f4s_place_before(void);      /* fsr4/fsr4_f4s.inc: the memory type, the numbers before; false: none */
static bool f4s_place_after(bool made);  /* fsr4/fsr4_f4s.inc: the placed line; false: FSR3 unavailable */
static void fsr3_made_add(VmaAllocator va, VkImage image, VkImageView view, VkBuffer buffer, VmaAllocation alloc,
                          uint64_t bytes)
{
    g_fsr3_made_va = va;
    if (g_fsr3_nmade < (int)(sizeof(g_fsr3_made) / sizeof(g_fsr3_made[0])))
        g_fsr3_made[g_fsr3_nmade++] = {image, view, buffer, alloc};
    g_fsr3_made_bytes += bytes;
}
#endif

static VkImageView fsr3_image(VkDevice device, VmaAllocator allocator, VkFormat fmt, uint32_t w, uint32_t h)
{
    VkImageCreateInfo ici = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = fmt;
    ici.extent = {w, h, 1};
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VmaAllocationCreateInfo aci = {};
    aci.usage = VMA_MEMORY_USAGE_GPU_ONLY;
#if FSR3_F4S
    const bool place = g_fsr3_place_type != ~0u;
    if (place)
    {
        aci.flags = VMA_ALLOCATION_CREATE_NEVER_ALLOCATE_BIT; /* the blocks held already, no dedicated retry */
        aci.memoryTypeBits = 1u << g_fsr3_place_type;
    }
#else
    const bool place = false;
#endif
    VkImage image = VK_NULL_HANDLE;
    VmaAllocation alloc = VK_NULL_HANDLE;
    VmaAllocationInfo info = {};
    VkResult r = vmaCreateImage(allocator, &ici, &aci, &image, &alloc, &info);
    if (r == VK_ERROR_OUT_OF_DEVICE_MEMORY && !place)
    {
        aci.flags |= VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
        r = vmaCreateImage(allocator, &ici, &aci, &image, &alloc, &info);
    }
    if (r != VK_SUCCESS)
    {
#if FSR3_F4S
        g_fsr3_nrefused += place;
#endif
        return VK_NULL_HANDLE;
    }
    VkImageViewCreateInfo vci = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = image;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = fmt;
    vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView view = VK_NULL_HANDLE;
    const bool vok = vkCreateImageView(device, &vci, nullptr, &view) == VK_SUCCESS;
#if FSR3_F4S
    if (place)
    {
        fsr3_made_add(allocator, image, vok ? view : VK_NULL_HANDLE, VK_NULL_HANDLE, alloc, info.size);
        if (w == FSR3_MW && h == FSR3_MH)
            g_fsr3_made_dm_bytes += info.size; /* only the dm images are the field's size */
    }
#endif
    return vok ? view : VK_NULL_HANDLE;
}

static VkBuffer fsr3_buffer(VmaAllocator allocator, VkDeviceSize bytes, bool mapped, void **out_mapped)
{
    VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = bytes;
    bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    VmaAllocationCreateInfo aci = {};
    aci.usage = mapped ? VMA_MEMORY_USAGE_CPU_TO_GPU : VMA_MEMORY_USAGE_GPU_ONLY;
    if (mapped)
        aci.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
#if FSR3_F4S
    const bool place = g_fsr3_place_type != ~0u;
    if (place)
    {
        aci.flags |= VMA_ALLOCATION_CREATE_NEVER_ALLOCATE_BIT;
        aci.memoryTypeBits = 1u << g_fsr3_place_type;
    }
#endif
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation alloc = VK_NULL_HANDLE;
    VmaAllocationInfo info = {};
    if (vmaCreateBuffer(allocator, &bci, &aci, &buffer, &alloc, &info) != VK_SUCCESS)
    {
#if FSR3_F4S
        g_fsr3_nrefused += place;
#endif
        return VK_NULL_HANDLE;
    }
#if FSR3_F4S
    if (place)
        fsr3_made_add(allocator, VK_NULL_HANDLE, VK_NULL_HANDLE, buffer, alloc, info.size);
#endif
    if (out_mapped)
        *out_mapped = info.pMappedData;
    return buffer;
}

#if FSR3_F4S
/* everything fsr3_init made, given back: its images, buffers, sampler, pipelines (a refused placement, F4s) */
static void fsr3_drop(VkDevice device)
{
    for (int i = g_fsr3_nmade - 1; i >= 0; i--)
    {
        const fsr3_made &m = g_fsr3_made[i];
        if (m.view)
            vkDestroyImageView(device, m.view, nullptr);
        if (m.image)
            vmaDestroyImage(g_fsr3_made_va, m.image, m.alloc);
        if (m.buffer)
            vmaDestroyBuffer(g_fsr3_made_va, m.buffer, m.alloc);
    }
    g_fsr3_nmade = 0;
    g_fsr3_made_bytes = g_fsr3_made_dm_bytes = 0;
    g_fsr3_x3_sets = false;
    __atomic_store_n(&g_f5_x3_ready, false, __ATOMIC_RELEASE); /* F5: no block carries two generated frames */
    g_fsr3_x4_sets = false;
    g_fsr3_x4_pipes = 0;
    __atomic_store_n(&g_f5_x4_ready, false, __ATOMIC_RELEASE); /* F5d: nor three */
    g_fsr3_set_uimo[0] = g_fsr3_set_uimo[1] = g_fsr3_set_uimo[2] = VK_NULL_HANDLE; /* F5h: gone with the pool */
    for (int l = 0; l < FSR3_LEVELS; l++)
    {
        g_fsr3_luma[0][l] = g_fsr3_luma[1][l] = VK_NULL_HANDLE;
        g_fsr3_of_raw[l] = g_fsr3_of_filt[l] = g_fsr3_of_pred[l] = VK_NULL_HANDLE;
    }
    g_fsr3_of_ba = g_fsr3_of_ab = g_fsr3_of_ab1 = g_fsr3_of_ab2 = VK_NULL_HANDLE;
    g_fsr3_of_keys_n = 2u;
    g_fsr3_dm[0] = g_fsr3_dm[1] = g_fsr3_dm[2] = VK_NULL_HANDLE;
    g_fsr3_prev_hist = g_fsr3_scd = g_fsr3_of_keys = VK_NULL_HANDLE;
    if (g_fsr3_sampler)
        vkDestroySampler(device, g_fsr3_sampler, nullptr);
    g_fsr3_sampler = VK_NULL_HANDLE;
    for (int p = 0; p < FSR3_PASSES; p++)
    {
        if (g_fsr3_pipe[p])
            vkDestroyPipeline(device, g_fsr3_pipe[p], nullptr);
        if (g_fsr3_playout[p])
            vkDestroyPipelineLayout(device, g_fsr3_playout[p], nullptr);
        if (g_fsr3_dsl[p])
            vkDestroyDescriptorSetLayout(device, g_fsr3_dsl[p], nullptr);
        g_fsr3_pipe[p] = VK_NULL_HANDLE;
        g_fsr3_playout[p] = VK_NULL_HANDLE;
        g_fsr3_dsl[p] = VK_NULL_HANDLE;
    }
    g_fsr3_ready = g_fsr3_fi_ready = g_fsr3_snap_ok = false;
}
#endif

static bool fsr3_pass(VkDevice device, int pass, const VkDescriptorType *types, uint32_t n)
{
    VkDescriptorSetLayoutBinding b[10] = {};
    for (uint32_t i = 0; i < n; i++)
    {
        b[i].binding = i;
        b[i].descriptorType = types[i];
        b[i].descriptorCount = 1;
        b[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    }
    VkDescriptorSetLayoutCreateInfo lci = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    lci.bindingCount = n;
    lci.pBindings = b;
    if (vkCreateDescriptorSetLayout(device, &lci, nullptr, &g_fsr3_dsl[pass]) != VK_SUCCESS)
        return false;
    VkPushConstantRange range = {VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(fsr3_push)};
    VkPipelineLayoutCreateInfo pci = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pci.setLayoutCount = 1;
    pci.pSetLayouts = &g_fsr3_dsl[pass];
    pci.pushConstantRangeCount = 1;
    pci.pPushConstantRanges = &range;
    if (vkCreatePipelineLayout(device, &pci, nullptr, &g_fsr3_playout[pass]) != VK_SUCCESS)
        return false;
    VkShaderModuleCreateInfo smi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    smi.codeSize = g_fsr3_spv_words[pass] * 4u;
    smi.pCode = g_fsr3_spv[pass];
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(device, &smi, nullptr, &module) != VK_SUCCESS)
        return false;
    VkComputePipelineCreateInfo ci = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    ci.stage.module = module;
    ci.stage.pName = "main";
    ci.layout = g_fsr3_playout[pass];
    const VkResult rc = vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &g_fsr3_pipe[pass]);
    if (rc != VK_SUCCESS)
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr3: pipeline pass %d FAILED (rc %d)\n", pass, (int)rc);
    return rc == VK_SUCCESS;
}

#if FSR3_F4S
/* F5d: one pass's objects given back (the FSR3_X4 passes when one of them failed; fsr3_drop gives back all) */
static void fsr3_pass_drop(VkDevice device, int pass)
{
    if (g_fsr3_pipe[pass])
        vkDestroyPipeline(device, g_fsr3_pipe[pass], nullptr);
    if (g_fsr3_playout[pass])
        vkDestroyPipelineLayout(device, g_fsr3_playout[pass], nullptr);
    if (g_fsr3_dsl[pass])
        vkDestroyDescriptorSetLayout(device, g_fsr3_dsl[pass], nullptr);
    g_fsr3_pipe[pass] = VK_NULL_HANDLE;
    g_fsr3_playout[pass] = VK_NULL_HANDLE;
    g_fsr3_dsl[pass] = VK_NULL_HANDLE;
}
#endif

static void fsr3_init(VkDevice device, VmaAllocator allocator)
{
    const char *const L = "/data/ps5-framegen-logs/ps5-worker.txt";
    if (!g_backend)
    {
        flog(L, "fsr3: needs g_backend\n");
        return;
    }
#if FSR3_F4S
    /* F4s: on F4q's diet store only (the layout of /data/ps5-fg-f4q-ring3, F4n, still has no FSR3): A = P, B = the game's
     * frame through g_f4q_gview, MOTION's pyramid level 1 as the vector field */
    if (!g_f4q_diet || !g_fg_ready)
    {
        flog(L, "fsr3: F4s runs on F4q's diet store with MOTION built (diet %d, MOTION ready %d) - not built\n",
             (int)g_f4q_diet, (int)g_fg_ready);
        return;
    }
    if (g_fg_lvl_w[1] != FSR3_MW || g_fg_lvl_h[1] != FSR3_MH)
    {
        flog(L, "fsr3: MOTION's pyramid level 1 is %ux%u, the passes were compiled for a %ux%u field - not built\n",
             g_fg_lvl_w[1], g_fg_lvl_h[1], FSR3_MW, FSR3_MH);
        return;
    }
#else
    if (G6_FSR4_F4)
    {
        /* F4i: an FSR4 build's backend is MOTION's store, its memory counted to the MiB (f4fg_build) */
        flog(L, "fsr3: not in an FSR4 build\n");
        return;
    }
#endif
    const VkDescriptorType SI = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, SB = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                           ST = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, CS = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    const VkDescriptorType t_luma[] = {CS, ST};
    const VkDescriptorType t_down[] = {SI, ST};
    const VkDescriptorType t_scd[] = {SI, SB, SB};
    const VkDescriptorType t_scd_fin[] = {SB};
    const VkDescriptorType t_search[] = {SI, SI, SI, ST, SB};
    const VkDescriptorType t_filter[] = {SI, ST};
    const VkDescriptorType t_scale[] = {SI, SI, SI, ST, SB};
    const VkDescriptorType t_warp[] = {CS, CS, CS, CS, SB, ST};
    const VkDescriptorType t_of_clear[] = {SI, SB, ST, ST};
    const VkDescriptorType t_of_scatter[] = {SI, SI, SI, SB, ST};
    const VkDescriptorType t_of_resolve[] = {SI, SB, ST, ST};
    const VkDescriptorType t_mv_prep[] = {SI, SI, ST, ST, ST, SB, SB};
    const VkDescriptorType t_mv_prep_snap[] = {SB, SI, ST, ST, ST, SB, SB}; /* 0: MOTION's snapshot buffer; 1: unread */
    const VkDescriptorType t_mv_skeys[] = {SI, SB};
    const VkDescriptorType t_mv_swrite[] = {SI, SB, ST, ST};
    const VkDescriptorType t_mv_down4[] = {SI, ST, ST, ST, ST};
    const VkDescriptorType t_fi_resolve[] = {CS, CS, CS, SI, SI, SI, SB, ST, SB}; /* 8: the UI masks (mvfg.inc) */

    const uint64_t c0 = tsc();
    const bool ok_of =
        fsr3_pass(device, FSR3_P_LUMA, t_luma, 2) &&
        fsr3_pass(device, FSR3_P_DOWN, t_down, 2) &&
        fsr3_pass(device, FSR3_P_SCD, t_scd, 3) &&
        fsr3_pass(device, FSR3_P_SCD_FIN, t_scd_fin, 1) &&
        fsr3_pass(device, FSR3_P_SEARCH, t_search, 5) &&
        fsr3_pass(device, FSR3_P_FILTER, t_filter, 2) &&
        fsr3_pass(device, FSR3_P_SCALE, t_scale, 5) &&
        fsr3_pass(device, FSR3_P_WARP, t_warp, 6);
    const bool ok_fi = ok_of &&
        fsr3_pass(device, FSR3_P_FI_OF_CLEAR, t_of_clear, 4) &&
        fsr3_pass(device, FSR3_P_FI_OF_SCATTER, t_of_scatter, 5) &&
        fsr3_pass(device, FSR3_P_FI_OF_RESOLVE, t_of_resolve, 4) &&
        fsr3_pass(device, FSR3_P_MV_PREP, t_mv_prep, 7) &&
        fsr3_pass(device, FSR3_P_MV_SKEYS, t_mv_skeys, 2) &&
        fsr3_pass(device, FSR3_P_MV_SWRITE, t_mv_swrite, 4) &&
        fsr3_pass(device, FSR3_P_MV_DOWN4, t_mv_down4, 5) &&
        fsr3_pass(device, FSR3_P_FI_RESOLVE_HW, t_fi_resolve, 9);
    /* F6e (upstream 02a1aaf, PR #145): the SW HDR resolve (pass 16, the biggest shader: 66 286 words with F6e) is built
     * only when a block first needs it (fsr3_sw_resolve_ready) - the console's shader compiler died on a bigger build
     * of it once (upstream), and the HW path (pass 15) is the one this game uses */
    /* not part of ok_fi: without it FSR3 reads the live images, as before */
    g_fsr3_snap_ok = ok_fi && fsr3_pass(device, FSR3_P_MV_PREP_SNAP, t_mv_prep_snap, 7);
    flog(L, "fsr3: %d FSR 3.1 (OF + Fast Tiled FI HW/SW) pipelines -> OF %s, FI %s (%llu ms)\n",
         FSR3_PASSES_BASE, ok_of ? "ok" : "FAILED", ok_fi ? "ok" : "FAILED",
         (unsigned long long)(TSC_NS(c0, tsc()) / 1000000ull));
#if FSR3_F4S
    /* F5d S4 (THIET-KE-F5D-X4.md): on the x4 store only, the FSR3_X4 passes - the per-generated-frame passes with the
     * third one's binding (of_ab2, MOTION's pyramid 2 level 1) appended to their layouts. Not part of ok_fi: one that
     * fails is given back and FSR3 stays x3 there (g_f5_x4_ready never comes up). The x2 and x3 layouts make none */
    g_fsr3_x4_pipes = 0;
    if (g_f5_x4 && ok_fi)
    {
        const VkDescriptorType t_of_field_x4[] = {SI, SB, ST, ST, ST};                /* of_clear / of_resolve + ofField2 */
        const VkDescriptorType t_mv_prep_x4[] = {SI, SI, ST, ST, ST, SB, SB, ST};      /* + lvl1c */
        const VkDescriptorType t_mv_prep_snap_x4[] = {SB, SI, ST, ST, ST, SB, SB, ST}; /* + lvl1c */
        const VkDescriptorType t_mv_swrite_x4[] = {SI, SB, ST, ST, ST};               /* + lvl1c */
        const uint64_t c4 = tsc();
        const uint32_t n4 = g_fsr3_snap_ok ? 7u : 6u;
        const bool ok4 = fsr3_pass(device, FSR3_P_FI_OF_CLEAR_X4, t_of_field_x4, 5) &&
                         fsr3_pass(device, FSR3_P_FI_OF_SCATTER_X4, t_of_scatter, 5) &&
                         fsr3_pass(device, FSR3_P_FI_OF_RESOLVE_X4, t_of_field_x4, 5) &&
                         fsr3_pass(device, FSR3_P_MV_PREP_X4, t_mv_prep_x4, 8) &&
                         fsr3_pass(device, FSR3_P_MV_SKEYS_X4, t_mv_skeys, 2) &&
                         fsr3_pass(device, FSR3_P_MV_SWRITE_X4, t_mv_swrite_x4, 5) &&
                         (!g_fsr3_snap_ok || fsr3_pass(device, FSR3_P_MV_PREP_SNAP_X4, t_mv_prep_snap_x4, 8));
        if (ok4)
            g_fsr3_x4_pipes = n4;
        else
            for (int p = FSR3_P_FI_OF_CLEAR_X4; p < FSR3_PASSES; p++)
                fsr3_pass_drop(device, p);
        flog(L, "fsr3: F5 x4 store - the third generated frame's %u FSR3_X4 pipelines (passes 18..%d) -> %s (%llu ms)\n",
             n4, g_fsr3_snap_ok ? 24 : 23, ok4 ? "ok" : "FAILED (FSR3 stays x3)",
             (unsigned long long)(TSC_NS(c4, tsc()) / 1000000ull));
    }
    g_fsr3_pipes_ms = TSC_NS(c0, tsc()) / 1000000ull;
    /* F4s needs phase 2 (frame interpolation); its own images and buffers go into the blocks held already */
    if (!ok_of || !ok_fi || !f4s_place_before())
    {
        fsr3_drop(device);
        return;
    }
    g_fsr3_nrefused = 0;
#endif
    if (!ok_of)
        return;

    bool res = true;
    for (int l = 0; l < FSR3_LEVELS; l++)
    {
        g_fsr3_lw[l] = l == 0 ? FSR3_LW : (g_fsr3_lw[l - 1] + 1u) / 2u;
        g_fsr3_lh[l] = l == 0 ? FSR3_LH : (g_fsr3_lh[l - 1] + 1u) / 2u;
        g_fsr3_fw[l] = (g_fsr3_lw[l] + 7u) / 8u;
        g_fsr3_fh[l] = (g_fsr3_lh[l] + 7u) / 8u;
        for (int s = 0; s < 2; s++)
        {
            g_fsr3_luma[s][l] = fsr3_image(device, allocator, VK_FORMAT_R8_UINT, g_fsr3_lw[l], g_fsr3_lh[l]);
            res = res && g_fsr3_luma[s][l];
        }
        g_fsr3_of_raw[l] = fsr3_image(device, allocator, VK_FORMAT_R16G16_SFLOAT, g_fsr3_fw[l], g_fsr3_fh[l]);
        g_fsr3_of_filt[l] = fsr3_image(device, allocator, VK_FORMAT_R16G16_SFLOAT, g_fsr3_fw[l], g_fsr3_fh[l]);
        g_fsr3_of_pred[l] = fsr3_image(device, allocator, VK_FORMAT_R16G16_SFLOAT, g_fsr3_fw[l], g_fsr3_fh[l]);
        res = res && g_fsr3_of_raw[l] && g_fsr3_of_filt[l] && g_fsr3_of_pred[l];
    }
    g_fsr3_of_ba = fsr3_image(device, allocator, VK_FORMAT_R16G16_SFLOAT, g_fsr3_fw[0], g_fsr3_fh[0]);
    g_fsr3_of_ab = fsr3_image(device, allocator, VK_FORMAT_R16G16_SFLOAT, g_fsr3_fw[0], g_fsr3_fh[0]);
    g_fsr3_of_ab1 = fsr3_image(device, allocator, VK_FORMAT_R16G16_SFLOAT, g_fsr3_fw[0], g_fsr3_fh[0]);
    res = res && g_fsr3_of_ba && g_fsr3_of_ab && g_fsr3_of_ab1;

    const VkDeviceSize hist_bytes = 9u * 64u * sizeof(float);
    const VkDeviceSize scd_bytes = 64u;
    const VkDeviceSize of_keys_bytes = (VkDeviceSize)g_fsr3_fw[0] * g_fsr3_fh[0] * 4u * 2u;
    void *hist_map = nullptr, *scd_map = nullptr;
    g_fsr3_prev_hist = fsr3_buffer(allocator, hist_bytes, true, &hist_map);
    g_fsr3_scd = fsr3_buffer(allocator, scd_bytes, true, &scd_map);
    res = res && g_fsr3_prev_hist && g_fsr3_scd && hist_map && scd_map;
    if (hist_map)
    {
        memset(hist_map, 0, hist_bytes);
        ps5vk_flush_cpu_cache(hist_map, hist_bytes);
    }
    if (scd_map)
    {
        memset(scd_map, 0, scd_bytes);
        ps5vk_flush_cpu_cache(scd_map, scd_bytes);
    }

    bool fi_res = ok_fi && g_fg_ready;
    if (fi_res)
    {
        g_fsr3_of_keys_n = 2u;
#if FSR3_F4S
        /* F5d: on the x4 store with its passes, a third slot (60 x 34 words more); refused, the two of x3 below */
        if (g_fsr3_x4_pipes != 0u)
        {
            const int refused = g_fsr3_nrefused;
            g_fsr3_of_keys = fsr3_buffer(allocator, of_keys_bytes / 2u * 3u, false, nullptr);
            if (g_fsr3_of_keys)
                g_fsr3_of_keys_n = 3u;
            else
                g_fsr3_nrefused = refused; /* not counted: the two-slot buffer is tried next */
        }
        if (!g_fsr3_of_keys)
#endif
            g_fsr3_of_keys = fsr3_buffer(allocator, of_keys_bytes, false, nullptr);
        fi_res = g_fsr3_of_keys != VK_NULL_HANDLE;
        for (int s = 0; s < 3 && fi_res; s++)
        {
            g_fsr3_dm[s] = fsr3_image(device, allocator, VK_FORMAT_R16G16B16A16_SFLOAT, FSR3_MW, FSR3_MH);
            fi_res = g_fsr3_dm[s] != VK_NULL_HANDLE;
        }
#if FSR3_F4S
        /* F5d: gen 2's optical-flow field (the x4 store, three key slots): after everything x3 has, and outside fi_res -
         * refused, FSR3 runs x3 there (g_fsr3_x4_sets) */
        if (fi_res && g_fsr3_of_keys_n == 3u)
            g_fsr3_of_ab2 = fsr3_image(device, allocator, VK_FORMAT_R16G16_SFLOAT, g_fsr3_fw[0], g_fsr3_fh[0]);
#endif
    }

    VkSamplerCreateInfo sci = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sci.magFilter = VK_FILTER_LINEAR;
    sci.minFilter = VK_FILTER_LINEAR;
    sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sci.maxLod = 0.0f;
    res = res && vkCreateSampler(device, &sci, nullptr, &g_fsr3_sampler) == VK_SUCCESS;
    flog(L, "fsr3: resources (3x %ux%u tiled dual-depth %.1f MiB + %ux%u OF) + sampler -> OF %s, FI %s\n", FSR3_MW,
         FSR3_MH, 3.0 * FSR3_MW * FSR3_MH * 8.0 / 1048576.0, FSR3_LW, FSR3_LH, res ? "ok" : "FAILED",
         fi_res ? "ok" : "unavailable");
#if FSR3_F4S
    g_fsr3_place_type = ~0u;
    if (!f4s_place_after(res && fi_res))
    {
        fsr3_drop(device); /* F4s: placed NO - FSR3 unavailable, MOTION stays */
        return;
    }
#endif
    if (!res)
        return;

    {
        /* + UI motion's 3 sets, + the 3 early-snapshot vector sets (1 SI, 2 SB, 3 ST each) */
        VkDescriptorPoolSize ps[4] = {{SI, 390}, {SB, 268}, {ST, 265}, {CS, 256}};
        VkDescriptorPoolCreateInfo ci = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        ci.maxSets = 262;
        ci.poolSizeCount = 4;
        ci.pPoolSizes = ps;
        if (vkCreateDescriptorPool(device, &ci, nullptr, &g_fsr3_pool) != VK_SUCCESS)
        {
            flog(L, "fsr3: descriptor pool FAILED\n");
#if FSR3_F4S
            fsr3_drop(device);
#endif
            return;
        }
    }

    auto alloc_set = [&](int pass) {
        VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = g_fsr3_pool;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &g_fsr3_dsl[pass];
        VkDescriptorSet s = VK_NULL_HANDLE;
        return vkAllocateDescriptorSets(device, &ai, &s) == VK_SUCCESS ? s : VK_NULL_HANDLE;
    };

    fg_writer w;
    bool sets = true;

    for (int r = 0; r < 3; r++)
    {
#if FSR3_F4S
        /* F4q diet: this block's frame is the game's display buffer under g_f4q_gview (f4q_diet_begin's raw words); two
         * sets {gview, luma[s][0]} fill every [r][s] (count % 3 picks nothing) */
        const VkImageView frame = g_f4q_gview;
#else
        const VkImageView frame = g_backend->FrameView((uint64_t)r);
#endif
        if (!frame) { sets = false; continue; }
        for (int s = 0; s < 2; s++)
        {
            if (FSR3_F4S && r > 0)
            {
                g_fsr3_set_luma[r][s] = g_fsr3_set_luma[0][s];
                continue;
            }
            g_fsr3_set_luma[r][s] = alloc_set(FSR3_P_LUMA);
            if (!g_fsr3_set_luma[r][s]) { sets = false; continue; }
            w.begin(g_fsr3_set_luma[r][s]);
            w.image(CS, frame, g_fsr3_sampler);
            w.image(ST, g_fsr3_luma[s][0]);
            w.commit(device);
        }
    }

    for (int s = 0; s < 2; s++)
    {
        for (int l = 0; l < FSR3_LEVELS - 1; l++)
        {
            g_fsr3_set_down[s][l] = alloc_set(FSR3_P_DOWN);
            if (!g_fsr3_set_down[s][l]) { sets = false; continue; }
            w.begin(g_fsr3_set_down[s][l]);
            w.image(SI, g_fsr3_luma[s][l]);
            w.image(ST, g_fsr3_luma[s][l + 1]);
            w.commit(device);
        }
        g_fsr3_set_scd[s] = alloc_set(FSR3_P_SCD);
        if (!g_fsr3_set_scd[s]) { sets = false; continue; }
        w.begin(g_fsr3_set_scd[s]);
        w.image(SI, g_fsr3_luma[s][0]);
        w.buffer(g_fsr3_prev_hist, hist_bytes);
        w.buffer(g_fsr3_scd, scd_bytes);
        w.commit(device);
    }

    g_fsr3_set_scd_fin = alloc_set(FSR3_P_SCD_FIN);
    if (!g_fsr3_set_scd_fin)
        sets = false;
    else
    {
        w.begin(g_fsr3_set_scd_fin);
        w.buffer(g_fsr3_scd, scd_bytes);
        w.commit(device);
    }

    for (int cur = 0; cur < 2; cur++)
    {
        const int prev = cur ^ 1;
        for (int dir = 0; dir < 2; dir++)
        {
            const int first = dir == 0 ? cur : prev;
            const int second = dir == 0 ? prev : cur;
            for (int l = 0; l < FSR3_LEVELS; l++)
            {
                g_fsr3_set_search[cur][dir][l] = alloc_set(FSR3_P_SEARCH);
                if (!g_fsr3_set_search[cur][dir][l]) { sets = false; continue; }
                w.begin(g_fsr3_set_search[cur][dir][l]);
                w.image(SI, g_fsr3_luma[first][l]);
                w.image(SI, g_fsr3_luma[second][l]);
                w.image(SI, l < FSR3_LEVELS - 1 ? g_fsr3_of_pred[l] : g_fsr3_of_filt[l]);
                w.image(ST, g_fsr3_of_raw[l]);
                w.buffer(g_fsr3_scd, scd_bytes);
                w.commit(device);
            }
            for (int l = 0; l < FSR3_LEVELS - 1; l++)
            {
                g_fsr3_set_scale[cur][dir][l] = alloc_set(FSR3_P_SCALE);
                if (!g_fsr3_set_scale[cur][dir][l]) { sets = false; continue; }
                w.begin(g_fsr3_set_scale[cur][dir][l]);
                w.image(SI, g_fsr3_luma[first][l + 1]);
                w.image(SI, g_fsr3_luma[second][l + 1]);
                w.image(SI, g_fsr3_of_filt[l + 1]);
                w.image(ST, g_fsr3_of_pred[l]);
                w.buffer(g_fsr3_scd, scd_bytes);
                w.commit(device);
            }
        }
        for (int l = 0; l < FSR3_LEVELS - 1; l++)
        {
            g_fsr3_set_scale_fast[cur][l] = alloc_set(FSR3_P_SCALE);
            if (!g_fsr3_set_scale_fast[cur][l]) { sets = false; continue; }
            w.begin(g_fsr3_set_scale_fast[cur][l]);
            w.image(SI, g_fsr3_luma[cur][l + 1]);
            w.image(SI, g_fsr3_luma[prev][l + 1]);
            w.image(SI, g_fsr3_of_raw[l + 1]);
            w.image(ST, g_fsr3_of_pred[l]);
            w.buffer(g_fsr3_scd, scd_bytes);
            w.commit(device);
        }
    }

    for (int dir = 0; dir < 2; dir++)
    {
        for (int l = 0; l < FSR3_LEVELS; l++)
        {
            g_fsr3_set_filter[dir][l] = alloc_set(FSR3_P_FILTER);
            if (!g_fsr3_set_filter[dir][l]) { sets = false; continue; }
            const VkImageView dst = l == 0 ? (dir == 0 ? g_fsr3_of_ba : g_fsr3_of_ab) : g_fsr3_of_filt[l];
            w.begin(g_fsr3_set_filter[dir][l]);
            w.image(SI, g_fsr3_of_raw[l]);
            w.image(ST, dst);
            w.commit(device);
        }
    }

#if !FSR3_F4S /* phase 1's warp sets (and the g_fg_copy path): not in F4s - phase 2 only, g_fg_copy goes to MOTION */
    for (int r = 0; r < 3; r++)
        for (int g = 0; g < 2; g++)
            for (int target = 0; target < 2; target++)
            {
                const VkImageView a = g_backend->FrameView((uint64_t)((r + 2) % 3));
                const VkImageView b = g_backend->FrameView((uint64_t)r);
                const VkImageView out = g_backend->OutputView((uint32_t)g, (uint32_t)target);
                if (!a || !b || !out) { sets = false; continue; }
                g_fsr3_set_warp[r][g][target] = alloc_set(FSR3_P_WARP);
                if (!g_fsr3_set_warp[r][g][target]) { sets = false; continue; }
                w.begin(g_fsr3_set_warp[r][g][target]);
                w.image(CS, a, g_fsr3_sampler);
                w.image(CS, b, g_fsr3_sampler);
                w.image(CS, g_fsr3_of_ba, g_fsr3_sampler);
                w.image(CS, g_fsr3_of_ab, g_fsr3_sampler);
                w.buffer(g_fsr3_scd, scd_bytes);
                w.image(ST, out);
                w.commit(device);
            }
#endif

    /* Phase 2 FI descriptor sets (sharing mvfg's g_fg_lvl[h][1..9], g_fg_keys, and g_fg_tags) */
    bool fi_sets = fi_res && sets;
    if (fi_sets)
    {
        const VkDeviceSize keys720_bytes = (VkDeviceSize)FSR3_MW * FSR3_MH * 4u * 2u;

        g_fsr3_set_of_clear = alloc_set(FSR3_P_FI_OF_CLEAR);
        if (!g_fsr3_set_of_clear) fi_sets = false;
        else
        {
            w.begin(g_fsr3_set_of_clear);
            w.image(SI, g_fsr3_of_raw[0]);
            w.buffer(g_fsr3_of_keys, of_keys_bytes);
            w.image(ST, g_fsr3_of_ab);
            w.image(ST, g_fsr3_of_ab1);
            w.commit(device);
        }

        for (int cur = 0; cur < 2; cur++)
        {
            g_fsr3_set_of_scatter[cur] = alloc_set(FSR3_P_FI_OF_SCATTER);
            if (!g_fsr3_set_of_scatter[cur]) { fi_sets = false; continue; }
            w.begin(g_fsr3_set_of_scatter[cur]);
            w.image(SI, g_fsr3_of_raw[0]);
            w.image(SI, g_fsr3_luma[cur][0]);
            w.image(SI, g_fsr3_luma[cur ^ 1][0]);
            w.buffer(g_fsr3_of_keys, of_keys_bytes);
            w.image(ST, g_fsr3_of_pred[0]);
            w.commit(device);
        }

        g_fsr3_set_of_resolve = alloc_set(FSR3_P_FI_OF_RESOLVE);
        if (!g_fsr3_set_of_resolve) fi_sets = false;
        else
        {
            w.begin(g_fsr3_set_of_resolve);
            w.image(SI, g_fsr3_of_pred[0]);
            w.buffer(g_fsr3_of_keys, of_keys_bytes);
            w.image(ST, g_fsr3_of_ab);
            w.image(ST, g_fsr3_of_ab1);
            w.commit(device);
        }

        for (int s = 0; s < 3; s++)
        {
            g_fsr3_set_mv_prep[s] = alloc_set(FSR3_P_MV_PREP);
            g_fsr3_set_mv_skeys[s] = alloc_set(FSR3_P_MV_SKEYS);
            g_fsr3_set_mv_swrite[s] = alloc_set(FSR3_P_MV_SWRITE);
            if (!g_fsr3_set_mv_prep[s] || !g_fsr3_set_mv_skeys[s] || !g_fsr3_set_mv_swrite[s])
            {
                fi_sets = false;
                continue;
            }
            w.begin(g_fsr3_set_mv_prep[s]);
            w.image(SI, g_mv_views[0]);
            w.image(SI, g_mv_views[1]);
            w.image(ST, g_fsr3_dm[s]);
            w.image(ST, g_fg_lvl[0][1]);
            w.image(ST, g_fg_lvl[1][1]);
            w.buffer(g_fg_keys, keys720_bytes);
            w.buffer(g_fg_tags, FG_TAGS_BYTES);
            w.commit(device);

            if (g_fsr3_snap_ok && g_fg_snap)
            {
                g_fsr3_set_mv_prep_snap[s] = alloc_set(FSR3_P_MV_PREP_SNAP);
                if (g_fsr3_set_mv_prep_snap[s])
                {
                    w.begin(g_fsr3_set_mv_prep_snap[s]);
                    w.buffer(g_fg_snap, (VkDeviceSize)FG_RW * FG_RH * 8u * 3u); /* mvfg.inc: 3 slots of uvec2 */
                    w.image(SI, g_mv_views[1]);
                    w.image(ST, g_fsr3_dm[s]);
                    w.image(ST, g_fg_lvl[0][1]);
                    w.image(ST, g_fg_lvl[1][1]);
                    w.buffer(g_fg_keys, keys720_bytes);
                    w.buffer(g_fg_tags, FG_TAGS_BYTES);
                    w.commit(device);
                }
                else
                    g_fsr3_snap_ok = false;
            }
            else
                g_fsr3_snap_ok = false;

            w.begin(g_fsr3_set_mv_skeys[s]);
            w.image(SI, g_fsr3_dm[s]);
            w.buffer(g_fg_keys, keys720_bytes);
            w.commit(device);

            w.begin(g_fsr3_set_mv_swrite[s]);
            w.image(SI, g_fsr3_dm[s]);
            w.buffer(g_fg_keys, keys720_bytes);
            w.image(ST, g_fg_lvl[0][1]);
            w.image(ST, g_fg_lvl[1][1]);
            w.commit(device);

            /* UI motion (FSR3 does not need it: without it the UI is held, as before). F4s left them out - PASS 13 was
             * compiled for a 1280x720 field only; F5h: it reads the header's field (MVFG_SPV_UIMO_DMW, checked above),
             * so the diet store has them too - 3 sets from this pool (sized for them), no image or buffer of their own:
             * the masks buffer holds the tiles' motions and lists (mvfg.inc FG_MASK_BYTES) */
            VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            ai.descriptorPool = g_fsr3_pool;
            ai.descriptorSetCount = 1;
            ai.pSetLayouts = &g_fg_dsl[13]; /* #163's 12 */
            g_fsr3_set_uimo[s] = VK_NULL_HANDLE;
            if (g_fg_dsl[13] && g_fg_masks &&
                vkAllocateDescriptorSets(device, &ai, &g_fsr3_set_uimo[s]) == VK_SUCCESS)
            {
                w.begin(g_fsr3_set_uimo[s]);
                w.buffer(g_fg_masks, FG_MASK_BYTES);
                w.image(SI, g_fsr3_dm[s]);
                w.buffer(g_fg_tags, FG_TAGS_BYTES);
                w.commit(device);
            }
            else
                g_fsr3_set_uimo[s] = VK_NULL_HANDLE;
        }

        for (int h = 0; h < 2; h++)
        {
            g_fsr3_set_mv_down4[h][0] = alloc_set(FSR3_P_MV_DOWN4);
            g_fsr3_set_mv_down4[h][1] = alloc_set(FSR3_P_MV_DOWN4);
            if (!g_fsr3_set_mv_down4[h][0] || !g_fsr3_set_mv_down4[h][1])
            {
                fi_sets = false;
                continue;
            }
            w.begin(g_fsr3_set_mv_down4[h][0]);
            w.image(SI, g_fg_lvl[h][1]);
            w.image(ST, g_fg_lvl[h][2]);
            w.image(ST, g_fg_lvl[h][3]);
            w.image(ST, g_fg_lvl[h][4]);
            w.image(ST, g_fg_lvl[h][5]);
            w.commit(device);

            w.begin(g_fsr3_set_mv_down4[h][1]);
            w.image(SI, g_fg_lvl[h][5]);
            w.image(ST, g_fg_lvl[h][6]);
            w.image(ST, g_fg_lvl[h][7]);
            w.image(ST, g_fg_lvl[h][8]);
            w.image(ST, g_fg_lvl[h][9]);
            w.commit(device);
        }

#if FSR3_F4S
        /* F4q diet: A = P (frame seq - 1), B = the game's frame (g_f4q_gview), one output; one set per dm slot fills
         * every [r][dms][0][t] (count % 3 and target pick nothing, gens is held at 1). The HW and SW resolves share it,
         * as every resolve set here does (their layouts are the same) */
        {
            const VkImageView pa = g_backend->FrameView(0), out0 = g_backend->OutputView(0, 0);
            for (int dms = 0; dms < 3; dms++)
            {
                const VkDescriptorSet set = pa && out0 && g_f4q_gview ? alloc_set(FSR3_P_FI_RESOLVE_HW) : VK_NULL_HANDLE;
                if (!set)
                {
                    fi_sets = false;
                    continue;
                }
                w.begin(set);
                w.image(CS, pa, g_fsr3_sampler);
                w.image(CS, g_f4q_gview, g_fsr3_sampler);
                w.image(CS, g_fsr3_of_ab, g_fsr3_sampler);
                w.image(SI, g_fg_lvl[0][1]);
                w.image(SI, g_fsr3_dm[(dms + 2) % 3]);
                w.image(SI, g_fsr3_dm[dms]);
                w.buffer(g_fg_tags, FG_TAGS_BYTES); /* the UI masks' tags are 16.. */
                w.image(ST, out0);
                w.buffer(g_fg_masks, FG_MASK_BYTES);
                w.commit(device);
                for (int r = 0; r < 3; r++)
                    for (int target = 0; target < 2; target++)
                        g_fsr3_set_fi_resolve[r][dms][0][target] = set;
            }
            /* F5 (THIET-KE-F5-X3-FSR3.md S3): the x3 store - the second generated frame's resolve sets, bound as they
             * are outside the diet store: its own scattered optical-flow field (of_ab1), level 1 of MOTION's second
             * pyramid (its own images in this layout, mvfg.inc), the second output image. Without them FSR3 stays x2
             * (fi_sets is not touched): g_f5_x3_ready then never comes up */
            g_fsr3_x3_sets = false;
            if (g_f5_x3 && fi_sets)
            {
                const VkImageView out1 = g_backend->OutputView(1, 0);
                bool x3 = pa && out1 && g_f4q_gview && g_fsr3_of_ab1 && g_fg_lvl[1][1] && g_fg_lvl[1][1] != g_fg_lvl[0][1];
                for (int dms = 0; dms < 3 && x3; dms++)
                {
                    const VkDescriptorSet set = alloc_set(FSR3_P_FI_RESOLVE_HW);
                    if (!set)
                    {
                        x3 = false;
                        break;
                    }
                    w.begin(set);
                    w.image(CS, pa, g_fsr3_sampler);
                    w.image(CS, g_f4q_gview, g_fsr3_sampler);
                    w.image(CS, g_fsr3_of_ab1, g_fsr3_sampler);
                    w.image(SI, g_fg_lvl[1][1]);
                    w.image(SI, g_fsr3_dm[(dms + 2) % 3]);
                    w.image(SI, g_fsr3_dm[dms]);
                    w.buffer(g_fg_tags, FG_TAGS_BYTES);
                    w.image(ST, out1);
                    w.buffer(g_fg_masks, FG_MASK_BYTES);
                    w.commit(device);
                    for (int r = 0; r < 3; r++)
                        for (int target = 0; target < 2; target++)
                            g_fsr3_set_fi_resolve[r][dms][1][target] = set;
                }
                g_fsr3_x3_sets = x3;
                flog(L, "fsr3: F5 x3 store - the second generated frame's 3 resolve sets (optical flow ab1, pyramid 1 "
                        "level 1 %p, output [0][1] %p) -> %s\n",
                     (void *)g_fg_lvl[1][1], (void *)out1, x3 ? "ok" : "FAILED (FSR3 stays x2)");
            }
            /* F5d S4 (THIET-KE-F5D-X4.md): the x4 store - the third generated frame. The FSR3_X4 passes' sets (of_ab2
             * and MOTION's pyramid 2 level 1 beside the others; the field's keys and of_keys with a third slot), down4
             * over pyramid 2, its 3 resolve sets (output [0][2]). Without any of them FSR3 stays x3 on the x4 store
             * (fi_sets is not touched): g_f5_x4_ready then never comes up */
            g_fsr3_x4_sets = false;
            if (g_f5_x4 && fi_sets && g_fsr3_x3_sets)
            {
                static_assert((uint64_t)FSR3_MW * FSR3_MH * 4u * 3u <= (uint64_t)FG_RW * FG_RH * 4u * 2u,
                              "MOTION's keys buffer holds the field's three slots");
                const VkImageView out2 = g_backend->OutputView(2, 0);
                const VkDeviceSize keys3_bytes = keys720_bytes / 2u * 3u, of_keys3_bytes = of_keys_bytes / 2u * 3u;
                bool x4 = g_fsr3_x4_pipes != 0u && g_fsr3_of_keys_n == 3u && g_fsr3_of_ab2 && g_fg_x4_pyr && out2 &&
                          pa && g_f4q_gview;
                for (int l = 1; l <= FG_LEVELS && x4; l++)
                    x4 = g_fg_lvl[2][l] && g_fg_lvl[2][l] != g_fg_lvl[0][l] && g_fg_lvl[2][l] != g_fg_lvl[1][l];
                auto x4_set = [&](int pass) {
                    const VkDescriptorSet s = x4 ? alloc_set(pass) : VK_NULL_HANDLE;
                    x4 = x4 && s;
                    return s;
                };
                g_fsr3_set_of_clear_x4 = x4_set(FSR3_P_FI_OF_CLEAR_X4);
                if (x4)
                {
                    w.begin(g_fsr3_set_of_clear_x4);
                    w.image(SI, g_fsr3_of_raw[0]);
                    w.buffer(g_fsr3_of_keys, of_keys3_bytes);
                    w.image(ST, g_fsr3_of_ab);
                    w.image(ST, g_fsr3_of_ab1);
                    w.image(ST, g_fsr3_of_ab2);
                    w.commit(device);
                }
                for (int cur = 0; cur < 2 && x4; cur++)
                {
                    g_fsr3_set_of_scatter_x4[cur] = x4_set(FSR3_P_FI_OF_SCATTER_X4);
                    if (!x4)
                        break;
                    w.begin(g_fsr3_set_of_scatter_x4[cur]);
                    w.image(SI, g_fsr3_of_raw[0]);
                    w.image(SI, g_fsr3_luma[cur][0]);
                    w.image(SI, g_fsr3_luma[cur ^ 1][0]);
                    w.buffer(g_fsr3_of_keys, of_keys3_bytes);
                    w.image(ST, g_fsr3_of_pred[0]);
                    w.commit(device);
                }
                g_fsr3_set_of_resolve_x4 = x4_set(FSR3_P_FI_OF_RESOLVE_X4);
                if (x4)
                {
                    w.begin(g_fsr3_set_of_resolve_x4);
                    w.image(SI, g_fsr3_of_pred[0]);
                    w.buffer(g_fsr3_of_keys, of_keys3_bytes);
                    w.image(ST, g_fsr3_of_ab);
                    w.image(ST, g_fsr3_of_ab1);
                    w.image(ST, g_fsr3_of_ab2);
                    w.commit(device);
                }
                for (int s = 0; s < 3 && x4; s++)
                {
                    g_fsr3_set_mv_prep_x4[s] = x4_set(FSR3_P_MV_PREP_X4);
                    g_fsr3_set_mv_skeys_x4[s] = x4_set(FSR3_P_MV_SKEYS_X4);
                    g_fsr3_set_mv_swrite_x4[s] = x4_set(FSR3_P_MV_SWRITE_X4);
                    /* pass 24 beside pass 17 only: FSR3 reads the early snapshot or the live images at every count */
                    g_fsr3_set_mv_prep_snap_x4[s] = g_fsr3_snap_ok ? x4_set(FSR3_P_MV_PREP_SNAP_X4) : VK_NULL_HANDLE;
                    if (!x4)
                        break;
                    w.begin(g_fsr3_set_mv_prep_x4[s]);
                    w.image(SI, g_mv_views[0]);
                    w.image(SI, g_mv_views[1]);
                    w.image(ST, g_fsr3_dm[s]);
                    w.image(ST, g_fg_lvl[0][1]);
                    w.image(ST, g_fg_lvl[1][1]);
                    w.buffer(g_fg_keys, keys3_bytes);
                    w.buffer(g_fg_tags, FG_TAGS_BYTES);
                    w.image(ST, g_fg_lvl[2][1]);
                    w.commit(device);
                    if (g_fsr3_snap_ok)
                    {
                        w.begin(g_fsr3_set_mv_prep_snap_x4[s]);
                        w.buffer(g_fg_snap, (VkDeviceSize)FG_RW * FG_RH * 8u * 3u); /* as pass 17's sets */
                        w.image(SI, g_mv_views[1]);
                        w.image(ST, g_fsr3_dm[s]);
                        w.image(ST, g_fg_lvl[0][1]);
                        w.image(ST, g_fg_lvl[1][1]);
                        w.buffer(g_fg_keys, keys3_bytes);
                        w.buffer(g_fg_tags, FG_TAGS_BYTES);
                        w.image(ST, g_fg_lvl[2][1]);
                        w.commit(device);
                    }
                    w.begin(g_fsr3_set_mv_skeys_x4[s]);
                    w.image(SI, g_fsr3_dm[s]);
                    w.buffer(g_fg_keys, keys3_bytes);
                    w.commit(device);
                    w.begin(g_fsr3_set_mv_swrite_x4[s]);
                    w.image(SI, g_fsr3_dm[s]);
                    w.buffer(g_fg_keys, keys3_bytes);
                    w.image(ST, g_fg_lvl[0][1]);
                    w.image(ST, g_fg_lvl[1][1]);
                    w.image(ST, g_fg_lvl[2][1]);
                    w.commit(device);
                }
                for (int st = 0; st < 2 && x4; st++)
                {
                    g_fsr3_set_mv_down4[2][st] = x4_set(FSR3_P_MV_DOWN4);
                    if (!x4)
                        break;
                    const int l0 = st == 0 ? 1 : 5; /* stage 0: level 1 -> 2..5, stage 1: 5 -> 6..9 (as h = 0, 1) */
                    w.begin(g_fsr3_set_mv_down4[2][st]);
                    w.image(SI, g_fg_lvl[2][l0]);
                    for (int k = 1; k <= 4; k++)
                        w.image(ST, g_fg_lvl[2][l0 + k]);
                    w.commit(device);
                }
                for (int dms = 0; dms < 3 && x4; dms++)
                {
                    const VkDescriptorSet set = x4_set(FSR3_P_FI_RESOLVE_HW);
                    if (!x4)
                        break;
                    w.begin(set);
                    w.image(CS, pa, g_fsr3_sampler);
                    w.image(CS, g_f4q_gview, g_fsr3_sampler);
                    w.image(CS, g_fsr3_of_ab2, g_fsr3_sampler);
                    w.image(SI, g_fg_lvl[2][1]);
                    w.image(SI, g_fsr3_dm[(dms + 2) % 3]);
                    w.image(SI, g_fsr3_dm[dms]);
                    w.buffer(g_fg_tags, FG_TAGS_BYTES);
                    w.image(ST, out2);
                    w.buffer(g_fg_masks, FG_MASK_BYTES);
                    w.commit(device);
                    for (int r = 0; r < 3; r++)
                        for (int target = 0; target < 2; target++)
                            g_fsr3_set_fi_resolve[r][dms][2][target] = set;
                }
                g_fsr3_x4_sets = x4;
                flog(L, "fsr3: F5 x4 store - the third generated frame's sets (FSR3_X4 passes %u, optical flow ab2 %p, "
                        "keys in 3 slots %d, pyramid 2 level 1 %p, output [0][2] %p: clear, scatter 2, resolve, prep 3%s, "
                        "keys 3, write 3, down4 2, resolve 3) -> %s\n",
                     g_fsr3_x4_pipes, (void *)g_fsr3_of_ab2, (int)(g_fsr3_of_keys_n == 3u), (void *)g_fg_lvl[2][1],
                     (void *)out2, g_fsr3_snap_ok ? " + 3 from the early snapshot" : "",
                     x4 ? "ok" : "FAILED (FSR3 stays x3)");
            }
        }
#else
        for (int r = 0; r < 3; r++)
            for (int dms = 0; dms < 3; dms++)
                for (int g = 0; g < 2; g++)
                    for (int target = 0; target < 2; target++)
                    {
                        const VkImageView a = g_backend->FrameView((uint64_t)((r + 2) % 3));
                        const VkImageView b = g_backend->FrameView((uint64_t)r);
                        const VkImageView out = g_backend->OutputView((uint32_t)g, (uint32_t)target);
                        const VkImageView ofv = (g == 0) ? g_fsr3_of_ab : g_fsr3_of_ab1;
                        if (!a || !b || !out) { fi_sets = false; continue; }
                        g_fsr3_set_fi_resolve[r][dms][g][target] = alloc_set(FSR3_P_FI_RESOLVE_HW);
                        if (!g_fsr3_set_fi_resolve[r][dms][g][target]) { fi_sets = false; continue; }
                        w.begin(g_fsr3_set_fi_resolve[r][dms][g][target]);
                        w.image(CS, a, g_fsr3_sampler);
                        w.image(CS, b, g_fsr3_sampler);
                        w.image(CS, ofv, g_fsr3_sampler);
                        w.image(SI, g_fg_lvl[g][1]);
                        w.image(SI, g_fsr3_dm[(dms + 2) % 3]);
                        w.image(SI, g_fsr3_dm[dms]);
                        w.buffer(g_fg_tags, FG_TAGS_BYTES); /* the UI masks' tags are 16.. */
                        w.image(ST, out);
                        w.buffer(g_fg_masks, FG_MASK_BYTES);
                        w.commit(device);
                    }
#endif
    }

    g_fsr3_ready = sets;
    g_fsr3_fi_ready = fi_sets;
#if FSR3_F4S
    /* F5: from here a live FSR3 block may carry two generated frames (fsr4/fsr4_f4s.inc f5_gens_cap) */
    __atomic_store_n(&g_f5_x3_ready, sets && fi_sets && g_fsr3_x3_sets, __ATOMIC_RELEASE);
    /* F5d: and three on the x4 store (f4s_fsr3_block; the worker asks for them from THIET-KE-F5D-X4.md S6 on) */
    __atomic_store_n(&g_f5_x4_ready, sets && fi_sets && g_fsr3_x3_sets && g_fsr3_x4_sets, __ATOMIC_RELEASE);
    flog(L, "fsr3: descriptor sets on F4q's diet store (luma 2, resolve 3, UI motion 3 %s, no warp / sharpened sets) -> "
            "%s; %s (field %ux%u)\n",
         g_fsr3_set_uimo[0] && g_fsr3_set_uimo[1] && g_fsr3_set_uimo[2] ? "ok (F5h)" : "FAILED - UI is held, not moved",
         sets && fi_sets ? "ok" : "FAILED", fi_sets ? "READY (F4s: Phase 2 FI+OF, run dry by fsr4/fsr4_f4s.inc)" : "not available",
         FSR3_MW, FSR3_MH);
    if (!sets || !fi_sets)
    {
        vkDestroyDescriptorPool(device, g_fsr3_pool, nullptr); /* its sets with it */
        g_fsr3_pool = VK_NULL_HANDLE;
        fsr3_drop(device);
    }
#else
    if (fi_sets)
        flog(L, "fsr3: UI motion sets -> %s\n",
             g_fsr3_set_uimo[0] && g_fsr3_set_uimo[1] && g_fsr3_set_uimo[2] ? "ok" : "FAILED (UI is held, not moved)");
    flog(L, "fsr3: descriptor sets -> OF %s, FI %s; %s (/data/ps5-fg-fsr3 or menu Generator -> FSR3)\n",
         sets ? "ok" : "FAILED", fi_sets ? "ok" : "fallback-OF",
         fi_sets ? "READY (Phase 2 Fast Tiled FI+OF, barrier-batched)" : (sets ? "READY (Phase 1 OF-only)" : "not available"));
#endif
}

/* the resolve sets over the sharpening pass's three pictures (post_rcas.inc calls this once both exist) */
static bool fsr3_post_sets(VkDevice device, VkDescriptorPool pool, const VkImageView post_view[3])
{
    if (FSR3_F4S || !g_fsr3_fi_ready || !g_backend)
        return false; /* F4s: an FSR4 build sharpens in FSR4's chain */
    const VkDescriptorType SI = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, ST = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                           CS = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    fg_writer w;
    bool ok = true;
    for (int r = 0; r < 3; r++)
        for (int dms = 0; dms < 3; dms++)
            for (int g = 0; g < 2; g++)
                for (int target = 0; target < 2; target++)
                {
                    const VkImageView out = g_backend->OutputView((uint32_t)g, (uint32_t)target);
                    const VkImageView ofv = (g == 0) ? g_fsr3_of_ab : g_fsr3_of_ab1;
                    VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
                    ai.descriptorPool = pool;
                    ai.descriptorSetCount = 1;
                    ai.pSetLayouts = &g_fsr3_dsl[FSR3_P_FI_RESOLVE_HW];
                    VkDescriptorSet set = VK_NULL_HANDLE;
                    if (!out || vkAllocateDescriptorSets(device, &ai, &set) != VK_SUCCESS || !set)
                    {
                        ok = false;
                        continue;
                    }
                    g_fsr3_set_fi_resolve_post[r][dms][g][target] = set;
                    w.begin(set);
                    w.image(CS, post_view[(r + 2) % 3], g_fsr3_sampler);
                    w.image(CS, post_view[r], g_fsr3_sampler);
                    w.image(CS, ofv, g_fsr3_sampler);
                    w.image(SI, g_fg_lvl[g][1]);
                    w.image(SI, g_fsr3_dm[(dms + 2) % 3]);
                    w.image(SI, g_fsr3_dm[dms]);
                    w.buffer(g_fg_tags, FG_TAGS_BYTES); /* the UI masks' tags are 16.. (was 64 bytes: out of range) */
                    w.image(ST, out);
                    w.buffer(g_fg_masks, FG_MASK_BYTES); /* binding 8, as the unsharpened sets (was left unwritten) */
                    w.commit(device);
                }
    g_fsr3_post_sets = ok;
    return ok;
}

/* FSR3 is built the first time it is selected, not at start-up (2026-12-01, the owner's Pro 13.00): its 17 pipelines
 * and ~24 MB were made for every player, MOTION and LSFG included, and its largest resolve took the game down inside
 * the shader compiler there. module_start only leaves the device and allocator here (fsr3_defer); fsr3_poll builds it
 * on the frame worker when /data/ps5-fg-fsr3 first appears (frame generation pauses for those ~2 s), once a session.
 * Until it is ready - or when it could not be built - MOTION stays on (fsr3_active, mvfg_poll). */
static VkDevice g_fsr3_dev = VK_NULL_HANDLE;
static VmaAllocator g_fsr3_alloc = VK_NULL_HANDLE;
static bool g_fsr3_tried = false;
static void fsr3_defer(VkDevice device, VmaAllocator allocator)
{
    g_fsr3_dev = device;
    g_fsr3_alloc = allocator;
}
/* FSR3 selected and running (mvfg_poll: MOTION off only then) */
static bool fsr3_active(void)
{
    return g_fsr3_on && g_fsr3_ready;
}
/* F6e (upstream 91036c2): the car bumper fix's live opt-out, read by both stores - fsr3_poll below (FSR3 from
 * /data/ps5-fg-fsr3) and f4s_poll (the diet store, for which fsr3_poll returns at once) */
static void fsr3_poll_fillfix(void)
{
    const bool fillfix = !sw_on("/data/ps5-fg-fsr3-nofillfix");
    if (fillfix != g_fsr3_fillfix || !g_fsr3_fillfix_said)
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "live: FSR3 hole fill + motion check %s\n",
             fillfix ? "ON (holes from A's own vectors, other objects' samples thrown out; /data/ps5-fg-fsr3-nofillfix = off)"
                     : "OFF: the old fill (/data/ps5-fg-fsr3-nofillfix)");
    g_fsr3_fillfix = fillfix;
    g_fsr3_fillfix_said = true;
}
/* F6e (upstream 02a1aaf): #145's three parts' live opt-outs, read by both stores (as fsr3_poll_fillfix) */
static void fsr3_poll_5s(void)
{
    static const struct { volatile bool *on; const char *sw, *what; } k5s[3] = {
        {&g_fsr3_shold, "/data/ps5-fg-fsr3-noshadowhold", "shadow hold (MOTION's r17 / r18)"},
        {&g_fsr3_crl, "/data/ps5-fg-fsr3-nocarrelight", "re-light around the car (in a car only)"},
        {&g_fsr3_croad, "/data/ps5-fg-fsr3-nocarroad", "road behind the car + one-warp bands re-lit"}};
    for (int i = 0; i < 3; ++i)
    {
        const bool on = !sw_on(k5s[i].sw);
        if (on != *k5s[i].on || !g_fsr3_5s_said)
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "live: FSR3 %s %s (%s)\n", k5s[i].what, on ? "ON" : "OFF", k5s[i].sw);
        *k5s[i].on = on;
    }
    g_fsr3_5s_said = true;
}
static void fsr3_poll(void)
{
    /* F4s: an FSR4 build builds and runs FSR3 from fsr4/fsr4_f4s.inc only (/data/ps5-fg-f4s-ms, dry: its frames are not
     * shown before step 4) - never from this flag, which a session of another build may have left */
    if (G6_FSR4_F4)
        return;
    const bool flag = sw_on("/data/ps5-fg-fsr3");
    if (flag && !g_fsr3_tried && g_fsr3_dev != VK_NULL_HANDLE)
    {
        g_fsr3_tried = true;
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr3: selected - building it now (once a session; frame generation pauses "
                                     "meanwhile)\n");
        lsfg_heap_scope(1); /* the compiler's small blocks from our own arena, not the game's heap (heap.cpp) */
        fsr3_init(g_fsr3_dev, g_fsr3_alloc);
        lsfg_heap_scope(-1);
        if (!g_fsr3_ready)
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr3: could not be built - MOTION stays on (see the fsr3: lines above)\n");
    }
    /* the diagnostic switches only while FSR3 can run: three stat() calls less per poll for everyone else */
    if (g_fsr3_ready && flag)
    {
        const bool noof = sw_on("/data/ps5-fg-fsr3-noof");
        if (noof != g_fsr3_noof)
        {
            g_fsr3_noof = noof;
            g_fsr3_last_seq = ~0ull; /* the OF pyramid was not kept up while it was off: restart the history */
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "live: FSR3 Optical Flow passes %s (/data/ps5-fg-fsr3-noof)\n",
                 noof ? "OFF (FI resolve only)" : "ON");
        }
        const bool allb = sw_on("/data/ps5-fg-fsr3-allbarriers");
        if (allb != g_fsr3_allbarriers)
        {
            g_fsr3_allbarriers = allb;
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "live: FSR3 barrier batching %s (/data/ps5-fg-fsr3-allbarriers)\n",
                 allb ? "OFF (barrier after every dispatch)" : "ON (grouped dispatches)");
        }
        const bool dbg = sw_on("/data/ps5-fg-fsr3-dbg");
        if (dbg != g_fsr3_dbg)
        {
            g_fsr3_dbg = dbg;
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "live: FSR3 debug view %s (/data/ps5-fg-fsr3-dbg)\n",
                 dbg ? "ON (generated pixels tinted by resolve branch)" : "off");
        }
        fsr3_poll_fillfix();
        fsr3_poll_5s();
        static bool st_logged = false;
        const bool stilltext = !sw_on("/data/ps5-fg-fsr3-nostilltext");
        if (stilltext != g_fsr3_stilltext || !st_logged)
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "live: fsr3 still text held %s\n",
                 stilltext ? "on (subtitles and prompts over warped road are held: TEST 5S still_ui)"
                           : "OFF (/data/ps5-fg-fsr3-nostilltext)");
        g_fsr3_stilltext = stilltext;
        st_logged = true;
        const bool shmove = sw_on("/data/ps5-fg-fsr3-shadowmove");
        if (shmove != g_fsr3_shmove)
        {
            g_fsr3_shmove = shmove;
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "live: FSR3 shadow on moving ground %s (/data/ps5-fg-fsr3-shadowmove)\n",
                 shmove ? "on - but compiled out of this build (fi_resolve.comp FSR3_SHADOW_MOVE=0)" : "off");
        }
    }
    const bool want = g_fsr3_ready && flag;
    if (want == g_fsr3_on)
        return;
    g_fsr3_on = want;
    g_fsr3_switches++;
    g_fsr3_last_seq = ~0ull;
    if (!want && g_backend)
        g_backend->Reset();
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "live: FSR3 %s\n",
         want ? (g_fsr3_fi_ready
                     ? "ON (Phase 2: AMD FidelityFX FSR 3.1 Fast Tiled FI + OF, barrier-batched)"
                     : "ON (Phase 1: AMD FidelityFX Optical Flow v5, HDR+SDR)")
              : "off");
}

/* Dispatch helper with selective per-group barrier emission: independent dispatches write disjoint images/buffers
 * with CS_PARTIAL_FLUSH only, while the group's final dispatch emits the full EOP + GLV_INV|GL1_INV barrier. */
static void fsr3_dispatch_ex(VkCommandBuffer cmd, int pass, VkDescriptorSet set, const fsr3_push &pc,
                             uint32_t gx, uint32_t gy, uint32_t gz, bool barrier)
{
    const bool suppress = !barrier && !g_fsr3_allbarriers && g_vkdevice != VK_NULL_HANDLE && (g_driver_flags & 2u) == 0u;
    if (suppress)
        ps5vk_ps5_set_flags(g_vkdevice, g_driver_flags | 2u);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_fsr3_pipe[pass]);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_fsr3_playout[pass], 0, 1, &set, 0, nullptr);
    vkCmdPushConstants(cmd, g_fsr3_playout[pass], VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(pc), &pc);
    vkCmdDispatch(cmd, gx, gy, gz);
    if (suppress)
        ps5vk_ps5_set_flags(g_vkdevice, g_driver_flags);
}

static void fsr3_dispatch(VkCommandBuffer cmd, int pass, VkDescriptorSet set, const fsr3_push &pc,
                          uint32_t gx, uint32_t gy, uint32_t gz)
{
    fsr3_dispatch_ex(cmd, pass, set, pc, gx, gy, gz, true);
}

static void fsr3_fg_dispatch(VkCommandBuffer cmd, int pass, VkDescriptorSet set, const fg_push &pc,
                             uint32_t w, uint32_t h, bool barrier)
{
    const bool suppress = !barrier && !g_fsr3_allbarriers && g_vkdevice != VK_NULL_HANDLE && (g_driver_flags & 2u) == 0u;
    if (suppress)
        ps5vk_ps5_set_flags(g_vkdevice, g_driver_flags | 2u);
    fg_dispatch(cmd, pass, set, pc, w, h);
    if (suppress)
        ps5vk_ps5_set_flags(g_vkdevice, g_driver_flags);
}

/* the resolve's pass for this block. Sharpened once with hardware 10-bit (post_rcas.inc): every view the passes before
 * it read is the ring's, so only now, after them, do the two pictures it reads take the ring's 2_10_10_10 words
 * (lsfg_hdr.inc); if they cannot, nothing of ours is installed and it resolves in software (bit 0, pass 16). */
/* F6e (upstream 02a1aaf, PR #145): pass 16 (the SW HDR resolve) is built the first time a block needs it - once a session,
 * under the compiler's own arena as fsr3_init; false: it is not there (failed, logged once) */
static bool fsr3_sw_resolve_ready(void)
{
    if (g_fsr3_pipe[FSR3_P_FI_RESOLVE_SW] != VK_NULL_HANDLE)
        return true;
    static bool tried = false;
    if (!tried && g_fsr3_dev != VK_NULL_HANDLE)
    {
        tried = true;
        const VkDescriptorType CS = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, SI = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                               SB = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, ST = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        const VkDescriptorType t_fi_resolve[] = {CS, CS, CS, SI, SI, SI, SB, ST, SB}; /* as fsr3_init's */
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr3: SW HDR resolve (pass 16) needed - building it now\n");
        const uint64_t c0 = tsc();
        lsfg_heap_scope(1);
        const bool ok = fsr3_pass(g_fsr3_dev, FSR3_P_FI_RESOLVE_SW, t_fi_resolve, 9);
        lsfg_heap_scope(-1);
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr3: SW HDR resolve -> %s (%llu ms)\n", ok ? "ok" : "FAILED: no FSR3 frames in the SW HDR mode this session",
             (unsigned long long)(TSC_NS(c0, tsc()) / 1000000ull));
    }
    return g_fsr3_pipe[FSR3_P_FI_RESOLVE_SW] != VK_NULL_HANDLE;
}
static int fsr3_post_res_pass(int res_pass, uint32_t r, uint32_t gens, uint32_t target, uint32_t *flags)
{
    if (!g_fsr3_post_pre || !g_fsr3_hw_hdr || fsr3_post_hw_views(r, gens, target))
        return res_pass;
    /* F6e: no SW resolve (its lazy build failed) - this block's resolves read the unsharpened pictures through the HW
     * views instead (upstream would bind the missing pipeline here) */
    if (!fsr3_sw_resolve_ready())
    {
        g_fsr3_post_pre = false;
        return res_pass;
    }
    *flags |= 1u;
    return FSR3_P_FI_RESOLVE_SW;
}

static bool fsr3_record(VkCommandBuffer cmd, uint64_t seq, uint32_t gens, uint32_t target)
{
    /* an HDR switch changes how every frame is encoded: the history's frames are the other encoding */
    static bool s_hdr = false;
    if (g_fg_hdr != s_hdr)
    {
        s_hdr = g_fg_hdr;
        g_fsr3_last_seq = ~0ull;
    }
#if FSR3_F4S
    /* F4s (design 4.2): 10-bit in software only - the resolve's pass 16 and of_luma's flags & 1 unpack the display
     * buffer's words themselves (lsfg_hdr.inc's 2_10_10_10 views would go on ring images the diet store does not have) */
    g_fsr3_hw_hdr = false;
#endif
    const uint64_t count = g_backend->Advance();
    const uint32_t r = (uint32_t)(count % 3ull);
    const uint32_t cur = (uint32_t)(count & 1ull);
#if FSR3_F4S
    /* F5d S4: three on the x4 store once its passes and sets are there (f4s_fsr3_block asks for them only then) */
    const uint32_t gens_max = g_fsr3_x4_sets ? 3u : 2u;
#else
    const uint32_t gens_max = 2u;
#endif
    if (gens < 1u || gens > gens_max)
        gens = 1u;
    /* F5d: a block with three generated frames runs the FSR3_X4 passes (a third field, key slot and level 1); one or
     * two run passes 8..13 / 17 as before */
    const bool x4 = gens == 3u;

    if (FSR3_F4S && g_fg_copy)
        return false; /* F4s: no copy path of its own (no warp sets); fsr4_f4s.inc gives these blocks to MOTION */
    if (g_fg_copy)
    {
        fsr3_push pc = {};
        pc.flags = (g_fg_hdr ? 1u : 0u) | 2u;
        pc.w = FSR3_OW;
        pc.h = FSR3_OH;
        pc.seq = (uint32_t)seq;
        for (uint32_t g = 0; g < gens; g++)
        {
            pc.t = gens == 2u ? (g == 0u ? 1.0f / 3.0f : 2.0f / 3.0f) : 0.5f;
            fsr3_dispatch_ex(cmd, FSR3_P_WARP, g_fsr3_set_warp[r][g][target & 1u], pc,
                             (FSR3_OW + 7u) / 8u, (FSR3_OH + 7u) / 8u, 1u, g + 1u == gens);
        }
        g_fsr3_blocks++;
        g_fsr3_gen_blocks++;
        return true;
    }

    const bool sw_hdr = g_fg_hdr && !g_fsr3_hw_hdr;

    /* ==================== PHASE 2: FAST TILED FSR 3.1 (720P DUAL-DEPTH MV + SPD + 1-DIR OF) ==================== */
    if (g_fsr3_fi_ready)
    {
        uint32_t words[3][8];
        uint64_t in[22];
        if (!mv_snapshot(words, in))
        {
            /* Upscaler has not run yet: present real frame cleanly with 0 dispatches (matches mvfg/LSFG pacing). */
            g_fsr3_last_seq = ~0ull;
            return false;
        }

        ps5vk_ps5_set_raw_view(g_mv_views[0], words[0]);
        ps5vk_ps5_set_raw_view(g_mv_views[1], words[1]);
        uint32_t rw = 0, rh = 0;
        if (!fg_render_size(words, &rw, &rh)) /* mvfg.inc: outside 256x144..2560x1440 -> real frames */
        {
            g_fsr3_last_seq = ~0ull;
            return false;
        }
        fg_bad_count(1, "fsr3");

        /* (review of #158) one primed block, as before: every dmPrev read in fi_resolve.comp checks the slot's frame tag
         * and falls back to B's depth when it is old, and a second primed block costs a generated frame per restart */
        /* F4q diet: and P holds frame seq - 1 only when the block of seq - 1 ran and copied it there (as MOTION) */
        const bool first = (g_fsr3_last_seq != seq - 1ull) || (count < 1ull) || (g_f4q_diet && !g_f4q_prev_ok);
        g_fsr3_last_seq = seq;
        g_fsr3_blocks++;

        const uint64_t calls = g_mv_calls;
        const uint64_t new_calls = calls - g_fg_calls_seen;
        g_fg_calls_seen = calls;
        g_fg_call_hist[new_calls < 3 ? new_calls : 3]++;
        g_fg_zero_run = new_calls ? 0u : g_fg_zero_run + 1u;
        const bool stale = g_fg_stale_on && g_fg_zero_run >= FG_STALE_RUN;
        g_fg_stale_blocks += stale;
        const uint64_t cuts = g_mv_cuts;
        const bool cut = g_fg_cut_on && cuts != g_fg_cuts_seen && new_calls != 0;
        g_fg_cuts_seen = cuts;
        g_fg_cut_blocks += cut;

        const bool active = !first && !stale && !cut;
        const bool run_of = !g_fsr3_noof;
#if FSR3_F4S
        /* generated frame g at (g + 1) / (gens + 1): 1/2; 1/3, 2/3 as always; F5d: 1/4, 2/4, 3/4 (f5_pick.h f5_gen_t,
         * host-tested: x2 and x3 get the exact floats they had) */
        const float tg[3] = {f5_gen_t(0u, gens), f5_gen_t(1u, gens), f5_gen_t(2u, gens)};
#else
        const float tg[3] = {gens == 2u ? (1.0f / 3.0f) : 0.5f, 2.0f / 3.0f, 2.0f / 3.0f};
#endif
        const float t0 = tg[0];
        const float t1 = gens >= 2u ? tg[1] : 2.0f / 3.0f; /* one: unread, MOTION's push (passes 5, 7) carries it as before */

        fsr3_push pc = {};
        pc.rw = rw;
        pc.rh = rh;
        pc.num_levels = FSR3_LEVELS;
        pc.seq = (uint32_t)seq;
        pc.flags = (sw_hdr ? 1u : 0u) | (g_fg_hud_mask ? 4u : 0u) | (first ? 16u : 0u) |
                   (g_fg_hud_extra ? 32u : 0u) | (g_fg_hud_always ? 64u : 0u) | (g_fg_hdr ? 128u : 0u) |
                   (!run_of ? 256u : 0u) | (active ? 512u : 0u) | ((stale || cut) ? 8u : 0u) | (cut ? 1024u : 0u) |
                   (g_fsr3_dbg ? 2048u : 0u);
        /* the exact UI masks (mvfg.inc phase 2): bit 12 = use them (the shader still checks both slots' tags),
         * bit 13 = the debug tint. The mask pass and its self-check run only in an active block. */
        const bool uim = mvfg_uimask_can();
        if (uim && g_fg_uimask_on)
            pc.flags |= 4096u;
        if (uim && g_fg_uimask_debug)
            pc.flags |= 8192u;
        if (uim && g_fg_uim_fallback)
            pc.flags |= 0x80000000u; /* bit 31 (F4y Y2): a frame without its own mask borrows the newest (mask_newest) */
        if (g_fsr3_shmove)
            pc.flags |= 131072u; /* bit 17: fi_resolve's shadow_move() */
        if (g_fsr3_fillfix)
            pc.flags |= 262144u; /* bit 18: fi_resolve's fill_fix() */
        if (g_fsr3_stilltext)
            pc.flags |= 32768u; /* bit 15 (F4y Y5): fi_resolve's still_ui() */
        /* F6e (upstream ed16e10 / 86b8991, e072fcc, c8398e4, 02a1aaf): MOTION's switches (mvfg.inc) cover FSR3's too */
        if (g_fg_shadow_edge)
            pc.flags |= 2097152u; /* bit 21: fi_resolve's shadow_edge() (TEST 5H / 5J; /data/ps5-fg-noshadowedge) */
        if (g_fg_no_exitfix)
            pc.flags |= 4194304u; /* bit 22: no exit-band carry (TEST 5O3; /data/ps5-fg-noexitfix) */
        if (g_fg_exit_debug)
            pc.flags |= 8388608u; /* bit 23: the exit band tinted (/data/ps5-fg-exitdebug) */
        if (g_fg_no_edgetol)
            pc.flags |= 16777216u; /* bit 24: no edge tolerance for B (TEST 5R; /data/ps5-fg-noedgetol) */
        if (g_fg_no_seamfeather)
            pc.flags |= 33554432u; /* bit 25: the exit band's seam not feathered / matched (TEST 5R; noseamfeather) */
        if (g_fg_no_bandgain)
            pc.flags |= 67108864u; /* bit 26: the exit band's brightness not matched (TEST 5R; nobandgain) */
        if (g_fsr3_shold)
            pc.flags |= 134217728u; /* bit 27: shadow_hold() (TEST 5S, PR #145; fsr3-noshadowhold) */
        if (g_fsr3_crl)
            pc.flags |= 268435456u; /* bit 28: car_relight() (TEST 5S, PR #145; fsr3-nocarrelight) */
        if (g_fsr3_croad)
            pc.flags |= 536870912u; /* bit 29: car_road() (TEST 5S, PR #145; fsr3-nocarroad) */

        const uint32_t next_slot = (uint32_t)((seq + 1ull) % 3ull);
        const uint32_t curr_slot = (uint32_t)(seq % 3ull);
        const uint32_t mv_gx = (FSR3_MW + 7u) / 8u, mv_gy = (FSR3_MH + 7u) / 8u;

        /* frame seq+1's motion + depth (owner's Pro, PSSR on, 2026-12-04: FSR3 ghosted around the character and did not
         * feel like 120; TAA mode was fine). With PSSR the live images this block would read have long been reused by
         * PSSR and the frames after it, so pass 17 reads MOTION's early snapshot of frame seq+1 instead - copied in the
         * game's own stream before PSSR (mvfg.inc es_record), the same copy MOTION reads - at the size kept with it.
         * The Pro's TAA mode has an early snapshot too (es_fallback_insert, after the upscaler's apply), so FSR3 reads it
         * there as well. Without one for that frame (base PS5, a Pro with PSSR off and no TAA mode, /data/ps5-fg-
         * noearlysnap) pass 11 reads the live images as before. */
        const VkDescriptorSet snap_set = x4 ? g_fsr3_set_mv_prep_snap_x4[next_slot] : g_fsr3_set_mv_prep_snap[next_slot];
        const bool from_snap = g_fsr3_snap_ok && snap_set != VK_NULL_HANDLE && es_early(seq) &&
                               g_fg_slot_seq[next_slot] == seq + 1ull && g_fg_slot_w[next_slot] != 0u &&
                               g_fg_slot_h[next_slot] != 0u;
        /* F5d: three generated frames - passes 24 / 21, which clear the third slot and level 1 as well */
        const int mv_pass = from_snap ? (x4 ? FSR3_P_MV_PREP_SNAP_X4 : FSR3_P_MV_PREP_SNAP)
                                      : (x4 ? FSR3_P_MV_PREP_X4 : FSR3_P_MV_PREP);
        const VkDescriptorSet mv_set = from_snap ? snap_set
                                                 : (x4 ? g_fsr3_set_mv_prep_x4[next_slot] : g_fsr3_set_mv_prep[next_slot]);
        if (from_snap)
        {
            pc.rw = g_fg_slot_w[next_slot];
            pc.rh = g_fg_slot_h[next_slot];
            g_fsr3_snap_blocks++;
        }
        else
            g_fsr3_live_blocks++;
        static int said_src = -1, said_n = 0;
        if (said_src != (int)from_snap && said_n < 16)
        {
            said_src = (int)from_snap;
            said_n++;
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr3: frame %llu: motion + depth %s\n",
                 (unsigned long long)seq,
                 from_snap ? "from the early snapshot (the copy MOTION reads, made in the game's stream)"
                           : "from the game's live images (no early snapshot for this frame)");
        }

        /* First block after startup / generator switch / missed frame: prime dm[next_slot] + cur luma pyramid
         * and return false so only the real frame is presented (no stale frameA flash or extra VideoOut flips!). */
        if (first)
        {
            pc.dir = gens;
            pc.w = FSR3_MW;
            pc.h = FSR3_MH;
            fsr3_dispatch_ex(cmd, mv_pass, mv_set, pc, mv_gx, mv_gy, 1u, !run_of);
            if (run_of)
            {
                pc.level = 0u;
                pc.w = g_fsr3_lw[0];
                pc.h = g_fsr3_lh[0];
                fsr3_dispatch(cmd, FSR3_P_LUMA, g_fsr3_set_luma[r][cur], pc, (pc.w + 7u) / 8u, (pc.h + 7u) / 8u, 1u);
                for (int l = 0; l < FSR3_LEVELS - 1; l++)
                {
                    pc.level = (uint32_t)(l + 1);
                    pc.w = g_fsr3_lw[l + 1];
                    pc.h = g_fsr3_lh[l + 1];
                    fsr3_dispatch(cmd, FSR3_P_DOWN, g_fsr3_set_down[cur][l], pc, (pc.w + 7u) / 8u, (pc.h + 7u) / 8u, 1u);
                }
            }
            return false;
        }

        const int res_pass = sw_hdr ? FSR3_P_FI_RESOLVE_SW : FSR3_P_FI_RESOLVE_HW;
        /* F6e (upstream 02a1aaf): pass 16 built now if this is the first block that needs it; failed: no FSR3 frames in
         * the SW HDR mode this session */
        if (res_pass == FSR3_P_FI_RESOLVE_SW && !fsr3_sw_resolve_ready())
            return false;

        /* Menu / pause (stale) or camera cut: fast passthrough (keeps 120 fps stats counter steady, zero MV/OF work) */
        if (!active)
        {
            const bool prime_luma = !stale && run_of;
            pc.dir = gens;
            pc.w = FSR3_MW;
            pc.h = FSR3_MH;
            fsr3_dispatch_ex(cmd, mv_pass, mv_set, pc, mv_gx, mv_gy, 1u, !prime_luma);
            if (prime_luma)
            {
                pc.level = 0u;
                pc.w = g_fsr3_lw[0];
                pc.h = g_fsr3_lh[0];
                fsr3_dispatch(cmd, FSR3_P_LUMA, g_fsr3_set_luma[r][cur], pc, (pc.w + 7u) / 8u, (pc.h + 7u) / 8u, 1u);
                for (int l = 0; l < FSR3_LEVELS - 1; l++)
                {
                    pc.level = (uint32_t)(l + 1);
                    pc.w = g_fsr3_lw[l + 1];
                    pc.h = g_fsr3_lh[l + 1];
                    fsr3_dispatch(cmd, FSR3_P_DOWN, g_fsr3_set_down[cur][l], pc, (pc.w + 7u) / 8u, (pc.h + 7u) / 8u, 1u);
                }
            }
            pc.w = FSR3_OW;
            pc.h = FSR3_OH;
            const int rp = fsr3_post_res_pass(res_pass, r, gens, target, &pc.flags);
            for (uint32_t g = 0; g < gens; g++)
            {
                pc.t = tg[g]; /* t0, t1 (F5d: and t2) */
                pc.dir = g;
                fsr3_dispatch_ex(cmd, rp, fsr3_fi_set((uint32_t)r, (uint32_t)curr_slot, g, target & 1u), pc,
                                 (FSR3_OW + 7u) / 8u, (FSR3_OH + 7u) / 8u, 1u, g + 1u == gens);
            }
            g_fsr3_gen_blocks++;
            return true;
        }

        fg_push fpc = {};
        fpc.seq = (uint32_t)seq;
        fpc.ntimes = gens;
        fpc.t0 = t0;
        fpc.t1 = t1;
        fpc.hud_mask = (g_fg_hud_mask ? 1u : 0u) | (sw_hdr ? 2u : 0u) |
                       (g_fg_hud_extra ? 4u : 0u) | (g_fg_hud_always ? 16u : 0u) |
                       (g_fg_hdr ? 2048u : 0u) | 32768u; /* bit 15: #153's HUD rules in pass 7 (mvfg.comp ARC_HUD) */
        const bool has_hud = (fpc.hud_mask & 1u) != 0u;
        const uint32_t of_gx = (g_fsr3_fw[0] + 7u) / 8u, of_gy = (g_fsr3_fh[0] + 7u) / 8u;

        /* Group 1: MV snapshot+clear (720p) + OF luma L0 (270p) + OF keys clear (60x34) + HUD Pass 7 half_ 0 */
        pc.dir = gens;
        pc.w = FSR3_MW;
        pc.h = FSR3_MH;
        fsr3_dispatch_ex(cmd, mv_pass, mv_set, pc, mv_gx, mv_gy, 1u, !run_of && !has_hud);
        if (run_of)
        {
            pc.level = 0u;
            pc.w = g_fsr3_lw[0];
            pc.h = g_fsr3_lh[0];
            fsr3_dispatch_ex(cmd, FSR3_P_LUMA, g_fsr3_set_luma[r][cur], pc, (pc.w + 7u) / 8u, (pc.h + 7u) / 8u, 1u, false);

            pc.dir = gens;
            pc.w = g_fsr3_fw[0];
            pc.h = g_fsr3_fh[0];
            fsr3_dispatch_ex(cmd, x4 ? FSR3_P_FI_OF_CLEAR_X4 : FSR3_P_FI_OF_CLEAR,
                             x4 ? g_fsr3_set_of_clear_x4 : g_fsr3_set_of_clear, pc, of_gx, of_gy, 1u, !has_hud);
        }
        if (has_hud)
        {
            fpc.half_ = 0u;
            fsr3_fg_dispatch(cmd, 7, g_fg_set_resolve[r][0][target & 1u], fpc, 1u, 1u, true);
        }

        /* Group 2: MV scatter atomic keys (720p) + OF luma L0->L1 + HUD Pass 7 half_ 1 */
        pc.dir = gens;
        pc.t = t0;
        pc.w = FSR3_MW;
        pc.h = FSR3_MH;
        fsr3_dispatch_ex(cmd, x4 ? FSR3_P_MV_SKEYS_X4 : FSR3_P_MV_SKEYS,
                         x4 ? g_fsr3_set_mv_skeys_x4[curr_slot] : g_fsr3_set_mv_skeys[curr_slot], pc, mv_gx, mv_gy, 1u,
                         !run_of && !has_hud);
        if (run_of)
        {
            pc.level = 1u;
            pc.w = g_fsr3_lw[1];
            pc.h = g_fsr3_lh[1];
            fsr3_dispatch_ex(cmd, FSR3_P_DOWN, g_fsr3_set_down[cur][0], pc, (pc.w + 7u) / 8u, (pc.h + 7u) / 8u, 1u, !has_hud);
        }
        if (has_hud)
        {
            fpc.half_ = 1u;
            fsr3_fg_dispatch(cmd, 7, g_fg_set_resolve[r][0][target & 1u], fpc, FG_HUD_GROUPS * 8u, 8u, true);
        }

        /* Group 3: MV scatter winners (720p) + OF luma L1->L2 */
        pc.dir = gens;
        pc.t = t0;
        pc.w = FSR3_MW;
        pc.h = FSR3_MH;
        fsr3_dispatch_ex(cmd, x4 ? FSR3_P_MV_SWRITE_X4 : FSR3_P_MV_SWRITE,
                         x4 ? g_fsr3_set_mv_swrite_x4[curr_slot] : g_fsr3_set_mv_swrite[curr_slot], pc, mv_gx, mv_gy, 1u,
                         !run_of);
        if (run_of)
        {
            pc.level = 2u;
            pc.w = g_fsr3_lw[2];
            pc.h = g_fsr3_lh[2];
            fsr3_dispatch_ex(cmd, FSR3_P_DOWN, g_fsr3_set_down[cur][1], pc, (pc.w + 7u) / 8u, (pc.h + 7u) / 8u, 1u, true);
        }

        /* Group 4: 4-level LDS SPD Down stage 0 (l1 -> l2..l5) + OF Search L2 */
        const uint32_t d4_gx0 = (g_fg_lvl_w[2] + 7u) / 8u, d4_gy0 = (g_fg_lvl_h[2] + 7u) / 8u;
        /* one pyramid a generated frame, the barrier after the last (F5d: h = 2 on the x4 store) */
        for (uint32_t h = 0; h < gens; h++)
            fsr3_dispatch_ex(cmd, FSR3_P_MV_DOWN4, g_fsr3_set_mv_down4[h][0], pc, d4_gx0, d4_gy0, 1u,
                             h + 1u == gens && !run_of);
        if (run_of)
        {
            pc.dir = 0u;
            pc.level = 2u;
            pc.w = g_fsr3_fw[2];
            pc.h = g_fsr3_fh[2];
            fsr3_dispatch_ex(cmd, FSR3_P_SEARCH, g_fsr3_set_search[cur][0][2], pc, pc.w, pc.h, 1u, true);
        }

        /* Group 5: 4-level LDS SPD Down stage 1 (l5 -> l6..l9) + OF Scale L2->L1 */
        const uint32_t d4_gx1 = (g_fg_lvl_w[6] + 7u) / 8u, d4_gy1 = (g_fg_lvl_h[6] + 7u) / 8u;
        for (uint32_t h = 0; h < gens; h++)
            fsr3_dispatch_ex(cmd, FSR3_P_MV_DOWN4, g_fsr3_set_mv_down4[h][1], pc, d4_gx1, d4_gy1, 1u,
                             h + 1u == gens && !run_of);
        if (run_of)
        {
            pc.dir = 0u;
            pc.level = 1u;
            pc.w = g_fsr3_fw[1];
            pc.h = g_fsr3_fh[1];
            fsr3_dispatch_ex(cmd, FSR3_P_SCALE, g_fsr3_set_scale_fast[cur][1], pc, (pc.w + 3u) / 4u, (pc.h + 3u) / 4u, 1u, true);
        }

        f4s_mark(cmd, F4S_MARK_A, false); /* F6g: the step stamp after group 5 */
        /* Groups 6..13: Pyramid Up (l = 8 -> 1 for h = 0 .. gens - 1) paired in lockstep with remaining 5 OF passes */
        for (int step = 0; step < 8; step++)
        {
            const int l = 8 - step;
            const bool has_of_step = run_of && (step < 5);
            fpc.rw = g_fg_lvl_w[l]; /* mvfg.comp pass 5: the level's size (FSR3 fills the whole FSR3_MW x FSR3_MH level 1) */
            fpc.rh = g_fg_lvl_h[l];
            for (uint32_t h = 0; h < gens; h++)
                fsr3_fg_dispatch(cmd, 5, g_fg_set_up[h][l], fpc, g_fg_lvl_w[l], g_fg_lvl_h[l],
                                 h + 1u == gens && !has_of_step);
            if (has_of_step)
            {
                if (step == 0)
                {
                    pc.dir = 0u;
                    pc.level = 1u;
                    pc.w = g_fsr3_fw[1];
                    pc.h = g_fsr3_fh[1];
                    fsr3_dispatch_ex(cmd, FSR3_P_SEARCH, g_fsr3_set_search[cur][0][1], pc, pc.w, pc.h, 1u, true);
                }
                else if (step == 1)
                {
                    pc.dir = 0u;
                    pc.level = 0u;
                    pc.w = g_fsr3_fw[0];
                    pc.h = g_fsr3_fh[0];
                    fsr3_dispatch_ex(cmd, FSR3_P_SCALE, g_fsr3_set_scale_fast[cur][0], pc, (pc.w + 3u) / 4u, (pc.h + 3u) / 4u, 1u, true);
                }
                else if (step == 2)
                {
                    pc.dir = 0u;
                    pc.level = 0u;
                    pc.w = g_fsr3_fw[0];
                    pc.h = g_fsr3_fh[0];
                    fsr3_dispatch_ex(cmd, FSR3_P_SEARCH, g_fsr3_set_search[cur][0][0], pc, pc.w, pc.h, 1u, true);
                }
                else if (step == 3)
                {
                    pc.dir = gens;
                    pc.t = t0;
                    pc.w = g_fsr3_fw[0];
                    pc.h = g_fsr3_fh[0];
                    fsr3_dispatch_ex(cmd, x4 ? FSR3_P_FI_OF_SCATTER_X4 : FSR3_P_FI_OF_SCATTER,
                                     x4 ? g_fsr3_set_of_scatter_x4[cur] : g_fsr3_set_of_scatter[cur], pc, of_gx, of_gy,
                                     1u, true);
                }
                else
                {
                    pc.dir = gens;
                    pc.t = t0;
                    pc.w = g_fsr3_fw[0];
                    pc.h = g_fsr3_fh[0];
                    fsr3_dispatch_ex(cmd, x4 ? FSR3_P_FI_OF_RESOLVE_X4 : FSR3_P_FI_OF_RESOLVE,
                                     x4 ? g_fsr3_set_of_resolve_x4 : g_fsr3_set_of_resolve, pc, of_gx, of_gy, 1u, true);
                }
            }
        }

        /* UI motion (mvfg.comp PASS 12 on frame seq's vectors, dm[curr_slot]): with the exact masks on, UI that moves
         * with the world (prompts, markers over their objects) is moved, not held - fi_resolve bit 14 */
        if ((pc.flags & 4096u) && g_fg_uimo_on && g_fsr3_set_uimo[curr_slot])
        {
            /* F5h: an x4 block's third time rides in pc.t (PASS 13 lists it with the second's: fi_resolve reads list
             * min(dir, 1)); fpc itself goes on to passes 5 and 7 unchanged */
            fg_push upc = fpc;
            if (x4)
                upc.t = tg[2];
            mvfg_uimo_tiles(cmd, 13, g_fsr3_set_uimo[curr_slot], upc); /* #163's 12 */
            pc.flags |= 16384u;
        }

        /* Group 14: Parallel 4K FSR 3.1 Resolve (g = 0 and g = 1 run back-to-back sharing hot L1/L2 caches!) */
        if (uim)
            mvfg_uimask_check(cmd, seq, g_fg_set_resolve[r][0][target & 1u], sw_hdr, g_fg_hdr);
        pc.w = FSR3_OW;
        pc.h = FSR3_OH;
        const int rp = fsr3_post_res_pass(res_pass, r, gens, target, &pc.flags);
        f4s_mark(cmd, F4S_MARK_RES, true); /* F4s: the timestamp in front of the 4K resolve (an active block) */
        for (uint32_t g = 0; g < gens; g++)
        {
            pc.t = tg[g]; /* t0, t1 (F5d: and t2 - output [0][2]) */
            pc.dir = g;
            fsr3_dispatch_ex(cmd, rp, fsr3_fi_set((uint32_t)r, (uint32_t)curr_slot, g, target & 1u), pc,
                             (FSR3_OW + 7u) / 8u, (FSR3_OH + 7u) / 8u, 1u, g + 1u == gens);
            /* F6g: the step stamps - after the first generated frame's resolve (it may still overlap the next one: no
             * barrier between them), and after the last (x2: the first is the last) */
            if (g == 0u)
                f4s_mark(cmd, F4S_MARK_B, false);
        }
        if (gens > 1u)
            f4s_mark(cmd, F4S_MARK_C, false);
        if (uim)
            mvfg_uimask_pass(cmd, seq); /* last: the game's UI for frame seq+1 is complete by now */
        g_fsr3_gen_blocks++;
        return true;
    }
    if (FSR3_F4S)
        return false; /* F4s: phase 2 only (fsr4_f4s.inc runs FSR3 only once it is FI-ready) */

    /* ==================== PHASE 1 FALLBACK: RGB-ONLY BIDIRECTIONAL OPTICAL FLOW ==================== */
    const bool first = (g_fsr3_last_seq != seq - 1ull) || (count < 1ull);
    g_fsr3_last_seq = seq;
    g_fsr3_blocks++;

    fsr3_push pc = {};
    pc.num_levels = FSR3_LEVELS;
    pc.seq = (uint32_t)seq;
    pc.flags = (sw_hdr ? 1u : 0u) | (g_fg_hud_mask ? 4u : 0u) | (first ? 16u : 0u) |
               (g_fg_hud_extra ? 32u : 0u) | (g_fg_hud_always ? 64u : 0u) | (g_fg_hdr ? 128u : 0u);

    pc.level = 0u;
    pc.w = g_fsr3_lw[0];
    pc.h = g_fsr3_lh[0];
    fsr3_dispatch(cmd, FSR3_P_LUMA, g_fsr3_set_luma[r][cur], pc,
                  (pc.w + 7u) / 8u, (pc.h + 7u) / 8u, 1u);
    for (int l = 0; l < FSR3_LEVELS - 1; l++)
    {
        pc.level = (uint32_t)(l + 1);
        pc.w = g_fsr3_lw[l + 1];
        pc.h = g_fsr3_lh[l + 1];
        fsr3_dispatch(cmd, FSR3_P_DOWN, g_fsr3_set_down[cur][l], pc,
                      (pc.w + 7u) / 8u, (pc.h + 7u) / 8u, 1u);
    }
    pc.level = 0u;
    pc.w = g_fsr3_lw[0];
    pc.h = g_fsr3_lh[0];
    fsr3_dispatch(cmd, FSR3_P_SCD, g_fsr3_set_scd[cur], pc, 3u, 3u, 1u);
    fsr3_dispatch(cmd, FSR3_P_SCD_FIN, g_fsr3_set_scd_fin, pc, 1u, 1u, 1u);

    if (first)
        return false;

    for (int pass_dir = 0; pass_dir < 2; pass_dir++)
    {
        const uint32_t dir = (pass_dir == 0) ? 1u : 0u;
        pc.dir = dir;
        for (int l = FSR3_LEVELS - 1; l >= 0; l--)
        {
            pc.level = (uint32_t)l;
            pc.w = g_fsr3_fw[l];
            pc.h = g_fsr3_fh[l];
            fsr3_dispatch(cmd, FSR3_P_SEARCH, g_fsr3_set_search[cur][dir][l], pc, pc.w, pc.h, 1u);
            fsr3_dispatch(cmd, FSR3_P_FILTER, g_fsr3_set_filter[dir][l], pc,
                          (pc.w + 7u) / 8u, (pc.h + 7u) / 8u, 1u);
            if (l > 0)
            {
                pc.level = (uint32_t)(l - 1);
                pc.w = g_fsr3_fw[l - 1];
                pc.h = g_fsr3_fh[l - 1];
                fsr3_dispatch(cmd, FSR3_P_SCALE, g_fsr3_set_scale[cur][dir][l - 1], pc,
                              (pc.w + 3u) / 4u, (pc.h + 3u) / 4u, 1u);
            }
        }
    }

    pc.level = 0u;
    pc.dir = 0u;
    pc.w = FSR3_OW;
    pc.h = FSR3_OH;
    for (uint32_t g = 0; g < gens; g++)
    {
        pc.t = gens == 2u ? (g == 0u ? 1.0f / 3.0f : 2.0f / 3.0f) : 0.5f;
        fsr3_dispatch_ex(cmd, FSR3_P_WARP, g_fsr3_set_warp[r][g][target & 1u], pc,
                         (FSR3_OW + 7u) / 8u, (FSR3_OH + 7u) / 8u, 1u, g + 1u == gens);
    }
    g_fsr3_gen_blocks++;
    return true;
}
