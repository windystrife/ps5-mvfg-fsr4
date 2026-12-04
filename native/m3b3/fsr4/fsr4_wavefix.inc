/* fsr4_wavefix.inc - the PS5 compute wave-ID fix, in every module build (FSR4 fork; proven by F1c, 2026-12-04).
 *
 * The vendored compiler (libpsbc, driver/prebuilt) reads a compute wave's index in its workgroup from TG_SIZE bits
 * 20-24 (s_bfe_u32 sN, sN, 0x50014: GFX10.3's field). On the PS5 those bits are 0 for every wave, so
 * gl_SubgroupID is 0 on every wave and gl_LocalInvocationIndex (lane + 32 x wave ID) repeats the first wave's 32
 * indices in the second: F1b found the head kernel's LDS colour tile half unfilled. PS5_Vulkan's
 * docs/HARDWARE_FINDINGS.md (2026-09-27) measured that bits 6-11 (Mesa's GFX6-10 field, the ordered wave ID, valid
 * while ordered append is off, as this driver dispatches) are right; F1c then matched lavapipe (0 % off).
 *
 * build-lsfg.sh renames the ps5vk_flush_cpu_cache calls of ps5vk_compute.o alone to fsr4_code_flush (G6_WAVEFIX,
 * on by default). The first of them comes right after the driver copied a compute pipeline's machine code into
 * its mapping, so the literal is patched before the flush; the other flushes 12 bytes of indirect dispatch
 * parameters, which the size and alignment tests leave alone. Every patched pipeline is a line in WF_LOG. */

#ifndef WF_LOG
#define WF_LOG "/data/ps5-framegen-logs/ps5-wavefix.txt"
#endif
extern "C" void ps5vk_flush_cpu_cache(const void *address, size_t bytes);
static volatile uint32_t g_wf_sites = 0, g_wf_codes = 0, g_wf_left = 0, g_wf_seen = 0;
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
        g_wf_seen++;
        g_wf_sites += fixed;
        g_wf_codes += fixed != 0;
        g_wf_left += left;
        if (fixed || left)
            flog(WF_LOG, "wave-id fix: code %p (%zu bytes): %u x s_bfe 0x50014 -> 0x60006%s\n", address, bytes, fixed,
                 left ? ", other 0x50014 words LEFT" : "");
    }
    ps5vk_flush_cpu_cache(address, bytes);
}
