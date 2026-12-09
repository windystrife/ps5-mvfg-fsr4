/* Host test of the graphics settings probe's bytes (native/one/gfxprobe_build.h, F4z).
 *   bash native/one/tests/run_gfxprobe_test.sh */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "../gfxprobe_build.h"

static int fails = 0, checks = 0;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        checks++;                                                                                                      \
        if (!(c)) {                                                                                                    \
            fails++;                                                                                                   \
            printf("FAIL: " __VA_ARGS__);                                                                              \
            printf("\n");                                                                                              \
        }                                                                                                              \
    } while (0)

static uint32_t target(const uint8_t *c, uint32_t va, uint32_t at) { /* rel32 at c[at], next instruction at at + 4 */
    int32_t r;
    memcpy(&r, c + at, 4);
    return va + at + 4u + (uint32_t)r;
}

int main(void) {
    static const uint32_t vas[] = {GPB_PREF, 0x8f6bf20u, 0x8f69300u, 0x8f6bfd0u};
    for (int light = 0; light < 2; light++)
        for (size_t k = 0; k < sizeof(vas) / sizeof(vas[0]); k++) {
            const uint32_t va = vas[k];
            uint8_t c[GPB_LEN + 8];
            memset(c, 0xcc, sizeof(c));
            gpb_build(c, va, light);
            CHECK(c[GPB_LEN] == 0xcc, "piece longer than GPB_LEN");
            /* mov [rip+d], rbx -> the object word */
            CHECK(c[0] == 0x48 && c[1] == 0x89 && c[2] == 0x1d && target(c, va, 3) == GPB_SLOT_PTR, "store rbx");
            /* mov rax, [rip+d] / lea rax, [rax+1] / mov [rip+d], rax -> the counter word */
            CHECK(c[7] == 0x48 && c[8] == 0x8b && c[9] == 0x05 && target(c, va, 10) == GPB_SLOT_CNT, "load count");
            CHECK(c[14] == 0x48 && c[15] == 0x8d && c[16] == 0x40 && c[17] == 0x01, "lea rax, [rax+1]");
            CHECK(c[18] == 0x48 && c[19] == 0x89 && c[20] == 0x05 && target(c, va, 21) == GPB_SLOT_CNT, "store count");
            /* the game's read, or lightgfx's xor */
            CHECK(memcmp(c + 25, light ? GPB_SITE_LIGHT : GPB_SITE_ORIG, 6) == 0, "the site's instruction");
            /* jmp back to the next instruction */
            CHECK(c[31] == 0xe9 && target(c, va, 32) == GPB_RET, "jmp back to %#x", target(c, va, 32));
            /* nothing loads from the code area (execute-only): the only rip-relative memory operands are the two
             * bss words */
            CHECK(GPB_SLOT_PTR >= 0xe7c7000u && GPB_SLOT_CNT == GPB_SLOT_PTR + 8u, "slots in the image's bss");
            uint8_t h[6];
            gpb_hook(h, va);
            CHECK(h[0] == 0xe9 && h[5] == 0x90 && target(h, GPB_SITE, 1) == va, "hook jumps to the piece");
        }
    CHECK(GPB_RET == 0x3f741bfu, "the next instruction after the 6-byte read");
    printf("gfxprobe_test: %s (%d checks)\n", fails ? "FAIL" : "PASS", checks);
    return fails != 0;
}
