/* fsr4_f4.inc - F4 of the FSR4 fork (THIET-KE-FSR4-MVFG.md): the student chain on screen, in place of the game's TAA
 * output, switched live from the menu (Upscaling > Upscaler > FSR4, /data/ps5-fg-upscaler-fsr4).
 *
 * Built only with G6_FSR4_F4=1 (toolchain/fsr4/build-f1-wsl.sh), in the FULL module (menu, live upscaler switch);
 * frame generation is forced off in this build (loop_label_inline.inc: gens 0).
 *
 * FSR4 rides on GAME TAA's machinery (upscale_live.inc): the game renders small and its TAA upscales to the output,
 * as with GAME TAA. Then, each frame, right after the game's upscaler recorded its commands (mv_apply_hook), a block
 * built ahead by the frame worker is copied into the game's own command buffer: the exposure (1 small kernel), then
 * the kernels of the chain (13: the student; 14: the teacher), reading the game's colour / depth / motion through the game's own descriptors and
 * storing the result over the TAA's output, through its descriptor too. What the game does after its upscaler
 * (post-processing, UI) then runs on FSR4's picture. A frame without a block shows the TAA's picture: never a hole.
 * F4e: only rgb is replaced - the last kernel loads each texel's alpha and stores it back (up to F4d it stored 0; the
 * game's TAA writes real data there, F2b's dumps: mean ~4.7k, correlated with luminance, so something may read it).
 *
 * F4c: a second family, the TEACHER - FSR4-Lite FP16, chain fp16P5h, 14 kernels (Upscaler > FSR4 FULL,
 * /data/ps5-fg-upscaler-fsr4full) - for the same three pairs (P5h_q, P5h_4, P5h_4q), through the same insertion, the
 * same exposure kernel and the same 112-byte UBO (the two generators write the same struct). Only the chain picked
 * holds memory; FSR4 <-> FSR4 FULL frees one and builds the other (GAME TAA shows for those seconds). And a test
 * switch, /data/ps5-fg-fsr4-jitflip (menu: FSR4 jitter FLIPPED): the jitter negated in the UBO, for both families.
 *
 * F4d: both families also for the game's LAUNCH render profiles (Game patches > Launch resolution: BALANCED 2240x1260,
 * FAST 2112x1188, PERF 1984x1116, each into 2560x1440; the game then renders that size from boot and no live render
 * switch - no reset of the game's - is needed). They are the 1080p -> 1440p kernels as they are: the render size
 * reaches a chain through its UBO and the game's descriptors only, so all pairs of a family with the same output
 * share kernels, images and scratch. The negated jitter is now the default (the owner's eye on the console: clearly
 * less ghosting and flicker); the test row has four values (F4_FLAG_JIT_*).
 *
 * Three chains a family, by the live (render, output) pair: 1920x1080 -> 2560x1440 (S3_stuq), 1920x1080 -> 3840x2160
 * (S3_stu4) and 2560x1440 -> 3840x2160 (S3_stu4q; today's live upscaler switch renders 1080p or 720p at a 4K output,
 * upscale_live.inc's ul_switch_mode, so this pair only shows up once that offers 1440p). Any other pair: nothing is
 * inserted (the TAA shows). Only the pair in use holds memory; a change of pair frees the old chain (after the GPU ran
 * its last block) and builds the other (~2 s, the TAA shows meanwhile). The two 4K chains are the same kernels and
 * the same output-size images: going from one to the other keeps everything (f4_tick).
 *
 * Threads:
 *   frame worker (f4_poll twice a second, f4_tick every loop): every Vulkan call - compiles (one kernel a tick),
 *     allocations, and each frame's block: recorded into one of F4_RING command buffers and turned into words
 *     (ps5vk_ps5_build_inline), at most 2 blocks ahead of the game.
 *   the game's render thread (f4_apply_before / f4_apply_after, from mv_apply_hook): memory only - it compares the
 *     live descriptors with the ones the next block was built for, writes the frame's constants into the block's own
 *     UBO, and copies the words (sceAgcCbNop + memcpy). It never waits, allocates, logs or calls Vulkan.
 *   status thread: /data/ps5-fg-status.txt once a second (the OnionHEN Mod overlay), the counters every 15 s.
 *
 * In-stream order: every dispatch ps5vk records ends with a barrier (a RELEASE_MEM writing a fence value at the end of
 * the pipe + a wait for it). In a block replayed from the game's stream those must not use the device's fence: the
 * module's own queue (the menu's blend) writes it too, in another order, and a wait could then never pass. So the
 * block's barriers are rewritten to a fence of our own (a qword in the frame-label page) with values that rise in
 * build order = run order, and one more barrier opens the block: everything the game recorded before it (its TAA) has
 * finished and is in memory before the chain reads and overwrites it.
 *
 * Exposure: F2b measured it on the CPU from a readback (mean luminance; 1 inside 0.02..2.0, else 0.18 / mean). Here
 * the same formula runs on the GPU inside the block - no readback, nothing waits. F4f: ONE kernel, one dispatch of one
 * workgroup (f4_exp.comp); up to F4e it was two (f4_exp_a.comp, f4_exp_b.comp), each with its barrier in front of the
 * chain's first kernel. A block is now the chain's kernels + 1 dispatch, with as many in-stream barriers.
 * F4e: it follows the scene smoothly (1/16 of the way a frame, in the log domain) and the chain's history is never
 * reset for it, as FSR4 runs in a game whose auto-exposure drifts. Up to F4d it was held and moved in steps: only
 * when the scene changed by a stop, and the kernel then reset the chain's history itself - with GTA's mean of ~13 that
 * was a full reset at every stop (panning sky <-> street), on the GPU, counted nowhere. That is still there as
 * /data/ps5-fg-fsr4-exp-step (menu: FSR4 exposure STEP), to compare. Resets the GPU raised are now counted: the
 * render thread reads a block's reset word back when it takes that block's UBO again, 8 blocks later (f4_apply_after).
 * The game's own exposure is not used: where it lives in the upscaler's inputs was never identified. */

#define F4_LOG "/data/ps5-framegen-logs/ps5-fsr4-f4.txt"
#define F4_STATUS "/data/ps5-fg-status.txt"
#define F4_FLAG "/data/ps5-fg-upscaler-fsr4" /* the menu's Upscaler row: FSR4 (with /data/ps5-fg-upscaler-taa) */
#define F4_FLAG_FULL "/data/ps5-fg-upscaler-fsr4full" /* F4c: FSR4 FULL, the teacher chain (with ...-upscaler-taa) */
/* F4d: the jitter's sign in the UBO. No switch: BOTH components negated (the default since F4d). The three switches,
 * the first one found: as the game holds it / only x negated / only y negated. F4c's /data/ps5-fg-fsr4-jitflip may
 * still be on a console: it is not read any more and changes nothing. */
#define F4_FLAG_JIT_GAME "/data/ps5-fg-fsr4-jit-game"
#define F4_FLAG_JIT_X "/data/ps5-fg-fsr4-jit-x"
#define F4_FLAG_JIT_Y "/data/ps5-fg-fsr4-jit-y"
/* F4e: the exposure moves in steps of a stop and resets the chain's history (F4c / F4d); no switch: smoothly */
#define F4_FLAG_EXP_STEP "/data/ps5-fg-fsr4-exp-step"
#define F4_FLAG_NOTS "/data/ps5-fsr4-nots"   /* no GPU timestamps around the block */
/* F4f, EXPERIMENTAL, off unless the switch is there (menu: Game TAA under FSR4 = SKIP): the game's TAA is recorded
 * by the game as always, but on a frame where OUR block went into the stream its DISPATCH packets are turned into NOP
 * packets of the same length, so its compute does not run - the chain overwrites its output anyway. See the insertion
 * in f4_apply_after for when it patches and when it does not. Known side effects:
 *   - the output image's alpha is no longer written by the game: the chain's last kernel keeps the alpha it finds
 *     (F4e), which is then whatever an earlier frame left there;
 *   - the TAA's own history is not updated while frames are skipped: after SKIP -> RUN, after FSR4 -> GAME TAA, and on
 *     any single frame our block misses (not ready, other images, no room), the TAA runs on a stale history and its
 *     picture may ghost for a few frames;
 *   - anything else the upscaler's compute passes write besides the output image is not written either. */
#define F4_FLAG_SKIP_TAA "/data/ps5-fg-fsr4-skip-taa"
#define F4L(...) flog(F4_LOG, __VA_ARGS__)
#define F4_RING 8u
#define F4_MAX_WORDS 16384u
#define F4_HEAD 25u /* a timestamp (8) + the opening barrier (17) */
#define F4_TAIL 8u  /* a timestamp */
#define F4_KMAX 14 /* a chain's kernels at the most: the student has 13, the teacher 14 (pre, 12 passes, post) */
#define F4_NPIPE (F4_KMAX + 2) /* + the exposure kernel (F4f) + the RCAS kernel (F4l) */
#define F4_PIPE_EXP F4_KMAX
#define F4_PIPE_RCAS (F4_KMAX + 1) /* F4l: FSR4's own sharpening + F4u's colour grade: the last dispatch while either row is on */
#define F4_NOP1 0xffff1000u /* a one-word type-3 NOP */
/* F4f: the game's own TAA is timed too - one more timestamp packet (the block's own, 8 words) goes into the game's
 * command buffer BEFORE its upscaler records (f4_apply_before), only while a chain is live and the insertion is proven
 * (g_f4_layout == 1), and only with this much room left in the buffer (words), so that it is never these 8 words that
 * fill it */
#define F4_TAA_TS_ROOM 8192u

enum { F4K_SSBO, F4K_UBO, F4K_SIMG, F4K_TEX, F4K_SAMP };
enum
{
    F4R_HIST,
    F4R_VEL,
    F4R_DEPTH,
    F4R_COLOR,
    F4R_RECUR,
    F4R_EXP,
    F4R_REPROJ,
    F4R_SCRATCH,
    F4R_UBO,
    F4R_SAMP,
    F4R_OUT,
    F4R_W /* + the weight buffer's index */
};
struct f4_blob
{
    const char *name;
    const uint8_t *data;
    uint32_t bytes;
};
struct f4_bind
{
    uint16_t n;
    uint8_t kind, role;
};
struct f4_kern
{
    const char *name;
    const uint32_t *spv;
    uint32_t words, gx, gy, nb;
    f4_bind b[12];
};
struct f4_variant
{
    const char *name, *what;
    int family; /* 0: the student (menu FSR4), 1: the teacher (menu FSR4 FULL) */
    uint32_t ow, oh, lw, lh, scratch;
    int nk;
    f4_kern k[F4_KMAX];
};
#include "fsr4_f4_data.h"
static_assert(F4_MAXK <= F4_KMAX, "fsr4_f4_data.h: a chain with more kernels than F4_KMAX");
/* F4g: the student (FSR4) was trained for 1.333x-2.0x; a chain of it above 2.0x (720p into 4K, 3.0x) or at 1.0x (F4m,
 * native AA) runs, outside that range - the logs and the menu's pairs line say so. FSR4 FULL is FSR4's own model: 3.0x is its Ultra Performance */
/* F4m: render = output - FSR4 as native AA (the game's TAA does not upscale there; QUALITY 1440P + Render 1440P) */
static inline bool f4_native(const f4_variant &V)
{
    return V.lw == V.ow && V.lh == V.oh;
}
/* F4m: also 1.0x (native AA) is outside the student's trained range - unless its checkpoint was trained at 1.0 too
 * (t10n, 12-05: gen_f4_h.py F4_STU_NATIVE from the checkpoint's "trained scales") */
static inline bool f4_untrained(const f4_variant &V)
{
    return V.family == 0 && (V.oh > 2u * V.lh || (f4_native(V) && !F4_STU_NATIVE));
}

/* the four game images a block is built for, and the sizes the upscaler runs at */
struct f4_key
{
    uint32_t w[4][8]; /* colour, depth, motion, the TAA's output */
    uint32_t lw, lh, ow, oh;
};
enum { F4S_NONE = 0, F4S_READY = 1, F4S_CALLED = 2, F4S_MISSED = 3 };
struct f4_slot
{
    volatile int state;
    uint64_t seq;
    uint32_t words;
    int var;
    uint32_t build;
    void *ubo; /* this block's own 112-byte UBO, mapped */
    bool rcas; /* F4l: the block ends with the RCAS dispatch (F4u: RCAS and / or the colour grade) */
    /* F4e, the render thread's own (the worker never touches them): the block it last inserted from this slot (0:
     * none), the reset word it wrote into the UBO for it, and which UBO that was */
    uint64_t rt_seq;
    uint32_t rt_w18, rt_build;
    void *rt_ubo;
    f4_key key;
    uint32_t buf[F4_MAX_WORDS];
};
enum { F4P_NONE = 0, F4P_BUILDING, F4P_READY, F4P_DRAINING };

static struct
{
    VkDevice dev;
    VmaAllocator va;
    uint32_t qf;
    bool deferred, dead;
    int base, base_step; /* base: 0 not made, 1 made, -1 failed */
    VkCommandPool cpool;
    VkCommandBuffer cmd[F4_RING];
    VkDescriptorPool dpool;
    VkSampler samp;
    VkImage dimg[4]; /* 8x8 images whose views carry the game's descriptors: motion, depth, colour, TAA output */
    VmaAllocation dimg_a[4];
    VkImageView dview[4];
    VkImage ximg; /* the exposure: the 4x1 state */
    VmaAllocation ximg_a;
    VkImageView xview;
    VkPipeline pipe[F4_NPIPE];
    VkPipelineLayout pl[F4_NPIPE];
    VkDescriptorSetLayout dsl[F4_NPIPE];
    VkShaderModule sm[F4_NPIPE];
    /* the chain in use */
    int var, phase, step;
    bool failed[F4_NVAR];
    bool left_out[F4_NVAR]; /* F4c: a teacher pair the reservation has no room for (f4_defer) */
    VkImage vimg[3]; /* history, reprojected, recurrent */
    VmaAllocation vimg_a[3];
    VkImageView vview[3];
    VkBuffer scratch, wbuf[F4_NW], ubo[F4_RING];
    VmaAllocation scratch_a, wbuf_a[F4_NW], ubo_a[F4_RING];
    void *ubo_map[F4_RING];
    VkDescriptorSet set_mid[F4_KMAX], set_slot[F4_RING][4]; /* per block: pre, head, the exposure, RCAS (F4l) */
    uint64_t bytes, drain_t0, drain_calls;
    uint32_t build_id, fence_val;
    uint64_t next_call;
    /* the last descriptors seen, by apply call (the worker's prediction of the next frame's) */
    f4_key hk[4];
    uint64_t hk_call[4];
    bool said_key, said_barriers, said_first, said_profile, said_inflight;
    bool said_native; /* F4m: the native AA key line (render = output), again after each game reset */
    bool rcas_ok, said_rcas; /* F4l: the RCAS pipeline (and this chain's sets for it) are there; its first block said */
    /* F4b: the memory reserved at module start (one block, every chain's images and buffers are cut from it) */
    VmaPool pool;
    uint64_t pool_bytes, last_want;
    int mode_prev;
} g_f4;

static f4_slot g_f4_slots[F4_RING];
static volatile int g_f4_flag = 0;      /* the worker's poll: 0 no FSR4, 1 FSR4 (the student), 2 FSR4 FULL (the teacher) */
/* F4r (THIET-KE-F4R P3): a test factor on the motion's scale in the UBO (floats 8-9, 1/LW and 1/LH), per mille:
 * 1000 as before (the default, bit for bit); /data/ps5-fg-fsr4-mvk holds a number, clamped to -2000..2000. The kit's
 * render-switch set forces its own (g_f4r_mvk_force, F4R_MVK_NONE: not forced) */
#define F4R_MVK_FILE "/data/ps5-fg-fsr4-mvk"
#define F4R_MVK_NONE (-100000)
static volatile int g_f4r_mvk = 1000, g_f4r_mvk_force = F4R_MVK_NONE;
static inline int f4r_mvk_now(void)
{
    const int f = __atomic_load_n(&g_f4r_mvk_force, __ATOMIC_ACQUIRE);
    return f != F4R_MVK_NONE ? f : __atomic_load_n(&g_f4r_mvk, __ATOMIC_ACQUIRE);
}
/* a small number in a file (def: no file, or nothing readable in it) */
static int f4r_read_int(const char *path, int def)
{
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
        return def;
    char t[24];
    const ssize_t n = read(fd, t, sizeof(t) - 1u);
    close(fd);
    if (n <= 0)
        return def;
    t[n] = 0;
    char *e = nullptr;
    const long v = strtol(t, &e, 10);
    return e == t ? def : v < -2000 ? -2000 : v > 2000 ? 2000 : (int)v;
}
static volatile int g_f4_jitmode = 0;   /* F4d: 0 both negated (default), 1 as the game holds it, 2 x negated, 3 y negated */
static const char *const k_f4_jitname[4] = {"BOTH FLIPPED (the default)", "GAME: as the game holds it", "X FLIPPED",
                                            "Y FLIPPED"};
static volatile uint32_t g_f4_jit[2] = {0u, 0u}; /* the jitter last written into a UBO (float bits), for the log */
static volatile int g_f4_expmode = 0;   /* F4e: 0 the exposure moves smoothly (default), 1 in steps with a reset (F4d) */
static volatile int g_f4_live_var = -1; /* the chain whose blocks the render thread may insert */
static volatile int g_f4_layout = 0;    /* the game's command buffer: 0 not checked yet, 1 as expected, -1 not: off */
static volatile int g_f4_nots = 0;
/* F4l: the menu's Sharpness row (the /data/ps5-fg-rcas-low|med|high switches, f4_poll) drives FSR4's own RCAS, the
 * block's last dispatch: OFF / LOW / MED / HIGH = s 0 / 0.35 / 0.70 / 0.95 on AMD's 0..1 scale, the strength
 * exp2(-(2 - 2 s)) = 0 / 0.406 / 0.660 / 0.933 (the display RCAS of the plain mvfg builds used 0 / 0.40 / 0.68 / 0.92).
 * g_f4_sharp_force (F4k): -1 follows the menu, 0 forces OFF for the comparison's upscaler shots. */
static volatile int g_f4_sharp = 0;
static volatile int g_f4_sharp_force = -1;
static const float k_f4_sharp_s[4] = {0.0f, 0.35f, 0.70f, 0.95f};
static const float k_f4_sharp_con[4] = {0.0f, 0.40613f, 0.65975f, 0.93303f}; /* exp2(2 s - 2), as logged */
static const char *const k_f4_sharp_name[4] = {"OFF", "LOW", "MED", "HIGH"};
static inline int f4_sharp_now(void)
{
    const int f = __atomic_load_n(&g_f4_sharp_force, __ATOMIC_ACQUIRE);
    const int v = f >= 0 ? f : __atomic_load_n(&g_f4_sharp, __ATOMIC_ACQUIRE);
    return v < 0 ? 0 : v > 3 ? 3 : v;
}
/* F4u: the menu's Color & contrast row (the /data/ps5-fg-color-subtle|vivid|cinema switches, f4_poll) grades the
 * colour in the same last dispatch, after RCAS, on the game's TAA output while it is still scene-linear (before the
 * game's post, tonemap and HUD). OFF / SUBTLE / VIVID / CINEMA = contrast 0 / 0.16 / 0.26 / 0.42 (an S-curve in stops
 * around the exposure state's smoothed mean luminance, texel 1), vibrance 0 / 0.45 / 1.00 / 0.30 (design
 * THIET-KE-F4U-COLOR.md). The levels go to the kernel in UBO byte 100 (f4_grade_word): bits 0..9 contrast x 1000,
 * bits 10..20 vibrance x 1000, bit 31 the test split (/data/ps5-fg-color-split: the left half graded only).
 * g_f4_color_force (F4k): -1 follows the menu, 0..3 forces that level for the comparison's shots. */
static volatile int g_f4_color = 0;
static volatile int g_f4_color_force = -1;
static volatile int g_f4_color_split = 0;
static const float k_f4_color_con[4] = {0.0f, 0.16f, 0.26f, 0.42f};
static const float k_f4_color_vib[4] = {0.0f, 0.45f, 1.00f, 0.30f};
static const char *const k_f4_color_name[4] = {"OFF", "SUBTLE", "VIVID", "CINEMA"};
static inline int f4_color_now(void)
{
    const int f = __atomic_load_n(&g_f4_color_force, __ATOMIC_ACQUIRE);
    const int v = f >= 0 ? f : __atomic_load_n(&g_f4_color, __ATOMIC_ACQUIRE);
    return v < 0 ? 0 : v > 3 ? 3 : v;
}
/* the level's word without the split bit (also for the log) */
static inline uint32_t f4_grade_level_word(int lv)
{
    if (lv <= 0 || lv > 3)
        return 0u;
    const uint32_t con = (uint32_t)(k_f4_color_con[lv] * 1000.0f + 0.5f);
    const uint32_t vib = (uint32_t)(k_f4_color_vib[lv] * 1000.0f + 0.5f);
    return (con > 1023u ? 1023u : con) | (vib > 2047u ? 2047u : vib) << 10;
}
/* the render thread's read: atomics and constants only (no wait, no log, no Vulkan) */
static inline uint32_t f4_grade_word(void)
{
    const uint32_t w = f4_grade_level_word(f4_color_now());
    if (w == 0u)
        return 0u;
    return w | (__atomic_load_n(&g_f4_color_split, __ATOMIC_ACQUIRE) ? 0x80000000u : 0u);
}
static volatile int g_f4_skiptaa = 0;  /* F4f: 1 the game's TAA dispatches are skipped under our block (the switch) */
static volatile uint64_t g_f4_use = 1;  /* the next block the render thread takes (it alone writes this) */
/* F4e: render threads between "may I insert" and "inserted" (f4_apply_after). The worker frees a chain only while
 * this is 0, read after it took g_f4_live_var away: a thread held up for longer than the drain's 200 ms between taking
 * a block and noting it (last_seq) could else have its chain freed under it. The render thread only counts (one locked
 * add each way): it never waits. Both sides use the strongest ordering - the count goes up BEFORE g_f4_live_var is
 * read, g_f4_live_var goes to -1 BEFORE the count is read - so one of the two always sees the other. */
static volatile int g_f4_inflight = 0;
struct f4_inflight_scope
{
    f4_inflight_scope() { __atomic_add_fetch(&g_f4_inflight, 1, __ATOMIC_SEQ_CST); }
    ~f4_inflight_scope() { __atomic_sub_fetch(&g_f4_inflight, 1, __ATOMIC_SEQ_CST); }
    f4_inflight_scope(const f4_inflight_scope &) = delete;
    f4_inflight_scope &operator=(const f4_inflight_scope &) = delete;
};
static volatile uint64_t g_f4_built = 0; /* the last block built (the worker alone writes this) */
static struct
{
    volatile uint64_t calls, inserted, notready, keymiss, noroom, nocb, layout_bad, resets, words;
    volatile uint64_t last_seq; /* the last block inserted */
    volatile uint64_t builds, build_fails, key_bad, rebuilds;
    volatile uint64_t gpu_resets; /* F4e: resets f4_exp.comp raised (read back from the UBO), not the CPU's */
    volatile uint64_t taa_ts;     /* F4f: timestamps put in front of the game's upscaler */
    /* F4f, SKIP: frames whose TAA dispatches were turned into NOPs, how many packets that was, and frames on which
     * the block went in but the TAA's words did not pass the list (nothing patched, the TAA ran) */
    volatile uint64_t skip_frames, skip_disp, skip_refused;
    volatile uint64_t rcas_blocks; /* F4l: blocks with the RCAS dispatch that went into the game's stream */
    volatile uint64_t color_blocks; /* F4u: of those, blocks whose UBO carried a colour grade (byte 100 != 0) */
} g_f4c;
/* F4f: why SKIP did not patch, the first time (the render thread writes the fields, then `set`; said once) */
static struct
{
    volatile uint32_t set;
    uint32_t verdict, why_h, why_at, words, flags;
    uint64_t call;
    uint32_t nwait; /* F4h: the range's waits and their verdicts */
    struct
    {
        uint32_t at, ctl, ref, mask, why, wr_at, wr_op, wr_val;
        uint64_t addr;
    } wait[4];
} g_f4_skip_why;
/* the live sizes and descriptors, for the worker and the status file (a sequence lock: odd while written) */
static struct
{
    volatile uint64_t seq;
    f4_key key;
    uint64_t call, tsc;
} g_f4_pub;
/* the render thread's own */
static uint64_t g_f4_cb = 0, g_f4_up0 = 0, g_f4_fs_ok = 0, g_f4_ctx_ok = 0, g_f4_last_call = 0;
static int g_f4_taa_ts_bad = 0; /* F4f: sceAgcCbNop(8) did not move the pointer by 8 or 9: no more TAA timestamps */
/* F4e: the jitter's phase, a log only. f4_apply_after takes the jitter from the upscaler (+0xf8, +0xfc) AFTER the
 * game's apply; if the apply moves it on (its frame counter is +0x1c8, modulo +0x1c0; the jitter comes from the table
 * at +0x190 - fsr4_f2.inc, F3), that would be the next frame's. For the 12 apply calls after a chain became READY,
 * and after each change of the FSR4 jitter row, the render thread notes those words before and after the apply into
 * a ring (memory only, the upscaler object's own fields, which F3 read every frame); the status thread writes them. */
struct f4_jrec
{
    uint64_t call;
    uint32_t cnt[2], mod[2], jit[2][2]; /* [0] before the apply, [1] after it */
    uint32_t tab[4];                    /* +0x190..+0x19f after the apply, as they are */
    uint32_t ubo[2];                    /* the jitter written into the block's UBO (float bits) */
    uint32_t inserted;
};
#define F4_JLOG 32u
#define F4_JLOG_CALLS 12u
static f4_jrec g_f4_jlog[F4_JLOG];
static volatile uint64_t g_f4_jlog_w = 0;   /* records in the ring so far (the render thread alone writes) */
static volatile uint32_t g_f4_jlog_req = 0; /* the worker: a new value asks for F4_JLOG_CALLS more */
static f4_jrec g_f4_jpend;                  /* the render thread's: the call being noted */
static uint32_t g_f4_jlog_seen = 0, g_f4_jlog_left = 0;
static int g_f4_jopen = 0; /* 0 nothing, 1 the "before" half is in g_f4_jpend, 2 complete: goes out at the next call */

/* our part of the frame-label page (GPU-visible direct memory, lsfg_test.cpp): the fence, the marker, timestamps */
static inline volatile uint64_t *f4_fence(void)
{
    return (volatile uint64_t *)((volatile uint8_t *)g_label + 0x1000);
}
static inline volatile uint32_t *f4_marker(void)
{
    return (volatile uint32_t *)((volatile uint8_t *)g_label + 0x1040);
}
static inline volatile uint64_t *f4_ts(uint32_t slot, uint32_t which)
{
    return (volatile uint64_t *)((volatile uint8_t *)g_label + 0x1100 + slot * 16u + which * 8u);
}
/* F4f: where the timestamp in front of the game's upscaler goes, for the call that takes the block of `slot` (right
 * after f4_ts's F4_RING pairs: one flush covers both) */
static inline volatile uint64_t *f4_ts_taa(uint32_t slot)
{
    return (volatile uint64_t *)((volatile uint8_t *)g_label + 0x1100 + F4_RING * 16u + slot * 8u);
}
/* F4l: the timestamp between the chain's last kernel and the RCAS dispatch of the block in `slot` (0x11C0..0x1200 of
 * the label page; nothing else uses 0x1000 and up but this module). The three kinds: one flush of F4_RING * 32 bytes. */
static inline volatile uint64_t *f4_ts_rcas(uint32_t slot)
{
    return (volatile uint64_t *)((volatile uint8_t *)g_label + 0x1100 + F4_RING * 24u + slot * 8u);
}

static inline void f4_desc(uint64_t obj, uint32_t w[8])
{
    const uint64_t desc = mv_ld(mv_ld(mv_ld(obj, 8), 0x28), 0x18);
    for (int j = 0; j < 4; j++)
    {
        const uint64_t q = mv_ld(desc, (uint64_t)j * 8u);
        w[2 * j] = (uint32_t)q;
        w[2 * j + 1] = (uint32_t)(q >> 32);
    }
}
static bool f4_pub_read(f4_key *k, uint64_t *call, uint64_t *t)
{
    for (int tries = 0; tries < 8; tries++)
    {
        const uint64_t s0 = __atomic_load_n(&g_f4_pub.seq, __ATOMIC_ACQUIRE);
        if (s0 & 1u)
            continue;
        *k = g_f4_pub.key;
        *call = g_f4_pub.call;
        *t = g_f4_pub.tsc;
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&g_f4_pub.seq, __ATOMIC_ACQUIRE) == s0)
            return *call != 0;
    }
    return false;
}

static const uint32_t k_f4_ts_packet[3] = {0xc0064900u, 0x0030c528u, 0x63000000u}; /* ps5vk_encode_trace_timestamp */

/* ================================================================ F4f / F4h: what the game's upscaler recorded
 * fsr4_f4_pm4.h: the words between the command buffer's write pointer before the game's apply (g_f4_up0) and the
 * point our block is inserted at, read as PM4 packets - f4_taa_walk, the list of packets SKIP lives with, the rule a
 * WAIT_REG_MEM has to pass (F4h), and the census' text. Plain C++ over the words, so a host test runs it
 * (fsr4/tests/pm4_walk_test.cpp).
 * The census (a log only): for the first F4_CEN_FRAMES inserted frames after a chain became READY the render thread
 * keeps the walk's result in a ring, the status thread writes it; F4h: the first of those frames' words are kept
 * whole too (g_f4_dump) and written in hex with every packet decoded. Memory only on the render thread: it reads the
 * words it has just recorded itself. */
#include "fsr4_f4_pm4.h"
#define F4_CEN 16u       /* the ring: two requests' worth, so the status thread (once a second) is never lapped */
#define F4_CEN_FRAMES 8u /* inserted frames noted after each READY */
static f4_taa_rec g_f4_cen[F4_CEN];
static volatile uint64_t g_f4_cen_w = 0;   /* records in the ring so far (the render thread alone writes) */
static volatile uint32_t g_f4_cen_req = 0; /* the worker: a new value asks for F4_CEN_FRAMES more */
static f4_taa_rec g_f4_walk;               /* the render thread's: this call's walk */
/* F4h: the whole range of the first census frame after a READY, as the game recorded it (before any patch). The
 * render thread writes the fields, then seq (odd while it writes); the status thread copies and checks seq */
#define F4_DUMP_WORDS 512u
static struct
{
    volatile uint32_t seq;
    uint32_t n, total;
    uint64_t call;
    uint32_t w[F4_DUMP_WORDS];
} g_f4_dump;
/* F4r (THIET-KE-F4R P4): at one jitter phase (the counter after the apply, modulo its cycle, = 3), the first time a
 * chain is live and at the first such apply after each reset of the game's: the upscaler object +0x40..+0x1ff, the
 * apply's 22 inputs, the TAA's 208-byte constants (the source of the range's first DMA_DATA, when readable). The
 * render thread fills it between two moves of g_f4r_seq (odd while written); the status thread writes it out, and
 * the words that differ from the first one when the sizes are the same (the clean state against a broken one) */
#define F4R_OBJ_WORDS 112u
#define F4R_CB_WORDS 52u
struct f4r_dump
{
    uint64_t gen, call, cb_src; /* gen: the slot-10 calls inside resets at the capture */
    uint32_t lw, lh, ow, oh, cnt, cyc, cb_ok, cb_ctl, cb_bytes, ndma;
    uint32_t obj[F4R_OBJ_WORDS];
    uint64_t in[22];
    uint32_t cb[F4R_CB_WORDS];
};
static volatile uint32_t g_f4r_seq = 0;
static f4r_dump g_f4r_dump;
static uint64_t g_f4r_gen_done = ~0ull; /* the render thread's: the reset generation last dumped */
static void f4r_capture(uint64_t b, uint64_t gen, uint64_t call, const f4_key &K, bool walked, uint32_t cnt, uint32_t cyc)
{
    const uint32_t sq = g_f4r_seq;
    __atomic_store_n(&g_f4r_seq, sq + 1u, __ATOMIC_RELEASE);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    f4r_dump &d = g_f4r_dump;
    d.gen = gen;
    d.call = call;
    d.lw = K.lw, d.lh = K.lh, d.ow = K.ow, d.oh = K.oh, d.cnt = cnt, d.cyc = cyc;
    for (uint32_t i = 0; i < F4R_OBJ_WORDS; i++)
        d.obj[i] = ul_ld32(b, 0x40u + 4u * (uint64_t)i);
    memcpy(d.in, g_mv_in, sizeof(d.in));
    d.cb_src = 0, d.cb_ok = 0, d.cb_ctl = 0, d.cb_bytes = 0, d.ndma = walked ? g_f4_walk.ndma : 0u;
    memset(d.cb, 0, sizeof(d.cb));
    if (walked && g_f4_walk.ndma != 0u)
    {
        d.cb_ctl = g_f4_walk.dma_ctl;
        d.cb_src = g_f4_walk.dma_src;
        d.cb_bytes = g_f4_walk.dma_bytes;
        const uint32_t sm = f4pm_dma_src(d.cb_ctl); /* 0 an address, 3 an address via L2; 1 GDS, 2 immediate data */
        if ((sm == 0u || sm == 3u) && mv_plausible(d.cb_src) && dcbp_readable(d.cb_src, F4R_CB_WORDS * 4u))
        {
            memcpy(d.cb, (const void *)(uintptr_t)d.cb_src, F4R_CB_WORDS * 4u);
            d.cb_ok = 1u;
        }
    }
    __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_store_n(&g_f4r_seq, sq + 2u, __ATOMIC_RELEASE);
}
/* F4h: the first frame SKIP patched - its waits, for the log (the render thread writes, then `set`) */
static struct
{
    volatile uint32_t set;
    uint32_t nwait, ndisp, words;
    uint64_t call;
    f4_taa_wait wait[F4_TAA_MAX_WAIT];
} g_f4_skip_ok;
static uint32_t g_f4_cen_seen = 0, g_f4_cen_left = 0;
/* F4q (THIET-KE-F4Q 6.4-6.5): the upscaler range's shape, apply by apply (the render thread writes; the worker logs) */
#define F4Q_SH_EV 8u
struct f4q_sh_ev
{
    uint64_t call;
    uint32_t ok, nd, words, pnd, pwords, verdict;
    uint32_t d[3][3]; /* the first three dispatches: x groups, y groups, initiator */
};
static struct
{
    volatile uint64_t known, other, held, back_resets; /* applies walked with the plain shape / another; blocks held
                                                        * for it; history resets on the first block back */
    volatile uint64_t first_other;                     /* the apply the last odd run began at */
    volatile uint32_t last_nd, ex_w, ex_h;             /* the last odd range: its dispatches, the extra pass's grid */
    volatile uint64_t ev_w;                            /* change events written */
    f4q_sh_ev ev[F4Q_SH_EV];
} g_f4q_sh;
static int g_f4q_sh_pok = -1; /* the render thread's: the previous range plain (1) / odd (0) / none yet (-1) */
static uint32_t g_f4q_sh_pnd = 0, g_f4q_sh_pwords = 0;
static bool g_f4q_sh_heldrun = false; /* a block was held since the last one went in */
static void f4q_shape_note(bool ok, uint64_t call)
{
    const f4_taa_rec &r = g_f4_walk;
    __atomic_store_n(&g_f4q_shape_now, ok ? 0u : 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_f4q_shape_nd, r.ndisp, __ATOMIC_RELEASE);
    __atomic_store_n(&g_f4q_shape_tsc, tsc(), __ATOMIC_RELEASE);
    if (ok)
        __atomic_store_n(&g_f4q_sh.known, g_f4q_sh.known + 1u, __ATOMIC_RELEASE);
    else
    {
        __atomic_store_n(&g_f4q_sh.other, g_f4q_sh.other + 1u, __ATOMIC_RELEASE);
        g_f4q_sh.last_nd = r.ndisp;
        g_f4q_sh.ex_w = r.ndisp > 2u ? r.disp_w[2][0] : 0u;
        g_f4q_sh.ex_h = r.ndisp > 2u ? r.disp_w[2][1] : 0u;
        if (g_f4q_sh_pok != 0)
            g_f4q_sh.first_other = call;
    }
    if (g_f4q_sh_pok == (ok ? 1 : 0) && g_f4q_sh_pnd == r.ndisp)
        return;
    /* a change (or an odd first range): one event for the log, and the census once more - its first frame's words
     * whole (the dump below, this same apply) */
    if (g_f4q_sh_pok >= 0 || !ok)
    {
        const uint64_t w = g_f4q_sh.ev_w;
        f4q_sh_ev &e = g_f4q_sh.ev[w % F4Q_SH_EV];
        e.call = call;
        e.ok = ok ? 1u : 0u;
        e.nd = r.ndisp;
        e.words = r.words;
        e.pnd = g_f4q_sh_pnd;
        e.pwords = g_f4q_sh_pwords;
        e.verdict = r.verdict;
        for (uint32_t d = 0; d < 3u; d++)
        {
            const bool have = d < r.ndisp && d < F4_TAA_MAX_DISP;
            e.d[d][0] = have ? r.disp_w[d][0] : 0u;
            e.d[d][1] = have ? r.disp_w[d][1] : 0u;
            e.d[d][2] = have ? r.disp_w[d][3] : 0u;
        }
        __atomic_store_n(&g_f4q_sh.ev_w, w + 1u, __ATOMIC_RELEASE);
        g_f4_cen_left = F4_CEN_FRAMES;
    }
    g_f4q_sh_pok = ok ? 1 : 0;
    g_f4q_sh_pnd = r.ndisp;
    g_f4q_sh_pwords = r.words;
}
/* the last walked range was odd, and lately (a stale value - FSR4 off, nothing walked - says nothing) */
static inline bool f4q_shape_odd_now(void)
{
    return __atomic_load_n(&g_f4q_shape_now, __ATOMIC_ACQUIRE) != 0u &&
           TSC_NS(__atomic_load_n(&g_f4q_shape_tsc, __ATOMIC_ACQUIRE), tsc()) < 1000000000ull;
}

/* ================================================================ the game's render thread: memory only */
static void f4_apply_before(uint64_t b)
{
    g_f4_cb = 0;
    /* F4e, the jitter's phase: the note of the call before this one goes into the ring, complete; then this call's
     * "before" half, while notes are asked for */
    if (g_f4_jopen == 2)
    {
        const uint64_t w = g_f4_jlog_w;
        g_f4_jlog[w % F4_JLOG] = g_f4_jpend;
        __atomic_store_n(&g_f4_jlog_w, w + 1u, __ATOMIC_RELEASE);
    }
    g_f4_jopen = 0;
    {
        const uint32_t rq = __atomic_load_n(&g_f4_jlog_req, __ATOMIC_ACQUIRE);
        if (rq != g_f4_jlog_seen)
        {
            g_f4_jlog_seen = rq;
            g_f4_jlog_left = F4_JLOG_CALLS;
        }
    }
    {
        const uint32_t rq = __atomic_load_n(&g_f4_cen_req, __ATOMIC_ACQUIRE); /* F4f: the census, as the phase note */
        if (rq != g_f4_cen_seen)
        {
            g_f4_cen_seen = rq;
            g_f4_cen_left = F4_CEN_FRAMES;
        }
    }
    if (g_f4_jlog_left != 0 && b == MV_OBJ_FALLBACK && mv_plausible(b))
    {
        memset(&g_f4_jpend, 0, sizeof(g_f4_jpend));
        g_f4_jpend.cnt[0] = ul_ld32(b, 0x1c8);
        g_f4_jpend.mod[0] = ul_ld32(b, 0x1c0);
        g_f4_jpend.jit[0][0] = ul_ld32(b, 0xf8);
        g_f4_jpend.jit[0][1] = ul_ld32(b, 0xfc);
        g_f4_jopen = 1;
    }
    if (__atomic_load_n(&g_f4_live_var, __ATOMIC_ACQUIRE) < 0)
        return;
    const uint64_t fs = dcbp_fs();
    uint64_t ctx = 0;
    if (fs == g_f4_fs_ok && fs != 0)
    {
        ctx = *(const volatile uint64_t *)(uintptr_t)(fs - 0x28);
        if (ctx != g_f4_ctx_ok)
            ctx = dcbp_readable(ctx + 0x12610, 0x30) ? ctx : 0;
    }
    else if (dcbp_readable(fs - 0x28, 8))
    {
        ctx = *(const volatile uint64_t *)(uintptr_t)(fs - 0x28);
        if (!dcbp_readable(ctx + 0x12610, 0x30))
            ctx = 0;
    }
    if (ctx == 0)
        return;
    g_f4_fs_ok = fs;
    g_f4_ctx_ok = ctx;
    g_f4_cb = ctx + 0x12610;
    /* F4f: a GPU timestamp in front of the upscaler's own commands, to time the game's TAA: with the block's head
     * timestamp (right after the TAA) it brackets what the upscaler records. Memory only, as the block's insertion:
     * sceAgcCbNop for 8 words, the packet written over them. Only once a block went in the same way (g_f4_layout == 1:
     * the buffer and sceAgcCbNop are what this code knows), with timestamps on, and with room to spare. It lands in
     * the slot of the block this call takes if it takes one (g_f4_use: this thread alone moves it); a call that takes
     * none leaves a timestamp no block pairs with (the status thread only pairs a head that follows it closely).
     * Only for the upscaler object f4_apply_after inserts for. g_f4_up0 is read AFTER it: "the upscaler's own words"
     * (f4_apply_after) never counts these 8. */
    {
        agc_cb_head *const c = (agc_cb_head *)(uintptr_t)g_f4_cb;
        if (b == MV_OBJ_FALLBACK && mv_plausible(b) && !g_f4_taa_ts_bad &&
            __atomic_load_n(&g_f4_layout, __ATOMIC_ACQUIRE) == 1 &&
            !__atomic_load_n(&g_f4_nots, __ATOMIC_ACQUIRE) && sceAgcCbNop != nullptr && g_label != nullptr &&
            c->bottom <= c->up && c->up <= c->down && (uint64_t)(c->down - c->up) >= F4_TAA_TS_ROOM)
        {
            uint32_t *const p = sceAgcCbNop((void *)c, 8u);
            const int64_t delta = p ? (int64_t)(c->up - p) : -1;
            if (p && (delta == 8 || delta == 9))
            {
                const uint64_t at = (uint64_t)(uintptr_t)f4_ts_taa((uint32_t)(g_f4_use % F4_RING));
                p[0] = k_f4_ts_packet[0];
                p[1] = k_f4_ts_packet[1];
                p[2] = k_f4_ts_packet[2];
                p[3] = (uint32_t)at;
                p[4] = (uint32_t)(at >> 32);
                p[5] = p[6] = p[7] = 0u;
                if (delta == 9)
                    p[8] = F4_NOP1;
                g_f4c.taa_ts++;
            }
            else
                g_f4_taa_ts_bad = 1; /* its NOP stays (harmless); the block's own insertion judges the layout */
        }
    }
    g_f4_up0 = (uint64_t)(uintptr_t)((const agc_cb_head *)(uintptr_t)g_f4_cb)->up;
}
/* after the game's upscaler recorded its commands. inputs_ok: mv_apply_hook read this call's descriptors;
 * cut: the game's own history reset, a field-of-view jump or a resize */
static void f4_apply_after(uint64_t a, uint64_t b, bool inputs_ok, bool cut)
{
    if (b != MV_OBJ_FALLBACK || !mv_plausible(b) || !inputs_ok)
        return;
    const uint64_t call = g_f4c.calls + 1u;
    if (g_f4_jopen == 1) /* F4e, the jitter's phase: the "after" half (b is the upscaler object, checked above) */
    {
        g_f4_jpend.call = call;
        g_f4_jpend.cnt[1] = ul_ld32(b, 0x1c8);
        g_f4_jpend.mod[1] = ul_ld32(b, 0x1c0);
        g_f4_jpend.jit[1][0] = ul_ld32(b, 0xf8);
        g_f4_jpend.jit[1][1] = ul_ld32(b, 0xfc);
        for (int j = 0; j < 4; j++)
            g_f4_jpend.tab[j] = ul_ld32(b, 0x190 + 4u * (uint64_t)j);
        g_f4_jopen = 2;
        g_f4_jlog_left--;
    }
    f4_key K;
    for (int j = 0; j < 8; j++)
    {
        K.w[0][j] = g_mv_words[2][j]; /* colour */
        K.w[1][j] = g_mv_words[1][j]; /* depth */
        K.w[2][j] = g_mv_words[0][j]; /* motion */
    }
    f4_desc(mv_ld(a, 0), K.w[3]);
    K.lw = ul_ld32(b, 0x44);
    K.lh = ul_ld32(b, 0x48);
    K.ow = ul_ld32(b, 0x4c);
    K.oh = ul_ld32(b, 0x50);
    {
        const uint64_t ps = g_f4_pub.seq;
        __atomic_store_n(&g_f4_pub.seq, ps | 1u, __ATOMIC_RELEASE);
        __atomic_thread_fence(__ATOMIC_RELEASE);
        g_f4_pub.key = K;
        g_f4_pub.call = call;
        g_f4_pub.tsc = tsc();
        __atomic_thread_fence(__ATOMIC_RELEASE);
        __atomic_store_n(&g_f4_pub.seq, (ps | 1u) + 1u, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&g_f4c.calls, call, __ATOMIC_RELEASE);
    const f4_inflight_scope inflight; /* F4e: from here to every way out of this function (see g_f4_inflight) */
    const int var = __atomic_load_n(&g_f4_live_var, __ATOMIC_SEQ_CST);
    if (var < 0 || __atomic_load_n(&g_f4_layout, __ATOMIC_ACQUIRE) < 0)
        return;
    if (g_f4_cb == 0)
    {
        /* f4_apply_before did not see the render thread's command buffer (FSR4 came on between the two, or the
         * context is not readable): no block is taken, nothing is judged */
        g_f4c.nocb++;
        return;
    }
    agc_cb_head *const c = (agc_cb_head *)(uintptr_t)g_f4_cb;
    const uint64_t up = c ? (uint64_t)(uintptr_t)c->up : 0;
    /* the upscaler's own words went into this buffer, just now (else this is not where its commands are) */
    const bool here = c != nullptr && sceAgcCbNop != nullptr && c->bottom <= c->up && c->up <= c->down &&
                      (uint64_t)(uintptr_t)c->bottom <= g_f4_up0 && g_f4_up0 < up && up - g_f4_up0 < (64u << 20);
    /* F4q (THIET-KE-F4Q 6.4): the TAA's own words, [g_f4_up0, up) - in this buffer, before where a block goes, written
     * by this thread during this call - walked on EVERY apply (97-143 words), before a block is taken: a range whose
     * shape is not the plain one (two direct dispatches, the render's grid of 8x8 then the output's; the game's Focus,
     * L3+R3, adds a third pass at half the render) gets no block, and the game's TAA picture is shown. After the third
     * pass the images the key names are not what it says any more (06/12: our block there made 64 KB tiles of garbage,
     * at RUN); the game's own picture in Focus was clean */
    bool shape_ok = true;
    if (here)
    {
        f4_taa_walk((const uint32_t *)(uintptr_t)g_f4_up0, (up - g_f4_up0) / 4u, &g_f4_walk);
        g_f4_walk.call = call;
        shape_ok = f4q_shape_ok(&g_f4_walk, K.lw, K.lh, K.ow, K.oh);
        f4q_shape_note(shape_ok, call);
        if (g_f4_cen_left != 0) /* as the game recorded it: before anything is patched */
        {
            if (g_f4_cen_left == F4_CEN_FRAMES) /* F4h: the first one's words, whole */
            {
                const uint32_t total = g_f4_walk.words;
                const uint32_t nd = total < F4_DUMP_WORDS ? total : F4_DUMP_WORDS;
                const uint32_t sq = g_f4_dump.seq;
                __atomic_store_n(&g_f4_dump.seq, sq + 1u, __ATOMIC_RELEASE);
                memcpy(g_f4_dump.w, (const void *)(uintptr_t)g_f4_up0, (size_t)nd * 4u);
                g_f4_dump.n = nd;
                g_f4_dump.total = total;
                g_f4_dump.call = call;
                __atomic_store_n(&g_f4_dump.seq, sq + 2u, __ATOMIC_RELEASE);
            }
            const uint64_t cw = g_f4_cen_w;
            g_f4_cen[cw % F4_CEN] = g_f4_walk;
            __atomic_store_n(&g_f4_cen_w, cw + 1u, __ATOMIC_RELEASE);
            g_f4_cen_left--;
        }
    }
    {
        /* F4r (P4): the dump, at the phase where the jitter is (0, 0), once a chain is live and after each reset */
        const uint64_t gen = __atomic_load_n(&g_ul_s10_reset_calls, __ATOMIC_ACQUIRE);
        const uint32_t cyc = ul_ld32(b, 0x1c0), cnt = ul_ld32(b, 0x1c8);
        if (gen != g_f4r_gen_done && cyc != 0u && cyc <= 64u && cnt % cyc == 3u % cyc)
        {
            g_f4r_gen_done = gen;
            f4r_capture(b, gen, call, K, here, cnt, cyc);
        }
    }
    /* the next block, if it was built for exactly these images and sizes; one built for others is dropped */
    f4_slot *s = nullptr;
    uint64_t use = 0;
    for (int tries = 0; tries < 3; tries++)
    {
        use = g_f4_use;
        f4_slot &cs = g_f4_slots[use % F4_RING];
        if (__atomic_load_n(&cs.state, __ATOMIC_ACQUIRE) != F4S_READY || cs.seq != use)
            break;
        int ready = F4S_READY;
        if (cs.var == var && memcmp(&cs.key, &K, sizeof(K)) == 0)
        {
            if (__atomic_compare_exchange_n(&cs.state, &ready, F4S_CALLED, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
                s = &cs;
            break;
        }
        if (!__atomic_compare_exchange_n(&cs.state, &ready, F4S_MISSED, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            break;
        g_f4c.keymiss++;
        __atomic_store_n(&g_f4_use, use + 1u, __ATOMIC_RELEASE);
    }
    if (s == nullptr)
    {
        g_f4c.notready++;
        return;
    }
    /* from here the block is ours: whatever happens, the next call looks at the next one */
    bool done = false;
    if (!here)
    {
        g_f4c.nocb++;
        if (__atomic_load_n(&g_f4_layout, __ATOMIC_ACQUIRE) == 0) /* the first look: not the layout this code knows */
        {
            g_f4c.layout_bad++;
            __atomic_store_n(&g_f4_layout, -1, __ATOMIC_RELEASE);
        }
    }
    else if (!shape_ok && !__atomic_load_n(&g_f4q_focus_insert, __ATOMIC_ACQUIRE))
    {
        /* F4q: not the plain shape - no block this frame, the game's TAA picture is shown (`done` stays false: the
         * block is MISSED). Nothing to reset: g_f4_last_call moves only when a block goes in, so the first block back
         * resets the history by itself (reset = cut || call != g_f4_last_call + 1) */
        __atomic_store_n(&g_f4q_sh.held, g_f4q_sh.held + 1u, __ATOMIC_RELEASE);
        g_f4q_sh_heldrun = true;
    }
    else if ((uint64_t)(c->down - c->up) < (uint64_t)s->words + 64u)
        g_f4c.noroom++; /* never past the end: no call into the game's out-of-space handler from here */
    else
    {
        /* the frame's constants (fsr4_f2.inc's layout, make_student_chain.py's ue_frame): motion in render pixels,
         * the jitter in render pixels as the upscaler holds it after its apply (b + 0xf8), only when it looks like
         * one; the exposure comes from the block's own kernels (the texture), so both pre-exposures are 1 */
        const bool reset = cut || call != g_f4_last_call + 1u;
        const uint32_t jb[2] = {ul_ld32(b, 0xf8), ul_ld32(b, 0xfc)};
        float jx, jy;
        memcpy(&jx, &jb[0], 4);
        memcpy(&jy, &jb[1], 4);
        /* F4d: both components negated by default (F4c's test on the console: clearly less ghosting and flicker than
         * the game's own sign); the menu's FSR4 jitter row picks the game's sign or one axis, to confirm each */
        const int jmode = __atomic_load_n(&g_f4_jitmode, __ATOMIC_ACQUIRE);
        const float jsx = (jmode == 0 || jmode == 2) ? -1.0f : 1.0f, jsy = (jmode == 0 || jmode == 3) ? -1.0f : 1.0f;
        const float jxu = (jx == jx && jx > -1.0f && jx < 1.0f) ? jsx * jx : 0.0f;
        const float jyu = (jy == jy && jy > -1.0f && jy < 1.0f) ? jsy * jy : 0.0f;
        {
            uint32_t jb2[2];
            memcpy(&jb2[0], &jxu, 4);
            memcpy(&jb2[1], &jyu, 4);
            g_f4_jit[0] = jb2[0];
            g_f4_jit[1] = jb2[1];
            if (g_f4_jopen == 2)
                g_f4_jpend.ubo[0] = jb2[0], g_f4_jpend.ubo[1] = jb2[1];
        }
        const float OW = (float)K.ow, OH = (float)K.oh, LW = (float)K.lw, LH = (float)K.lh;
        const float sx = OW / LW, sy = OH / LH;
        const float mk = (float)f4r_mvk_now() / 1000.0f; /* F4r P3: 1 unless the test asks (x 1.0f: the same bits) */
        const float u16[16] = {1.0f / OW, 1.0f / OH, sx, sy, 1.0f / sx, 1.0f / sy, jxu, jyu,
                               (1.0f / LW) * mk, (1.0f / LH) * mk, OW, OH, LW, LH, 0.0f, 0.0f};
        uint8_t *const u = (uint8_t *)s->ubo;
        /* F4e: did the GPU raise the reset of the block that used this UBO before (f4_exp.comp writes word 18)?
         * Only when that block has run to its end - the marker, written by the last packet of a block, is at it or
         * past it - and only for a word the CPU wrote as 0. Both are GPU-written memory: the CPU's lines are dropped
         * first, then read (as the status thread reads the marker, the fence and the timestamps); this thread flushed
         * the UBO's lines after its own write, so the read comes from memory. */
        if (s->rt_seq != 0 && s->rt_ubo == s->ubo && s->rt_build == s->build)
        {
            ps5vk_flush_cpu_cache((const void *)f4_marker(), 4);
            if ((int32_t)(*f4_marker() - (uint32_t)s->rt_seq) >= 0)
            {
                ps5vk_flush_cpu_cache(u + 72, 4);
                const uint32_t w18 = *(const volatile uint32_t *)(u + 72);
                if (s->rt_w18 == 0u && w18 != 0u)
                    g_f4c.gpu_resets++;
            }
        }
        s->rt_seq = 0; /* until this block is in the game's stream */
        memcpy(u, u16, 64);
        const uint32_t ui[5] = {K.ow, K.oh, reset ? 1u : 0u, K.lw, K.lh};
        memcpy(u + 64, ui, 20);
        const float pe[2] = {1.0f, 1.0f};
        memcpy(u + 84, pe, 8);
        /* F4l: byte 92 (rcas_enabled) stays 0 - the post kernel reads it and would store mu-law colour into the
         * game's image; byte 96 (rcas_sharpness) = s of the level now, read by f4_rcas.comp only (0: it stores
         * nothing, for a block built with RCAS just before the row went OFF) */
        const float rs[2] = {0.0f, k_f4_sharp_s[f4_sharp_now()]};
        memcpy(u + 92, rs, 8);
        /* F4u: byte 100 (the chain's kernels declare it pad and never read it) = the colour grade's word, read by
         * f4_rcas.comp only; 0 (Color OFF) is the 4 bytes F4l wrote here */
        const uint32_t gw = f4_grade_word();
        memcpy(u + 100, &gw, 4);
        /* word 26: the exposure state's tag; word 27 (F4e): 0 the exposure moves smoothly, 1 in steps (f4_exp.comp;
         * both are past what the chain's kernels read) */
        const uint32_t tail[2] = {s->build, __atomic_load_n(&g_f4_expmode, __ATOMIC_ACQUIRE) ? 1u : 0u};
        memcpy(u + 104, tail, 8);
        ps5vk_flush_cpu_cache(u, 112);
        uint32_t *const p = sceAgcCbNop((void *)c, s->words);
        const int64_t delta = p ? (int64_t)(c->up - p) : -1;
        if (!p || (delta != (int64_t)s->words && delta != (int64_t)s->words + 1))
        {
            /* not what this code expects of sceAgcCbNop: its NOP stays (harmless), FSR4 is off for the session */
            g_f4c.layout_bad++;
            __atomic_store_n(&g_f4_layout, -1, __ATOMIC_RELEASE);
        }
        else
        {
            memcpy(p, s->buf, (size_t)s->words * sizeof(uint32_t));
            if (delta == (int64_t)s->words + 1)
                p[s->words] = F4_NOP1;
            if (__atomic_load_n(&g_f4_layout, __ATOMIC_ACQUIRE) == 0)
                __atomic_store_n(&g_f4_layout, 1, __ATOMIC_RELEASE);
            g_f4_last_call = call;
            if (g_f4_jopen == 2)
                g_f4_jpend.inserted = 1u;
            s->rt_seq = use;
            s->rt_w18 = reset ? 1u : 0u;
            s->rt_build = s->build;
            s->rt_ubo = s->ubo;
            g_f4c.resets += reset;
            g_f4c.words = s->words;
            if (g_f4q_sh_heldrun)
            {
                g_f4q_sh_heldrun = false;
                if (reset)
                    __atomic_store_n(&g_f4q_sh.back_resets, g_f4q_sh.back_resets + 1u, __ATOMIC_RELEASE);
            }
            __atomic_store_n(&g_f4c.last_seq, use, __ATOMIC_RELEASE);
            __atomic_store_n(&g_f4c.inserted, g_f4c.inserted + 1u, __ATOMIC_RELEASE);
            if (s->rcas)
                __atomic_store_n(&g_f4c.rcas_blocks, g_f4c.rcas_blocks + 1u, __ATOMIC_RELEASE);
            if (s->rcas && gw != 0u)
                __atomic_store_n(&g_f4c.color_blocks, g_f4c.color_blocks + 1u, __ATOMIC_RELEASE);
            done = true;
            /* F4f: the TAA's own words were walked above (F4q: on every apply, before the block was taken) */
            const bool skip = __atomic_load_n(&g_f4_skiptaa, __ATOMIC_ACQUIRE) != 0;
            if (skip)
            {
                /* SKIP (F4_FLAG_SKIP_TAA). Reached only here: our block is in the stream, right behind these words
                 * (the memcpy above), so this frame's picture is the chain's whether the TAA runs or not; on every
                 * way out before this point nothing is patched and the TAA runs as recorded. Nothing can run these
                 * words yet: they are in the buffer this thread is still recording into (`here`: g_f4_up0 and `up`
                 * lie in the buffer whose head we hold, and the upscaler's words landed between them) - the same
                 * ground the block's own insertion stands on. Only when the whole range passed the list (F4W_OK:
                 * every packet known, no call into other words, no wait, no CPU-visible write, no draw, 1..16
                 * dispatches of the known lengths; F4h: a DMA_DATA stays as it is, and a WAIT_REG_MEM only when a
                 * kept packet before it in this range writes a value that satisfies it - fsr4_f4_pm4.h; each frame
                 * is judged on its own words). The patch is ONE word a packet: the header becomes a type-3 NOP
                 * with the same count, so the packet keeps its length and its body is skipped as a NOP's payload;
                 * every other packet (state, events, releases) stays as the game wrote it. Memory writes only.
                 * F4q: the plain shape only - in the game's Focus the third pass would be NOPed with the rest, and its
                 * image never written (the 06/12 second fault); an odd range is left as the game recorded it */
                if (g_f4_walk.verdict == F4W_OK && shape_ok)
                {
                    uint32_t *const w0 = (uint32_t *)(uintptr_t)g_f4_up0;
                    for (uint32_t d = 0; d < g_f4_walk.ndisp; d++)
                        w0[g_f4_walk.disp_at[d]] = (g_f4_walk.disp_h[d] & 0x3fff0000u) | 0xc0001000u;
                    __atomic_store_n(&g_f4c.skip_disp, g_f4c.skip_disp + g_f4_walk.ndisp, __ATOMIC_RELEASE);
                    __atomic_store_n(&g_f4c.skip_frames, g_f4c.skip_frames + 1u, __ATOMIC_RELEASE);
                    if (!g_f4_skip_ok.set) /* F4h: what the first patched frame stood on, for the log */
                    {
                        g_f4_skip_ok.nwait = g_f4_walk.nwait;
                        g_f4_skip_ok.ndisp = g_f4_walk.ndisp;
                        g_f4_skip_ok.words = g_f4_walk.words;
                        g_f4_skip_ok.call = call;
                        for (uint32_t k = 0; k < F4_TAA_MAX_WAIT; k++)
                            g_f4_skip_ok.wait[k] = g_f4_walk.wait[k];
                        __atomic_store_n(&g_f4_skip_ok.set, 1u, __ATOMIC_RELEASE);
                    }
                }
                else if (g_f4_walk.verdict != F4W_OK)
                {
                    __atomic_store_n(&g_f4c.skip_refused, g_f4c.skip_refused + 1u, __ATOMIC_RELEASE);
                    if (!g_f4_skip_why.set)
                    {
                        g_f4_skip_why.verdict = g_f4_walk.verdict;
                        g_f4_skip_why.why_h = g_f4_walk.why_h;
                        g_f4_skip_why.why_at = g_f4_walk.why_at;
                        g_f4_skip_why.words = g_f4_walk.words;
                        g_f4_skip_why.flags = g_f4_walk.flags;
                        g_f4_skip_why.call = call;
                        g_f4_skip_why.nwait = g_f4_walk.nwait;
                        for (uint32_t k = 0; k < 4u && k < F4_TAA_MAX_WAIT; k++)
                        {
                            const f4_taa_wait &q = g_f4_walk.wait[k];
                            g_f4_skip_why.wait[k].at = q.at, g_f4_skip_why.wait[k].ctl = q.ctl;
                            g_f4_skip_why.wait[k].ref = q.ref, g_f4_skip_why.wait[k].mask = q.mask;
                            g_f4_skip_why.wait[k].why = q.why, g_f4_skip_why.wait[k].wr_at = q.wr_at;
                            g_f4_skip_why.wait[k].wr_op = q.wr_op, g_f4_skip_why.wait[k].wr_val = q.wr_val;
                            g_f4_skip_why.wait[k].addr = q.addr;
                        }
                        __atomic_store_n(&g_f4_skip_why.set, 1u, __ATOMIC_RELEASE);
                    }
                }
            }
        }
    }
    if (!done)
        __atomic_store_n(&s->state, F4S_MISSED, __ATOMIC_RELEASE);
    __atomic_store_n(&g_f4_use, use + 1u, __ATOMIC_RELEASE);
}

/* ================================================================ F4b: where the memory stands
 * The driver turns every failure of vkAllocateMemory into VK_ERROR_OUT_OF_DEVICE_MEMORY (-2): the kernel's own refusal
 * (sceKernelAllocateDirectMemory), a refused mapping, or an address outside what the GPU takes. This tells them apart,
 * from the module's side: what the kernel still has (the largest free block, and the free blocks walking up), a probe
 * allocation of the size that failed (taken and given straight back, never mapped), and what this module's Vulkan
 * allocator holds. One line in the F4 log; `worker` also puts it in the worker's log. */
extern "C" int64_t sceKernelGetDirectMemorySize(void);
extern "C" int32_t sceKernelAllocateDirectMemory(int64_t, int64_t, size_t, size_t, int, int64_t *);
extern "C" int32_t sceKernelAvailableDirectMemorySize(int64_t start, int64_t end, size_t alignment, int64_t *at, size_t *size)
    __attribute__((weak));
extern "C" int32_t sceKernelReleaseDirectMemory(int64_t start, size_t len) __attribute__((weak));
static void f4_mem_report(const char *when, uint64_t want, bool worker)
{
    const int64_t total = sceKernelGetDirectMemorySize();
    char s[900];
    int n = snprintf(s, sizeof(s), "memory (%s): direct memory %lld MiB in all", when, (long long)(total >> 20));
    if (sceKernelAvailableDirectMemorySize)
    {
        int64_t at = 0;
        size_t big = 0;
        const int32_t rc = sceKernelAvailableDirectMemorySize(0, total, 0x200000, &at, &big);
        n += snprintf(s + n, sizeof(s) - (size_t)n, "; kernel: largest free block (2 MiB aligned) %.1f MiB at %#llx (rc 0x%08x)",
                      rc == 0 ? (double)big / 1048576.0 : 0.0, (unsigned long long)(rc == 0 ? at : 0), (unsigned)rc);
        /* the free blocks, walking up from 0 (a lower bound if the kernel names the largest block first, not the lowest) */
        uint64_t sum = 0;
        int blocks = 0;
        int64_t from = 0;
        while (blocks < 128 && from < total)
        {
            int64_t a2 = 0;
            size_t z2 = 0;
            if (sceKernelAvailableDirectMemorySize(from, total, 0x4000, &a2, &z2) != 0 || z2 == 0 || a2 < from)
                break;
            sum += z2;
            blocks++;
            from = a2 + (int64_t)z2;
        }
        n += snprintf(s + n, sizeof(s) - (size_t)n, ", %.1f MiB free in %d block(s) walking up", (double)sum / 1048576.0, blocks);
    }
    else
        n += snprintf(s + n, sizeof(s) - (size_t)n, "; kernel: sceKernelAvailableDirectMemorySize did not resolve");
    if (want != 0)
    {
        const size_t len = (size_t)((want + 0x1fffffull) & ~0x1fffffull);
        if (sceKernelReleaseDirectMemory)
        {
            /* the driver's own call: type 0, 2 MiB alignment (driver/ps5vk_direct_memory.c) */
            int64_t phys = -1;
            const int32_t arc = sceKernelAllocateDirectMemory(0, total, len, 0x200000, 0, &phys);
            int32_t rrc = 0;
            if (arc == 0)
                rrc = sceKernelReleaseDirectMemory(phys, len);
            n += snprintf(s + n, sizeof(s) - (size_t)n, "; probe of the %.1f MiB that failed: rc 0x%08x%s", (double)len / 1048576.0,
                          (unsigned)arc,
                          arc == 0 ? " - the kernel HAS it now (given back): the failure was the mapping / the address, or "
                                     "memory came free since"
                                   : " - the kernel refuses it: no direct memory of this size is left");
            if (arc == 0 && rrc != 0)
                n += snprintf(s + n, sizeof(s) - (size_t)n, " (release rc 0x%08x!)", (unsigned)rrc);
        }
        else
            n += snprintf(s + n, sizeof(s) - (size_t)n, "; no probe (sceKernelReleaseDirectMemory did not resolve)");
    }
    {
        VmaBudget bud[VK_MAX_MEMORY_HEAPS] = {};
        vmaGetHeapBudgets(g_f4.va, bud);
        uint64_t blk = 0, used = 0;
        uint32_t nb = 0, na = 0;
        for (uint32_t i = 0; i < VK_MAX_MEMORY_HEAPS; i++)
        {
            blk += bud[i].statistics.blockBytes;
            used += bud[i].statistics.allocationBytes;
            nb += bud[i].statistics.blockCount;
            na += bud[i].statistics.allocationCount;
        }
        n += snprintf(s + n, sizeof(s) - (size_t)n,
                      "; this module's Vulkan memory: %.1f MiB in %u block(s), %.1f MiB of it used by %u allocation(s); of that "
                      "FSR4: reserved %.1f MiB, chain in use %.1f MiB (not counted: the menu's 21.9 MiB and the driver's own "
                      "pool, the 80 MiB compile arena, the module image)",
                      (double)blk / 1048576.0, nb, (double)used / 1048576.0, na, (double)g_f4.pool_bytes / 1048576.0,
                      (double)g_f4.bytes / 1048576.0);
    }
    F4L("%s\n", s);
    if (worker)
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F4 %s\n", s);
}

/* F4n (THIET-KE-F4N-4K-FG.md): Output 4K with Frame gen asked at launch. g_f4n_fg_out: the chains left out of the
 * reservation only because Frame gen holds their memory (not the 400 MiB cap); g_f4n_rest: of the largest such 4K chain,
 * what is not its history + reprojected (those two go into the Frame gen store once MOTION gives it); g_f4n_split_pool:
 * set (the Frame gen pool) once the store is given - a 4K chain then makes those two images there and everything else
 * inside FSR4's block, never outside both (the kernel's free memory stays the game's). Worker thread only. */
static bool g_f4n_fg_out[F4_NVAR] = {};
static uint64_t g_f4n_rest = 0;
static VmaPool g_f4n_split_pool = VK_NULL_HANDLE;

/* ================================================================ the frame worker: Vulkan */
/* F4b: from the block reserved at module start if there is one; else (or if it has no room, which its size rules out)
 * the lazy path of F4: the allocator's own blocks, then a block of its own. F4n: inside_only - never outside the block */
static bool f4_buffer(uint32_t bytes, VkBufferUsageFlags usage, VkBuffer *b, VmaAllocation *a, void **map, const char *what,
                      bool inside_only = false)
{
    VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = bytes ? bytes : 16;
    bci.usage = usage;
    VmaAllocationCreateInfo aci = {};
    aci.usage = VMA_MEMORY_USAGE_CPU_TO_GPU; /* the driver has one memory type: device-local, host-visible, coherent */
    aci.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo info = {};
    g_f4.last_want = bytes;
    VkResult r = VK_ERROR_OUT_OF_DEVICE_MEMORY;
    if (g_f4.pool)
    {
        aci.pool = g_f4.pool;
        r = vmaCreateBuffer(g_f4.va, &bci, &aci, b, a, &info);
        aci.pool = VK_NULL_HANDLE;
        if (r != VK_SUCCESS)
            F4L("  alloc %-22s %10u bytes: the reserved block gave %d - %s\n", what, bytes, (int)r,
                inside_only ? "not tried outside it (F4n: the kernel's free memory stays the game's)" : "trying outside it");
    }
    if (r != VK_SUCCESS && !inside_only)
    {
        r = vmaCreateBuffer(g_f4.va, &bci, &aci, b, a, &info);
        if (r == VK_ERROR_OUT_OF_DEVICE_MEMORY && bytes >= (1u << 20))
        {
            aci.flags |= VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
            r = vmaCreateBuffer(g_f4.va, &bci, &aci, b, a, &info);
        }
    }
    if (r != VK_SUCCESS || !info.pMappedData)
    {
        F4L("  alloc %-22s %10u bytes: FAILED %d\n", what, bytes, (int)r);
        if (r == VK_SUCCESS)
            vmaDestroyBuffer(g_f4.va, *b, *a);
        *b = VK_NULL_HANDLE;
        *a = VK_NULL_HANDLE;
        return false;
    }
    *map = info.pMappedData;
    if (bytes >= (1u << 20))
        F4L("  alloc %-22s %10u bytes (%.1f MiB) at %p\n", what, bytes, (double)bytes / 1048576.0, info.pMappedData);
    g_f4.bytes += bytes;
    return true;
}
/* F4n: first - a pool tried before the reserved block (the Frame gen pool, once its store is given); inside_only - never
 * outside those two */
static bool f4_image(uint32_t w, uint32_t h, VkFormat fmt, bool storage, bool sampled, VkImage *img, VmaAllocation *a,
                     VkImageView *view, const char *what, VmaPool first = VK_NULL_HANDLE, bool inside_only = false)
{
    VkImageCreateInfo ici = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = fmt;
    ici.extent = {w, h, 1};
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                (storage ? VK_IMAGE_USAGE_STORAGE_BIT : 0) | (sampled ? VK_IMAGE_USAGE_SAMPLED_BIT : 0);
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VmaAllocationCreateInfo aci = {};
    aci.usage = VMA_MEMORY_USAGE_GPU_ONLY;
    bool dedicated = false;
    g_f4.last_want = (uint64_t)w * h * (fmt == VK_FORMAT_R16G16B16A16_SFLOAT ? 8u : 4u);
    VkResult r = VK_ERROR_OUT_OF_DEVICE_MEMORY;
    const char *where = "";
    if (first)
    {
        aci.pool = first;
        r = vmaCreateImage(g_f4.va, &ici, &aci, img, a, nullptr);
        aci.pool = VK_NULL_HANDLE;
        if (r == VK_SUCCESS)
            where = " in the Frame gen pool (F4n)";
        else
            F4L("  alloc %-22s %ux%u: the Frame gen pool gave %d - trying the reserved block\n", what, w, h, (int)r);
    }
    if (r != VK_SUCCESS && g_f4.pool)
    {
        aci.pool = g_f4.pool;
        r = vmaCreateImage(g_f4.va, &ici, &aci, img, a, nullptr);
        aci.pool = VK_NULL_HANDLE;
        if (r != VK_SUCCESS)
            F4L("  alloc %-22s %ux%u: the reserved block gave %d - %s\n", what, w, h, (int)r,
                inside_only ? "not tried outside it (F4n: the kernel's free memory stays the game's)" : "trying outside it");
    }
    if (r != VK_SUCCESS && !inside_only)
    {
        r = vmaCreateImage(g_f4.va, &ici, &aci, img, a, nullptr);
        if (r == VK_ERROR_OUT_OF_DEVICE_MEMORY)
        {
            aci.flags |= VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
            r = vmaCreateImage(g_f4.va, &ici, &aci, img, a, nullptr);
            dedicated = true;
        }
    }
    if (r != VK_SUCCESS)
    {
        F4L("  alloc %-22s %ux%u fmt %d: FAILED %d\n", what, w, h, (int)fmt, (int)r);
        *img = VK_NULL_HANDLE;
        *a = VK_NULL_HANDLE;
        *view = VK_NULL_HANDLE;
        return false;
    }
    VkImageViewCreateInfo vci = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = *img;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = fmt;
    vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    r = vkCreateImageView(g_f4.dev, &vci, nullptr, view);
    if (r != VK_SUCCESS)
    {
        F4L("  view  %-22s: FAILED %d\n", what, (int)r);
        vmaDestroyImage(g_f4.va, *img, *a);
        *img = VK_NULL_HANDLE;
        *a = VK_NULL_HANDLE;
        *view = VK_NULL_HANDLE;
        return false;
    }
    VkMemoryRequirements req = {};
    vkGetImageMemoryRequirements(g_f4.dev, *img, &req);
    if (req.size >= (1u << 20))
    {
        VmaAllocationInfo ai = {};
        vmaGetAllocationInfo(g_f4.va, *a, &ai);
        F4L("  alloc %-22s %ux%u: %llu bytes (%.1f MiB) at offset %#llx%s%s\n", what, w, h, (unsigned long long)req.size,
            (double)req.size / 1048576.0, (unsigned long long)ai.offset, where,
            dedicated ? " (its own memory block, after an out-of-memory in the pool)" : "");
    }
    g_f4.bytes += req.size;
    return true;
}
static bool f4_pipeline(int k, const char *name, const uint32_t *spv, uint32_t words, const f4_bind *b, uint32_t nb)
{
    VkDescriptorSetLayoutBinding lb[12] = {};
    static const VkDescriptorType T[5] = {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                                          VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                                          VK_DESCRIPTOR_TYPE_SAMPLER};
    for (uint32_t i = 0; i < nb && i < 12; i++)
    {
        lb[i].binding = b[i].n;
        lb[i].descriptorType = T[b[i].kind];
        lb[i].descriptorCount = 1;
        lb[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    }
    VkDescriptorSetLayoutCreateInfo lci = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    lci.bindingCount = nb;
    lci.pBindings = lb;
    VkResult r = vkCreateDescriptorSetLayout(g_f4.dev, &lci, nullptr, &g_f4.dsl[k]);
    if (r == VK_SUCCESS)
    {
        VkPipelineLayoutCreateInfo pci = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pci.setLayoutCount = 1;
        pci.pSetLayouts = &g_f4.dsl[k];
        r = vkCreatePipelineLayout(g_f4.dev, &pci, nullptr, &g_f4.pl[k]);
    }
    if (r == VK_SUCCESS)
    {
        VkShaderModuleCreateInfo smi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        smi.codeSize = (size_t)words * 4u;
        smi.pCode = spv;
        r = vkCreateShaderModule(g_f4.dev, &smi, nullptr, &g_f4.sm[k]);
    }
    if (r != VK_SUCCESS)
    {
        F4L("  %s: layout/module FAILED %d\n", name, (int)r);
        return false;
    }
    F4L("  compile %-10s (%6u bytes SPIR-V) ...\n", name, words * 4u); /* a crash in the compiler names its kernel */
    VkComputePipelineCreateInfo ci = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    ci.stage.module = g_f4.sm[k];
    ci.stage.pName = "main";
    ci.layout = g_f4.pl[k];
    const uint64_t t0 = tsc();
    lsfg_heap_scope(1); /* the compiler's small blocks from the compile arena (heap.cpp), not the game's heap */
    r = vkCreateComputePipelines(g_f4.dev, VK_NULL_HANDLE, 1, &ci, nullptr, &g_f4.pipe[k]);
    lsfg_heap_scope(-1);
    const uint64_t t1 = tsc();
    size_t a_size = 0, a_used = 0, a_live = 0, a_peak = 0, a_miss_max = 0;
    unsigned long long a_allocs = 0, a_full = 0, a_miss_bytes = 0;
    lsfg_heap_arena_stats(&a_size, &a_used, &a_live, &a_peak, &a_allocs, &a_full);
    lsfg_heap_arena_misses(&a_miss_bytes, &a_miss_max);
    F4L("  compile %-10s -> %d in %llu ms | arena cut %zu/%zu KiB, held %zu KiB, %llu requests without room so far "
        "(%llu KiB)\n",
        name, (int)r, (unsigned long long)(TSC_NS(t0, t1) / 1000000ull), a_used >> 10, a_size >> 10, a_live >> 10, a_full,
        a_miss_bytes >> 10);
    if (r != VK_SUCCESS)
        g_f4.pipe[k] = VK_NULL_HANDLE;
    return r == VK_SUCCESS;
}
static void f4_pipeline_destroy(int k)
{
    if (g_f4.pipe[k])
        vkDestroyPipeline(g_f4.dev, g_f4.pipe[k], nullptr);
    if (g_f4.sm[k])
        vkDestroyShaderModule(g_f4.dev, g_f4.sm[k], nullptr);
    if (g_f4.pl[k])
        vkDestroyPipelineLayout(g_f4.dev, g_f4.pl[k], nullptr);
    if (g_f4.dsl[k])
        vkDestroyDescriptorSetLayout(g_f4.dev, g_f4.dsl[k], nullptr);
    g_f4.pipe[k] = VK_NULL_HANDLE;
    g_f4.sm[k] = VK_NULL_HANDLE;
    g_f4.pl[k] = VK_NULL_HANDLE;
    g_f4.dsl[k] = VK_NULL_HANDLE;
}
/* a set of pipeline k: each binding's resource by its role (block: whose UBO) */
static VkDescriptorSet f4_set(int k, const f4_bind *b, uint32_t nb, uint32_t block)
{
    VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = g_f4.dpool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &g_f4.dsl[k];
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (vkAllocateDescriptorSets(g_f4.dev, &ai, &set) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    VkWriteDescriptorSet w[12] = {};
    VkDescriptorBufferInfo bi[12] = {};
    VkDescriptorImageInfo ii[12] = {};
    const f4_variant &V = f4_var_tab[g_f4.var];
    for (uint32_t i = 0; i < nb && i < 12; i++)
    {
        w[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w[i].dstSet = set;
        w[i].dstBinding = b[i].n;
        w[i].descriptorCount = 1;
        const uint32_t role = b[i].role;
        if (b[i].kind == F4K_SSBO || b[i].kind == F4K_UBO)
        {
            w[i].descriptorType =
                b[i].kind == F4K_UBO ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            if (role == F4R_SCRATCH)
                bi[i] = {g_f4.scratch, 0, V.scratch};
            else if (role == F4R_UBO)
                bi[i] = {g_f4.ubo[block], 0, 112};
            else if (role >= F4R_W && role < F4R_W + F4_NW && g_f4.wbuf[role - F4R_W] != VK_NULL_HANDLE)
                bi[i] = {g_f4.wbuf[role - F4R_W], 0, f4_w_tab[role - F4R_W].bytes};
            else
                return VK_NULL_HANDLE;
            w[i].pBufferInfo = &bi[i];
        }
        else if (b[i].kind == F4K_SAMP)
        {
            w[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
            ii[i] = {g_f4.samp, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
            w[i].pImageInfo = &ii[i];
        }
        else
        {
            VkImageView v = VK_NULL_HANDLE;
            switch (role)
            {
            case F4R_HIST: v = g_f4.vview[0]; break;
            case F4R_REPROJ: v = g_f4.vview[1]; break;
            case F4R_RECUR: v = g_f4.vview[2]; break;
            case F4R_VEL: v = g_f4.dview[0]; break;
            case F4R_DEPTH: v = g_f4.dview[1]; break;
            case F4R_COLOR: v = g_f4.dview[2]; break;
            case F4R_OUT: v = g_f4.dview[3]; break;
            case F4R_EXP: v = g_f4.xview; break;
            default: break;
            }
            if (v == VK_NULL_HANDLE)
                return VK_NULL_HANDLE;
            const bool st = b[i].kind == F4K_SIMG;
            w[i].descriptorType = st ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
            ii[i] = {VK_NULL_HANDLE, v, st ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            w[i].pImageInfo = &ii[i];
        }
    }
    vkUpdateDescriptorSets(g_f4.dev, nb, w, 0, nullptr);
    return set;
}

/* the sets of one chain: up to 12 shared + 3 per block (pre, head / post, the exposure) = 36 */
static VkResult f4_dpool_make(void)
{
    VkDescriptorPoolSize ps[5] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 96}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 32},
                                  {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 96}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 128},
                                  {VK_DESCRIPTOR_TYPE_SAMPLER, 16}};
    VkDescriptorPoolCreateInfo dci = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dci.maxSets = 64;
    dci.poolSizeCount = 5;
    dci.pPoolSizes = ps;
    g_f4.dpool = VK_NULL_HANDLE;
    return vkCreateDescriptorPool(g_f4.dev, &dci, nullptr, &g_f4.dpool);
}
/* once a session, when FSR4 is first picked: what the chains share. One step a tick (a compile each) */
/* f4_exp.comp: the game's colour, the exposure state, the block's UBO as a storage buffer (it writes the reset word) */
static const f4_bind k_f4_exp_b[3] = {{0, F4K_TEX, F4R_COLOR}, {1, F4K_SIMG, 0}, {2, F4K_SSBO, F4R_UBO}};
/* f4_rcas.comp (F4l): the chain's history (this frame's model colour, read only), the exposure state, the game's TAA
 * output (rgb replaced, alpha kept), the block's UBO */
static const f4_bind k_f4_rcas_b[4] = {
    {0, F4K_TEX, F4R_HIST}, {1, F4K_TEX, F4R_EXP}, {2, F4K_SIMG, F4R_OUT}, {3, F4K_UBO, F4R_UBO}};
static void f4_base_step(void)
{
    bool ok = true;
    if (g_f4.base_step == 0)
    {
        F4L("F4 (FSR4 fork): FSR4 picked for the first time - the shared part (frame generation is OFF in this build); "
            "student weights: %s; teacher: %s\n", F4_WEIGHTS, F4_TEACHER);
        f4_mem_report("FSR4 first picked", 0, false);
        VkCommandPoolCreateInfo pci = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pci.queueFamilyIndex = g_f4.qf;
        VkResult r = vkCreateCommandPool(g_f4.dev, &pci, nullptr, &g_f4.cpool);
        if (r == VK_SUCCESS)
        {
            VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
            ai.commandPool = g_f4.cpool;
            ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            ai.commandBufferCount = F4_RING;
            r = vkAllocateCommandBuffers(g_f4.dev, &ai, g_f4.cmd);
        }
        if (r == VK_SUCCESS)
            r = f4_dpool_make();
        if (r == VK_SUCCESS)
        {
            VkSamplerCreateInfo sci = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            sci.magFilter = sci.minFilter = VK_FILTER_LINEAR;
            sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
            sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            sci.maxLod = 0.0f;
            r = vkCreateSampler(g_f4.dev, &sci, nullptr, &g_f4.samp);
        }
        ok = r == VK_SUCCESS;
        static const VkFormat df[4] = {VK_FORMAT_R16G16_SFLOAT, VK_FORMAT_R32_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT,
                                       VK_FORMAT_R16G16B16A16_SFLOAT};
        static const char *const dn[4] = {"view: motion", "view: depth", "view: colour", "view: TAA output"};
        for (int i = 0; i < 4 && ok; i++)
            ok = f4_image(8, 8, df[i], i == 3, i != 3, &g_f4.dimg[i], &g_f4.dimg_a[i], &g_f4.dview[i], dn[i]);
        ok = ok && f4_image(4, 1, VK_FORMAT_R32_SFLOAT, true, true, &g_f4.ximg, &g_f4.ximg_a, &g_f4.xview,
                            "exposure: state");
        F4L("  command pool, %u command buffers, descriptor pool, sampler, 4 raw views, exposure state: %s (%d)\n",
            F4_RING, ok ? "ok" : "FAILED", (int)r);
    }
    else if (g_f4.base_step == 1)
        ok = f4_pipeline(F4_PIPE_EXP, "exp", f4_spv_exp, (uint32_t)(sizeof(f4_spv_exp) / 4u), k_f4_exp_b, 3);
    else
    {
        /* F4l: RCAS. Without it FSR4 runs as F4k and the Sharpness row does nothing this session */
        g_f4.rcas_ok = f4_pipeline(F4_PIPE_RCAS, "rcas", f4_spv_rcas, (uint32_t)(sizeof(f4_spv_rcas) / 4u), k_f4_rcas_b, 4);
        if (!g_f4.rcas_ok)
            F4L("F4l: the RCAS kernel did not compile - Sharpness and Color do nothing this session, FSR4 runs\n");
    }
    if (!ok)
    {
        g_f4.base = -1;
        g_f4.dead = true;
        F4L("F4: the shared part could not be made - FSR4 is off for this session (GAME TAA shows)\n");
        return;
    }
    if (++g_f4.base_step == 3)
        g_f4.base = 1;
}

/* the chain's own memory and pipelines back (no block of it is in the game's stream any more) */
static void f4_variant_destroy(void)
{
    if (g_f4.dpool)
    {
        /* its sets go with the pool (destroy + create: the calls F1 / F2b used on the console) */
        vkDestroyDescriptorPool(g_f4.dev, g_f4.dpool, nullptr);
        if (f4_dpool_make() != VK_SUCCESS)
        {
            g_f4.dead = true;
            F4L("F4: the descriptor pool could not be made again - FSR4 is off for this session\n");
        }
    }
    for (int k = 0; k < F4_KMAX; k++)
        f4_pipeline_destroy(k);
    for (int i = 0; i < 3; i++)
    {
        if (g_f4.vview[i])
            vkDestroyImageView(g_f4.dev, g_f4.vview[i], nullptr);
        if (g_f4.vimg[i])
            vmaDestroyImage(g_f4.va, g_f4.vimg[i], g_f4.vimg_a[i]);
        g_f4.vview[i] = VK_NULL_HANDLE;
        g_f4.vimg[i] = VK_NULL_HANDLE;
    }
    if (g_f4.scratch)
        vmaDestroyBuffer(g_f4.va, g_f4.scratch, g_f4.scratch_a);
    g_f4.scratch = VK_NULL_HANDLE;
    for (int i = 0; i < F4_NW; i++)
    {
        if (g_f4.wbuf[i])
            vmaDestroyBuffer(g_f4.va, g_f4.wbuf[i], g_f4.wbuf_a[i]);
        g_f4.wbuf[i] = VK_NULL_HANDLE;
    }
    for (uint32_t i = 0; i < F4_RING; i++)
    {
        if (g_f4.ubo[i])
            vmaDestroyBuffer(g_f4.va, g_f4.ubo[i], g_f4.ubo_a[i]);
        g_f4.ubo[i] = VK_NULL_HANDLE;
        g_f4.ubo_map[i] = nullptr;
    }
    const bool had = g_f4.var >= 0;
    if (had)
        F4L("chain %s: freed (%.1f MiB)\n", f4_var_tab[g_f4.var].name, (double)g_f4.bytes / 1048576.0);
    g_f4.bytes = 0;
    if (had)
        f4_mem_report("after a chain was freed", 0, false); /* F4c: what the game itself holds now */
    g_f4.var = -1;
    g_f4.phase = F4P_NONE;
    g_f4.step = 0;
}
static void f4_variant_fail(const char *why, bool mem = false)
{
    const int v = g_f4.var;
    F4L("chain %s: %s - this size pair shows GAME TAA; tried once more only when FSR4 is picked again in the menu "
        "(GAME TAA, then FSR4)\n", f4_var_tab[v].name, why);
    if (mem)
        f4_mem_report("after the failed allocation, before the chain is freed", g_f4.last_want, true);
    f4_variant_destroy();
    g_f4.failed[v] = true;
}
/* does chain V read weight buffer i */
static bool f4_w_used(const f4_variant &V, int i)
{
    for (int k = 0; k < V.nk; k++)
        for (uint32_t j = 0; j < V.k[k].nb; j++)
            if (V.k[k].b[j].role == (uint32_t)(F4R_W + i))
                return true;
    return false;
}
/* one step a tick: the chain's compiles (13 or 14), the memory, the sets */
static void f4_build_step(void)
{
    const f4_variant &V = f4_var_tab[g_f4.var];
    if (g_f4.step == 0)
        F4L("chain %s (%s, %s): building - %d kernels, one a step; GAME TAA shows meanwhile\n", V.name,
            V.family ? "FSR4 FULL, the teacher" : "FSR4, the student", V.what, V.nk);
    if (g_f4.step < V.nk)
    {
        const f4_kern &K = V.k[g_f4.step];
        if (!f4_pipeline(g_f4.step, K.name, K.spv, K.words, K.b, K.nb))
        {
            f4_variant_fail("a kernel did not compile");
            return;
        }
        g_f4.step++;
        return;
    }
    if (g_f4.step == V.nk)
    {
        /* F4n: a 4K chain after Frame gen gave its store: history + reprojected there, the rest in the reserved block,
         * nothing outside the two */
        const VmaPool fgp = V.oh == 2160u ? g_f4n_split_pool : VK_NULL_HANDLE;
        const bool split = fgp != VK_NULL_HANDLE;
        bool ok = f4_image(V.ow, V.oh, VK_FORMAT_R16G16B16A16_SFLOAT, true, true, &g_f4.vimg[0], &g_f4.vimg_a[0],
                           &g_f4.vview[0], "history", fgp, split);
        ok = ok && f4_image(V.ow, V.oh, VK_FORMAT_R16G16B16A16_SFLOAT, true, true, &g_f4.vimg[1], &g_f4.vimg_a[1],
                            &g_f4.vview[1], "reprojected", fgp, split);
        ok = ok && f4_image(V.ow, V.oh, VK_FORMAT_R8G8B8A8_UNORM, true, true, &g_f4.vimg[2], &g_f4.vimg_a[2],
                            &g_f4.vview[2], "recurrent", VK_NULL_HANDLE, split);
        void *m = nullptr;
        ok = ok && f4_buffer(V.scratch, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &g_f4.scratch, &g_f4.scratch_a, &m, "scratch",
                             split);
        if (ok)
        {
            memset(m, 0, V.scratch);
            ps5vk_flush_cpu_cache(m, V.scratch);
        }
        for (int i = 0; i < F4_NW && ok; i++)
        {
            if (!f4_w_used(V, i))
                continue; /* the other family's */
            ok = f4_buffer(f4_w_tab[i].bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &g_f4.wbuf[i], &g_f4.wbuf_a[i], &m,
                           f4_w_tab[i].name, split);
            if (ok)
            {
                memcpy(m, f4_w_tab[i].data, f4_w_tab[i].bytes);
                ps5vk_flush_cpu_cache(m, f4_w_tab[i].bytes);
            }
        }
        for (uint32_t i = 0; i < F4_RING && ok; i++)
        {
            ok = f4_buffer(112, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &g_f4.ubo[i],
                           &g_f4.ubo_a[i], &g_f4.ubo_map[i], "ubo", split);
            if (ok)
            {
                memset(g_f4.ubo_map[i], 0, 112);
                ps5vk_flush_cpu_cache(g_f4.ubo_map[i], 112);
            }
        }
        if (!ok)
        {
            f4_variant_fail("its memory could not be allocated", true);
            return;
        }
        g_f4.step++;
        return;
    }
    /* the sets; the history, the recurrent state and the exposure state start as whatever the memory held: the first
     * block resets the chain (the render thread's reset on a gap, and f4_exp.comp's on a state without this
     * build's tag), and a reset reads neither */
    bool ok = true;
    for (int k = 1; k < V.nk - 1 && ok; k++)
        ok = (g_f4.set_mid[k] = f4_set(k, V.k[k].b, V.k[k].nb, 0)) != VK_NULL_HANDLE;
    for (uint32_t i = 0; i < F4_RING && ok; i++)
    {
        g_f4.set_slot[i][0] = f4_set(0, V.k[0].b, V.k[0].nb, i);
        g_f4.set_slot[i][1] = f4_set(V.nk - 1, V.k[V.nk - 1].b, V.k[V.nk - 1].nb, i);
        /* the exposure (F4f, one kernel): the game's colour through its raw view (as the step-1 kernel's set read it
         * up to F4e), the state, this block's UBO as a storage buffer (written directly) */
        VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = g_f4.dpool;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &g_f4.dsl[F4_PIPE_EXP];
        VkDescriptorSet sb = VK_NULL_HANDLE;
        if (vkAllocateDescriptorSets(g_f4.dev, &ai, &sb) == VK_SUCCESS)
        {
            VkDescriptorImageInfo ii[2] = {{VK_NULL_HANDLE, g_f4.dview[2], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                           {VK_NULL_HANDLE, g_f4.xview, VK_IMAGE_LAYOUT_GENERAL}};
            VkDescriptorBufferInfo bi = {g_f4.ubo[i], 0, 112};
            VkWriteDescriptorSet w[3] = {};
            for (int j = 0; j < 3; j++)
            {
                w[j].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                w[j].dstSet = sb;
                w[j].dstBinding = (uint32_t)j;
                w[j].descriptorCount = 1;
                w[j].descriptorType = j == 0   ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
                                      : j == 1 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE
                                               : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                if (j < 2)
                    w[j].pImageInfo = &ii[j];
                else
                    w[j].pBufferInfo = &bi;
            }
            vkUpdateDescriptorSets(g_f4.dev, 3, w, 0, nullptr);
        }
        g_f4.set_slot[i][2] = sb;
        ok = g_f4.set_slot[i][0] && g_f4.set_slot[i][1] && sb;
    }
    /* F4l: RCAS's set per block (history, exposure, the game's output, this block's UBO); 8 more of the pool's 64 */
    for (uint32_t i = 0; i < F4_RING && ok && g_f4.rcas_ok; i++)
        if ((g_f4.set_slot[i][3] = f4_set(F4_PIPE_RCAS, k_f4_rcas_b, 4, i)) == VK_NULL_HANDLE)
        {
            g_f4.rcas_ok = false;
            F4L("F4l: the RCAS sets could not be made - Sharpness and Color do nothing this session, FSR4 runs\n");
        }
    if (!ok)
    {
        f4_variant_fail("a descriptor set could not be made");
        return;
    }
    /* the render thread inserts nothing now (g_f4_live_var < 0, for a while): start the blocks where it stands */
    for (uint32_t i = 0; i < F4_RING; i++)
        __atomic_store_n(&g_f4_slots[i].state, F4S_NONE, __ATOMIC_RELEASE);
    __atomic_store_n(&g_f4_built, __atomic_load_n(&g_f4_use, __ATOMIC_ACQUIRE) - 1u, __ATOMIC_RELEASE);
    g_f4.build_id++;
    g_f4.next_call = 0;
    g_f4.said_first = false;
    g_f4.phase = F4P_READY;
    g_f4c.rebuilds++;
    __atomic_store_n(&g_f4_jlog_req, g_f4_jlog_req + 1u, __ATOMIC_RELEASE); /* F4e: the jitter's phase, 12 calls */
    __atomic_store_n(&g_f4_cen_req, g_f4_cen_req + 1u, __ATOMIC_RELEASE);   /* F4f: the TAA's census, 8 frames */
    F4L("chain %s (%s): READY, build %u - %.1f MiB of its own (history, reprojected, recurrent, scratch, weights, %u "
        "UBOs); the output goes straight into the game's TAA image%s\n",
        V.name, V.what, g_f4.build_id, (double)g_f4.bytes / 1048576.0, F4_RING,
        !f4_untrained(V) ? ""
        : f4_native(V)   ? "; NOTE: 1.0x (native AA) is OUTSIDE the student's trained range (1.333x-2.0x)"
                         : "; NOTE: 3.0x is OUTSIDE the student's trained range (1.333x-2.0x) - expect a weaker picture "
                           "than at 2.0x; FSR4 FULL has this ratio as its own Ultra Performance");
    if (f4_untrained(V))
        flog("/data/ps5-framegen-logs/ps5-worker.txt",
             "fsr4 F4g: chain %s (%s) runs OUTSIDE the student's trained range (1.333x-2.0x)\n", V.name, V.what);
    f4_mem_report("after a chain became READY", 0, false); /* F4c: what the game itself holds at this size */
}

/* the descriptors a block may be built for: what F2b measured (formats 71 / 22 / 29 / 71, the render and output
 * sizes), and an output image the chain can store into as it is - uncompressed, laid out as the 1440p one */
static bool f4_key_ok(const f4_key &K, const f4_variant &V)
{
    static const uint32_t want_fmt[4] = {71u, 22u, 29u, 71u};
    bool ok = K.lw == V.lw && K.lh == V.lh && K.ow == V.ow && K.oh == V.oh;
    for (int i = 0; i < 4 && ok; i++)
    {
        const uint32_t *w = K.w[i];
        uint32_t dw = 0, dh = 0;
        if (w[0] == 0u || (w[1] | w[2]) == 0u)
            return false;
        mv_desc_size(w[1], w[2], &dw, &dh);
        ok = ((w[1] >> 20) & 0x1ffu) == want_fmt[i] && dw == (i == 3 ? K.ow : K.lw) && dh == (i == 3 ? K.oh : K.lh);
    }
    /* F4m: at render = output the TAA could write in place - then its output is our colour input too: no block */
    return ok && K.w[3][3] == 0x91b00facu && K.w[3][6] == 0u && K.w[3][7] == 0u &&
           !(K.w[3][0] == K.w[0][0] && (K.w[3][1] & 0xffu) == (K.w[0][1] & 0xffu));
}
/* the descriptors the apply call `target` will most likely bring: the last ones, or - if the game alternates between
 * two sets of images - the ones of two calls before */
static void f4_predict(uint64_t call, uint64_t target, f4_key *out)
{
    const f4_key &k0 = g_f4.hk[call & 3u];
    *out = k0;
    if (call < 3 || g_f4.hk_call[(call - 1u) & 3u] != call - 1u || g_f4.hk_call[(call - 2u) & 3u] != call - 2u)
        return;
    const f4_key &k1 = g_f4.hk[(call - 1u) & 3u], &k2 = g_f4.hk[(call - 2u) & 3u];
    if (memcmp(&k0, &k1, sizeof(k0)) != 0 && memcmp(&k0, &k2, sizeof(k0)) == 0 && ((target - call) & 1u))
        *out = k1;
}
static bool f4_is_barrier(const uint32_t *w)
{
    return w[0] == 0xc0064900u && w[1] == 0x0000c52du && w[2] == 0x20000000u && w[8] == 0xc0079300u &&
           (w[9] | 0x100u) == 0x06000115u && w[10] == w[3] && w[11] == w[4] && w[12] == w[5] && w[13] == 0u;
}
/* block `seq` for the images of K: recorded, turned into words, its barriers moved to our own fence */
static bool f4_build_slot(uint64_t seq, const f4_key &K)
{
    const uint32_t i = (uint32_t)(seq % F4_RING);
    f4_slot &s = g_f4_slots[i];
    const f4_variant &V = f4_var_tab[g_f4.var];
    __atomic_store_n(&s.state, F4S_NONE, __ATOMIC_RELEASE);
    ps5vk_ps5_set_raw_view(g_f4.dview[0], K.w[2]);
    ps5vk_ps5_set_raw_view(g_f4.dview[1], K.w[1]);
    ps5vk_ps5_set_raw_view(g_f4.dview[2], K.w[0]);
    ps5vk_ps5_set_raw_view(g_f4.dview[3], K.w[3]);
    VkCommandBuffer const cmd = g_f4.cmd[i];
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    if (vkResetCommandBuffer(cmd, 0) != VK_SUCCESS || vkBeginCommandBuffer(cmd, &bi) != VK_SUCCESS)
        return false;
    /* F4l: + the last dispatch (F4u: RCAS and / or the colour grade) while the Sharpness or the Color row is not OFF
     * (a block with both OFF is F4k's, word for word) */
    const bool rcas = g_f4.rcas_ok && (f4_sharp_now() != 0 || f4_color_now() != 0);
    const int ndisp = V.nk + 1 + (rcas ? 1 : 0); /* F4f: one exposure dispatch; every dispatch ends with its barrier */
    for (int d = 0; d < ndisp; d++)
    {
        if (rcas && d == ndisp - 1)
        {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_f4.pipe[F4_PIPE_RCAS]);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_f4.pl[F4_PIPE_RCAS], 0, 1,
                                    &g_f4.set_slot[i][3], 0, nullptr);
            vkCmdDispatch(cmd, (K.ow + 7u) / 8u, (K.oh + 7u) / 8u, 1);
            continue;
        }
        /* the exposure first (the chain's pre and head read it), then the chain in order */
        const int k = d == 0 ? F4_PIPE_EXP : d - 1;
        const VkDescriptorSet set = d == 0          ? g_f4.set_slot[i][2]
                                    : k == 0        ? g_f4.set_slot[i][0]
                                    : k == V.nk - 1 ? g_f4.set_slot[i][1]
                                                    : g_f4.set_mid[k];
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_f4.pipe[k]);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g_f4.pl[k], 0, 1, &set, 0, nullptr);
        if (d == 0)
            vkCmdDispatch(cmd, 1, 1, 1); /* one workgroup: f4_exp.comp */
        else
            vkCmdDispatch(cmd, V.k[k].gx, V.k[k].gy, 1);
    }
    if (vkEndCommandBuffer(cmd) != VK_SUCCESS)
        return false;
    uint32_t *const body = s.buf + F4_HEAD;
    const bool ts = !g_f4_nots;
    const uint32_t mid = rcas && ts ? 8u : 0u; /* F4l: room for the timestamp in front of the RCAS dispatch */
    uint32_t n = ps5vk_ps5_build_inline(cmd, body, F4_MAX_WORDS - F4_HEAD - F4_TAIL - mid, nullptr, 0,
                                         (uint32_t *)f4_marker(), (uint32_t)seq);
    if (n == 0)
    {
        if (!g_f4.said_barriers)
            F4L("block %llu: ps5vk could not turn the recording into words (too long for %u, or it needs CPU steps)\n",
                (unsigned long long)seq, F4_MAX_WORDS);
        g_f4.said_barriers = true;
        return false;
    }
    /* every dispatch's barrier: to our fence, with our values (rising in build order, which is the run order) */
    const uint64_t fence = (uint64_t)(uintptr_t)f4_fence();
    const uint32_t v0 = ++g_f4.fence_val;
    uint32_t found = 0, w9 = 0, w16 = 0, q_rcas = 0;
    for (uint32_t p = 0; p + 17u <= n;)
    {
        if (!f4_is_barrier(body + p))
        {
            p++;
            continue;
        }
        uint32_t *const b = body + p;
        if (found == 0)
        {
            w9 = b[9];
            w16 = b[16];
        }
        const uint32_t v = ++g_f4.fence_val;
        b[3] = b[10] = (uint32_t)fence;
        b[4] = b[11] = (uint32_t)(fence >> 32);
        b[5] = b[12] = v;
        found++;
        p += 17u;
        if (rcas && found == (uint32_t)ndisp - 1u)
            q_rcas = p; /* F4l: right after the chain's last kernel's barrier - the RCAS dispatch's packets follow */
    }
    if (found != (uint32_t)ndisp)
    {
        /* ps5vk's in-stream barrier is off, or not the packets this code knows: without them the kernels would read
         * each other's unfinished work */
        if (!g_f4.said_barriers)
            F4L("block %llu: %u in-stream barriers found in %u words, %d expected - FSR4 is off for this session\n",
                (unsigned long long)seq, found, n, ndisp);
        g_f4.said_barriers = true;
        g_f4.dead = true;
        return false;
    }
    /* F4l: a timestamp between the chain's last kernel (its barrier waits for it: the stamp is when it is done) and
     * the RCAS dispatch; the block is copied whole into the game's buffer, so a packet between two whole packets is
     * safe (the barriers above hold their fence's address and value, nothing points inside the block) */
    if (mid && q_rcas > 0 && q_rcas < n)
    {
        memmove(body + q_rcas + 8u, body + q_rcas, (size_t)(n - q_rcas) * 4u);
        const uint64_t at = (uint64_t)(uintptr_t)f4_ts_rcas(i);
        uint32_t *const q = body + q_rcas;
        q[0] = k_f4_ts_packet[0];
        q[1] = k_f4_ts_packet[1];
        q[2] = k_f4_ts_packet[2];
        q[3] = (uint32_t)at;
        q[4] = (uint32_t)(at >> 32);
        q[5] = q[6] = q[7] = 0u;
        n += 8u;
    }
    else
        q_rcas = 0;
    /* in front: a timestamp, then a barrier - all the game recorded before this (its TAA) is done and in memory */
    uint32_t *h = s.buf;
    for (int t = 0; t < 2; t++)
    {
        uint32_t *const q = t == 0 ? h : body + n;
        if (ts)
        {
            const uint64_t at = (uint64_t)(uintptr_t)f4_ts(i, (uint32_t)t);
            q[0] = k_f4_ts_packet[0];
            q[1] = k_f4_ts_packet[1];
            q[2] = k_f4_ts_packet[2];
            q[3] = (uint32_t)at;
            q[4] = (uint32_t)(at >> 32);
            q[5] = q[6] = q[7] = 0u;
        }
        else
            for (int j = 0; j < 8; j++)
                q[j] = F4_NOP1;
    }
    h += 8;
    h[0] = 0xc0064900u;
    h[1] = 0x0000c52du;
    h[2] = 0x20000000u;
    h[3] = h[10] = (uint32_t)fence;
    h[4] = h[11] = (uint32_t)(fence >> 32);
    h[5] = h[12] = v0;
    h[6] = h[7] = 0u;
    h[8] = 0xc0079300u;
    h[9] = w9;
    h[13] = 0u;
    h[14] = h[15] = UINT32_MAX;
    h[16] = w16;
    s.words = F4_HEAD + n + F4_TAIL;
    s.key = K;
    s.var = g_f4.var;
    s.build = g_f4.build_id;
    s.ubo = g_f4.ubo_map[i];
    s.seq = seq;
    s.rcas = rcas;
    __atomic_store_n(&s.state, F4S_READY, __ATOMIC_RELEASE);
    if (rcas && !g_f4.said_rcas)
    {
        g_f4.said_rcas = true;
        F4L("block %llu: %u words (%d dispatches, %u barriers), RCAS yes: %u x %u groups, reads the history %ux%u, "
            "timestamp %s (sharpness %s, color %s)\n",
            (unsigned long long)seq, s.words, ndisp, found + 1u, (K.ow + 7u) / 8u, (K.oh + 7u) / 8u, K.ow, K.oh,
            q_rcas ? "in front of it" : "off", k_f4_sharp_name[f4_sharp_now()], k_f4_color_name[f4_color_now()]);
    }
    if (!g_f4.said_first)
    {
        g_f4.said_first = true;
        F4L("block %llu: %u words (%d dispatches, %u barriers on our fence %p from value %u, wait word %08x poll %u, "
            "timestamps %s)\n",
            (unsigned long long)seq, s.words, ndisp, found + 1u, (void *)f4_fence(), v0, w9, w16, ts ? "on" : "off");
    }
    return true;
}
/* keep up to 2 blocks ahead of the game */
static void f4_fill(uint64_t call, const f4_key &K0)
{
    for (int n = 0; n < 2 && !g_f4.dead; n++)
    {
        const uint64_t use = __atomic_load_n(&g_f4_use, __ATOMIC_ACQUIRE), built = g_f4_built;
        if (built + 1u >= use + 2u)
            return;
        const uint64_t target = g_f4.next_call > call ? g_f4.next_call : call + 1u;
        f4_key K;
        f4_predict(call, target, &K);
        (void)K0;
        if (!f4_key_ok(K, f4_var_tab[g_f4.var]))
        {
            g_f4c.key_bad++;
            if (!g_f4.said_key)
            {
                g_f4.said_key = true;
                static const char *const nm[4] = {"colour", "depth", "motion", "TAA out"};
                F4L("the game's images are not what the chain %s is made for (render %ux%u output %ux%u) - no block "
                    "(said once):\n",
                    f4_var_tab[g_f4.var].name, K.lw, K.lh, K.ow, K.oh);
                for (int i = 0; i < 4; i++)
                    F4L("    %-7s fmt %u | %08x %08x %08x %08x %08x %08x %08x %08x\n", nm[i], (K.w[i][1] >> 20) & 0x1ffu,
                        K.w[i][0], K.w[i][1], K.w[i][2], K.w[i][3], K.w[i][4], K.w[i][5], K.w[i][6], K.w[i][7]);
            }
            return;
        }
        const uint64_t seq = built + 1u;
        if (!f4_build_slot(seq, K))
        {
            g_f4c.build_fails++;
            return;
        }
        g_f4.next_call = target + 1u;
        g_f4c.builds++;
        __atomic_store_n(&g_f4_built, seq, __ATOMIC_RELEASE);
    }
}

/* F4d, for the menu (menu.inc, any thread; the table is constant): is there a chain of `family` (0 FSR4, 1 FSR4 FULL,
 * -1 either) for this size pair */
static bool f4_has_pair(int family, uint32_t lw, uint32_t lh, uint32_t ow, uint32_t oh)
{
    for (int v = 0; v < F4_NVAR; v++)
        if ((family < 0 || f4_var_tab[v].family == family) && f4_var_tab[v].lw == lw && f4_var_tab[v].lh == lh &&
            f4_var_tab[v].ow == ow && f4_var_tab[v].oh == oh && !g_f4.left_out[v])
            return true;
    return false;
}
/* ... and the family's pairs into one output as one help line, from the table: "FSR4: 1080/1116/1188/1260p → 1440p."
 * (the render heights rising). F4g: one output a line - the output running (out_h 2160: 4K, anything else: 1440p) -
 * since all of them no longer fit the help's width, and the line then names only what can run at this output.
 * Written once per family and output; the same bytes whoever writes them. */
/* F4j: a chain's render height the menu can reach at this launch - the launch render, or 1080 / 720 below it where the
 * Render row exists (a 1440p or 1080p launch); every height before the bring-up knows the launch */
static bool f4_pair_reachable(uint32_t lh)
{
    const uint32_t boot = g_ul_boot_rh;
    if (!__atomic_load_n(&g_ul_ready, __ATOMIC_ACQUIRE) || boot == 0u || lh == boot)
        return true;
    return (boot == 1440u || boot == 1080u) && lh < boot && (lh == 1080u || lh == 720u);
}
static const char *f4_pairs_text(int family, uint32_t out_h)
{
    static char text[2][2][96];
    static volatile int done[2][2] = {{0, 0}, {0, 0}};
    const int f = family ? 1 : 0, o = out_h == 2160u ? 1 : 0;
    if (__atomic_load_n(&done[f][o], __ATOMIC_ACQUIRE))
        return text[f][o];
    const uint32_t oh = o ? 2160u : 1440u;
    char t[96];
    /* F4m: the native AA pair (render = output) only while the line still fits the help's width (before the bring-up
     * every height is listed: 720/1080/1116/1188/1260/1440*p is 1079 px of the 848) */
    for (int skip_native = 0; skip_native < 2; skip_native++)
    {
        int n = snprintf(t, sizeof(t), "%s:", f ? "FSR4" : "FSR4-SOLIZ"); /* the menu's names (MD_UPS_NAMES) */
        uint32_t last_lh = 0;
        bool star = false;
        for (int k = 0; k < F4_NVAR && n < (int)sizeof(t) - 48; k++)
        {
            uint32_t lh = UINT32_MAX;
            int at = -1;
            for (int v = 0; v < F4_NVAR; v++)
                if (f4_var_tab[v].family == f && f4_var_tab[v].oh == oh && f4_var_tab[v].lh > last_lh &&
                    f4_var_tab[v].lh < lh && (!skip_native || !f4_native(f4_var_tab[v])) &&
                    f4_pair_reachable(f4_var_tab[v].lh)) /* F4j: only what this launch can reach (the text's width) */
                    lh = f4_var_tab[v].lh, at = v;
            if (lh == UINT32_MAX)
                break;
            const bool un = f4_untrained(f4_var_tab[at]); /* "720*" into 4K: above the student's 2.0x; "1440*": 1.0x */
            star = star || un;
            n += snprintf(t + n, sizeof(t) - (size_t)n, "%s%u%s", last_lh ? "/" : " ", lh, un ? "*" : "");
            last_lh = lh;
        }
        if (!last_lh)
            snprintf(t + n, sizeof(t) - (size_t)n, " no chain into %s.", o ? "4K" : "1440p");
        else
            snprintf(t + n, sizeof(t) - (size_t)n, "p → %s.%s", o ? "4K" : "1440p", star ? " *untrained ratio." : "");
        if (md_text_w(MF_HELP, t, 0.f) <= (float)(MD_W - 2 * MD_L))
            break;
    }
    memcpy(text[f][o], t, sizeof(t));
    if (__atomic_load_n(&g_ul_ready, __ATOMIC_ACQUIRE)) /* F4j: kept once the launch is known */
        __atomic_store_n(&done[f][o], 1, __ATOMIC_RELEASE);
    return text[f][o];
}
/* F4d: the render the game runs at = the launch profile it was patched with (native/one/patches.inc gp_res_profile),
 * unless the live render switch changed it since */
static void f4_log_profile(const char *when, uint32_t lw, uint32_t lh, uint32_t ow, uint32_t oh)
{
    const char *const prof = lw == 2560u && lh == 1440u   ? "QUALITY 1440P (the game's own)"
                             : lw == 2240u && lh == 1260u ? "BALANCED 1260P"
                             : lw == 2112u && lh == 1188u ? "FAST 1188P"
                             : lw == 1984u && lh == 1116u ? "PERF 1116P"
                             : lw == 1920u && lh == 1080u ? "PERF 1080P (or the live Render row)"
                             : lw == 1280u && lh == 720u  ? "PERF 720P (or the live Render row)"
                                                          : "none of the launch profiles";
    /* F4g: a launch profile without the launch upscale lowers the post chain with the render (patches.inc): the
     * game's upscaler then has the same size in and out, and there is no upscale step for FSR4 to replace */
    const char *const hint =
        !(lw == ow && lh == oh) ? ""
        : lw == 2560u ? " (render = output: FSR4 / FSR4 FULL run as native AA (F4m); GAME TAA is the game's plain "
                        "TAA)"
                      : " (render = output at launch: pick GAME TAA / FSR4 - the Output row raises the post chain to "
                        "1440p or 4K through the game's reset (F4j), or Game patches: Launch upscale TO 1440P for no "
                        "reset)";
    char s[640];
    snprintf(s, sizeof(s),
             "launch profile (%s): the game renders %ux%u, its upscaler's output is %ux%u - %s; launched at a render "
             "height of %u; chains for this pair: FSR4 %s, FSR4 FULL %s%s",
             when, lw, lh, ow, oh, prof, g_ul_boot_rh, f4_has_pair(0, lw, lh, ow, oh) ? "yes" : "NO",
             f4_has_pair(1, lw, lh, ow, oh) ? "yes" : "NO",
             hint);
    F4L("%s\n", s);
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F4d: %s\n", s);
}

/* F4j: FSR4's reservation as it would be with its 4K pairs kept (f4_defer) - for the "4K beside Frame gen" line */
static uint64_t g_f4j_need_all = 0;
/* F4m: FSR4's reservation with its 1440p-output pairs only (f4_defer) - what it keeps beside a frame generator */
static uint64_t g_f4m_need_1440 = 0;
#if G6_FSR4_FG
/* F4s (fsr4_f4s.inc, included after this file): FSR3 beside FSR4, dry, and the FG block's timestamps */
static void f4s_start(void);   /* module start, after Frame gen READY: the switches and the crash guard */
static void f4s_poll(void);    /* twice a second on the worker: FSR3's build when its rules let it */
static bool f4s_holds_4k(void); /* Output 4K waits while FSR3 is still to be built at the session's start */
static const char *f4s_fz_ask(void); /* fsr4_f4k.inc's frame gen set on the diet store: the freeze capture (step 4) */
/* step 4: the generator of the frames shown (the worker, each block with a generated frame asked): 0 MOTION, 1 FSR3 -
 * the status line's eng= */
static volatile int g_f4s_eng = 0;
/* ================================================================ F4i: MOTION frame generation x2 beside FSR4 */
/* The menu's Frame gen row (menu.inc, flag "f4-fg") asks for it at the next launch. Then, at module start:
 *  - FSR4's reservation leaves out the 4K-output pairs, and the Output row stays at 1440P: that memory goes to MOTION;
 *  - f4fg_build sizes one VMA pool exactly - the frame ring (3 x 32 MiB), two output images (2 x 32 MiB) and MOTION's
 *    buffers and images at its 1920x1080 ring (mvfg_spv_f4i.h, ~128 MiB), each as the driver sizes it, placed in the
 *    order they are made - and makes it only if the kernel has it with F4FG_HEADROOM left for the game (Fable's F4i
 *    design: 552 MiB free at a PERF 1080P launch, ~456 MiB for FSR4 + MOTION, ~96 MiB left);
 *  - the LSFG backend as a store only (patch_lsfg_store.py), then MOTION's 13 pipelines and its resources on the frame
 *    worker, every allocation into that pool; then g_f4fg_on: one generated frame a real frame at the most
 *    (loop_label_inline.inc), none in 40 -> 120.
 * Anything short of that: real frames only, as F4h, and the F4 log says why. */
#define F4FG_FLAG "/data/ps5-fg-f4-fg"
#define F4FG_HEADROOM (80ull << 20) /* left free for the game after both pools (the kernel's free blocks, summed) */
#define F4FG_MARGIN (4ull << 20)    /* on top of the placed sizes */
static bool worker_run(void (*fn)(void *), void *arg, uint32_t timeout_ms); /* loop_label_inline.inc (below) */
static bool g_f4fg_asked = false; /* Frame gen ON at launch */
static VmaPool g_f4fg_pool = VK_NULL_HANDLE;
static uint64_t g_f4fg_pool_bytes = 0;
static uint64_t g_f4fg_need = 0; /* F4m: the pool f4fg_build sized (kept even when it then refused) */
static uint64_t g_f4fg_store_bytes = 0; /* F4n: the store's share of it (the frame ring + the output images, placed first) */
static bool g_f4fg_pool_kept = false;   /* F4n: MOTION failed and left resources in its pool (not given back) */
static uint64_t g_f4n_img2 = 0;         /* F4n: two RGBA16F 3840x2160 images as the driver sizes and places them */
#define F4N_NO_YIELD_FLAG "/data/ps5-fg-f4n-no-yield" /* F4n off: Frame gen keeps the 4K pairs out, as F4m */

/* the kernel's free direct memory: the largest block (2 MiB aligned) and the free blocks summed walking up from 0 (a
 * lower bound, as f4_mem_report says) */
static void f4fg_free(uint64_t *big, uint64_t *sum)
{
    *big = *sum = 0;
    if (!sceKernelAvailableDirectMemorySize)
        return;
    const int64_t total = sceKernelGetDirectMemorySize();
    int64_t at = 0;
    size_t z = 0;
    if (sceKernelAvailableDirectMemorySize(0, total, 0x200000, &at, &z) == 0)
        *big = z;
    int blocks = 0;
    int64_t from = 0;
    while (blocks < 128 && from < total)
    {
        int64_t a2 = 0;
        size_t z2 = 0;
        if (sceKernelAvailableDirectMemorySize(from, total, 0x4000, &a2, &z2) != 0 || z2 == 0 || a2 < from)
            break;
        *sum += z2;
        blocks++;
        from = a2 + (int64_t)z2;
    }
}
static uint64_t f4fg_align(uint64_t v, uint64_t a)
{
    return a > 1u ? (v + a - 1u) / a * a : v;
}
/* one image as the driver sizes it (a throw-away image of the same create info, no memory bound), and one buffer */
static bool f4fg_req_image(VkDevice device, uint32_t w, uint32_t h, VkFormat fmt, VkImageUsageFlags usage, uint32_t mips,
                           VkMemoryRequirements *r, VkResult *rc_out = nullptr)
{
    VkImageCreateInfo ici = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = fmt;
    ici.extent = {w, h, 1};
    ici.mipLevels = mips ? mips : 1u;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = usage;
    ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImage img = VK_NULL_HANDLE;
    const VkResult rc = vkCreateImage(device, &ici, nullptr, &img);
    if (rc_out)
        *rc_out = rc;
    if (rc != VK_SUCCESS || img == VK_NULL_HANDLE)
        return false;
    *r = {};
    vkGetImageMemoryRequirements(device, img, r);
    vkDestroyImage(device, img, nullptr);
    return true;
}
static bool f4fg_req_buffer(VkDevice device, uint64_t bytes, VkMemoryRequirements *r)
{
    VkBufferCreateInfo bci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = bytes;
    bci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT; /* mvfg.inc fg_buffer */
    VkBuffer b = VK_NULL_HANDLE;
    if (vkCreateBuffer(device, &bci, nullptr, &b) != VK_SUCCESS || b == VK_NULL_HANDLE)
        return false;
    *r = {};
    vkGetBufferMemoryRequirements(device, b, r);
    vkDestroyBuffer(device, b, nullptr);
    return true;
}
/* placed at the next free byte past *at that its alignment and the buffer-image granularity allow; F4m: align_max,
 * when given, keeps the largest alignment the driver asked for */
static void f4fg_place_req(const VkMemoryRequirements &r, uint64_t gran, uint64_t *at, uint64_t *align_max)
{
    *at = f4fg_align(*at, r.alignment > gran ? r.alignment : gran) + r.size;
    if (align_max && r.alignment > *align_max)
        *align_max = r.alignment;
}
static void f4fg_refuse(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void f4fg_refuse(const char *fmt, ...)
{
    char s[600];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof(s), fmt, ap);
    va_end(ap);
    F4L("F4i: Frame gen NOT built: %s - real frames only this session (FSR4 as F4h)\n", s);
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F4i: Frame gen NOT built: %s\n", s);
}
/* the Frame gen pool as the driver sizes it, everything in the order the store and mvfg_init make it: F4i's store (frame
 * ring 3 + outputs 2) and MOTION with two pyramids, or F4q's diet store (P - a storage image too - + one output) and one
 * pyramid, or F5's x3 store (diet with x3: P + two outputs by generation, two pyramids), or F5d's x4 store (P + three
 * outputs, f5_fg_layout's pyramids). outs / pyramids / share_l0: f5_pick.h f5_layout (f5_fg_layout gives the session's;
 * the placing is f5_fg_pool, host-tested). 0 when the driver refused a throw-away image or buffer.
 * F5d S0: the driver's own size of a pyramid's level 0 (the [CHUA DO] of THIET-KE-F5D-X4.md 4 - option B's exact MiB)
 * and of its levels 1..9, kept for f4fg_build's F5d line */
static VkMemoryRequirements g_f5d_l0 = {}; /* level 0 of a pyramid, as the last f4fg_size had it */
static uint64_t g_f5d_l19 = 0;             /* levels 1..9 of a pyramid, placed one after another */
static_assert(FG_LEVELS + 1 <= F5_FG_LEVELS_MAX, "f5_pick.h f5_fg_reqs holds every level of a pyramid");
static uint64_t f4fg_size(VkDevice device, VmaAllocator allocator, bool diet, uint32_t outs, uint32_t pyramids,
                          bool share_l0, uint64_t *store_out, uint64_t *motion_out)
{
    VmaAllocatorInfo vai = {};
    vmaGetAllocatorInfo(allocator, &vai);
    VkPhysicalDeviceProperties pp = {};
    vkGetPhysicalDeviceProperties(vai.physicalDevice, &pp);
    const uint64_t gran = pp.limits.bufferImageGranularity ? pp.limits.bufferImageGranularity : 1u;
    const VkImageUsageFlags ring_use = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                       VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                       (diet ? VK_IMAGE_USAGE_STORAGE_BIT : 0u); /* patch_lsfg_store.py */
    const VkImageUsageFlags out_use = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                      VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    const VkImageUsageFlags fg_use = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT; /* mvfg.inc fg_image */
    VkMemoryRequirements r = {};
    f5_fg_reqs q = {};
    auto take = [&](bool got, f5_req *to) {
        if (got)
            *to = f5_req{r.size, r.alignment};
        return got;
    };
    const uint64_t rn = (uint64_t)FG_RW * FG_RH;
    bool ok = take(f4fg_req_image(device, LSFG_W, LSFG_H, LSFG_FORMAT, ring_use, 1u, &r), &q.frame) &&
              take(f4fg_req_image(device, LSFG_W, LSFG_H, VK_FORMAT_R8G8B8A8_UNORM, out_use, 1u, &r), &q.out) &&
              take(f4fg_req_buffer(device, rn * 8u * 3u, &r), &q.snap) &&
              take(f4fg_req_buffer(device, rn * 4u * 2u, &r), &q.keys) &&
              take(f4fg_req_buffer(device, FG_TAGS_BYTES, &r), &q.tags) &&
              take(f4fg_req_buffer(device, FG_MASK_BYTES, &r), &q.masks) &&
              take(f4fg_req_image(device, FG_RW, FG_RH, VK_FORMAT_R16G16B16A16_SFLOAT, fg_use, 1u, &r), &q.dil);
    {
        uint32_t lw = FG_RW, lh = FG_RH;
        for (int l = 0; l <= FG_LEVELS && ok; l++)
        {
            if (l > 0)
                lw = (lw + 1u) / 2u, lh = (lh + 1u) / 2u;
            ok = take(f4fg_req_image(device, lw, lh, VK_FORMAT_R16G16B16A16_SFLOAT, fg_use, 1u, &r), &q.lvl[l]);
            if (ok && l == 0)
                g_f5d_l0 = r;
        }
        q.nlvl = FG_LEVELS + 1;
    }
    if (!ok)
        return 0;
    uint64_t at = 0;
    for (int l = 1; l <= FG_LEVELS; l++)
        f5_place(q.lvl[l], gran, &at);
    g_f5d_l19 = at;
    const f5_layout lay = {diet ? 1u : 3u, outs, pyramids, share_l0};
    return f5_fg_pool(&q, gran, lay, F4FG_MARGIN, store_out, motion_out);
}
static uint64_t f4fg_size(VkDevice device, VmaAllocator allocator, const f5_layout &lay, uint64_t *store_out,
                          uint64_t *motion_out)
{
    return f4fg_size(device, allocator, lay.frames == 1u, lay.outs, lay.pyramids, lay.share_l0, store_out, motion_out);
}

/* F4q 2 (THIET-KE-F4Q 2): at module start, before FSR4's reservation - does the diet store fit beside FSR4 with its 4K
 * pairs (all = that reservation)? The kernel's free sum K0 - all - pool >= F4FG_HEADROOM, and the largest block holds
 * each; 8 MiB short is taken from FSR4's 16 MiB margin (rung 2: its largest chain still has 8 left). True: *take is
 * FSR4's reservation. False (short, refused, or /data/ps5-fg-f4q-ring3): F4n's layout (168 + 296, the store given for 4K) */
#define F4Q_RING3_FLAG "/data/ps5-fg-f4q-ring3"
/* F5 (THIET-KE-F5-X3-FSR3.md S2): the menu's Frame gen row at ON X3 - the x3 layout, if the kernel has it: FSR4 with its
 * 1440p pairs only (n1440) + the diet store with two outputs and both pyramids, 80 MiB left for the game. Then Mode
 * 40 -> 120 carries two generated frames a real one (FSR3) and Output stays 1440P. Short: the layout this launch would
 * have had without the switch (the F4q line below says which). The rule itself is f5_pick.h's f5_tier (host-tested) */
#define F5_X3_FLAG "/data/ps5-fg-f4-x3"
/* F5d (THIET-KE-F5D-X4.md S2): the menu's Frame gen row at ON X4 - the x4 layout, if the kernel has it: FSR4 with its
 * 1440p pairs only + the diet store with three outputs (f5_fg_layout's pyramids), 80 MiB left for the game; Output
 * stays 1440P (Output 4K is x2 only). Short: the x3 layout, then the layout this launch would have had without either
 * switch. The x4 layout is the x3 layout and more: g_f5_x3 is set with it, so everything x3 does (the 1440p pairs
 * only, Output held, Mode 40->120 with two) holds there too; g_f5_x4 adds the third output */
#define F5_X4_FLAG "/data/ps5-fg-f4-x4"
static_assert(F5_HEADROOM == F4FG_HEADROOM, "f5_pick.h keeps the game's headroom of f4fg_build");
static bool f4q_diet_decide(VkDevice device, VmaAllocator allocator, uint64_t all, uint64_t n1440, uint64_t *take)
{
    uint64_t store = 0, motion = 0;
    const uint64_t pool = f4fg_size(device, allocator, f5_fg_layout(true, false, false), &store, &motion);
    uint64_t big = 0, sum = 0;
    f4fg_free(&big, &sum);
    const bool off = sw_on(F4Q_RING3_FLAG);
    const bool x4_asked = !off && sw_on(F5_X4_FLAG);
    const bool x3_asked = !off && sw_on(F5_X3_FLAG);
    const bool x3_try = x3_asked || x4_asked; /* ON X4 short falls to x3 */
    uint64_t store3 = 0, motion3 = 0, store4 = 0, motion4 = 0;
    const uint64_t pool3 = x3_try ? f4fg_size(device, allocator, f5_fg_layout(true, true, false), &store3, &motion3) : 0;
    const f5_layout lay4 = f5_fg_layout(true, true, true);
    const uint64_t pool4 = x4_asked ? f4fg_size(device, allocator, lay4, &store4, &motion4) : 0;
    /* the tier: x4 if asked and it fits, then x3 if asked (or x4 was) and it fits, else F4q's rule as it always was
     * (off: no diet pool to try) */
    const int tier = f5_tier(sum, big, all, n1440, off ? 0 : pool, pool3, pool4, x3_asked, x4_asked, take);
    g_f5_x4 = tier == F5_TIER_X4;
    g_f5_x3 = tier == F5_TIER_X3 || g_f5_x4;
    g_f5_x4_asked = x4_asked; /* F5d S7: the menu's ON X4 help (asked and short) */
    if (x4_asked)
    {
        const int64_t kept4 = (int64_t)sum - (int64_t)n1440 - (int64_t)pool4;
        /* how much was missing: the game's 80 MiB, or the largest block */
        const int64_t short_sum = (int64_t)F4FG_HEADROOM - kept4;
        const int64_t short_big = (int64_t)(n1440 > pool4 ? n1440 : pool4) - (int64_t)big;
        const int64_t short4 = short_sum > short_big ? short_sum : short_big;
        char why[200];
        if (g_f5_x4)
            snprintf(why, sizeof(why), "X4: up to three generated frames a real one (FSR3), Output held at 1440P");
        else if (!pool4)
            snprintf(why, sizeof(why), "SHORT: the driver refused a throw-away image while sizing the x4 store - x3 next");
        else if (!n1440)
            snprintf(why, sizeof(why), "SHORT: this build's table has no 1440p-output pair - x3 next");
        else
            snprintf(why, sizeof(why), "SHORT by %.1f MiB (%s) - x3 next", short4 > 0 ? (double)short4 / 1048576.0 : 0.0,
                     short_sum >= short_big ? "the game's 80" : "the largest block");
        F4L("F5: x4 asked (" F5_X4_FLAG "): FSR4 with its 1440p pairs only %.1f + pool %.1f (store %.1f - previous frame "
            "1 x %ux%u + outputs %u x %ux%u; MOTION %.1f, %u pyramids%s) of the kernel's %.1f (largest block %.1f): the "
            "game would keep %.1f (%.0f wanted) - %s\n",
            (double)n1440 / 1048576.0, (double)pool4 / 1048576.0, (double)store4 / 1048576.0, LSFG_W, LSFG_H, lay4.outs,
            LSFG_W, LSFG_H, (double)motion4 / 1048576.0, lay4.pyramids, lay4.share_l0 ? ", level 0 shared" : "",
            (double)sum / 1048576.0, (double)big / 1048576.0, kept4 > 0 ? (double)kept4 / 1048576.0 : 0.0,
            (double)F4FG_HEADROOM / 1048576.0, why);
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F5: x4 asked - %s\n",
             g_f5_x4 ? "X4 layout (FSR4 1440p pairs + the x4 store)" : "SHORT: x3 tried next");
        if (g_f5_x4)
            return true; /* the diet store's paths, with the second and third outputs and pyramids (level 0 shared) */
    }
    if (x3_try)
    {
        const int64_t kept3 = (int64_t)sum - (int64_t)n1440 - (int64_t)pool3;
        F4L("F5: %s: FSR4 with its 1440p pairs only %.1f + pool %.1f (store %.1f - previous frame "
            "1 x %ux%u + outputs 2 x %ux%u; MOTION %.1f, two pyramids) of the kernel's %.1f (largest block %.1f): the game "
            "would keep %.1f (%.0f wanted) - %s\n",
            x3_asked ? "x3 asked (" F5_X3_FLAG ")" : "x3 tried (x4 asked and short)", (double)n1440 / 1048576.0,
            (double)pool3 / 1048576.0, (double)store3 / 1048576.0, LSFG_W, LSFG_H, LSFG_W,
            LSFG_H, (double)motion3 / 1048576.0, (double)sum / 1048576.0, (double)big / 1048576.0,
            kept3 > 0 ? (double)kept3 / 1048576.0 : 0.0, (double)F4FG_HEADROOM / 1048576.0,
            g_f5_x3  ? "X3: two generated frames a real one in Mode 40->120 (FSR3), Output held at 1440P"
            : !pool3 ? "SHORT: the driver refused a throw-away image while sizing the x3 store - the layout below"
            : !n1440 ? "SHORT: this build's table has no 1440p-output pair - the layout below"
                     : "SHORT: the layout below (x2), as without the switch");
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F5: x3 %s - %s\n", x3_asked ? "asked" : "tried",
             g_f5_x3 ? "X3 layout (FSR4 1440p pairs + the x3 store)" : "SHORT: this launch's x2 layout");
        if (g_f5_x3)
            return true; /* the diet store's paths, with the second output and pyramid */
    }
    const char *v = "SHORT: Frame gen gives its store for 4K (F4n)";
    const bool ok = tier == F5_TIER_BOTH || tier == F5_TIER_BOTH_M8;
    if (off)
        v = "OFF by " F4Q_RING3_FLAG ": Frame gen gives its store for 4K (F4n)";
    else if (!pool)
        v = "SHORT: the driver refused a throw-away image while sizing the diet store - F4n's layout";
    else if (tier == F5_TIER_BOTH)
        v = "BOTH: Output 4K and Frame gen together";
    else if (tier == F5_TIER_BOTH_M8)
        v = "BOTH (margin 8): FSR4's margin 16 -> 8 MiB, Output 4K and Frame gen together";
    const int64_t kept = (int64_t)sum - (int64_t)*take - (int64_t)pool;
    F4L("F4q: 4K with Frame gen: FSR4 %.1f + pool %.1f (store %.1f - previous frame 1 x %ux%u + output 1 x %ux%u; MOTION "
        "%.1f, one pyramid) of the kernel's %.1f (largest block %.1f): the game keeps %.1f (%.0f wanted) - %s\n",
        (double)*take / 1048576.0, (double)pool / 1048576.0, (double)store / 1048576.0, LSFG_W, LSFG_H, LSFG_W, LSFG_H,
        (double)motion / 1048576.0, (double)sum / 1048576.0, (double)big / 1048576.0,
        kept > 0 ? (double)kept / 1048576.0 : 0.0, (double)F4FG_HEADROOM / 1048576.0, v);
    return ok;
}

/* module start, after FSR4's reservation (f4_defer): the FG pool, the store and MOTION - or nothing */
static void f4fg_build(VkDevice device, VmaAllocator allocator)
{
    /* 1. the launch render must fit MOTION's ring, or be the game's own 1440p (its Render row then offers 1080P / 720P:
     *    a larger render is never snapshotted - fg_render_size - so those frames go out real) */
    uint32_t z[4] = {0u, 0u, 0u, 0u};
    if (mv_plausible(MV_OBJ_FALLBACK))
        for (int i = 0; i < 4; i++)
            z[i] = ul_ld32(MV_OBJ_FALLBACK, 0x44 + 4 * i);
    bool sized = true;
    for (int i = 0; i < 4; i++)
        sized = sized && z[i] >= 180u && z[i] <= 7680u;
    if (!sized)
    {
        f4fg_refuse("the game's upscaler holds no plausible sizes at module start (%u x %u -> %u x %u)", z[0], z[1], z[2],
                    z[3]);
        return;
    }
    const bool fits = z[0] <= FG_RW && z[1] <= FG_RH;
    const bool quality = z[0] == 2560u && z[1] == 1440u && z[2] == 2560u && z[3] == 1440u;
    if (!fits && !quality)
    {
        f4fg_refuse("this launch renders %u x %u, above MOTION's %u x %u ring beside FSR4 - Launch resolution PERF 1080P or "
                    "PERF 720P (or QUALITY 1440P with the Render row at 1080P / 720P)",
                    z[0], z[1], FG_RW, FG_RH);
        return;
    }
    const bool diet = g_f4q_diet; /* F4q: the diet store (f4_defer decided it before FSR4's reservation) */
    const bool x3 = g_f5_x3;      /* F5: with two outputs and both pyramids; FSR4 holds no 4K pair then */
    if (!((z[2] == 2560u && z[3] == 1440u) || (diet && !x3 && z[2] == 3840u && z[3] == 2160u)))
    {
        f4fg_refuse("the game's upscaler outputs %u x %u, not the 1440p FSR4 runs at beside Frame gen%s", z[2], z[3],
                    x3 ? " x3 (F5: FSR4 keeps its 1440p pairs only)" : diet ? " (or 4K with the diet store)" : "");
        return;
    }
    /* 2. the pool's size: everything the store and mvfg_init make, as the driver sizes it, in that order */
    VmaAllocatorInfo vai = {};
    vmaGetAllocatorInfo(allocator, &vai);
    uint64_t store_bytes = 0, motion_bytes = 0;
    const bool x4 = g_f5_x4; /* F5d: and a third output (g_f5_x3 is true with it) */
    const f5_layout lay = f5_fg_layout(diet, x3, x4);
    const uint64_t need = f4fg_size(device, allocator, lay, &store_bytes, &motion_bytes);
    if (!need)
    {
        f4fg_refuse("the driver refused a throw-away image or buffer while sizing the pool");
        return;
    }
    g_f4fg_store_bytes = store_bytes; /* F4n */
    g_f4fg_need = need;
    /* 3. the kernel must have it in one block, and the game keep F4FG_HEADROOM after it */
    uint64_t big = 0, sum = 0;
    f4fg_free(&big, &sum);
    char pyr[80];
    if (x4)
        snprintf(pyr, sizeof(pyr), ", %u pyramids%s (F5d x4 on the diet store)", lay.pyramids,
                 lay.share_l0 ? ", level 0 shared" : "");
    else
        snprintf(pyr, sizeof(pyr), "%s",
                 x3 ? ", two pyramids (F5 x3 on the diet store)" : diet ? ", one pyramid (F4q diet)" : "");
    F4L("F4i: Frame gen pool: %.1f MiB (the store %.1f - %s %ux%u + outputs %d x %ux%u; MOTION %.1f at its %ux%u "
        "ring%s; + %.0f margin); the kernel has %.1f MiB in its largest block, %.1f MiB free in all; after the pool the game "
        "would keep %.1f MiB (at least %.0f wanted)\n",
        (double)need / 1048576.0, (double)store_bytes / 1048576.0, diet ? "previous frame 1 x" : "frame ring 3 x", LSFG_W,
        LSFG_H, (int)lay.outs, LSFG_W, LSFG_H, (double)motion_bytes / 1048576.0, FG_RW, FG_RH, pyr,
        (double)F4FG_MARGIN / 1048576.0, (double)big / 1048576.0,
        (double)sum / 1048576.0, sum > need ? (double)(sum - need) / 1048576.0 : 0.0, (double)F4FG_HEADROOM / 1048576.0);
    /* F5d S0: a pyramid's level 0 as the driver sizes it - option B's exact MiB (THIET-KE-F5D-X4.md 4, 8) */
    F4L("F5d: MOTION's pyramid as the driver sizes it: level 0 (%ux%u RGBA16F) %.2f MiB, alignment %llu KiB (%.2f MiB "
        "raw); levels 1..%d %.2f MiB placed - a pyramid %.2f MiB, one sharing level 0 (x4, option B) %.2f MiB\n",
        FG_RW, FG_RH, (double)g_f5d_l0.size / 1048576.0, (unsigned long long)(g_f5d_l0.alignment >> 10),
        (double)((uint64_t)FG_RW * FG_RH * 8u) / 1048576.0, FG_LEVELS, (double)g_f5d_l19 / 1048576.0,
        (double)(g_f5d_l0.size + g_f5d_l19) / 1048576.0, (double)g_f5d_l19 / 1048576.0);
    {
        /* F4j: would 4K output fit beside Frame gen? FSR4 would reserve g_f4j_need_all (its 4K pairs kept) instead of
         * g_f4.pool_bytes; the game keeps what is left after that and the pool. The output stays 1440p either way in
         * F4j: this line is the console's evidence for a later build */
        const int64_t keep = (int64_t)sum + (int64_t)g_f4.pool_bytes - (int64_t)g_f4j_need_all - (int64_t)need;
        F4L("F4j: 4K beside Frame gen: FSR4 would take %.1f MiB (now %.1f), the pool %.1f: the game would keep %.1f MiB "
            "(%.0f wanted)%s - Output stays 1440P\n",
            (double)g_f4j_need_all / 1048576.0, (double)g_f4.pool_bytes / 1048576.0, (double)need / 1048576.0,
            keep > 0 ? (double)keep / 1048576.0 : 0.0, (double)F4FG_HEADROOM / 1048576.0,
            keep > 0 ? "" : " (short of memory)");
    }
    if (big < need || sum < need + F4FG_HEADROOM)
    {
        f4fg_refuse("not enough memory beside FSR4: the pool needs %.1f MiB in one block (the largest is %.1f) and %.0f MiB "
                    "must stay free for the game (%.1f would)",
                    (double)need / 1048576.0, (double)big / 1048576.0, (double)F4FG_HEADROOM / 1048576.0,
                    sum > need ? (double)(sum - need) / 1048576.0 : 0.0);
        return;
    }
    /* 4. the pool: one block, made now, kept for the session (FSR4's way) */
    VmaAllocationCreateInfo aci = {};
    aci.usage = VMA_MEMORY_USAGE_CPU_TO_GPU;
    uint32_t type = 0;
    VkResult r = vmaFindMemoryTypeIndex(allocator, ~0u, &aci, &type);
    VmaPoolCreateInfo pci = {};
    pci.memoryTypeIndex = type;
    pci.blockSize = need;
    pci.minBlockCount = 1;
    pci.maxBlockCount = 1;
    VmaPool pool = VK_NULL_HANDLE;
    if (r == VK_SUCCESS)
        r = vmaCreatePool(allocator, &pci, &pool);
    if (r != VK_SUCCESS || pool == VK_NULL_HANDLE)
    {
        f4fg_refuse("the pool of %.1f MiB could not be made (%d)", (double)need / 1048576.0, (int)r);
        f4_mem_report("after the failed Frame gen pool", need, true);
        return;
    }
    /* 5. the store, from the pool */
    g_alloc_pool = pool;
    lsfg::Backend *const b = new lsfg::Backend();
    std::string err;
    bool store_ok = b->CreateStore(vai.physicalDevice, device, allocator, LSFG_W, LSFG_H, LSFG_FORMAT, err, lay.frames,
                                   lay.outs); /* F4q: the diet store - P + one output; F5 x3: + gen 1's; F5d x4: + gen 2's */
    if (store_ok && x3 && (!b->OutputView(1, 0) || !b->OutputMapped(1, 0)))
    {
        store_ok = false;
        err = "the x3 store has no second generation's output image";
    }
    if (store_ok && x4 && (!b->OutputView(2, 0) || !b->OutputMapped(2, 0)))
    {
        store_ok = false;
        err = "the x4 store has no third generation's output image";
    }
    if (store_ok)
    {
        /* the copy-out is a plain memcpy into the display buffers only when the output is tiled as they are (ps5vk:
         * 2 MiB alignment, lsfg_test.cpp's output check) - an F4 build made no present image to tile it through */
        VkMemoryRequirements oreq = {};
        vkGetImageMemoryRequirements(device, b->OutputImage(), &oreq);
        if (oreq.alignment < 0x200000u)
        {
            store_ok = false;
            err = "the output image is not tiled (alignment " + std::to_string((unsigned long long)oreq.alignment) + ")";
        }
        if (store_ok && x3)
        {
            /* F5: the second generation's output is copied out the same way */
            vkGetImageMemoryRequirements(device, b->OutputImage(1, 0), &oreq);
            if (oreq.alignment < 0x200000u)
            {
                store_ok = false;
                err = "the second output image is not tiled (alignment " +
                      std::to_string((unsigned long long)oreq.alignment) + ")";
            }
        }
        if (store_ok && x4)
        {
            /* F5d: and the third generation's */
            vkGetImageMemoryRequirements(device, b->OutputImage(2, 0), &oreq);
            if (oreq.alignment < 0x200000u)
            {
                store_ok = false;
                err = "the third output image is not tiled (alignment " +
                      std::to_string((unsigned long long)oreq.alignment) + ")";
            }
        }
    }
    if (store_ok)
    {
        /* 6. MOTION: its pipelines and resources on the frame worker's stack (as lsfg_test.cpp builds it in other
         *    builds), every allocation into the pool */
        g_backend = b;
        struct f4fg_boot
        {
            VkDevice device;
            VmaAllocator allocator;
        } boot = {device, allocator};
        lsfg_heap_scope(1); /* the compiler's small blocks from our own arena, not the game's heap (heap.cpp) */
        if (!worker_run([](void *p) { mvfg_init(((f4fg_boot *)p)->device, ((f4fg_boot *)p)->allocator); }, &boot, 3000))
        {
            flog("/data/ps5-framegen-logs/ps5-worker.txt",
                 "fsr4 F4i: the frame worker did not take MOTION's start-up job - built on the start-up thread\n");
            mvfg_init(device, allocator);
        }
        lsfg_heap_scope(-1);
    }
    g_alloc_pool = VK_NULL_HANDLE;
    VmaDetailedStatistics st = {};
    vmaCalculatePoolStatistics(allocator, pool, &st);
    if (!store_ok || !g_fg_ready)
    {
        /* give back what can be: the store's images; the pool too when nothing of MOTION's is left in it (a pipeline
         * that failed returns before any resource is made) */
        g_backend = nullptr;
        delete b;
        vmaCalculatePoolStatistics(allocator, pool, &st);
        const uint32_t left = st.statistics.allocationCount;
        if (left == 0)
            vmaDestroyPool(allocator, pool);
        g_f4fg_pool_kept = left != 0; /* F4n: that memory is not back in the kernel */
        f4fg_refuse("%s; the pool %s", store_ok ? "MOTION could not be built (ps5-worker.txt: the mvfg: lines)" : err.c_str(),
                    left == 0 ? "given back" : "KEPT: MOTION's resources are left in it");
        return;
    }
    g_f4fg_pool = pool;
    g_f4fg_pool_bytes = need;
    __atomic_store_n(&g_f4fg_on, true, __ATOMIC_RELEASE);
    F4L("F4i: Frame gen READY - MOTION x2 beside FSR4 (render up to %ux%u -> 4K display buffers): pool %.1f MiB, %.1f MiB "
        "of it used by %u allocations; one generated frame a real frame (Mode 30->60 / 60->120; none in 40->120 / "
        "UNLOCKED / OFF)%s\n",
        FG_RW, FG_RH, (double)need / 1048576.0, (double)st.statistics.allocationBytes / 1048576.0,
        st.statistics.allocationCount,
        diet ? "; F4q diet store: the current frame read from the game's display buffer, the previous one in P" : "");
    if (x4)
        F4L("F5: the x4 store is up (three outputs by generation, %u pyramids%s): FSR3 builds its third generated frame "
            "on it (the fsr3: F5 x4 store lines); UNLOCK 120HZ then picks x2, x3 or x4 by the frame rate (FSR3; "
            "/data/ps5-fg-x3cap: x3 at the most, live), Mode 40->120 carries two as on the x3 store; MOTION keeps one, "
            "none in 40->120\n",
            lay.pyramids, lay.share_l0 ? ", level 0 shared" : "");
    else if (x3)
        F4L("F5: the x3 store is up (two outputs by generation, two pyramids): Mode 40->120 carries two generated frames "
            "a real one once FSR3 is built and the Generator row is FSR3 (fsr4_f4s.inc); MOTION keeps one, none in "
            "40->120\n");
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F4i: Frame gen READY (MOTION beside FSR4, pool %.1f MiB%s)\n",
         (double)need / 1048576.0, x4 ? "; F5d x4 store" : x3 ? "; F5 x3 store" : "");
    f4_mem_report("after F4i's Frame gen pool", 0, true);
}

/* ================================================================ F4n: Output 4K with Frame gen asked at launch */
/* THIET-KE-F4N-4K-FG.md (option B2). MOTION runs at 1440p output only, so 4K and MOTION never run together: picking
 * Output 4K stops MOTION for the session and its store - the frame ring and the output images, made first in the Frame
 * gen pool - holds the 4K chain's history + reprojected; the rest of that chain fits FSR4's own block. No pool is made
 * or destroyed for it and the kernel's free memory does not move. Frame gen stays off until the next launch (its row
 * stays ON). Also: Frame gen asked but not built - FSR4 takes its 4K-sized block back at once. */
static VkResult f4n_make_pool(VmaAllocator allocator, uint64_t bytes, VmaPool *pool)
{
    VmaAllocationCreateInfo aci = {};
    aci.usage = VMA_MEMORY_USAGE_CPU_TO_GPU;
    uint32_t type = 0;
    VkResult r = vmaFindMemoryTypeIndex(allocator, ~0u, &aci, &type);
    VmaPoolCreateInfo pci = {};
    pci.memoryTypeIndex = type;
    pci.blockSize = bytes;
    pci.minBlockCount = 1;
    pci.maxBlockCount = 1;
    *pool = VK_NULL_HANDLE;
    if (r == VK_SUCCESS)
        r = vmaCreatePool(allocator, &pci, pool);
    if (r != VK_SUCCESS)
        *pool = VK_NULL_HANDLE;
    return r;
}
/* the 4K pairs Frame gen held are back (both ways in: the store given, or Frame gen not built) */
static void f4n_pairs_back(void)
{
    for (int v = 0; v < F4_NVAR; v++)
        if (g_f4n_fg_out[v])
            g_f4.left_out[v] = false;
}
/* module start, after f4fg_build and the FSR 3.1 dry run (f4_defer) */
static void f4n_after_fg(VkDevice device, VmaAllocator allocator)
{
    if (g_f5_x3 && __atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE))
    {
        /* F5: the x3 layout runs - FSR4 holds its 1440p pairs only and the store is not given for 4K (its second output
         * and pyramid took that room): Output stays 1440P this session. Not built: F4n's cases (b) / (c) below - FSR4's
         * block takes its 4K size back */
        __atomic_store_n(&g_f4n_yield, F4N_Y_NO, __ATOMIC_SEQ_CST);
        if (g_f5_x4)
        {
            /* F5d: the x4 layout is the x3 layout and more - the same hold (Output 4K is x2 only) */
            F4L("F5: x4 runs - FSR4's reservation %.1f MiB holds its 1440p pairs only: Output stays 1440P this session "
                "(Frame gen ON, not ON X3 / ON X4, for Output 4K with Frame gen - x2 there)\n",
                (double)g_f4.pool_bytes / 1048576.0);
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F5: x4 runs: Output held at 1440P\n");
            return;
        }
        F4L("F5: x3 runs - FSR4's reservation %.1f MiB holds its 1440p pairs only: Output stays 1440P this session (Frame "
            "gen ON, not ON X3, for Output 4K with Frame gen)\n",
            (double)g_f4.pool_bytes / 1048576.0);
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F5: x3 runs: Output held at 1440P\n");
        return;
    }
    if (g_f4q_diet && !g_f5_x3)
    {
        /* F4q 4.4: FSR4 reserved its 4K pairs beside the diet store - nothing to give way: the Output row is open, with
         * Frame gen (BOTH) or without it (it was not built: DONE, as F4n's case (b)) */
        const bool on = __atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE);
        __atomic_store_n(&g_f4n_yield, on ? F4N_Y_BOTH : F4N_Y_DONE, __ATOMIC_SEQ_CST);
        __atomic_store_n(&g_ul_out_ok, __atomic_load_n(&g_ul_out_can, __ATOMIC_SEQ_CST), __ATOMIC_SEQ_CST);
        F4L("F4q: %s - FSR4's reservation %.1f MiB holds its 4K pairs\n",
            on ? "BOTH: the Output row is open and Frame gen runs at 1440P and at 4K (the diet store)"
               : "the diet store was not built: the Output row is open, real frames only",
            (double)g_f4.pool_bytes / 1048576.0);
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F4q: %s\n",
             on ? "BOTH: Output open, Frame gen at 1440P and 4K" : "diet store not built: Output open, real frames");
        return;
    }
    if (g_f4n_rest == 0)
        return; /* no 4K pair in this build's table */
    if (__atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE))
    {
        /* (a) MOTION runs: would its store take the 4K chain's two largest images, and the rest FSR4's block? */
        VmaAllocatorInfo vai = {};
        vmaGetAllocatorInfo(allocator, &vai);
        VkPhysicalDeviceProperties pp = {};
        vkGetPhysicalDeviceProperties(vai.physicalDevice, &pp);
        const uint64_t gran = pp.limits.bufferImageGranularity ? pp.limits.bufferImageGranularity : 1u;
        VkMemoryRequirements r = {};
        const bool ok = f4fg_req_image(device, 3840u, 2160u, VK_FORMAT_R16G16B16A16_SFLOAT,
                                       VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                           VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, /* f4_image's */
                                       1u, &r);
        uint64_t at = 0;
        if (ok)
        {
            f4fg_place_req(r, gran, &at, nullptr);
            f4fg_place_req(r, gran, &at, nullptr);
        }
        g_f4n_img2 = at;
        const bool off = sw_on(F4N_NO_YIELD_FLAG);
        const bool fits = ok && g_f4n_img2 <= g_f4fg_store_bytes && g_f4n_rest + (16ull << 20) <= g_f4.pool_bytes;
        F4L("F4n: 4K by yielding Frame gen: FSR4's two 4K images need %.1f MiB of the store's %.1f; the rest of the largest "
            "4K chain %.1f MiB (+16 margin) of FSR4's %.1f - %s\n",
            (double)g_f4n_img2 / 1048576.0, (double)g_f4fg_store_bytes / 1048576.0, (double)g_f4n_rest / 1048576.0,
            (double)g_f4.pool_bytes / 1048576.0,
            off    ? "OFF by " F4N_NO_YIELD_FLAG
            : fits ? "FITS: the Output row is open, picking 4K stops MOTION for this session"
                   : "SHORT: Output stays 1440P while Frame gen is on");
        __atomic_store_n(&g_f4n_yield, fits && !off ? F4N_Y_CAN : F4N_Y_NO, __ATOMIC_SEQ_CST);
        return;
    }
    if (g_f4fg_pool_kept || !g_f4.pool)
        return; /* (c) MOTION's resources are left in its pool, or FSR4 has no block: as F4m */
    /* (b) Frame gen asked but not built, its pool given back: FSR4's block regrown to the size with its 4K pairs */
    VmaDetailedStatistics st = {};
    vmaCalculatePoolStatistics(allocator, g_f4.pool, &st);
    uint64_t big = 0, sum = 0;
    f4fg_free(&big, &sum);
    const uint64_t was = g_f4.pool_bytes, want = g_f4j_need_all;
    if (st.statistics.allocationCount != 0 || want <= was || sum + was < want + F4FG_HEADROOM)
    {
        F4L("F4n: Frame gen was asked but not built; FSR4's block stays %.1f MiB (%u allocations in it, %.1f MiB wanted, the "
            "kernel has %.1f MiB free) - Output stays 1440P\n",
            (double)was / 1048576.0, st.statistics.allocationCount, (double)want / 1048576.0, (double)sum / 1048576.0);
        return;
    }
    vmaDestroyPool(allocator, g_f4.pool);
    g_f4.pool = VK_NULL_HANDLE;
    VkResult rc = f4n_make_pool(allocator, want, &g_f4.pool);
    if (rc != VK_SUCCESS)
    {
        const VkResult rc2 = f4n_make_pool(allocator, was, &g_f4.pool);
        F4L("F4n: FSR4's block of %.1f MiB FAILED %d; back to %.1f MiB: %s - Output stays 1440P\n", (double)want / 1048576.0,
            (int)rc, (double)was / 1048576.0, rc2 == VK_SUCCESS ? "made" : "FAILED too (FSR4 allocates lazily, as F4)");
        if (rc2 != VK_SUCCESS)
            g_f4.pool_bytes = 0;
        return;
    }
    g_f4.pool_bytes = want;
    f4n_pairs_back();
    __atomic_store_n(&g_f4n_yield, F4N_Y_DONE, __ATOMIC_SEQ_CST);
    __atomic_store_n(&g_ul_out_ok, __atomic_load_n(&g_ul_out_can, __ATOMIC_SEQ_CST), __ATOMIC_SEQ_CST);
    F4L("F4n: Frame gen was asked but not built: FSR4's reservation %.1f -> %.1f MiB (its 4K pairs are back), the Output "
        "row opens\n",
        (double)was / 1048576.0, (double)want / 1048576.0);
    flog("/data/ps5-framegen-logs/ps5-worker.txt",
         "fsr4 F4n: Frame gen was asked but not built: FSR4's reservation %.1f -> %.1f MiB, the Output row opens\n",
         (double)was / 1048576.0, (double)want / 1048576.0);
    f4_mem_report("F4n: after FSR4's block took its 4K size", 0, true);
}
/* ================================================================ F4q: the 4K gate (THIET-KE-F4Q-4K-FG-KIT.md 4.1-4.5)
 * Fixes three faults of the 12-06 run (F4n): (a) the kernel was judged only AFTER MOTION had stopped, so a short kernel
 * cost Frame gen for nothing; (b) FAILED was final - a kernel that later had room never opened 4K; (c) a QUALITY launch
 * (render = post: no upscale step yet) was held to 144 MiB, a rule the 12-06 log refutes for that launch (its first
 * upscale step took 0.7 MiB). Now: Output 4K reaches the game only through g_f4q_4k_go (upscale_live.inc
 * ul_switch_mode), closed until the gate passes; the kernel is looked at before MOTION is touched; a short kernel waits
 * (WAITK, looked at again every poll); a launch with no upscale step goes in three steps - Render 1080P (the game's
 * first upscale step, Frame gen keeps running), Output 4K, then the render back to the launch's, each behind the gate. */
#define F4Q_RESET_NEED (64ull << 20)   /* kernel wanted before asking the game for a reset to / at 4K (a reset measured
                                        * 0.0-0.7 MiB; the kernel stands at 81-84 with Frame gen on, so 80 at the press
                                        * would miss by 1-2 MiB of drift; the load-time 80 stays) */
#define F4Q_DIRECT_NEED (128ull << 20) /* no upscale step yet: straight to 4K only with this much (Fable 12: one reset) */
#define F4Q_STEP_NS 40000000000ull     /* the render step must come within 40 s */
static bool g_f4q_up_seen = false;     /* the game has had an upscale step this session (sticky; the frame worker's) */

static uint64_t f4q_kfree(void)
{
    uint64_t big = 0, sum = 0;
    f4fg_free(&big, &sum);
    __atomic_store_n(&g_f4q_kfree_mib, (uint32_t)(sum >> 20), __ATOMIC_RELEASE);
    return sum;
}

/* F4n's yield, after the gate has passed: MOTION stops; once the frames in flight are done its store goes back into the
 * Frame gen pool for FSR4's 4K history + reprojected. Runs every poll from STOPPING on, whatever the Output row says -
 * a half-stopped MOTION is never left behind */
static void f4q_yield_step(int y)
{
    static uint64_t s_t0 = 0, s_seq0 = 0;
    if (y == F4N_Y_CAN)
    {
        __atomic_store_n(&g_f4fg_on, false, __ATOMIC_SEQ_CST); /* no generated frame recorded from here (gens 0) */
        __atomic_store_n(&g_f4n_gave, true, __ATOMIC_SEQ_CST);
        s_t0 = tsc();
        s_seq0 = __atomic_load_n(&g_flip_seq, __ATOMIC_ACQUIRE);
        __atomic_store_n(&g_f4n_yield, F4N_Y_STOPPING, __ATOMIC_SEQ_CST);
        F4L("F4n: Output 4K picked with Frame gen running, the gate passed (kernel %u MiB): MOTION stops now (no "
            "generated frames from here), its store goes to FSR4 once the frames in flight are done\n",
            __atomic_load_n(&g_f4q_kfree_mib, __ATOMIC_ACQUIRE));
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F4n: Output 4K picked: MOTION stops for this session\n");
        return;
    }
    if (y == F4N_Y_STOPPING)
    {
        /* the blocks MOTION recorded run in the game's stream up to ~3 frames later: 30 real frames and 1.5 s, or 10 s
         * when the game shows nothing new (the system menu) - its GPU work is long over then */
        const uint64_t frames = __atomic_load_n(&g_flip_seq, __ATOMIC_ACQUIRE) - s_seq0;
        const uint64_t ns = TSC_NS(s_t0, tsc());
        if (!((frames >= 30u && ns >= 1500000000ull) || ns >= 10000000000ull))
            return;
        g_fg_ready = false; /* mvfg.inc: nothing of MOTION's records or resolves any more */
        lsfg::Backend *const b = g_backend;
        g_backend = nullptr;
        delete b; /* the store's images back into the Frame gen pool */
        VmaDetailedStatistics st = {};
        vmaCalculatePoolStatistics(g_f4.va, g_f4fg_pool, &st);
        F4L("F4n: MOTION is quiet (%llu real frames, %.0f ms): the store's %.1f MiB are back in the Frame gen pool - %.1f "
            "MiB used by %u allocations, largest free range %.1f MiB (%.1f for FSR4's two 4K images%s)\n",
            (unsigned long long)frames, (double)ns / 1e6, (double)g_f4fg_store_bytes / 1048576.0,
            (double)st.statistics.allocationBytes / 1048576.0, st.statistics.allocationCount,
            (double)st.unusedRangeSizeMax / 1048576.0, (double)g_f4n_img2 / 1048576.0,
            st.unusedRangeSizeMax >= g_f4n_img2 ? "" : " - SHORT: the 4K chain fails its memory, GAME TAA 4K shows");
        /* the free range is not a gate (F4q 4.5): sized at load (126.7 <= 160.0) and measured twice at 160.0; short, the
         * 4K chain fails in inside_only and the Output still opens, with GAME TAA 4K */
        f4n_pairs_back();
        g_f4n_split_pool = g_f4fg_pool;
        y = F4N_Y_WAITK;
        __atomic_store_n(&g_f4n_yield, F4N_Y_WAITK, __ATOMIC_SEQ_CST);
    }
    if (y == F4N_Y_WAITK)
    {
        static uint32_t said_mib = ~0u;
        const uint64_t k = f4q_kfree();
        if (k < F4Q_RESET_NEED)
        {
            const uint32_t mib = (uint32_t)(k >> 20);
            if (said_mib == ~0u || (said_mib > mib ? said_mib - mib : mib - said_mib) >= 4u)
            {
                said_mib = mib;
                F4L("F4q: the store is given; the kernel has %.1f MiB free, %.0f wanted for the game's reset - 4K waits "
                    "(looked at again every poll)\n",
                    (double)k / 1048576.0, (double)F4Q_RESET_NEED / 1048576.0);
                flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F4q: 4K waits for the kernel (%.1f MiB free)\n",
                     (double)k / 1048576.0);
            }
            return;
        }
        __atomic_store_n(&g_f4n_yield, F4N_Y_DONE, __ATOMIC_SEQ_CST);
        __atomic_store_n(&g_ul_out_ok, __atomic_load_n(&g_ul_out_can, __ATOMIC_SEQ_CST), __ATOMIC_SEQ_CST);
        F4L("F4n: Output opens (the kernel has %.1f MiB free) - FSR4's 4K pairs build history + reprojected in the Frame gen "
            "pool, the rest in its own %.1f MiB; Frame gen stays off until the next launch\n",
            (double)k / 1048576.0, (double)g_f4.pool_bytes / 1048576.0);
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F4n: Output opens (4K pairs in the Frame gen store)\n");
        f4_mem_report("F4n: after Frame gen gave its store", 0, true);
    }
}

/* F4q 6.4-6.5, the worker's half: the shape changes the render thread noted, in the log; and the Frame gen hold while
 * the shape is odd - generated frames stand on MOTION's snapshots of the same images the block could not trust (no run
 * with Focus and Frame gen on yet: /data/ps5-fg-f4q-focus-fg leaves Frame gen running, to find out) */
static void f4q_shape_poll(void)
{
    static uint64_t s_ev_r = 0, s_back_seq = 0;
    const uint64_t ew = __atomic_load_n(&g_f4q_sh.ev_w, __ATOMIC_ACQUIRE);
    if (ew - s_ev_r > F4Q_SH_EV)
        s_ev_r = ew - F4Q_SH_EV;
    const bool ins_any = __atomic_load_n(&g_f4q_focus_insert, __ATOMIC_ACQUIRE);
    const bool fg_keep = __atomic_load_n(&g_f4q_focus_fg, __ATOMIC_ACQUIRE);
    const bool skip = __atomic_load_n(&g_f4_skiptaa, __ATOMIC_ACQUIRE) != 0;
    const bool fg_on = __atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE);
    for (; s_ev_r < ew; s_ev_r++)
    {
        const f4q_sh_ev e = g_f4q_sh.ev[s_ev_r % F4Q_SH_EV];
        char ds[112] = "";
        size_t dl = 0;
        for (uint32_t d = 0; d < 3u && d < e.nd && dl < sizeof(ds); d++)
        {
            const int k = snprintf(ds + dl, sizeof(ds) - dl, "%s%ux%u i%04x", d ? ", " : "", e.d[d][0], e.d[d][1],
                                   e.d[d][2] & 0xffffu);
            dl += k > 0 ? (size_t)k : 0u;
        }
        const char *blk = e.ok ? "inserted" : ins_any ? "inserted anyway (focus-insert)" : "held (GAME TAA shows)";
        const char *sk = !skip                              ? "off (RUN)"
                         : e.ok && e.verdict == (uint32_t)F4W_OK ? "patches this shape"
                                                              : "not patched (only the known shape)";
        const char *fg = !fg_on  ? "off"
                         : e.ok  ? "runs again after 30 frames of the known shape"
                         : fg_keep ? "keeps running (focus-fg)"
                                   : "held: real frames only";
        F4L("F4q: upscaler shape changed at apply %llu: %u dispatches [%s%s], %u words (was %u dispatches, %u words) - "
            "FSR4 block %s, SKIP %s, Frame gen %s\n",
            (unsigned long long)e.call, e.nd, ds, e.nd > 3u ? ", ..." : "", e.words, e.pnd, e.pwords, blk, sk, fg);
        flog("/data/ps5-framegen-logs/ps5-worker.txt",
             "fsr4 F4q: upscaler shape at apply %llu: %u dispatches, %u words - FSR4 block %s\n",
             (unsigned long long)e.call, e.nd, e.words, blk);
    }
    const bool odd = f4q_shape_odd_now();
    const uint32_t hold = __atomic_load_n(&g_f4q_fg_hold, __ATOMIC_ACQUIRE);
    if (odd && !fg_keep)
    {
        s_back_seq = 0;
        if (!(hold & 8u))
        {
            __atomic_store_n(&g_f4q_fg_hold, hold | 8u, __ATOMIC_RELEASE);
            if (fg_on)
                F4L("F4q: Frame gen held while the upscaler's shape is odd (real frames only)\n");
        }
    }
    else if (hold & 8u)
    {
        const uint64_t seq = __atomic_load_n(&g_flip_seq, __ATOMIC_ACQUIRE);
        if (s_back_seq == 0)
            s_back_seq = seq ? seq : 1u;
        else if (seq - s_back_seq >= 30u)
        {
            __atomic_store_n(&g_f4q_fg_hold, hold & ~8u, __ATOMIC_RELEASE);
            s_back_seq = 0;
            if (fg_on)
                F4L("F4q: Frame gen back after 30 frames of the known shape (its history starts over)\n");
        }
    }
}

/* F4q 4.3: Frame gen held through the game's resets (bit 1 of g_f4q_fg_hold) - from the poll that sees one wanted or run
 * until 30 real frames after the last one ran, 15 s at the most (a reset the game does not take holds it no longer; the
 * same request does not hold it again). The frames in between go out real (direct_frame); generated frames come back
 * through the worker's restart (MOTION's history over, loop_label_inline.inc) and mvfg_poll looks for the UI layer again */
static void f4q_reset_hold(void)
{
    static bool s_init = false, s_expired = false;
    static uint32_t s_resets = 0;
    static uint64_t s_t0 = 0, s_seq0 = 0;
    const uint32_t rs = __atomic_load_n(&g_ul_resets_done, __ATOMIC_ACQUIRE);
    if (!s_init)
    {
        s_init = true;
        s_resets = rs;
    }
    const bool ran = rs != s_resets;
    s_resets = rs;
    const bool wanted = __atomic_load_n(&g_ul_ready, __ATOMIC_ACQUIRE) && __atomic_load_n(&g_ul_on, __ATOMIC_ACQUIRE) &&
                        __atomic_load_n(&g_ul_mode, __ATOMIC_ACQUIRE) != g_ul_applied;
    if (!wanted)
        s_expired = false;
    const uint64_t seq = __atomic_load_n(&g_flip_seq, __ATOMIC_ACQUIRE);
    const uint32_t hold = __atomic_load_n(&g_f4q_fg_hold, __ATOMIC_ACQUIRE);
    const bool fg = __atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE);
    if ((wanted && !s_expired) || ran)
    {
        s_seq0 = seq;
        if (!(hold & 1u))
        {
            s_t0 = tsc();
            __atomic_or_fetch(&g_f4q_fg_hold, 1u, __ATOMIC_ACQ_REL);
            if (fg)
                F4L("F4q: Frame gen held through the game's reset (%s; real frames only)\n",
                    ran ? "it ran" : "asked");
        }
        return;
    }
    if (!(hold & 1u))
        return;
    const bool late = TSC_NS(s_t0, tsc()) >= 15000000000ull;
    if (seq - s_seq0 >= 30u || late)
    {
        __atomic_and_fetch(&g_f4q_fg_hold, ~1u, __ATOMIC_ACQ_REL);
        s_expired = late && wanted;
        if (fg)
            F4L("F4q: Frame gen back after the reset (%s; MOTION's history starts over)\n",
                late ? "15 s: the reset did not come" : "30 real frames since it ran");
    }
}

/* twice a second (f4_poll, the frame worker: the same thread that records MOTION's frames) */
static void f4q_poll(void)
{
    static int s_want = 0;
    static uint64_t s_step_t0 = 0, s_step_k0 = 0;
    static uint32_t s_step_resets = 0, s_step3_said = ~0u;
    f4q_shape_poll();
    f4q_reset_hold();
    int y = __atomic_load_n(&g_f4n_yield, __ATOMIC_SEQ_CST);
    if (y == F4N_Y_DONE || y == F4N_Y_BOTH)
    {
        /* ul_install may have come after (it reads g_f4n_yield too); a cheap repeat either way */
        if (__atomic_load_n(&g_ul_out_can, __ATOMIC_SEQ_CST) && !__atomic_load_n(&g_ul_out_ok, __ATOMIC_SEQ_CST))
            __atomic_store_n(&g_ul_out_ok, true, __ATOMIC_SEQ_CST);
    }
    if (y == F4N_Y_STOPPING || y == F4N_Y_WAITK)
    {
        f4q_yield_step(y);
        y = __atomic_load_n(&g_f4n_yield, __ATOMIC_SEQ_CST);
    }
    if (!__atomic_load_n(&g_ul_ready, __ATOMIC_ACQUIRE))
        return; /* no live upscaler this launch: no Output row */
    const uint32_t applied = g_ul_applied;
    if (!g_f4q_up_seen && (g_ul_boot_s90 != g_ul_boot_s94 || applied != UL_KEEP))
    {
        g_f4q_up_seen = true;
        if (g_f4q_gate != F4Q_G_STEP1) /* the staged route logs its own, with the kernel before */
            F4L("F4q: first upscale step (%s): the kernel has %.1f MiB free\n",
                g_ul_boot_s90 != g_ul_boot_s94 ? "the launch's own" : ul_name(applied), (double)f4q_kfree() / 1048576.0);
    }
    const bool want4k = sw_on(UL_FLAG_OUT4K) && sw_on(UL_FLAG_TAA);
    s_want = want4k ? s_want + 1 : 0;
    const int g = g_f4q_gate;
    if (!want4k)
    {
        /* back to 1440P (or GAME TAA off): the next 4K pick goes through the gate again; a store already given goes on
         * being given above (f4q_yield_step) */
        __atomic_store_n(&g_f4q_4k_go, false, __ATOMIC_RELEASE);
        if (__atomic_load_n(&g_f4q_step_r, __ATOMIC_ACQUIRE) >= 0)
        {
            __atomic_store_n(&g_f4q_step_r, -1, __ATOMIC_RELEASE);
            F4L("F4q: Output 1440P picked - the staged route's render step is dropped (the Render row's own again)\n");
        }
        if (g != F4Q_G_IDLE)
            __atomic_store_n(&g_f4q_gate, F4Q_G_IDLE, __ATOMIC_RELEASE);
        return;
    }
    /* F4s (design 4.4): with /data/ps5-fg-f4s-ms at launch FSR3 is built first (the kernel still has 84 MiB, 8.6 after
     * the reset to 4K) - the gate waits for that build, 60 s at the most (fsr4_f4s.inc) */
    if (f4s_holds_4k())
        return;
    if (s_want >= 2 && __atomic_load_n(&g_f4q_step_fail, __ATOMIC_ACQUIRE))
        __atomic_store_n(&g_f4q_step_fail, false, __ATOMIC_RELEASE); /* picked again: the old failure's help goes */
    int ng = g;
    if (g == F4Q_G_IDLE && s_want >= 2) /* two polls in a row: a second to press back */
    {
        const uint64_t k = f4q_kfree();
        if (g_f4q_up_seen && k >= F4Q_RESET_NEED)
            ng = F4Q_G_OPEN;
        else if (g_f4q_up_seen)
        {
            ng = F4Q_G_WAITK;
            F4L("F4q: Output 4K picked; the kernel has %.1f MiB free, %.0f wanted before anything stops - 4K waits (Frame "
                "gen keeps running), looked at again every poll\n",
                (double)k / 1048576.0, (double)F4Q_RESET_NEED / 1048576.0);
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F4q: 4K waits: the kernel has %.1f MiB free (%.0f)\n",
                 (double)k / 1048576.0, (double)F4Q_RESET_NEED / 1048576.0);
        }
        else if (k >= F4Q_DIRECT_NEED)
        {
            ng = F4Q_G_OPEN;
            F4L("F4q: Output 4K picked at render = output (QUALITY): the kernel has %.1f MiB free - straight to 4K, one "
                "reset (%.0f wanted for that)\n",
                (double)k / 1048576.0, (double)F4Q_DIRECT_NEED / 1048576.0);
        }
        else
        {
            ng = F4Q_G_STEP1;
            s_step_t0 = tsc();
            s_step_k0 = k;
            s_step_resets = __atomic_load_n(&g_ul_resets_done, __ATOMIC_ACQUIRE);
            __atomic_store_n(&g_f4q_step_r, (int)UL_1080, __ATOMIC_RELEASE);
            F4L("F4q: Output 4K picked at render = output (QUALITY): the kernel has %.1f MiB free - 3 steps (%.0f wanted "
                "for the direct way): Render 1080P, Output 4K, the render back\n",
                (double)k / 1048576.0, (double)F4Q_DIRECT_NEED / 1048576.0);
            F4L("F4q: 4K step 1/3 (Render 1080P): asked; the kernel has %.1f MiB free (%.0f wanted) - Frame gen keeps "
                "running\n",
                (double)k / 1048576.0, (double)F4Q_RESET_NEED / 1048576.0);
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F4q: 4K in 3 steps: Render 1080P first (kernel %.1f MiB)\n",
                 (double)k / 1048576.0);
        }
    }
    else if (g == F4Q_G_STEP1)
    {
        const bool came = (applied & 0xfu) == UL_1080 && __atomic_load_n(&g_ul_mode, __ATOMIC_ACQUIRE) == applied &&
                          __atomic_load_n(&g_ul_resets_done, __ATOMIC_ACQUIRE) != s_step_resets;
        if (came)
        {
            const uint64_t k = f4q_kfree();
            g_f4q_up_seen = true;
            F4L("F4q: 4K step 1/3 (Render 1080P): done in %.1f s; the kernel %.1f -> %.1f MiB - %s\n",
                (double)TSC_NS(s_step_t0, tsc()) / 1e9, (double)s_step_k0 / 1048576.0, (double)k / 1048576.0,
                k >= F4Q_RESET_NEED ? "step 2 next" : "4K waits for the kernel");
            F4L("F4q: first upscale step this session: the kernel %.1f -> %.1f MiB\n", (double)s_step_k0 / 1048576.0,
                (double)k / 1048576.0);
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F4q: first upscale step: kernel %.1f -> %.1f MiB\n",
                 (double)s_step_k0 / 1048576.0, (double)k / 1048576.0);
            ng = k >= F4Q_RESET_NEED ? F4Q_G_OPEN : F4Q_G_WAITK;
        }
        else if (TSC_NS(s_step_t0, tsc()) >= F4Q_STEP_NS)
        {
            __atomic_store_n(&g_f4q_step_r, -1, __ATOMIC_RELEASE);
            sw_set(UL_FLAG_OUT4K, false);
            __atomic_store_n(&g_f4q_step_fail, true, __ATOMIC_RELEASE);
            F4L("F4q: 4K step 1/3 (Render 1080P) NOT done: no reset in %.0f s (images made with %s, wanted %s) - Output "
                "back to 1440P, the Render row's own again\n",
                (double)F4Q_STEP_NS / 1e9, ul_name(applied), ul_name(__atomic_load_n(&g_ul_mode, __ATOMIC_ACQUIRE)));
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F4q: the render step for 4K did not come: Output 1440P\n");
            ng = F4Q_G_IDLE;
        }
    }
    else if (g == F4Q_G_WAITK)
    {
        const uint64_t k = f4q_kfree();
        if (k >= F4Q_RESET_NEED)
        {
            F4L("F4q: the kernel has %.1f MiB free now - 4K goes on\n", (double)k / 1048576.0);
            ng = F4Q_G_OPEN;
        }
    }
    if (ng != g)
        __atomic_store_n(&g_f4q_gate, ng, __ATOMIC_RELEASE);
    if (ng != F4Q_G_OPEN)
        return;
    /* OPEN: F4n's layout gives MOTION's store first - the kernel was judged above, before MOTION stops (fix (a)) */
    if (y == F4N_Y_CAN && __atomic_load_n(&g_ul_out_can, __ATOMIC_SEQ_CST))
    {
        f4q_yield_step(y);
        return;
    }
    if (y == F4N_Y_STOPPING || y == F4N_Y_WAITK)
        return; /* the store is on its way (above) */
    if (!__atomic_load_n(&g_f4q_4k_go, __ATOMIC_ACQUIRE))
    {
        __atomic_store_n(&g_f4q_4k_go, true, __ATOMIC_RELEASE); /* ul_poll asks the game for the reset */
        if (__atomic_load_n(&g_f4q_step_r, __ATOMIC_ACQUIRE) >= 0)
            F4L("F4q: 4K step 2/3 (Output 4K): asked; the kernel has %u MiB free (%.0f wanted) - render 1080p into 4K\n",
                __atomic_load_n(&g_f4q_kfree_mib, __ATOMIC_ACQUIRE), (double)F4Q_RESET_NEED / 1048576.0);
        else
            F4L("F4q: 4K gate open (the kernel has %u MiB free): the game's reset to 3840x2160 is asked\n",
                __atomic_load_n(&g_f4q_kfree_mib, __ATOMIC_ACQUIRE));
    }
    /* step 3: 4K is latched with the staged render - the render back to the Render row's choice, one more reset, behind
     * the same gate; short, 1080p -> 4K stays and the log says why */
    if ((applied & UL_OUT4K) != 0 && __atomic_load_n(&g_f4q_step_r, __ATOMIC_ACQUIRE) >= 0)
    {
        const uint64_t k = f4q_kfree();
        if (k >= F4Q_RESET_NEED)
        {
            __atomic_store_n(&g_f4q_step_r, -1, __ATOMIC_RELEASE);
            F4L("F4q: 4K step 2/3 (Output 4K): done (%s)\n", ul_name(applied));
            F4L("F4q: 4K step 3/3 (render back): asked; the kernel has %.1f MiB free (%.0f wanted)\n", (double)k / 1048576.0,
                (double)F4Q_RESET_NEED / 1048576.0);
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F4q: step 3: the render back at 4K (kernel %.1f MiB)\n",
                 (double)k / 1048576.0);
        }
        else if (s_step3_said != (uint32_t)(k >> 20))
        {
            s_step3_said = (uint32_t)(k >> 20);
            F4L("F4q: 4K step 3/3 (render back) waits: the kernel has %.1f MiB free, %.0f wanted - 1080p -> 4K stays\n",
                (double)k / 1048576.0, (double)F4Q_RESET_NEED / 1048576.0);
        }
    }
}

/* ================================================================ F4m part B: FSR 3.1 frame gen beside FSR4, dry run */
/* THIET-KE-F4M-NATIVE-AA-FSR3.md 10.2-10.5. A frame generator built as UE 4.27 / 5.8 build FSR 3.1's: one context that
 * owns everything (no MOTION resources borrowed), its vector field at the launch render (maxRenderSize), interpolating
 * the store's 4K frames. fsr3fg_list names every resource in the order it would be made - the one list F4n builds from,
 * so what is measured here and what is built later cannot drift apart. This build only asks the driver for the sizes
 * (throw-away images and buffers, nothing bound, nothing kept), prints the pools and whether the game would keep
 * F4FG_HEADROOM beside FSR4 with its 1440p pairs: at module start, after each game reset, and once after 120 s in game.
 * It runs when Frame gen is ON at launch, or with the switch F4M_DRY_FLAG; it makes no pipeline and changes nothing. */
#define F4M_DRY_FLAG "/data/ps5-fg-f4m-fsr3-dry"
/* fsr3.inc's sizes (FSR3_LW / LH / LEVELS / MW / MH; that file is not in every F4 build, and is not changed here) */
#define F3_LITE_LW 480u
#define F3_LITE_LH 270u
#define F3_LITE_LEVELS 3
#define F3_PS5_MW 1280u
#define F3_PS5_MH 720u
enum
{
    F3G_SHARED,  /* dilated depth, dilated MVs, reconstructed previous depth - two sets (UE's shared resources) */
    F3G_RENDER,  /* interpolation at the render size */
    F3G_DISPLAY, /* interpolation at the display size: the inpainting pyramid, the inpainting mask */
    F3G_OF,      /* optical flow */
    F3G_UI,      /* PS5's own: the UI masks and the tags */
    F3G_STORE,   /* the frame ring and the outputs (present, as F4i) */
    F3G_N
};
enum
{
    F3OF_UE = 0,   /* optical flow as UE sizes it: luma at the display size, 7 levels */
    F3OF_LITE = 1, /* optical flow as fsr3.inc runs it today: luma 480x270, 3 levels */
    F3OF_PS5 = 2   /* the whole list at today's fsr3.inc sizes, self-owned (its vector field 1280x720) */
};
struct f3_res
{
    bool image;
    uint32_t w, h, mips;
    VkFormat fmt;
    VkImageUsageFlags usage;
    uint64_t bytes; /* buffers */
    uint32_t count;
    int group;
    const char *name;
};
typedef bool (*f3_emit_fn)(void *ctx, const f3_res &r);
static const VkImageUsageFlags F3_USE = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT; /* fsr3.inc fsr3_image */
static uint32_t f3_mips_full(uint32_t w, uint32_t h)
{
    uint32_t m = 1u, z = w > h ? w : h;
    while (z > 1u)
        z >>= 1, m++;
    return m;
}
static bool f3_img(f3_emit_fn emit, void *ctx, int g, const char *name, uint32_t w, uint32_t h, VkFormat fmt, uint32_t count,
                   uint32_t mips = 1u)
{
    const f3_res r = {true, w, h, mips, fmt, F3_USE, 0u, count, g, name};
    return emit(ctx, r);
}
static bool f3_buf(f3_emit_fn emit, void *ctx, int g, const char *name, uint64_t bytes)
{
    const f3_res r = {false, 0u, 0u, 0u, VK_FORMAT_UNDEFINED, 0u, bytes, 1u, g, name};
    return emit(ctx, r);
}
/* fsr3.inc's optical flow at 480x270, 3 levels, one direction (its own images and buffers, fsr3_init) */
static bool f3_list_of_lite(f3_emit_fn emit, void *ctx)
{
    uint32_t lw = F3_LITE_LW, lh = F3_LITE_LH, fw0 = 0, fh0 = 0;
    for (int l = 0; l < F3_LITE_LEVELS; l++)
    {
        if (l > 0)
            lw = (lw + 1u) / 2u, lh = (lh + 1u) / 2u;
        const uint32_t fw = (lw + 7u) / 8u, fh = (lh + 7u) / 8u;
        if (l == 0)
            fw0 = fw, fh0 = fh;
        if (!f3_img(emit, ctx, F3G_OF, "OF luma", lw, lh, VK_FORMAT_R8_UINT, 2u) ||
            !f3_img(emit, ctx, F3G_OF, "OF vectors raw / filtered / predicted", fw, fh, VK_FORMAT_R16G16_SFLOAT, 3u))
            return false;
    }
    return f3_img(emit, ctx, F3G_OF, "OF fields B->A, A->B x2", fw0, fh0, VK_FORMAT_R16G16_SFLOAT, 3u) &&
           f3_buf(emit, ctx, F3G_OF, "OF histogram", 9u * 64u * 4u) && f3_buf(emit, ctx, F3G_OF, "OF scene change", 64u) &&
           f3_buf(emit, ctx, F3G_OF, "OF keys", (uint64_t)fw0 * fh0 * 4u * 2u);
}
/* every resource of the frame generator, in the order it would be made (design 10.3). mrw x mrh: the largest render
 * it takes (the launch render); dw x dh: the display buffers it interpolates (the store's) */
static bool fsr3fg_list(uint32_t mrw, uint32_t mrh, uint32_t dw, uint32_t dh, int of_mode, f3_emit_fn emit, void *ctx)
{
    if (of_mode == F3OF_PS5)
    {
        /* today's fsr3.inc sizes, but owning what it borrows from MOTION today: levels 1..9 of a 2560x1440 ring (from
         * 1280x720, two sets), the scatter keys at 1280x720, the UI masks and tags */
        if (!f3_list_of_lite(emit, ctx) ||
            !f3_img(emit, ctx, F3G_SHARED, "dual depth + MV history", F3_PS5_MW, F3_PS5_MH, VK_FORMAT_R16G16B16A16_SFLOAT, 3u))
            return false;
        uint32_t lw = F3_PS5_MW, lh = F3_PS5_MH;
        for (int l = 1; l <= FG_LEVELS; l++)
        {
            if (l > 1)
                lw = (lw + 1u) / 2u, lh = (lh + 1u) / 2u;
            if (!f3_img(emit, ctx, F3G_DISPLAY, "pyramid level", lw, lh, VK_FORMAT_R16G16B16A16_SFLOAT, 2u))
                return false;
        }
        return f3_buf(emit, ctx, F3G_RENDER, "scatter keys", (uint64_t)F3_PS5_MW * F3_PS5_MH * 8u) &&
               f3_buf(emit, ctx, F3G_UI, "tags", FG_TAGS_BYTES) && f3_buf(emit, ctx, F3G_UI, "UI masks", FG_MASK_BYTES);
    }
    /* shared, two sets (U3): the previous frame's are needed for disocclusion */
    if (!f3_img(emit, ctx, F3G_SHARED, "dilated depth", mrw, mrh, VK_FORMAT_R32_SFLOAT, 2u) ||
        !f3_img(emit, ctx, F3G_SHARED, "dilated MVs", mrw, mrh, VK_FORMAT_R16G16_SFLOAT, 2u) ||
        !f3_img(emit, ctx, F3G_SHARED, "reconstructed previous depth", mrw, mrh, VK_FORMAT_R32_UINT, 2u))
        return false;
    /* interpolation at the render size (U6) */
    if (!f3_img(emit, ctx, F3G_RENDER, "reconstructed depth (interpolated)", mrw, mrh, VK_FORMAT_R32_UINT, 1u) ||
        !f3_img(emit, ctx, F3G_RENDER, "game MV field X / Y", mrw, mrh, VK_FORMAT_R32_UINT, 2u) ||
        !f3_img(emit, ctx, F3G_RENDER, "optical flow MV field X / Y", mrw, mrh, VK_FORMAT_R32_UINT, 2u) ||
        !f3_img(emit, ctx, F3G_RENDER, "disocclusion mask", mrw, mrh, VK_FORMAT_R8G8_UNORM, 1u))
        return false;
    /* interpolation at the display size (U6); no previous-interpolation-source image: the ring's previous frame is it */
    const uint32_t pw = (dw + 1u) / 2u, ph = (dh + 1u) / 2u;
    if (!f3_img(emit, ctx, F3G_DISPLAY, "inpainting pyramid", pw, ph, VK_FORMAT_R16G16B16A16_SFLOAT, 1u, f3_mips_full(pw, ph)) ||
        !f3_img(emit, ctx, F3G_DISPLAY, "inpainting mask", dw, dh, VK_FORMAT_R8_UNORM, 1u))
        return false;
    /* optical flow (U5) */
    if (of_mode == F3OF_UE)
    {
        const uint32_t vw = (dw + 7u) / 8u, vh = (dh + 7u) / 8u;
        if (!f3_img(emit, ctx, F3G_OF, "OF luma, 7 levels", dw, dh, VK_FORMAT_R8_UINT, 2u, 7u) ||
            !f3_img(emit, ctx, F3G_OF, "OF vectors, 7 levels", vw, vh, VK_FORMAT_R16G16_SINT, 2u, 7u) ||
            !f3_img(emit, ctx, F3G_OF, "OF vectors out", vw, vh, VK_FORMAT_R16G16_SINT, 1u) ||
            !f3_buf(emit, ctx, F3G_OF, "OF histogram", 9u * 64u * 4u) || !f3_buf(emit, ctx, F3G_OF, "OF scene change", 64u))
            return false;
    }
    else if (!f3_list_of_lite(emit, ctx))
        return false;
    /* PS5's own: the UI masks and the tags (as MOTION's) */
    return f3_buf(emit, ctx, F3G_UI, "tags", FG_TAGS_BYTES) && f3_buf(emit, ctx, F3G_UI, "UI masks", FG_MASK_BYTES);
}
/* the store, as f4fg_build places it: the frame ring 3 x LSFG and `outputs` x RGBA8 output images */
static bool f3_list_store(uint32_t outputs, f3_emit_fn emit, void *ctx)
{
    const VkImageUsageFlags ring_use = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                       VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const VkImageUsageFlags out_use = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                                      VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    const f3_res ring = {true, LSFG_W, LSFG_H, 1u, LSFG_FORMAT, ring_use, 0u, 3u, F3G_STORE, "frame ring"};
    const f3_res out = {true, LSFG_W, LSFG_H, 1u, VK_FORMAT_R8G8B8A8_UNORM, out_use, 0u, outputs, F3G_STORE, "output"};
    return emit(ctx, ring) && emit(ctx, out);
}
/* the dry run's emitter: the driver asked once for each distinct resource, every copy placed as f4fg_build places */
struct f3_dry
{
    VkDevice device;
    uint64_t gran;
    struct
    {
        bool image;
        uint32_t w, h, mips;
        VkFormat fmt, used; /* used: fmt, or the stand-in the driver took in its place (F4m-2) */
        VkImageUsageFlags usage;
        uint64_t bytes;
        VkMemoryRequirements req;
    } cache[64];
    VkPhysicalDevice phys;
    char subs[320]; /* F4m-2: "name fmt->stand-in (rc, features)", one per refused format */
    int ncache;
    uint32_t queries;
    /* this run */
    uint64_t at, raw, align_max, grp[F3G_N];
    uint32_t images, buffers;
    char refused[200];
};
static f3_dry g_f3d; /* module start only (f4_defer), then read by nothing: no lock */
static uint32_t f3_bpp(VkFormat f)
{
    switch (f)
    {
    case VK_FORMAT_R8_UINT:
    case VK_FORMAT_R8_UNORM:
        return 1u;
    case VK_FORMAT_R8G8_UNORM:
    case VK_FORMAT_R16_UINT:
    case VK_FORMAT_R16_SFLOAT:
        return 2u;
    case VK_FORMAT_R16G16B16A16_SFLOAT:
        return 8u;
    default:
        return 4u; /* R32 / RG16 / RGBA8 / A2B10G10R10 */
    }
}
/* F4m-2: formats to size an image with when the driver refuses the FSR3 one as a storage image - the same size first,
 * then larger (a real port would need the same stand-in, so the pool is honest); 0 ends the list */
static VkFormat f3_standin(VkFormat f, int i)
{
    static const VkFormat rg8[] = {VK_FORMAT_R16_UINT, VK_FORMAT_R32_UINT, VK_FORMAT_UNDEFINED};
    static const VkFormat r8u[] = {VK_FORMAT_R8_UINT, VK_FORMAT_R16_UINT, VK_FORMAT_R32_UINT, VK_FORMAT_UNDEFINED};
    static const VkFormat r8i[] = {VK_FORMAT_R8_UNORM, VK_FORMAT_R16_UINT, VK_FORMAT_R32_UINT, VK_FORMAT_UNDEFINED};
    const VkFormat *l = f == VK_FORMAT_R8G8_UNORM ? rg8 : f == VK_FORMAT_R8_UNORM ? r8u : f == VK_FORMAT_R8_UINT ? r8i : nullptr;
    return l ? l[i] : VK_FORMAT_UNDEFINED;
}
static bool f3_dry_emit(void *p, const f3_res &r)
{
    f3_dry &d = *(f3_dry *)p;
    int k = 0;
    for (; k < d.ncache; k++)
    {
        const auto &e = d.cache[k];
        if (e.image == r.image && (r.image ? e.w == r.w && e.h == r.h && e.mips == r.mips && e.fmt == r.fmt && e.usage == r.usage
                                           : e.bytes == r.bytes))
            break;
    }
    VkMemoryRequirements req;
    VkFormat used = r.fmt;
    if (k < d.ncache)
        req = d.cache[k].req, used = d.cache[k].used;
    else
    {
        d.queries++;
        VkResult rc = VK_SUCCESS;
        bool ok = r.image ? f4fg_req_image(d.device, r.w, r.h, r.fmt, r.usage, r.mips, &req, &rc)
                          : f4fg_req_buffer(d.device, r.bytes, &req);
        if (!ok && r.image)
        {
            /* F4m-2: say what the driver offers for the format, then size it with a stand-in it takes */
            VkFormatProperties fp = {};
            if (d.phys)
                vkGetPhysicalDeviceFormatProperties(d.phys, r.fmt, &fp);
            VkFormat sub = VK_FORMAT_UNDEFINED;
            for (int i = 0; (sub = f3_standin(r.fmt, i)) != VK_FORMAT_UNDEFINED; i++)
                if (f4fg_req_image(d.device, r.w, r.h, sub, r.usage, r.mips, &req))
                    break;
            const size_t n = strlen(d.subs);
            if (n + 2 < sizeof(d.subs))
                snprintf(d.subs + n, sizeof(d.subs) - n, "%s%s format %d -> %d (rc %d, optimal features %#x)", n ? "; " : "",
                         r.name, (int)r.fmt, (int)sub, (int)rc, (unsigned)fp.optimalTilingFeatures);
            if (sub != VK_FORMAT_UNDEFINED)
                ok = true, used = sub;
        }
        if (!ok)
        {
            if (r.image)
                snprintf(d.refused, sizeof(d.refused), "%s, %ux%u, format %d, %u mip(s), no stand-in taken either", r.name,
                         r.w, r.h, (int)r.fmt, r.mips);
            else
                snprintf(d.refused, sizeof(d.refused), "%s, %llu bytes", r.name, (unsigned long long)r.bytes);
            return false;
        }
        if (d.ncache < (int)(sizeof(d.cache) / sizeof(d.cache[0])))
        {
            auto &e = d.cache[d.ncache++];
            e.image = r.image, e.w = r.w, e.h = r.h, e.mips = r.mips, e.fmt = r.fmt, e.usage = r.usage, e.bytes = r.bytes;
            e.req = req, e.used = used;
        }
    }
    uint64_t raw = r.bytes;
    if (r.image)
    {
        raw = 0;
        for (uint32_t m = 0; m < (r.mips ? r.mips : 1u); m++)
        {
            const uint32_t mw = r.w >> m ? r.w >> m : 1u, mh = r.h >> m ? r.h >> m : 1u;
            raw += (uint64_t)mw * mh * f3_bpp(used);
        }
    }
    for (uint32_t i = 0; i < r.count; i++)
    {
        const uint64_t before = d.at;
        f4fg_place_req(req, d.gran, &d.at, &d.align_max);
        d.grp[r.group] += d.at - before;
        d.raw += raw;
        if (r.image)
            d.images++;
        else
            d.buffers++;
    }
    return true;
}
static void f3_dry_begin(uint64_t start)
{
    g_f3d.at = start;
    g_f3d.raw = g_f3d.align_max = 0;
    for (int g = 0; g < F3G_N; g++)
        g_f3d.grp[g] = 0;
    g_f3d.images = g_f3d.buffers = 0;
}
/* the pools the dry run measured (+ F4FG_MARGIN, 2 MiB rounded, as f4fg_build): UE, UE with a 4-image store, UE at
 * 1280x720, LITE-OF, PS5-LITE; 0 = not measured */
enum
{
    F3P_UE,
    F3P_UE4,
    F3P_UE720,
    F3P_LITE,
    F3P_PS5,
    F3P_N
};
static uint64_t g_f4m_pool[F3P_N] = {};
static bool g_f4m_dry_ok = false;
static double f3_mib(uint64_t v)
{
    return (double)v / 1048576.0;
}
/* F5d S0: vkloader/vk_mem_alloc.cpp - the allocator's own blocks one by one (size, unused, largest unused range) */
extern "C" uint32_t ps5vma_default_blocks(VmaAllocator a, uint32_t max, uint32_t *type, VkDeviceSize *size,
                                          VkDeviceSize *unused, VkDeviceSize *range_max);
static void f4m_fsr3_verdict(const char *when)
{
    if (!g_f4m_dry_ok)
        return;
    uint64_t big = 0, sum = 0;
    f4fg_free(&big, &sum);
    /* the allocator's own blocks, unused: what VMA holds beyond its allocations, less the free part of the two pools
     * (printed only, not decided on) */
    uint64_t slack = 0;
    {
        VmaBudget bud[VK_MAX_MEMORY_HEAPS] = {};
        vmaGetHeapBudgets(g_f4.va, bud);
        uint64_t blk = 0, used = 0;
        for (uint32_t i = 0; i < VK_MAX_MEMORY_HEAPS; i++)
            blk += bud[i].statistics.blockBytes, used += bud[i].statistics.allocationBytes;
        uint64_t pool_free = 0;
        const VmaPool pools[2] = {g_f4.pool, g_f4fg_pool};
        for (int i = 0; i < 2; i++)
            if (pools[i] != VK_NULL_HANDLE)
            {
                VmaDetailedStatistics st = {};
                vmaCalculatePoolStatistics(g_f4.va, pools[i], &st);
                pool_free += st.statistics.blockBytes - st.statistics.allocationBytes;
            }
        const uint64_t unused = blk > used ? blk - used : 0;
        slack = unused > pool_free ? unused - pool_free : 0;
    }
    /* F5d S0 (THIET-KE-F5D-X4.md 3): those blocks one by one - their size, unused bytes and largest unused range (one
     * image needs one range of its size in one block: option C's question). Printed only */
    char blocks[300];
    {
        enum
        {
            SHOW = 6
        };
        uint32_t bt[SHOW] = {};
        VkDeviceSize bs[SHOW] = {}, bu[SHOW] = {}, br[SHOW] = {};
        const uint32_t nb = ps5vma_default_blocks(g_f4.va, SHOW, bt, bs, bu, br);
        int at = snprintf(blocks, sizeof(blocks), " (%u block%s, MiB size / unused / largest unused range:", nb,
                          nb == 1u ? "" : "s");
        for (uint32_t i = 0; i < nb && i < (uint32_t)SHOW && at > 0 && at < (int)sizeof(blocks); i++)
            at += snprintf(blocks + at, sizeof(blocks) - (size_t)at, "%s type %u %.1f / %.1f / %.1f", i ? "," : "", bt[i],
                           f3_mib(bs[i]), f3_mib(bu[i]), f3_mib(br[i]));
        if (at > 0 && at < (int)sizeof(blocks))
            snprintf(blocks + at, sizeof(blocks) - (size_t)at, "%s)", nb > (uint32_t)SHOW ? ", ..." : nb ? "" : " none");
    }
    const int64_t avail = (int64_t)sum + (int64_t)g_f4.pool_bytes + (int64_t)g_f4fg_pool_bytes;
    double keep[F3P_N];
    const char *v[F3P_N];
    for (int i = 0; i < F3P_N; i++)
    {
        const int64_t k = avail - (int64_t)g_f4m_need_1440 - (int64_t)g_f4m_pool[i];
        keep[i] = (double)k / 1048576.0;
        v[i] = k >= (int64_t)F4FG_HEADROOM ? "FITS" : "SHORT";
    }
    char s[1000]; /* flog keeps 1023 bytes */
    snprintf(s, sizeof(s),
             "F4m: FSR3 FG beside FSR4 (%s): kernel free %.1f MiB in all, largest block %.1f | held now: FSR4 %.1f, MOTION's "
             "pool %.1f | FSR4 with its 1440p pairs only: %.1f | the allocator's own blocks: %.1f MiB unused%s | the game "
             "would keep: UE %.1f, UE 4-image %.1f, UE@720 %.1f, LITE-OF %.1f, PS5-LITE %.1f MiB (%.0f wanted) -> UE %s, UE "
             "4-image %s, UE@720 %s, LITE-OF %s, PS5-LITE %s",
             when, f3_mib(sum), f3_mib(big), f3_mib(g_f4.pool_bytes), f3_mib(g_f4fg_pool_bytes), f3_mib(g_f4m_need_1440),
             f3_mib(slack), blocks, keep[F3P_UE], keep[F3P_UE4], keep[F3P_UE720], keep[F3P_LITE], keep[F3P_PS5],
             f3_mib(F4FG_HEADROOM), v[F3P_UE], v[F3P_UE4], v[F3P_UE720], v[F3P_LITE], v[F3P_PS5]);
    F4L("%s\n", s);
    flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 %s\n", s);
}
/* module start, after f4fg_build (f4_defer): the sizes, the pools, the first verdict */
static void f4m_fsr3_dry(VkDevice device, VmaAllocator allocator)
{
    uint32_t z[4] = {0u, 0u, 0u, 0u};
    if (mv_plausible(MV_OBJ_FALLBACK))
        for (int i = 0; i < 4; i++)
            z[i] = ul_ld32(MV_OBJ_FALLBACK, 0x44 + 4 * i);
    if (z[0] < 180u || z[0] > 7680u || z[1] < 180u || z[1] > 7680u)
    {
        F4L("F4m: FSR3 FG dry run stopped: the game's upscaler holds no plausible render size at module start (%u x %u)\n",
            z[0], z[1]);
        return;
    }
    const uint32_t mrw = z[0], mrh = z[1], dw = LSFG_W, dh = LSFG_H;
    VmaAllocatorInfo vai = {};
    vmaGetAllocatorInfo(allocator, &vai);
    VkPhysicalDeviceProperties pp = {};
    vkGetPhysicalDeviceProperties(vai.physicalDevice, &pp);
    g_f3d.device = device;
    g_f3d.phys = vai.physicalDevice;
    g_f3d.gran = pp.limits.bufferImageGranularity ? pp.limits.bufferImageGranularity : 1u;
    g_f3d.ncache = 0;
    g_f3d.queries = 0;
    g_f3d.refused[0] = 0;
    g_f3d.subs[0] = 0;
    const uint64_t t0 = tsc();
    auto pool = [](uint64_t at) { return f4fg_align(at + F4FG_MARGIN, 2ull << 20); };
    bool ok = true;
    /* the store: 5 images (as F4i) and 4 (one output) */
    f3_dry_begin(0);
    ok = f3_list_store(2u, f3_dry_emit, &g_f3d);
    const uint64_t store5 = g_f3d.at;
    f3_dry_begin(0);
    ok = ok && f3_list_store(1u, f3_dry_emit, &g_f3d);
    const uint64_t store4 = g_f3d.at;
    /* UE at the launch render, placed after the 5-image store: the first line's numbers */
    uint64_t grp[F3G_N] = {}, raw = 0, amax = 0;
    uint32_t nimg = 0, nbuf = 0;
    if (ok)
    {
        f3_dry_begin(store5);
        ok = fsr3fg_list(mrw, mrh, dw, dh, F3OF_UE, f3_dry_emit, &g_f3d);
        for (int g = 0; g < F3G_N; g++)
            grp[g] = g_f3d.grp[g];
        raw = g_f3d.raw, amax = g_f3d.align_max, nimg = g_f3d.images, nbuf = g_f3d.buffers;
        g_f4m_pool[F3P_UE] = pool(g_f3d.at);
    }
    const uint64_t placed_ue = g_f3d.at - store5;
    if (ok)
    {
        f3_dry_begin(store4);
        ok = fsr3fg_list(mrw, mrh, dw, dh, F3OF_UE, f3_dry_emit, &g_f3d);
        g_f4m_pool[F3P_UE4] = pool(g_f3d.at);
    }
    if (ok)
    {
        f3_dry_begin(store5);
        ok = fsr3fg_list(1280u, 720u, dw, dh, F3OF_UE, f3_dry_emit, &g_f3d);
        g_f4m_pool[F3P_UE720] = pool(g_f3d.at);
    }
    uint64_t of_lite = 0;
    if (ok)
    {
        f3_dry_begin(store5);
        ok = fsr3fg_list(mrw, mrh, dw, dh, F3OF_LITE, f3_dry_emit, &g_f3d);
        of_lite = g_f3d.grp[F3G_OF];
        g_f4m_pool[F3P_LITE] = pool(g_f3d.at);
    }
    if (ok)
    {
        f3_dry_begin(store5);
        ok = fsr3fg_list(mrw, mrh, dw, dh, F3OF_PS5, f3_dry_emit, &g_f3d);
        g_f4m_pool[F3P_PS5] = pool(g_f3d.at);
    }
    if (g_f3d.subs[0])
    {
        F4L("F4m: the driver refuses some FSR3 formats as storage images; sized with a stand-in it takes (the same size "
            "or larger - a real FSR3 port needs the same): %s\n", g_f3d.subs);
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F4m: FSR3 formats refused, stand-ins used: %s\n", g_f3d.subs);
    }
    if (!ok)
    {
        F4L("F4m: FSR3 FG dry run stopped: the driver refused a throw-away image or buffer (%s)\n", g_f3d.refused);
        flog("/data/ps5-framegen-logs/ps5-worker.txt",
             "fsr4 F4m: FSR3 FG dry run stopped: the driver refused a throw-away image or buffer (%s)\n", g_f3d.refused);
        return;
    }
    F4L("F4m: FSR3 FG as UE sizes it (dry run, nothing kept): display %ux%u, max render %ux%u | shared (dilated depth, "
        "dilated MVs, reconstructed depth, x2) %.1f MiB | interpolation at render size %.1f | at display size (inpainting "
        "pyramid %ux%u, mask) %.1f | optical flow UE (luma %ux%u, 7 levels x2) %.1f, LITE (luma %ux%u, 3 levels) %.1f | UI "
        "masks %.1f | no previous-source image (the ring's previous frame) | %u images, %u buffers, largest alignment %llu "
        "KiB, granularity %llu, padding over the raw sizes %.1f MiB\n",
        dw, dh, mrw, mrh, f3_mib(grp[F3G_SHARED]), f3_mib(grp[F3G_RENDER]), (dw + 1u) / 2u, (dh + 1u) / 2u,
        f3_mib(grp[F3G_DISPLAY]), dw, dh, f3_mib(grp[F3G_OF]), F3_LITE_LW, F3_LITE_LH, f3_mib(of_lite), f3_mib(grp[F3G_UI]), nimg,
        nbuf, (unsigned long long)(amax >> 10), (unsigned long long)g_f3d.gran,
        placed_ue > raw ? f3_mib(placed_ue - raw) : 0.0);
    F4L("F4m: FSR3 FG store: ring 3 + outputs 2 x %ux%u = %.1f MiB (with one output %.1f)\n", dw, dh, f3_mib(store5),
        f3_mib(store4));
    char motion[64];
    if (g_f4fg_need)
        snprintf(motion, sizeof(motion), "%.1f", f3_mib(g_f4fg_need));
    else
        snprintf(motion, sizeof(motion), "not sized (Frame gen OFF at launch)");
    F4L("F4m: FSR3 FG pools (+ %.0f MiB margin each): UE @ %ux%u %.1f MiB (4-image store %.1f) | UE @ 1280x720 %.1f | "
        "LITE-OF @ %ux%u %.1f | PS5-LITE (today's fsr3.inc sizes, self-owned) %.1f | MOTION as F4i sizes it %s\n",
        f3_mib(F4FG_MARGIN), mrw, mrh, f3_mib(g_f4m_pool[F3P_UE]), f3_mib(g_f4m_pool[F3P_UE4]),
        f3_mib(g_f4m_pool[F3P_UE720]), mrw, mrh, f3_mib(g_f4m_pool[F3P_LITE]), f3_mib(g_f4m_pool[F3P_PS5]), motion);
    F4L("F4m: FSR3 FG dry run: %u driver queries for %d distinct resources, %llu ms\n", g_f3d.queries, g_f3d.ncache,
        (unsigned long long)(TSC_NS(t0, tsc()) / 1000000ull));
    g_f4m_dry_ok = true;
    f4m_fsr3_verdict("module start");
}
#endif /* G6_FSR4_FG */

/* module_start: the device and the allocator are left here, and (F4b) FSR4's memory is reserved; the rest is made when
 * FSR4 is first picked */
static void *f4_status_thread(void *);
static void gfxset_tick(const char *rkeys, unsigned real_x100); /* gfxset.inc (F4z): the game's graphics settings */
static void gs_up_start(uint64_t k0); /* gfxset.inc (F4z3): the gfx-up fuse's memory check at module start */
static void rstat_start(void);                 /* fsr4_rstat.inc: the overlay's DRAWS / GPU TIME */
static void rstat_tick(char *out, size_t cap); /* ... their keys, once a second */
static int rstat_busy_pct(void);              /* F5f: ... and the GPU busy share for the stats bar (-1: not known) */
alignas(0x4000) static uint8_t g_f4_status_stack[256u * 1024u];
static void f4_defer(VkDevice device, VmaAllocator allocator, uint32_t qf)
{
    g_f4.dev = device;
    g_f4.va = allocator;
    g_f4.qf = qf;
    g_f4.var = -1;
    {
        const int fd = open(F4_LOG, O_WRONLY | O_CREAT | O_TRUNC, 0777); /* a new log each session */
        if (fd >= 0)
            close(fd);
    }
    F4L("F4b (FSR4 fork) F4i F4j F4k F4l F4m F4u F4v F4w F4x F5: module start; student weights: %s; teacher: %s\n", F4_WEIGHTS, F4_TEACHER);
#if G6_FSR4_FG
    /* F4i: Frame gen asked at launch - FSR4 keeps its 1440p-output pairs only and the Output row stays at 1440P, so
     * that memory goes to MOTION (f4fg_build, after the reservation) */
    g_f4fg_asked = sw_on(F4FG_FLAG);
    if (g_f4fg_asked)
    {
        __atomic_store_n(&g_ul_out_ok, false, __ATOMIC_RELEASE);
        F4L("F4i: Frame gen ON at launch (" F4FG_FLAG "): with the diet store beside FSR4's 4K pairs if the kernel has "
            "both (F4q, the line below); else FSR4's 4K-output pairs are left out of its reservation and the Output row "
            "starts at 1440P - picking 4K stops MOTION for this session and gives its store to those pairs (F4n)\n");
    }
    else
        F4L("F4i: Frame gen OFF at launch (the menu's Frame gen row, then restart the game): real frames only\n");
#endif
    f4_mem_report("module start, before FSR4's reservation", 0, true);
#if G6_FSR4_FG
    {
        uint64_t big = 0, sum = 0; /* F4z3 (THIET-KE-F4Z3 4.3): K0 for the gfx-up fuse - f4fg_free, never f4q_kfree */
        f4fg_free(&big, &sum);
        gs_up_start(sum); /* without Frame gen in the build: no baseline, the fuse stays off */
    }
#endif
    /* F4b: FSR4's memory NOW, while the kernel still has it (on the console every chain failed for memory when it was
     * asked for at the first pick, after the game's resets): one block for the largest chain - both its output-size
     * images, the recurrent state, the scratch buffer - plus the weights, the UBOs, the shared small images and a
     * margin; kept for the session, every chain cut from it (a VMA pool of exactly one block). */
    {
        /* F4c: each chain's own need - its three output-size images, its scratch, its weights - and the block is the
         * largest of them + a margin (alignment between images and buffers, the UBOs, the 8x8 / exposure images),
         * if that is 400 MiB at the most; else the teacher pairs that do not fit are left out (their size pair then
         * shows GAME TAA under FSR4 FULL) and the block is the largest of the rest */
        const uint64_t margin = 16ull << 20, cap = 400ull << 20;
        uint64_t one[F4_NVAR], need = 0, need_all = 0; /* F4j: need_all = the block with the 4K pairs kept too */
        uint64_t need_1440 = 0;                        /* F4m: the block with the 1440p-output pairs only */
#if G6_FSR4_FG
        /* F4q 2: Frame gen asked - the diet store beside FSR4 WITH its 4K pairs, if the kernel has both (decided here,
         * before anything is reserved); else F4n's layout below (the 4K pairs left out, given back when 4K is picked) */
        uint64_t diet_take = 0;
        if (g_f4fg_asked)
        {
            uint64_t all = 0, n1440 = 0; /* F5: n1440 = the block with the 1440p-output pairs only (need_1440 below) */
            for (int v = 0; v < F4_NVAR; v++)
            {
                const f4_variant &V = f4_var_tab[v];
                uint64_t o = (uint64_t)V.ow * V.oh * (8u + 8u + 4u) + V.scratch;
                for (int i = 0; i < F4_NW; i++)
                    if (f4_w_used(V, i))
                        o += f4_w_tab[i].bytes + 0x10000u;
                const bool over = V.family == 1 && ((o + margin + 0x1fffffull) & ~0x1fffffull) > cap;
                if (!over && o > all)
                    all = o;
                if (!over && V.oh != 2160u && o > n1440)
                    n1440 = o;
            }
            all = (all + margin + 0x1fffffull) & ~0x1fffffull;
            if (n1440)
                n1440 = (n1440 + margin + 0x1fffffull) & ~0x1fffffull;
            g_f4q_diet = f4q_diet_decide(device, allocator, all, n1440, &diet_take);
        }
        /* F5: the x3 layout is the diet store too, but FSR4 keeps its 1440p pairs only - the 4K pairs are left out as in
         * F4n's layout (and come back the same way if Frame gen is then not built: f4n_after_fg (b)) */
        const bool fg_holds_4k = g_f4fg_asked && (!g_f4q_diet || g_f5_x3);
#endif
        for (int v = 0; v < F4_NVAR; v++)
        {
            const f4_variant &V = f4_var_tab[v];
            one[v] = (uint64_t)V.ow * V.oh * (8u + 8u + 4u) + V.scratch;
            for (int i = 0; i < F4_NW; i++)
                if (f4_w_used(V, i))
                    one[v] += f4_w_tab[i].bytes + 0x10000u;
            const bool over = V.family == 1 && ((one[v] + margin + 0x1fffffull) & ~0x1fffffull) > cap;
#if G6_FSR4_FG
            const bool fg_out = fg_holds_4k && V.oh == 2160u; /* F4i: Frame gen holds the 4K pairs' memory (not F4q's diet) */
#else
            const bool fg_out = false;
#endif
            g_f4.left_out[v] = over || fg_out;
            g_f4n_fg_out[v] = fg_out && !over; /* F4n: Output 4K brings these back */
            if (!over && V.oh == 2160u)
            {
                /* F4n: what a 4K chain keeps in FSR4's block once history + reprojected sit in the Frame gen store */
                const uint64_t two = (uint64_t)V.ow * V.oh * 16u, rest = one[v] > two ? one[v] - two : 0;
                g_f4n_rest = rest > g_f4n_rest ? rest : g_f4n_rest;
            }
            F4L("  chain %-8s (%s, %s): %d kernels, needs %.1f MiB%s%s%s\n", V.name, V.family ? "FSR4 FULL" : "FSR4", V.what,
                V.nk, (double)one[v] / 1048576.0,
                over     ? " - LEFT OUT: over the 400 MiB the reservation may take"
                : fg_out ? (g_f5_x3 ? " - LEFT OUT while Frame gen x3 runs (F5): Output stays 1440P"
                                    : " - LEFT OUT while Frame gen runs (F4i); Output 4K brings it back (F4n)")
                         : "",
                f4_untrained(V) ? " - outside the student's trained range (1.333x-2.0x)" : "",
                !(f4_native(V) && V.family == 1) ? ""
                : F4_TEACHER_NATIVE_N            ? " - native AA with FSR4's own Native AA model (v07 i8 native)"
                                                 : " - native AA with FSR4's QUALITY model (its Native AA model is not embedded)");
            if (!g_f4.left_out[v])
                need = one[v] > need ? one[v] : need;
            if (!over)
                need_all = one[v] > need_all ? one[v] : need_all;
            if (!over && V.oh != 2160u)
                need_1440 = one[v] > need_1440 ? one[v] : need_1440;
        }
        need += margin;
        need = (need + 0x1fffffull) & ~0x1fffffull;
        g_f4j_need_all = (need_all + margin + 0x1fffffull) & ~0x1fffffull;
        g_f4m_need_1440 = (need_1440 + margin + 0x1fffffull) & ~0x1fffffull;
#if G6_FSR4_FG
        if (g_f4q_diet && !g_f5_x3 && diet_take)
            need = diet_take; /* F4q: all the pairs (rung 2: 8 MiB less margin); F5 x3: the 1440p pairs, as sized here */
#endif
        VmaAllocationCreateInfo aci = {};
        aci.usage = VMA_MEMORY_USAGE_CPU_TO_GPU;
        uint32_t type = 0;
        VkResult r = vmaFindMemoryTypeIndex(allocator, ~0u, &aci, &type);
        VmaPoolCreateInfo pci = {};
        pci.memoryTypeIndex = type;
        pci.blockSize = need;
        pci.minBlockCount = 1; /* allocated here, never given back */
        pci.maxBlockCount = 1;
        g_f4.last_want = need;
        if (r == VK_SUCCESS)
            r = vmaCreatePool(allocator, &pci, &g_f4.pool);
        if (r != VK_SUCCESS)
        {
            g_f4.pool = VK_NULL_HANDLE;
            F4L("reservation: %.1f MiB FAILED %d - FSR4 allocates when it is picked, as F4 did (and may fail the same way)\n",
                (double)need / 1048576.0, (int)r);
            flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 F4: reservation of %.1f MiB FAILED %d - lazy allocation\n",
                 (double)need / 1048576.0, (int)r);
            f4_mem_report("after the failed reservation", need, true);
        }
        else
        {
            g_f4.pool_bytes = need;
            F4L("reservation: %.1f MiB in one block, kept for the session - every chain's images and buffers come from it\n",
                (double)need / 1048576.0);
            f4_mem_report("after FSR4's reservation", 0, true);
        }
    }
    /* F4d: which launch profile runs - the sizes the game's upscaler holds now (as the menu reads them); if it is not
     * sized yet, f4_tick says it at the first upscaler call */
    if (mv_plausible(MV_OBJ_FALLBACK))
    {
        const uint32_t z[4] = {ul_ld32(MV_OBJ_FALLBACK, 0x44), ul_ld32(MV_OBJ_FALLBACK, 0x48), ul_ld32(MV_OBJ_FALLBACK, 0x4c),
                               ul_ld32(MV_OBJ_FALLBACK, 0x50)};
        if (z[0] >= 180u && z[0] <= 7680u && z[1] >= 180u && z[1] <= 7680u && z[2] >= 180u && z[2] <= 7680u && z[3] >= 180u &&
            z[3] <= 7680u)
        {
            f4_log_profile("module start", z[0], z[1], z[2], z[3]);
            g_f4.said_profile = true;
        }
    }
#if G6_FSR4_FG
    if (g_f4fg_asked)
        f4fg_build(device, allocator); /* F4i: MOTION beside FSR4, or nothing (the F4 log says why) */
    if (g_f4fg_asked || sw_on(F4M_DRY_FLAG))
        f4m_fsr3_dry(device, allocator); /* F4m part B: FSR 3.1 FG's memory as UE sizes it, nothing kept */
    if (g_f4fg_asked)
        f4n_after_fg(device, allocator); /* F4n: can Output 4K take MOTION's store - or FSR4's 4K pairs back now */
    f4s_start(); /* F4s: /data/ps5-fg-f4s-ms, -off, the unfinished-build marker (FSR3 is built later, on the worker) */
#endif
    rstat_start(); /* the overlay's DRAWS / GPU TIME: /data/ps5-fg-norstat */
    g_f4.deferred = true;
    pthread_attr_t attr;
    pthread_t th = {};
    int rc = -99;
    if (pthread_attr_init(&attr) == 0)
    {
        rc = pthread_attr_setstack(&attr, g_f4_status_stack, sizeof(g_f4_status_stack));
        if (rc == 0)
            rc = pthread_create(&th, &attr, f4_status_thread, nullptr);
        pthread_attr_destroy(&attr);
    }
    flog("/data/ps5-framegen-logs/ps5-worker.txt",
         "fsr4 F4c: Upscaler > FSR4 (%s, the student) / FSR4 FULL (%s, the teacher) build their chain when first "
         "picked; frame generation %s; reserved %.1f MiB; student weights: %s; teacher: %s; status thread %d\n",
         F4_FLAG, F4_FLAG_FULL,
         __atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE) ? "ON (F4i: MOTION x2 beside FSR4)"
                                                        : "OFF this session (its resources are not made)",
         (double)g_f4.pool_bytes / 1048576.0, F4_WEIGHTS, F4_TEACHER, rc);
}
/* twice a second, with the other switches */
static void f4_poll(void)
{
    const bool taa = sw_on(UL_FLAG_TAA);
    __atomic_store_n(&g_f4_flag, !taa ? 0 : sw_on(F4_FLAG_FULL) ? 2 : sw_on(F4_FLAG) ? 1 : 0, __ATOMIC_RELEASE);
    const int jm = sw_on(F4_FLAG_JIT_GAME) ? 1 : sw_on(F4_FLAG_JIT_X) ? 2 : sw_on(F4_FLAG_JIT_Y) ? 3 : 0;
    if (jm != g_f4_jitmode) /* F4e: the FSR4 jitter row changed - the jitter's phase once more (this thread and
                             * f4_build_step, both the worker, are the only writers of the request) */
        __atomic_store_n(&g_f4_jlog_req, g_f4_jlog_req + 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&g_f4_jitmode, jm, __ATOMIC_RELEASE);
    __atomic_store_n(&g_f4_expmode, sw_on(F4_FLAG_EXP_STEP) ? 1 : 0, __ATOMIC_RELEASE);
    __atomic_store_n(&g_f4_nots, sw_on(F4_FLAG_NOTS) ? 1 : 0, __ATOMIC_RELEASE);
    __atomic_store_n(&g_f4_skiptaa, sw_on(F4_FLAG_SKIP_TAA) ? 1 : 0, __ATOMIC_RELEASE); /* F4f, experimental */
    {
        /* F4r (P3): the motion factor's file (opened only while the switch cache says it is there) */
        const int k = sw_on(F4R_MVK_FILE) ? f4r_read_int(F4R_MVK_FILE, 1000) : 1000;
        static int k_said = 1000;
        __atomic_store_n(&g_f4r_mvk, k, __ATOMIC_RELEASE);
        if (k != k_said)
        {
            k_said = k;
            F4L("F4r: the motion's scale in FSR4's UBO x %.3f (" F4R_MVK_FILE "%s)\n", (double)k / 1000.0,
                k == 1000 ? ": gone or 1000, as before" : ", TEST");
        }
    }
    {
        /* F4q 6.5: the Focus test switches (none by default) */
        const bool fi = sw_on("/data/ps5-fg-f4q-focus-insert"), ff = sw_on("/data/ps5-fg-f4q-focus-fg");
        static int said = -1;
        const int now = (fi ? 1 : 0) + (ff ? 2 : 0);
        __atomic_store_n(&g_f4q_focus_insert, fi, __ATOMIC_RELEASE);
        __atomic_store_n(&g_f4q_focus_fg, ff, __ATOMIC_RELEASE);
        if (now != said)
        {
            said = now;
            F4L("F4q: the upscaler's shape guard: a range that is not the plain two passes gets %s; Frame gen in it %s\n",
                fi ? "our block anyway (TEST: focus-insert)" : "no FSR4 block (GAME TAA shows)",
                ff ? "keeps running (TEST: focus-fg)" : "is held (real frames only)");
        }
    }
    {
        /* F4l: the Sharpness row's switches (the same ones the display RCAS of the plain builds reads) */
        const int sh = sw_on("/data/ps5-fg-rcas-high") ? 3 : sw_on("/data/ps5-fg-rcas-med") ? 2
                     : sw_on("/data/ps5-fg-rcas-low")  ? 1 : 0;
        static int sh_said = -1, force_said = -2;
        const int force = __atomic_load_n(&g_f4_sharp_force, __ATOMIC_ACQUIRE);
        __atomic_store_n(&g_f4_sharp, sh, __ATOMIC_RELEASE);
        if (sh != sh_said || force != force_said)
        {
            const int now = f4_sharp_now();
            const bool live = __atomic_load_n(&g_f4_live_var, __ATOMIC_ACQUIRE) >= 0;
            if (sh_said < 0)
                F4L("F4l: Sharpness is FSR4's own RCAS (after the chain's last kernel, before the game's post): OFF / "
                    "LOW / MED / HIGH = s 0 / 0.35 / 0.70 / 0.95, strength exp2(-(2 - 2 s)) = 0 / 0.406 / 0.660 / "
                    "0.933; source: the chain's history image (no memory of its own); now %s\n",
                    k_f4_sharp_name[now]);
            else
                F4L("F4l: Sharpness %s -> %s (s %.2f, strength %.3f)%s - %s\n",
                    k_f4_sharp_name[sh_said < 0 ? 0 : sh_said], k_f4_sharp_name[sh], (double)k_f4_sharp_s[now],
                    (double)k_f4_sharp_con[now],
                    force == 0 ? "; forced OFF by the comparison capture" : "",
                    live ? "in the blocks built from now on"
                         : "no FSR4 chain is live (GAME TAA / OFF): nothing is sharpened in this build");
            sh_said = sh;
            force_said = force;
        }
    }
    {
        /* F4u: the Color & contrast row's switches (the same ones the display grade of the plain builds reads) and
         * the test split (no menu row) */
        const int co = sw_on("/data/ps5-fg-color-cinema") ? 3 : sw_on("/data/ps5-fg-color-vivid") ? 2
                     : sw_on("/data/ps5-fg-color-subtle") ? 1 : 0;
        const int split = sw_on("/data/ps5-fg-color-split") ? 1 : 0;
        static int co_said = -1, cforce_said = -2, split_said = -1;
        const int force = __atomic_load_n(&g_f4_color_force, __ATOMIC_ACQUIRE);
        __atomic_store_n(&g_f4_color, co, __ATOMIC_RELEASE);
        __atomic_store_n(&g_f4_color_split, split, __ATOMIC_RELEASE);
        if (co != co_said || force != cforce_said || split != split_said)
        {
            const int now = f4_color_now();
            const bool live = __atomic_load_n(&g_f4_live_var, __ATOMIC_ACQUIRE) >= 0;
            const uint32_t w = f4_grade_word();
            if (co_said < 0)
                F4L("F4u: Color & contrast is graded in the FSR4 block (its last dispatch, after RCAS, on scene-linear "
                    "colour before the game's post): OFF / SUBTLE / VIVID / CINEMA = contrast 0 / 0.16 / 0.26 / 0.42, "
                    "vibrance 0 / 0.45 / 1.00 / 0.30; pivot: the exposure state's mean luminance; no memory of its own; "
                    "now %s%s\n",
                    k_f4_color_name[now], split ? " (TEST split: left half only)" : "");
            else
            {
                char forced[48] = "";
                if (force >= 0)
                    snprintf(forced, sizeof forced, "; forced %s by the comparison capture", k_f4_color_name[now]);
                F4L("F4u: Color %s -> %s (contrast %.2f, vibrance %.2f, UBO byte 100 = 0x%08x)%s%s - %s\n",
                    k_f4_color_name[co_said < 0 ? 0 : co_said], k_f4_color_name[co], (double)k_f4_color_con[now],
                    (double)k_f4_color_vib[now], w, forced, split ? "; TEST split: left half only" : "",
                    live ? "in the blocks built from now on"
                         : "no FSR4 chain is live (GAME TAA / OFF): nothing is graded in this build");
            }
            co_said = co;
            cforce_said = force;
            split_said = split;
        }
    }
    /* F4j: after each game reset the live path asked for (a new render / output): the kernel's memory and the sizes
     * the game's upscaler holds now - the game's memory at every Output / Render pick, as evidence */
    static uint32_t resets_seen = 0;
    const uint32_t rd = __atomic_load_n(&g_ul_resets_done, __ATOMIC_ACQUIRE);
    if (rd != resets_seen && g_f4.deferred)
    {
        resets_seen = rd;
        g_f4.said_native = false; /* F4m: the native AA key line again at the new sizes */
        f4_mem_report("F4j: after a game reset", 0, true);
        if (mv_plausible(MV_OBJ_FALLBACK))
            f4_log_profile("F4j: after a game reset", ul_ld32(MV_OBJ_FALLBACK, 0x44), ul_ld32(MV_OBJ_FALLBACK, 0x48),
                           ul_ld32(MV_OBJ_FALLBACK, 0x4c), ul_ld32(MV_OBJ_FALLBACK, 0x50));
#if G6_FSR4_FG
        f4m_fsr3_verdict("after a game reset"); /* F4m part B (nothing when the dry run did not run) */
#endif
    }
#if G6_FSR4_FG
    {
        /* F4m part B: the verdict once more after 120 s of the game's upscaler running without a stop (in game, not in
         * a loading screen or the pause menu) - does the game take more memory after start-up? */
        static bool said_120 = false;
        static uint64_t calls_prev = 0, run_t0 = 0;
        const uint64_t c = __atomic_load_n(&g_f4c.calls, __ATOMIC_ACQUIRE);
        if (g_f4m_dry_ok && !said_120)
        {
            if (c == calls_prev)
                run_t0 = 0;
            else if (calls_prev != 0 && run_t0 == 0)
                run_t0 = tsc();
            else if (run_t0 != 0 && TSC_NS(run_t0, tsc()) >= 120000000000ull)
            {
                said_120 = true;
                f4m_fsr3_verdict("120 s in game");
            }
        }
        calls_prev = c;
    }
    f4s_poll(); /* F4s: FSR3's build (before the 4K gate below, which waits for it at the session's start) */
    f4q_poll(); /* F4q: the 4K gate; F4n: Output 4K picked while MOTION runs - MOTION gives its store */
#endif
}
/* every loop of the frame worker: one slow step at the most, then this frame's blocks */
static void f4_tick(void)
{
    if (!g_f4.deferred || g_label == nullptr)
        return;
    const int mode = __atomic_load_n(&g_f4_flag, __ATOMIC_ACQUIRE); /* 0 off, 1 FSR4, 2 FSR4 FULL */
    const bool flag = mode != 0;
    /* F4b: FSR4 picked again (off -> on, or the other of FSR4 / FSR4 FULL): a chain that failed may be tried once
     * more - one try a pick, never a loop */
    if (flag && mode != g_f4.mode_prev)
        for (int v = 0; v < F4_NVAR; v++)
            if (g_f4.failed[v])
            {
                g_f4.failed[v] = false;
                F4L("chain %s: FSR4 picked again - one more try\n", f4_var_tab[v].name);
            }
    g_f4.mode_prev = mode;
    f4_key K;
    uint64_t call = 0, t = 0;
    const bool have = f4_pub_read(&K, &call, &t) && TSC_NS(t, tsc()) < 1000000000ull;
    if (have && !g_f4.said_profile)
    {
        g_f4.said_profile = true;
        f4_log_profile("the first upscaler call", K.lw, K.lh, K.ow, K.oh);
    }
    if (have && K.lw == K.ow && K.lh == K.oh && __atomic_load_n(&g_ul_on, __ATOMIC_ACQUIRE) && !g_f4.said_native)
    {
        /* F4m: what the game's plain TAA brings at render = output - the shape FSR4 needs, on the first run */
        g_f4.said_native = true;
        uint32_t sz[4][2] = {};
        for (int i = 0; i < 4; i++)
            if (K.w[i][0] != 0u && (K.w[i][1] | K.w[i][2]) != 0u)
                mv_desc_size(K.w[i][1], K.w[i][2], &sz[i][0], &sz[i][1]);
        float jx = 0.0f, jy = 0.0f;
        uint32_t jmod = 0;
        if (mv_plausible(MV_OBJ_FALLBACK))
        {
            const uint32_t jb[2] = {ul_ld32(MV_OBJ_FALLBACK, 0xf8), ul_ld32(MV_OBJ_FALLBACK, 0xfc)};
            memcpy(&jx, &jb[0], 4);
            memcpy(&jy, &jb[1], 4);
            jmod = ul_ld32(MV_OBJ_FALLBACK, 0x1c0);
        }
        int nv = -1;
        for (int v = 0; v < F4_NVAR && nv < 0; v++)
            if (f4_native(f4_var_tab[v]) && f4_var_tab[v].lw == K.lw && f4_var_tab[v].lh == K.lh)
                nv = v;
        const bool same = K.w[3][0] == K.w[0][0] && (K.w[3][1] & 0xffu) == (K.w[0][1] & 0xffu);
        char s[512];
        snprintf(s, sizeof(s),
                 "F4m: native AA key (render = output %ux%u): colour fmt %u %ux%u | depth fmt %u %ux%u | motion fmt %u "
                 "%ux%u | TAA out fmt %u %ux%u, word 3 %08x, words 6/7 %08x %08x, %s | jitter %+.5f %+.5f, phase mod %u | "
                 "chains: FSR4 %s, FSR4 FULL %s -> key %s",
                 K.lw, K.lh, (K.w[0][1] >> 20) & 0x1ffu, sz[0][0], sz[0][1], (K.w[1][1] >> 20) & 0x1ffu, sz[1][0],
                 sz[1][1], (K.w[2][1] >> 20) & 0x1ffu, sz[2][0], sz[2][1], (K.w[3][1] >> 20) & 0x1ffu, sz[3][0],
                 sz[3][1], K.w[3][3], K.w[3][6], K.w[3][7], same ? "THE SAME image as colour" : "another image than colour",
                 (double)jx, (double)jy, jmod, f4_has_pair(0, K.lw, K.lh, K.ow, K.oh) ? "yes" : "NO",
                 f4_has_pair(1, K.lw, K.lh, K.ow, K.oh) ? "yes" : "NO",
                 nv < 0 ? "- (no 1:1 chain)" : f4_key_ok(K, f4_var_tab[nv]) ? "OK" : "REFUSED");
        F4L("%s\n", s);
        flog("/data/ps5-framegen-logs/ps5-worker.txt", "fsr4 %s\n", s);
    }
    if (have && g_f4.hk_call[call & 3u] != call)
    {
        g_f4.hk[call & 3u] = K;
        g_f4.hk_call[call & 3u] = call;
    }
    if (!g_f4.dead && __atomic_load_n(&g_f4_layout, __ATOMIC_ACQUIRE) < 0)
    {
        g_f4.dead = true;
        F4L("F4: the game's command buffer is not laid out as this code expects (the upscaler's words did not land in "
            "the render thread's buffer, or sceAgcCbNop moved its pointer by another amount) - FSR4 is off for this "
            "session, GAME TAA shows\n");
    }
    /* the chain this moment asks for: the upscaler live, a size pair we have a chain for; built when FSR4 is first
     * picked there, then kept while the pair stays (GAME TAA <-> FSR4 is then instant) */
    int want = -1;
    if (!g_f4.dead && !have)
        want = g_f4.var; /* no upscaler call for a second (a pause, a loading screen, a reset): keep what is there */
    else if (!g_f4.dead && __atomic_load_n(&g_ul_on, __ATOMIC_ACQUIRE))
        for (int v = 0; v < F4_NVAR; v++)
            if (K.lw == f4_var_tab[v].lw && K.lh == f4_var_tab[v].lh && K.ow == f4_var_tab[v].ow &&
                K.oh == f4_var_tab[v].oh && !g_f4.failed[v] && !g_f4.left_out[v] &&
                (flag ? f4_var_tab[v].family == mode - 1 : g_f4.var == v))
                want = v;
    switch (g_f4.phase)
    {
    case F4P_NONE:
        if (want < 0 || !have)
            break;
        if (f4v_staged())
            break; /* F4v: a screenshot's staging sits in this reservation for about a second (it is taken only while
                    * a chain is READY, so a switch drains the old chain as always); the new chain is built after it */
        if (g_f4.base == 0)
        {
            f4_base_step();
            break;
        }
        g_f4.var = want;
        g_f4.step = 0;
        g_f4.bytes = 0;
        g_f4.phase = F4P_BUILDING;
        break;
    case F4P_BUILDING:
        if (want != g_f4.var)
        {
            F4L("chain %s: the size pair changed while it was built\n", f4_var_tab[g_f4.var].name);
            f4_variant_destroy(); /* no block of it was ever built */
        }
        else
            f4_build_step();
        break;
    case F4P_READY:
        if (want >= 0 && want != g_f4.var && f4_var_tab[want].ow == f4_var_tab[g_f4.var].ow &&
            f4_var_tab[want].oh == f4_var_tab[g_f4.var].oh && f4_var_tab[want].scratch == f4_var_tab[g_f4.var].scratch &&
            f4_var_tab[want].family == f4_var_tab[g_f4.var].family && f4_var_tab[want].nk == f4_var_tab[g_f4.var].nk &&
            f4_var_tab[want].k[0].spv == f4_var_tab[g_f4.var].k[0].spv &&
            f4_var_tab[want].k[f4_var_tab[want].nk - 1].spv == f4_var_tab[g_f4.var].k[f4_var_tab[want].nk - 1].spv)
        {
            /* the other 4K chain: the same kernels, images and scratch - only the render size differs, and that is in
             * each block's key and UBO. Blocks built for the old pair are dropped by their key. */
            F4L("chain %s -> %s: the same kernels and output-size memory, kept\n", f4_var_tab[g_f4.var].name,
                f4_var_tab[want].name);
            __atomic_store_n(&g_f4_live_var, -1, __ATOMIC_RELEASE);
            g_f4.var = want;
            break;
        }
        if (want != g_f4.var)
        {
            /* no new insertions; its memory goes back once the GPU ran the last block that was inserted */
            __atomic_store_n(&g_f4_live_var, -1, __ATOMIC_SEQ_CST); /* F4e: before g_f4_inflight is read (DRAINING) */
            g_f4.said_inflight = false;
            for (uint32_t i = 0; i < F4_RING; i++)
            {
                int ready = F4S_READY;
                (void)__atomic_compare_exchange_n(&g_f4_slots[i].state, &ready, F4S_NONE, false, __ATOMIC_ACQ_REL,
                                                  __ATOMIC_ACQUIRE);
            }
            g_f4.drain_t0 = tsc();
            g_f4.drain_calls = __atomic_load_n(&g_f4c.calls, __ATOMIC_ACQUIRE);
            g_f4.phase = F4P_DRAINING;
            break;
        }
        __atomic_store_n(&g_f4_live_var, flag ? g_f4.var : -1, __ATOMIC_RELEASE);
        if (flag && have)
            f4_fill(call, K);
        break;
    case F4P_DRAINING:
    {
        const uint64_t ns = TSC_NS(g_f4.drain_t0, tsc());
        /* F4e: no render thread inside f4_apply_after's insertion - read FIRST: g_f4_live_var is -1 since the drain
         * began, so once this reads 0 no block can be taken any more and last_seq below is final. Not 0: nothing is
         * freed this tick (the worker does not wait either; it looks again at its next loop) */
        const int busy = __atomic_load_n(&g_f4_inflight, __ATOMIC_SEQ_CST);
        ps5vk_flush_cpu_cache((const void *)f4_marker(), 4);
        const uint64_t last = __atomic_load_n(&g_f4c.last_seq, __ATOMIC_ACQUIRE);
        const bool ran = last == 0 || (int32_t)(*f4_marker() - (uint32_t)last) >= 0;
        /* not by time alone: a block the GPU has not run yet may still be queued (a pause, rest mode) - freed unseen
         * only once the game has recorded 30 more frames since, i.e. that block was never submitted */
        const uint64_t more = __atomic_load_n(&g_f4c.calls, __ATOMIC_ACQUIRE) - g_f4.drain_calls;
        if (busy != 0)
        {
            /* said once a drain, and only when it has lasted: a thread inside for 2 s is stopped (a debugger, a
             * suspend), not slow - the chain stays until it is out, however long (freeing under it is the one thing
             * this guards against; a render thread that never comes out means the game is gone) */
            if (ns > 2000000000ull && !g_f4.said_inflight)
            {
                g_f4.said_inflight = true;
                F4L("chain %s: %d render thread(s) still inside the insertion %llu ms after the drain began - not "
                    "freed until they are out\n",
                    f4_var_tab[g_f4.var].name, busy, (unsigned long long)(ns / 1000000ull));
            }
            break;
        }
        if (ns > 200000000ull && (ran || (ns > 3000000000ull && more >= 30u)))
        {
            if (!ran)
                F4L("chain %s: the last inserted block (%llu) did not report after 3 s and %llu more frames (marker "
                    "%u) - never submitted: freed\n",
                    f4_var_tab[g_f4.var].name, (unsigned long long)last, (unsigned long long)more,
                    (unsigned)*f4_marker());
            f4_variant_destroy();
        }
        break;
    }
    default:
        break;
    }
}

/* ================================================================ the status file and the counters */
/* F4f: text appended to a line being put together; never past cap, always ended */
static void f4_cat(char *buf, size_t cap, size_t *len, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static void f4_cat(char *buf, size_t cap, size_t *len, const char *fmt, ...)
{
    if (*len + 1u >= cap)
        return;
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(buf + *len, cap - *len, fmt, ap);
    va_end(ap);
    if (n > 0)
        *len = *len + (size_t)n < cap ? *len + (size_t)n : cap - 1u;
}
static void *f4_status_thread(void *)
{
    uint64_t seq = 0, last_calls = 0, last_ins = 0, last_tsc = tsc(), ticks = 0;
    uint64_t c0[6] = {0, 0, 0, 0, 0, 0};
    uint64_t w_tsc = last_tsc, w_calls = 0, w_flips = 0; /* F4d: the 15 s window's start, for the real frame rate */
    uint64_t w_gpu_resets = 0;                           /* F4e: ... and for the resets the GPU raised */
    uint64_t j_read = 0;                                 /* F4e: the jitter-phase notes written so far */
    uint64_t w_taa_ts = 0;                               /* F4f: the TAA timestamps at the window's start */
    uint64_t c_read = 0;                                 /* F4f: the census records written so far */
    uint64_t w_skip[3] = {0, 0, 0};                      /* F4f: SKIP's counters at the window's start */
    bool said_skip = false, said_skip_why = false;
    uint32_t dump_seen = 0; /* F4h: g_f4_dump.seq written out */
    /* F4s: the present thread's real flips and shown generated frames at the last line (the banner's counters, read
     * here for the overlay's REAL / FRAME) */
    uint64_t m_real = __atomic_load_n(&g_real_flips, __ATOMIC_RELAXED);
    uint64_t m_gen = __atomic_load_n(&g_submit_ok, __ATOMIC_RELAXED);
    for (;;)
    {
        usleep(1000000);
        const uint64_t now = tsc();
        const uint64_t calls = __atomic_load_n(&g_f4c.calls, __ATOMIC_ACQUIRE);
        const uint64_t ins = __atomic_load_n(&g_f4c.inserted, __ATOMIC_ACQUIRE);
        const double s = (double)TSC_NS(last_tsc, now) / 1e9;
        const uint64_t dc = calls - last_calls, di = ins - last_ins;
        const double fps = s > 0.0 ? (double)dc / s : 0.0;
        last_calls = calls;
        last_ins = ins;
        last_tsc = now;
        f4_key K = {};
        uint64_t call = 0, t = 0;
        const bool have = f4_pub_read(&K, &call, &t);
        const bool fsr4 = di != 0 && di * 2u >= dc;
        const int lv = __atomic_load_n(&g_f4_live_var, __ATOMIC_ACQUIRE);
        const bool full = lv >= 0 && lv < F4_NVAR && f4_var_tab[lv].family == 1;
        const unsigned c100 = (unsigned)(fps * 100.0 + 0.5);
        /* F4i: MOTION beside FSR4 - the generated frames a real frame now (the worker's count, held at 1), the output
         * rate from it, and the display's refresh */
        const bool fgon = __atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE);
        /* F5: two with the x3 store and FSR3 in Mode 40->120; F5d S6: three with the x4 store in UNLOCK 120HZ (gens=3,
         * out = base x 4) */
        const uint32_t gcapv = f5_gens_cap();
        const uint32_t gcap = gcapv > 1u ? gcapv : 1u;
        const uint32_t gn = fgon ? (g_gens > gcap ? gcap : (uint32_t)g_gens) : 0u;
        char hz[16] = "-";
        if (gn != 0u && g_vblank_ticks != 0u)
            snprintf(hz, sizeof(hz), "%u", (unsigned)((double)g_tsc_hz * 100.0 / (double)g_vblank_ticks + 0.5));
        /* F4s: measured real= / total= (fps x100) - only while frame generation presents (Mode OFF flips directly and
         * these counters stand still): without them the overlay falls back to base= / out= */
        const uint64_t mr = __atomic_load_n(&g_real_flips, __ATOMIC_RELAXED);
        const uint64_t mg = __atomic_load_n(&g_submit_ok, __ATOMIC_RELAXED);
        const uint64_t dmr = mr - m_real, dmg = mg - m_gen;
        m_real = mr;
        m_gen = mg;
        char meas[48] = "";
        if (gn != 0u && dmr != 0u && s > 0.0)
            snprintf(meas, sizeof(meas), " real=%u total=%u", (unsigned)((double)dmr * 100.0 / s + 0.5),
                     (unsigned)((double)(dmr + dmg) * 100.0 / s + 0.5));
        /* F4s step 4: the generator of the frames shown (fsr4_f4s.inc f4s_block_gen) */
        const int engv = __atomic_load_n(&g_f4s_eng, __ATOMIC_ACQUIRE);
        const char *const eng = !fgon ? "-" : engv ? "fsr3" : "mvfg";
        /* the OnionHEN overlay's DRAWS / GPU TIME (fsr4_rstat.inc): draws= dapx= prims= papx= gpu= gb= gfg= */
        char rkeys[160];
        rstat_tick(rkeys, sizeof(rkeys));
        /* F5h: the dynamic count - dyn=off, x2 / x3 / x4, or x2-30 (x4's fallback: 30 real + 1 generated, 2 vblanks
         * each); at the end, after the keys the overlay reads */
        const bool f5h = __atomic_load_n(&g_f5d_on, __ATOMIC_ACQUIRE) && __atomic_load_n(&g_f5h.on, __ATOMIC_ACQUIRE);
        char dyn[16];
        if (!__atomic_load_n(&g_f5d_on, __ATOMIC_ACQUIRE))
            snprintf(dyn, sizeof dyn, "off");
        else if (f5h)
            snprintf(dyn, sizeof dyn, "x2-30");
        else
            snprintf(dyn, sizeof dyn, "x%u", (unsigned)__atomic_load_n(&g_f5d.n, __ATOMIC_ACQUIRE));
        char line[420];
        const int n = snprintf(line, sizeof(line),
                               "v=1 seq=%llu fg=%u eng=%s gens=%u base=%u out=%u%s hz=%s hdr=%u ul=%d ups=%s rin=%ux%u "
                               "rout=%ux%u%s dyn=%s\n",
                               (unsigned long long)++seq, gn != 0u ? 1u : 0u, eng, gn, c100,
                               c100 * (1u + gn), meas, hz, menu_hdr_now() ? 1u : 0u, menu_ups_state(),
                               fsr4 ? (full ? "fsr4full" : "fsr4") : __atomic_load_n(&g_ul_on, __ATOMIC_ACQUIRE) ? "taa" : "off",
                               have ? K.lw : 0u, have ? K.lh : 0u, have ? K.ow : 0u, have ? K.oh : 0u, rkeys, dyn);
        const int fd = open(F4_STATUS ".tmp", O_WRONLY | O_CREAT | O_TRUNC, 0777);
        if (fd >= 0)
        {
            (void)!write(fd, line, (size_t)n);
            close(fd);
            (void)rename(F4_STATUS ".tmp", F4_STATUS);
        }
        /* F4z: the same values for the module's own stats bar (menu.inc menu_bar_f4): the two bars say the same */
        {
            menu_bar_f4 bar = {};
            const bool m = meas[0] != 0;
            bar.real_x100 = m ? (unsigned)((double)dmr * 100.0 / s + 0.5) : c100;
            bar.total_x100 = m ? (unsigned)((double)(dmr + dmg) * 100.0 / s + 0.5) : c100 * (1u + gn);
            bar.fg = gn != 0u;
            bar.ups = fsr4 ? (full ? 3 : 2) : __atomic_load_n(&g_ul_on, __ATOMIC_ACQUIRE) ? 1 : 0;
            bar.ul = menu_ups_state();
            bar.rin_w = have ? K.lw : 0u, bar.rin_h = have ? K.lh : 0u;
            bar.rout_w = have ? K.ow : 0u, bar.rout_h = have ? K.oh : 0u;
            const auto key = [&](const char *k) { /* draws= / dapx= of rstat_tick's keys; "-" -> -1 */
                const char *at = strstr(rkeys, k);
                if (!at)
                    return -1;
                at += strlen(k);
                return *at >= '0' && *at <= '9' ? (int)strtol(at, nullptr, 10) : -1;
            };
            bar.draws = key(" draws="), bar.dapx = key(" dapx="), bar.papx = key(" papx=");
            {
                const char *at = strstr(rkeys, " prims="); /* up to 4e9: not an int */
                at = at ? at + 7 : nullptr;
                bar.prims = at && *at >= '0' && *at <= '9' ? strtoll(at, nullptr, 10) : -1;
            }
            bar.gpu_pct = rstat_busy_pct(); /* F5f: the bar only, not the status line (rstat_gpu.h) */
            bar.f5h = f5h && gn != 0u;
            menu_bar_f4_put(bar);
            gfxset_tick(rkeys, bar.real_x100); /* F4z: ps5-gfxset.txt (reads only) */
        }
        /* F4e: the jitter's phase - the render thread's notes, as they come (at most F4_JLOG_CALLS a request) */
        {
            const uint64_t jw = __atomic_load_n(&g_f4_jlog_w, __ATOMIC_ACQUIRE);
            if (jw - j_read > F4_JLOG)
                j_read = jw - F4_JLOG; /* lapped (never, at 12 a request): the oldest are gone */
            for (; j_read < jw; j_read++)
            {
                const f4_jrec r = g_f4_jlog[j_read % F4_JLOG];
                float f[6];
                memcpy(&f[0], r.jit[0], 8);
                memcpy(&f[2], r.jit[1], 8);
                memcpy(&f[4], r.ubo, 8);
                F4L("jitter phase: apply %llu | before: counter %u (mod %u) jitter %+.5f %+.5f | after: counter %u "
                    "(mod %u) jitter %+.5f %+.5f%s | +0x190: %08x %08x %08x %08x | block %s, UBO jitter %+.5f %+.5f "
                    "(%s)\n",
                    (unsigned long long)r.call, r.cnt[0], r.mod[0], (double)f[0], (double)f[1], r.cnt[1], r.mod[1],
                    (double)f[2], (double)f[3],
                    r.jit[0][0] != r.jit[1][0] || r.jit[0][1] != r.jit[1][1] ? " (the apply CHANGED it)" : " (unchanged)",
                    r.tab[0], r.tab[1], r.tab[2], r.tab[3], r.inserted ? "inserted" : "not inserted", (double)f[4],
                    (double)f[5], k_f4_jitname[__atomic_load_n(&g_f4_jitmode, __ATOMIC_ACQUIRE) & 3]);
            }
        }
        /* F4f: the census of what the game's upscaler recorded - the render thread's records, as they come (at most
         * F4_CEN_FRAMES a READY; the ring holds two requests' worth) */
        {
            const uint64_t cw = __atomic_load_n(&g_f4_cen_w, __ATOMIC_ACQUIRE);
            if (cw - c_read > F4_CEN)
                c_read = cw - F4_CEN;
            for (; c_read < cw; c_read++)
            {
                static f4_taa_rec r; /* this thread's alone; not on its stack */
                r = g_f4_cen[c_read % F4_CEN];
                char t[900];
                size_t tl = 0;
                t[0] = 0;
                for (uint32_t f = 0; f < 12u; f++)
                    if (r.flags & (1u << f))
                        f4_cat(t, sizeof(t), &tl, "%s%s", tl ? ", " : "", k_f4wf_name[f]);
                F4L("TAA census: apply %llu | %u words between the buffer's pointer before the apply and our block, "
                    "%u walked, %u packets (type 0: %u, type 2: %u, one-word NOPs: %u) | for SKIP: %s%s | flagged: %s\n",
                    (unsigned long long)r.call, r.words, r.walked, r.packets, r.type0, r.type2, r.nop1,
                    k_f4w_name[r.verdict < 6u ? r.verdict : 1u], r.verdict == F4W_OK ? "" : " - it would NOT be patched",
                    tl ? t : "nothing");
                if (r.verdict == F4W_BROKEN || r.verdict == F4W_REFUSED)
                    F4L("TAA census: apply %llu | the first packet not on the list: header %08x (type %u, opcode %02x, "
                        "%u words) at word %u\n",
                        (unsigned long long)r.call, r.why_h, r.why_h >> 30, (r.why_h >> 8) & 0xffu,
                        (r.why_h >> 30) == 2u || r.why_h == F4_NOP1 ? 1u : ((r.why_h >> 16) & 0x3fffu) + 2u, r.why_at);
                tl = 0;
                t[0] = 0;
                for (uint32_t op = 0; op < 256u; op++)
                    if (r.hist[op])
                        f4_cat(t, sizeof(t), &tl, " %02x x%u", op, (unsigned)r.hist[op]);
                F4L("TAA census: apply %llu | type-3 packets by opcode:%s\n", (unsigned long long)r.call, tl ? t : " none");
                tl = 0;
                t[0] = 0;
                for (uint32_t d = 0; d < r.ndisp && d < F4_TAA_MAX_DISP; d++)
                {
                    if (((r.disp_h[d] >> 8) & 0xffu) == 0x15u)
                        f4_cat(t, sizeof(t), &tl, " | word %u DIRECT %u x %u x %u (header %08x, initiator %08x)",
                               r.disp_at[d], r.disp_w[d][0], r.disp_w[d][1], r.disp_w[d][2], r.disp_h[d], r.disp_w[d][3]);
                    else
                        f4_cat(t, sizeof(t), &tl, " | word %u INDIRECT offset %u (header %08x, initiator %08x)",
                               r.disp_at[d], r.disp_w[d][0], r.disp_h[d], r.disp_w[d][1]);
                }
                for (uint32_t d = 0; d < r.nib; d++)
                    f4_cat(t, sizeof(t), &tl, " | INDIRECT_BUFFER words %08x %08x %08x", r.ib[d][0], r.ib[d][1], r.ib[d][2]);
                F4L("TAA census: apply %llu | %u dispatch packet%s%s\n", (unsigned long long)r.call, r.ndisp,
                    r.ndisp == 1u ? "" : "s", t);
                /* F4h: every wait and what SKIP makes of it on this frame's words */
                for (uint32_t k = 0; k < r.nwait && k < F4_TAA_MAX_WAIT; k++)
                {
                    const f4_taa_wait &q = r.wait[k];
                    F4L("TAA census: apply %llu | wait %u of %u at word %u: control %08x (function %s, %s, engine %s), "
                        "address %#llx, reference %08x, mask %08x, poll %u | for SKIP: %s | writer: %s at word %u, value "
                        "%08x\n",
                        (unsigned long long)r.call, k + 1u, r.nwait, q.at, q.ctl, k_f4pm_func[f4pm_wait_func(q.ctl)],
                        f4pm_wait_space(q.ctl) == 1u ? "memory" : f4pm_wait_space(q.ctl) == 0u ? "REGISTER" : "space ?",
                        f4pm_wait_engine(q.ctl) ? "PFP" : "ME", (unsigned long long)q.addr, q.ref, q.mask, q.poll,
                        k_f4q_name[q.why < 9u ? q.why : 2u], q.wr_op ? f4pm_op_name(q.wr_op) : "none", q.wr_at, q.wr_val);
                }
            }
        }
        /* F4r (P4): the dumps - three lines (the object in two), then the words that differ from the first dump */
        {
            static uint32_t r_seen = 0;
            static bool have_first = false;
            static f4r_dump D, F; /* this thread's alone: the one just read, the first one */
            const uint32_t s0 = __atomic_load_n(&g_f4r_seq, __ATOMIC_ACQUIRE);
            if (s0 != r_seen && !(s0 & 1u))
            {
                memcpy(&D, &g_f4r_dump, sizeof(D));
                __atomic_thread_fence(__ATOMIC_ACQUIRE);
                if (__atomic_load_n(&g_f4r_seq, __ATOMIC_ACQUIRE) == s0) /* else: written meanwhile, next second */
                {
                    r_seen = s0;
                    const uint32_t nsw = __atomic_load_n(&g_ul_render_switches, __ATOMIC_ACQUIRE),
                                   nsm = __atomic_load_n(&g_ul_same_resets, __ATOMIC_ACQUIRE),
                                   nrs = __atomic_load_n(&g_ul_resets_seen, __ATOMIC_ACQUIRE);
                    char tag[64];
                    if (!have_first)
                        snprintf(tag, sizeof(tag), "%s", nrs == 0u ? "launch" : "first (after resets)");
                    else
                        snprintf(tag, sizeof(tag), "reset %u", nrs);
                    F4L("F4r dump %s render %ux%u output %ux%u | apply %llu, phase %u of %u, resets seen %u (live render "
                        "switches %u, same-size %u), slot-10 calls inside resets %llu\n",
                        tag, D.lw, D.lh, D.ow, D.oh, (unsigned long long)D.call, D.cnt % (D.cyc ? D.cyc : 1u), D.cyc, nrs,
                        nsw, nsm, (unsigned long long)D.gen);
                    for (uint32_t h = 0; h < 2u; h++)
                    {
                        char t[600];
                        size_t tl = 0;
                        t[0] = 0;
                        for (uint32_t j = h * 56u; j < (h + 1u) * 56u; j++)
                            f4_cat(t, sizeof(t), &tl, " %08x", D.obj[j]);
                        F4L("F4r dump %s | obj+%#x:%s\n", tag, 0x40u + h * 56u * 4u, t);
                    }
                    {
                        char t[440];
                        size_t tl = 0;
                        t[0] = 0;
                        for (uint32_t j = 0; j < 22u; j++)
                            f4_cat(t, sizeof(t), &tl, " %016llx", (unsigned long long)D.in[j]);
                        F4L("F4r dump %s | in:%s\n", tag, t);
                    }
                    if (D.cb_ok)
                    {
                        char t[520];
                        size_t tl = 0;
                        t[0] = 0;
                        for (uint32_t j = 0; j < F4R_CB_WORDS; j++)
                            f4_cat(t, sizeof(t), &tl, " %08x", D.cb[j]);
                        F4L("F4r dump %s | taa cb @%#llx (DMA_DATA control %08x, %u bytes, %u in the range):%s\n", tag,
                            (unsigned long long)D.cb_src, D.cb_ctl, D.cb_bytes & 0x3ffffffu, D.ndma, t);
                    }
                    else
                        F4L("F4r dump %s | taa cb: not readable (%s; source %#llx, control %08x)\n", tag,
                            D.ndma == 0u ? "no DMA_DATA in the range, or no range walked" : "not an address in memory",
                            (unsigned long long)D.cb_src, D.cb_ctl);
                    if (!have_first)
                    {
                        memcpy(&F, &D, sizeof(F));
                        have_first = true;
                    }
                    else if (D.lw == F.lw && D.lh == F.lh && D.ow == F.ow && D.oh == F.oh)
                    {
                        char to[420], tc[300];
                        size_t ol = 0, cl = 0;
                        to[0] = tc[0] = 0;
                        uint32_t no = 0, nc = 0, ni = 0;
                        for (uint32_t j = 0; j < F4R_OBJ_WORDS; j++)
                            if (D.obj[j] != F.obj[j] && no++ < 40u)
                                f4_cat(to, sizeof(to), &ol, " +%#x", 0x40u + 4u * j);
                        for (uint32_t j = 0; j < 22u; j++)
                            ni += D.in[j] != F.in[j];
                        if (D.cb_ok && F.cb_ok)
                            for (uint32_t j = 0; j < F4R_CB_WORDS; j++)
                                if (D.cb[j] != F.cb[j] && nc++ < 40u)
                                    f4_cat(tc, sizeof(tc), &cl, " %u", j);
                        F4L("F4r diff %s vs the first dump (same render %ux%u, output %ux%u): obj words differ: %u%s%s ; in "
                            "words differ: %u of 22 ; cb words differ: %s%u%s%s\n",
                            tag, D.lw, D.lh, D.ow, D.oh, no, no ? " at" : "", to, ni, D.cb_ok && F.cb_ok ? "" : "(not both readable) ",
                            nc, nc ? " at" : "", tc);
                    }
                    else
                        F4L("F4r diff %s: render %ux%u output %ux%u, the first dump %ux%u -> %ux%u - not the same sizes, "
                            "no diff\n",
                            tag, D.lw, D.lh, D.ow, D.oh, F.lw, F.lh, F.ow, F.oh);
                }
            }
        }
        /* F4h: the first census frame's words, whole: hex, then every packet decoded (fsr4_f4_pm4.h) */
        {
            const uint32_t s0 = __atomic_load_n(&g_f4_dump.seq, __ATOMIC_ACQUIRE);
            if (s0 != dump_seen && !(s0 & 1u))
            {
                static uint32_t dw[F4_DUMP_WORDS]; /* this thread's alone */
                static f4_taa_rec dr;
                const uint32_t dn = g_f4_dump.n <= F4_DUMP_WORDS ? g_f4_dump.n : F4_DUMP_WORDS, dtotal = g_f4_dump.total;
                const uint64_t dcall = g_f4_dump.call;
                memcpy(dw, g_f4_dump.w, (size_t)dn * 4u);
                if (__atomic_load_n(&g_f4_dump.seq, __ATOMIC_ACQUIRE) == s0) /* else: written meanwhile, next second */
                {
                    dump_seen = s0;
                    F4L("TAA words: apply %llu | the game's upscaler recorded %u words; %u of them follow (hex, 8 a "
                        "line), then each packet\n",
                        (unsigned long long)dcall, dtotal, dn);
                    for (uint32_t i = 0; i < dn; i += 8u)
                    {
                        char t[160];
                        size_t tl = 0;
                        t[0] = 0;
                        for (uint32_t j = i; j < dn && j < i + 8u; j++)
                            f4_cat(t, sizeof(t), &tl, " %08x", dw[j]);
                        F4L("TAA words: %4u:%s\n", i, t);
                    }
                    f4_taa_walk(dw, dn, &dr); /* the waits' verdicts for the text (the same code SKIP runs) */
                    uint32_t i = 0, wk = 0;
                    while (i < dn)
                    {
                        const uint32_t h = dw[i];
                        const uint32_t size = ((h >> 30) == 2u || h == F4_NOP1) ? 1u : ((h >> 16) & 0x3fffu) + 2u;
                        if ((h >> 30) == 1u || size > dn - i)
                        {
                            F4L("TAA packet: word %u: %08x - not a packet this walk follows (or cut by the %u-word "
                                "limit): stopped\n",
                                i, h, F4_DUMP_WORDS);
                            break;
                        }
                        const f4_taa_wait *q = nullptr;
                        if ((h >> 30) == 3u && h != F4_NOP1 && ((h >> 8) & 0xffu) == 0x3cu)
                        {
                            if (wk < dr.nwait && wk < F4_TAA_MAX_WAIT && dr.wait[wk].at == i)
                                q = &dr.wait[wk];
                            wk++;
                        }
                        char t[700];
                        f4pm_packet_text(dw + i, size, i, q, t, sizeof(t));
                        F4L("TAA packet: %s\n", t);
                        i += size;
                    }
                    F4L("TAA words: apply %llu | for SKIP this frame: %s (%u dispatch packet%s, %u wait%s)\n",
                        (unsigned long long)dcall, k_f4w_name[dr.verdict < 6u ? dr.verdict : 1u], dr.ndisp,
                        dr.ndisp == 1u ? "" : "s", dr.nwait, dr.nwait == 1u ? "" : "s");
                }
            }
        }
        /* F4f, SKIP: the first frame it patched, and the first it refused with the reason - once each */
        if (!said_skip && __atomic_load_n(&g_f4c.skip_frames, __ATOMIC_ACQUIRE) != 0)
        {
            said_skip = true;
            F4L("Game TAA under FSR4 = SKIP: patching - on frames with our block the TAA's dispatch packets become NOPs "
                "of the same length (%llu packets on %llu frames so far); the output's alpha and the TAA's history are "
                "no longer refreshed by the game\n",
                (unsigned long long)g_f4c.skip_disp, (unsigned long long)g_f4c.skip_frames);
            /* F4h: what the first patched frame stood on - every wait it kept, and why */
            if (__atomic_load_n(&g_f4_skip_ok.set, __ATOMIC_ACQUIRE) != 0)
            {
                F4L("Game TAA under FSR4 = SKIP: first patched at apply %llu - %u words, %u dispatch packet(s) made "
                    "NOPs, %u wait(s) kept%s\n",
                    (unsigned long long)g_f4_skip_ok.call, g_f4_skip_ok.words, g_f4_skip_ok.ndisp, g_f4_skip_ok.nwait,
                    g_f4_skip_ok.nwait ? ":" : "");
                for (uint32_t k = 0; k < g_f4_skip_ok.nwait && k < F4_TAA_MAX_WAIT; k++)
                {
                    const f4_taa_wait &q = g_f4_skip_ok.wait[k];
                    F4L("Game TAA under FSR4 = SKIP: kept wait at word %u: memory %#llx, (value & %08x) %s %08x, engine "
                        "%s - satisfied by the %s at word %u of the same range, which stays and writes %08x there\n",
                        q.at, (unsigned long long)q.addr, q.mask, k_f4pm_func[f4pm_wait_func(q.ctl)], q.ref,
                        f4pm_wait_engine(q.ctl) ? "PFP" : "ME", f4pm_op_name(q.wr_op), q.wr_at, q.wr_val);
                }
            }
        }
        if (!said_skip_why && __atomic_load_n(&g_f4_skip_why.set, __ATOMIC_ACQUIRE) != 0)
        {
            said_skip_why = true;
            char t[400];
            size_t tl = 0;
            t[0] = 0;
            for (uint32_t f = 0; f < 12u; f++)
                if (g_f4_skip_why.flags & (1u << f))
                    f4_cat(t, sizeof(t), &tl, "%s%s", tl ? ", " : "", k_f4wf_name[f]);
            F4L("Game TAA under FSR4 = SKIP: NOT patched at apply %llu, the TAA ran (said once; counted in the 15 s TAA "
                "line) - %s | %u words, the first packet not on the list: header %08x (type %u, opcode %02x) at word "
                "%u | flagged: %s\n",
                (unsigned long long)g_f4_skip_why.call, k_f4w_name[g_f4_skip_why.verdict < 6u ? g_f4_skip_why.verdict : 1u],
                g_f4_skip_why.words, g_f4_skip_why.why_h, g_f4_skip_why.why_h >> 30, (g_f4_skip_why.why_h >> 8) & 0xffu,
                g_f4_skip_why.why_at, tl ? t : "nothing");
            for (uint32_t k = 0; k < g_f4_skip_why.nwait && k < 4u; k++) /* F4h: the waits, each with its verdict */
                F4L("Game TAA under FSR4 = SKIP: wait %u of %u at word %u: control %08x, address %#llx, reference %08x, "
                    "mask %08x - %s | writer: %s at word %u, value %08x\n",
                    k + 1u, g_f4_skip_why.nwait, g_f4_skip_why.wait[k].at, g_f4_skip_why.wait[k].ctl,
                    (unsigned long long)g_f4_skip_why.wait[k].addr, g_f4_skip_why.wait[k].ref, g_f4_skip_why.wait[k].mask,
                    k_f4q_name[g_f4_skip_why.wait[k].why < 9u ? g_f4_skip_why.wait[k].why : 2u],
                    g_f4_skip_why.wait[k].wr_op ? f4pm_op_name(g_f4_skip_why.wait[k].wr_op) : "none",
                    g_f4_skip_why.wait[k].wr_at, g_f4_skip_why.wait[k].wr_val);
        }
        /* the counters, every 15 s while FSR4 was ever picked (the log exists from then on) */
        if (++ticks % 15u != 0)
            continue;
        /* F4d: the window as it really was (15 sleeps of 1 s are longer than 15 s), whether the line is written or not */
        const uint64_t w_ticks = now - w_tsc;
        const uint64_t w_dc = calls - w_calls;
        const uint64_t flips = __atomic_load_n(&g_flips, __ATOMIC_RELAXED); /* the worker's: the game's flips taken */
        const uint64_t w_df = flips - w_flips;
        w_tsc = now;
        w_calls = calls;
        w_flips = flips;
        if (g_f4.base == 0 || g_label == nullptr)
            continue;
        /* GPU time of the last blocks: the two timestamps around each (10 ns ticks) */
        double ms_min = 1e30, ms_sum = 0.0;
        int ms_n = 0;
        /* F4f: the game's TAA - from the timestamp in front of the upscaler's commands to the block's head (taa), and
         * to the block's end (all); only a head that follows its TAA timestamp within 50 ms is the same frame's */
        double taa_min = 1e30, taa_sum = 0.0, all_sum = 0.0;
        int taa_n = 0;
        /* F4l: RCAS - from the stamp in front of it to the block's end; only a stamp between the block's two is this
         * block's (a slot's last RCAS stamp stays behind when its next block has none) */
        double rc_min = 1e30, rc_sum = 0.0, ch_sum = 0.0;
        int rc_n = 0;
        ps5vk_flush_cpu_cache((const void *)f4_ts(0, 0), F4_RING * 32u); /* + F4l's RCAS stamps */
        ps5vk_flush_cpu_cache((const void *)f4_marker(), 4);
        ps5vk_flush_cpu_cache((const void *)f4_fence(), 8);
        for (uint32_t i = 0; i < F4_RING; i++)
        {
            const uint64_t a = *f4_ts(i, 0), b = *f4_ts(i, 1);
            if (a != 0 && b > a && b - a < 100000000ull)
            {
                const double ms = (double)(b - a) / 100000.0;
                ms_min = ms < ms_min ? ms : ms_min;
                ms_sum += ms;
                ms_n++;
                const uint64_t m = *f4_ts_rcas(i);
                if (m > a && m < b)
                {
                    const double rm = (double)(b - m) / 100000.0;
                    rc_min = rm < rc_min ? rm : rc_min;
                    rc_sum += rm;
                    ch_sum += (double)(m - a) / 100000.0;
                    rc_n++;
                }
                const uint64_t t0 = *f4_ts_taa(i);
                if (t0 != 0 && a > t0 && a - t0 < 5000000ull)
                {
                    const double tm = (double)(a - t0) / 100000.0;
                    taa_min = tm < taa_min ? tm : taa_min;
                    taa_sum += tm;
                    all_sum += (double)(b - t0) / 100000.0;
                    taa_n++;
                }
            }
        }
        const uint64_t c1[6] = {calls, ins, g_f4c.notready, g_f4c.keymiss, g_f4c.noroom, g_f4c.resets};
        const int var = g_f4.var, phase = g_f4.phase;
        const uint32_t jbits[2] = {g_f4_jit[0], g_f4_jit[1]};
        float jlog[2];
        memcpy(jlog, jbits, 8);
        static const char *const pn[4] = {"none", "building", "ready", "draining"};
        char f4r_line[200]; /* F4r (P5): how dirty the pictures are, and the motion factor when it is a test */
        {
            const int mk = f4r_mvk_now();
            const int ml = snprintf(f4r_line, sizeof(f4r_line),
                                    " | live render switches %u (same-size resets %u), render at launch %ux%u",
                                    __atomic_load_n(&g_ul_render_switches, __ATOMIC_ACQUIRE),
                                    __atomic_load_n(&g_ul_same_resets, __ATOMIC_ACQUIRE), g_ul_boot_rw, g_ul_boot_rh);
            if (mk != 1000 && ml > 0 && (size_t)ml < sizeof(f4r_line))
                snprintf(f4r_line + ml, sizeof(f4r_line) - (size_t)ml, " | mv k %.3f", (double)mk / 1000.0);
        }
        F4L("15 s: chain %s (%s%s) render %ux%u output %ux%u | applies %llu, inserted %llu, skipped: not ready %llu, "
            "other images %llu, no room %llu | history resets %llu | totals: inserted %llu of %llu, not ready %llu, "
            "other images %llu, no room %llu, not in the buffer %llu, layout bad %llu | blocks built %llu, build "
            "fails %llu, images refused %llu, chain builds %llu | block %llu words, GPU %s%.2f ms min %.2f ms avg "
            "(%d blocks), TAA %.2f ms (%d) | marker %u of %llu, fence %u of %u | jitter in the UBO %+.4f %+.4f (%s)%s\n",
            var >= 0 ? f4_var_tab[var].name : "-", pn[phase & 3], g_f4.dead ? ", OFF for the session" : "", have ? K.lw : 0u,
            have ? K.lh : 0u, have ? K.ow : 0u, have ? K.oh : 0u, (unsigned long long)(c1[0] - c0[0]),
            (unsigned long long)(c1[1] - c0[1]), (unsigned long long)(c1[2] - c0[2]), (unsigned long long)(c1[3] - c0[3]),
            (unsigned long long)(c1[4] - c0[4]), (unsigned long long)(c1[5] - c0[5]), (unsigned long long)ins,
            (unsigned long long)calls, (unsigned long long)g_f4c.notready, (unsigned long long)g_f4c.keymiss,
            (unsigned long long)g_f4c.noroom, (unsigned long long)g_f4c.nocb, (unsigned long long)g_f4c.layout_bad,
            (unsigned long long)g_f4c.builds, (unsigned long long)g_f4c.build_fails, (unsigned long long)g_f4c.key_bad,
            (unsigned long long)g_f4c.rebuilds, (unsigned long long)g_f4c.words, ms_n ? "" : "(no timestamps) ",
            ms_n ? ms_min : 0.0, ms_n ? ms_sum / ms_n : 0.0, ms_n, taa_n ? taa_sum / taa_n : 0.0, taa_n,
            (unsigned)*f4_marker(),
            (unsigned long long)g_f4c.last_seq, (unsigned)*f4_fence(), g_f4.fence_val, (double)jlog[0], (double)jlog[1],
            k_f4_jitname[__atomic_load_n(&g_f4_jitmode, __ATOMIC_ACQUIRE) & 3], f4r_line);
        memcpy(c0, c1, sizeof(c0));
        {
            /* F4l: the sharpness, what reached the GPU and what RCAS costs there */
            static uint64_t w_rcas = 0, w_ins = 0;
            const uint64_t rb = __atomic_load_n(&g_f4c.rcas_blocks, __ATOMIC_ACQUIRE);
            const int now = f4_sharp_now();
            F4L("15 s sharpness: %s (s %.2f)%s%s | blocks with RCAS inserted %llu of %llu | RCAS on the GPU %s%.2f ms min "
                "%.2f ms avg (%d blocks: last chain kernel done -> block end) | chain without it %.2f ms avg\n",
                k_f4_sharp_name[now], (double)k_f4_sharp_s[now],
                __atomic_load_n(&g_f4_sharp_force, __ATOMIC_ACQUIRE) == 0 ? " forced OFF (comparison)" : "",
                g_f4.rcas_ok ? "" : " - RCAS not built", (unsigned long long)(rb - w_rcas),
                (unsigned long long)(ins - w_ins), rc_n ? "" : "(no stamps) ", rc_n ? rc_min : 0.0,
                rc_n ? rc_sum / rc_n : 0.0, rc_n, rc_n ? ch_sum / rc_n : 0.0);
            w_rcas = rb;
            w_ins = ins;
        }
        {
            /* F4u: the colour grade, what reached the GPU and what the last dispatch (RCAS and / or the grade) costs */
            static uint64_t w_col = 0, w_ins2 = 0;
            const uint64_t cb = __atomic_load_n(&g_f4c.color_blocks, __ATOMIC_ACQUIRE);
            const int now = f4_color_now();
            F4L("15 s color: %s (contrast %.2f, vibrance %.2f)%s%s | sharpness %s | blocks with the grade inserted %llu "
                "of %llu | last dispatch (RCAS and / or grade) on the GPU %s%.2f ms min %.2f ms avg (%d blocks) | UBO "
                "byte 100 = 0x%08x\n",
                k_f4_color_name[now], (double)k_f4_color_con[now], (double)k_f4_color_vib[now],
                __atomic_load_n(&g_f4_color_force, __ATOMIC_ACQUIRE) >= 0 ? " forced (comparison)" : "",
                __atomic_load_n(&g_f4_color_split, __ATOMIC_ACQUIRE) ? " split test" : "",
                k_f4_sharp_name[f4_sharp_now()], (unsigned long long)(cb - w_col), (unsigned long long)(ins - w_ins2),
                rc_n ? "" : "(no stamps) ", rc_n ? rc_min : 0.0, rc_n ? rc_sum / rc_n : 0.0, rc_n, f4_grade_word());
            w_col = cb;
            w_ins2 = ins;
        }
        /* F4f: the game's TAA in GPU time, a line of its own. Both timestamps are written when the GPU's pipe reaches
         * them: "TAA" is what ran between the upscaler's first command and the block's head; if the TAA's compute
         * were still running at the head (the block's opening barrier, after the head, waits for it), that part shows
         * in the block's own time instead - "start to block end" holds both whichever way, so that figure with the
         * TAA run and with it skipped is the whole gain. */
        {
            const uint64_t tt = __atomic_load_n(&g_f4c.taa_ts, __ATOMIC_RELAXED);
            F4L("15 s TAA: the game's TAA on the GPU %s%.2f ms min %.2f ms avg (%d blocks: upscaler start -> block "
                "head) | upscaler start -> block end %.2f ms avg | timestamps in front of the upscaler: %llu, %llu in "
                "all%s\n",
                taa_n ? "" : "(no pair) ", taa_n ? taa_min : 0.0, taa_n ? taa_sum / taa_n : 0.0, taa_n,
                taa_n ? all_sum / taa_n : 0.0, (unsigned long long)(tt - w_taa_ts), (unsigned long long)tt,
                __atomic_load_n(&g_f4_nots, __ATOMIC_ACQUIRE) ? " (timestamps are off: " F4_FLAG_NOTS ")" : "");
            w_taa_ts = tt;
            const uint64_t sk[3] = {__atomic_load_n(&g_f4c.skip_frames, __ATOMIC_RELAXED),
                                    __atomic_load_n(&g_f4c.skip_disp, __ATOMIC_RELAXED),
                                    __atomic_load_n(&g_f4c.skip_refused, __ATOMIC_RELAXED)};
            F4L("15 s TAA skip: Game TAA under FSR4 = %s | frames with the TAA's dispatches skipped %llu (%llu "
                "dispatch packets), frames with our block where the TAA still ran because its words did not pass the "
                "list %llu | in all: %llu frames, %llu packets, %llu not passed\n",
                __atomic_load_n(&g_f4_skiptaa, __ATOMIC_ACQUIRE) ? "SKIP (experimental)" : "RUN (the default)",
                (unsigned long long)(sk[0] - w_skip[0]), (unsigned long long)(sk[1] - w_skip[1]),
                (unsigned long long)(sk[2] - w_skip[2]), (unsigned long long)sk[0], (unsigned long long)sk[1],
                (unsigned long long)sk[2]);
            {
                /* F4q 6.5: the upscaler's shape over the window */
                static uint64_t w_sh[6] = {0, 0, 0, 0, 0, 0};
                const uint64_t sh[6] = {__atomic_load_n(&g_f4q_sh.known, __ATOMIC_RELAXED),
                                        __atomic_load_n(&g_f4q_sh.other, __ATOMIC_RELAXED),
                                        __atomic_load_n(&g_f4q_sh.held, __ATOMIC_RELAXED),
                                        __atomic_load_n(&g_f4q_sh.back_resets, __ATOMIC_RELAXED),
                                        __atomic_load_n(&g_flip_seq, __ATOMIC_RELAXED),
                                        __atomic_load_n(&g_f4c.calls, __ATOMIC_RELAXED)};
                const f4_key pk = g_f4_pub.key; /* the pair now running (a log only: a torn read shows as odd sizes) */
                F4L("15 s shape: known (2: %ux%u + %ux%u) on %llu frames | other on %llu (last %u dispatches, extra "
                    "%ux%u, first at apply %llu) | blocks held for the shape %llu, history resets on return %llu | SKIP "
                    "patched %llu | flips %llu, applies %llu%s%s\n",
                    (pk.lw + 7u) / 8u, (pk.lh + 7u) / 8u, (pk.ow + 7u) / 8u, (pk.oh + 7u) / 8u,
                    (unsigned long long)(sh[0] - w_sh[0]), (unsigned long long)(sh[1] - w_sh[1]),
                    (unsigned)g_f4q_sh.last_nd, (unsigned)g_f4q_sh.ex_w, (unsigned)g_f4q_sh.ex_h,
                    (unsigned long long)g_f4q_sh.first_other, (unsigned long long)(sh[2] - w_sh[2]),
                    (unsigned long long)(sh[3] - w_sh[3]), (unsigned long long)(sk[0] - w_skip[0]),
                    (unsigned long long)(sh[4] - w_sh[4]), (unsigned long long)(sh[5] - w_sh[5]),
                    __atomic_load_n(&g_f4q_focus_insert, __ATOMIC_ACQUIRE) ? " | TEST focus-insert" : "",
                    __atomic_load_n(&g_f4q_focus_fg, __ATOMIC_ACQUIRE) ? " | TEST focus-fg" : "");
                memcpy(w_sh, sh, sizeof(w_sh));
            }
            memcpy(w_skip, sk, sizeof(w_skip));
        }
        /* F4d: the real frame rate and what paces it. A line of its own (flog cuts at 1024 bytes). The limiter's
         * figures are the worker's plain globals, read here as write_counters reads them from the housekeeping thread;
         * a figure caught mid-change is one window's line at the most. */
        {
            const uint64_t per = __atomic_load_n(&g_period_ticks, __ATOMIC_RELAXED);
            const uint64_t vbl = __atomic_load_n(&g_vblank_ticks, __ATOMIC_RELAXED);
            const uint64_t hz = __atomic_load_n(&g_tsc_hz, __ATOMIC_RELAXED);
            const uint32_t gfps = __atomic_load_n(&g_game_fps, __ATOMIC_RELAXED);
            const int mode = g_ival[IT_MODE];
            const double w_s = hz ? (double)w_ticks / (double)hz : 0.0;
            const uint64_t gr = __atomic_load_n(&g_f4c.gpu_resets, __ATOMIC_RELAXED);
            F4L("15 s exposure: %s | history resets raised on the GPU (the exposure kernel's, read back 8 blocks "
                "later) %llu, %llu in all\n",
                __atomic_load_n(&g_f4_expmode, __ATOMIC_ACQUIRE) ? "STEP (a reset at each stop, as F4d)"
                                                                  : "SMOOTH (the default: no reset)",
                (unsigned long long)(gr - w_gpu_resets), (unsigned long long)gr);
            w_gpu_resets = gr;
            F4L("15 s pacing: real %.2f fps (%llu applies in %.2f s; %.2f by the game's %llu flips) | mode %s | game "
                "frame rate %u (0 = free) | limiter %.2f fps (%llu vblank%s a frame%s) | output %.2f Hz\n",
                w_s > 0.0 ? (double)w_dc / w_s : 0.0, (unsigned long long)w_dc, w_s,
                w_s > 0.0 ? (double)w_df / w_s : 0.0, (unsigned long long)w_df,
                mode < 0 || mode > MODE_OTHER                     ? "?"
                : !__atomic_load_n(&g_f4fg_on, __ATOMIC_ACQUIRE) ? MD_IT[IT_MODE].vals[mode]
                : g_f5_x3 && mode == MODE_40_120                 ? MD_F5_MODE_NAME        /* F5: the x3 layout's first slot */
                                                                 : MD_MODE_FG_NAMES[mode], /* F4i/F4j: MOTION runs */
                gfps,
                per ? (double)hz / (double)per : 0.0, (unsigned long long)(vbl ? (per + vbl / 2u) / vbl : 0u),
                vbl && (per + vbl / 2u) / vbl == 1u ? "" : "s", g_hold2 ? ", 30 held at 120 Hz" : "",
                vbl ? (double)hz / (double)vbl : 0.0);
            /* F4j: UNLOCK FG 120HZ - the real frame interval, the generated frame's phase and how the intervals fall
             * on the vblanks (the flip hook's counts), this window */
            static uint64_t w_hist[5] = {}, w_gen = 0, w_ronly = 0;
            uint64_t dh[5];
            for (int i = 0; i < 5; i++)
            {
                const uint64_t h = __atomic_load_n(&g_f4j_hist[i], __ATOMIC_RELAXED);
                dh[i] = h - w_hist[i];
                w_hist[i] = h;
            }
            const uint64_t gen = __atomic_load_n(&g_generated, __ATOMIC_RELAXED),
                           ronly = __atomic_load_n(&g_real_only, __ATOMIC_RELAXED);
            if (__atomic_load_n(&g_f4j_adapt, __ATOMIC_ACQUIRE))
            {
                const uint64_t ema = __atomic_load_n(&g_f4j_ema, __ATOMIC_RELAXED);
                F4L("F4j: unlock + FG: real interval %.2f ms = %.2f vblanks, t %.3f | real intervals of 2/3/4/5/6+ "
                    "vblanks: %llu/%llu/%llu/%llu/%llu | generated shown %llu, real only %llu\n",
                    hz ? (double)ema * 1000.0 / (double)hz : 0.0, vbl ? (double)ema / (double)vbl : 0.0, (double)g_f4j_t,
                    (unsigned long long)dh[0], (unsigned long long)dh[1], (unsigned long long)dh[2],
                    (unsigned long long)dh[3], (unsigned long long)dh[4], (unsigned long long)(gen - w_gen),
                    (unsigned long long)(ronly - w_ronly));
            }
            w_gen = gen;
            w_ronly = ronly;
        }
    }
    return nullptr;
}
