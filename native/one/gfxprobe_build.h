/* gfxprobe_build.h - the graphics settings probe's bytes (F4z, THIET-KE-F4Z-GFXTAB-STATBAR.md 11.1; switch
 * /data/ps5-fg-patch-gfxprobe, next launch). Pure bytes, no process access: the host test builds them too.
 *
 * The renderer's function around eboot 0x3f741b9 reads the graphics settings through rbx and copies them to its own
 * globals (the three reads lightgfx replaces: [rbx+0xc64] DirectionalShadowQuality, [rbx+0xda8]
 * VolumetricsRaymarchQuality, [rbx+0xda4] VolumetricsLightingQuality - the offsets of gfxrows.json). The probe takes
 * the 6 bytes of the second read (mov eax, [rbx+0xda8]) for a jump to 36 bytes in the code padding that store rbx and
 * count the calls in two free 8-byte words of the image's bss, run the read, and jump back. Nothing is read from the
 * code area (a console runs it execute-only); rax is dead (the read writes eax next), no instruction of ours touches
 * the flags. The module (native/m3b3/gfxset.inc) reads the two words and the settings object, and writes nothing.
 *
 * With lightgfx on (its line at the same 6 bytes: xor eax, eax + 4 nops, written first) the piece ends with those
 * bytes instead of the read: the same result as lightgfx alone. */
#pragma once
#include <stdint.h>
#include <string.h>

#define GPB_SITE 0x3f741b9u          /* eboot: mov eax, [rbx+0xda8] (XML 0x043741b9, lightgfx's second line) */
#define GPB_RET (GPB_SITE + 6u)      /* the next instruction */
#define GPB_SLOT_PTR 0xe7c7f10u      /* bss: the settings object (rbx) - free: the Weather fix keeps 0xe7c7f00..07, */
#define GPB_SLOT_CNT 0xe7c7f18u      /* the calls - VI-Patch's view word is 0xe7c7f80, the world-wait counter 0xe7c7ff8 */
#define GPB_LEN 36u
#define GPB_PREF 0x8f6bb20u          /* its usual place: after the Graphics tab's usual place (0x8f6b9c0 + 303) + margin */

static const uint8_t GPB_SITE_ORIG[6] = {0x8b, 0x83, 0xa8, 0x0d, 0x00, 0x00};  /* mov eax, [rbx+0xda8] */
static const uint8_t GPB_SITE_LIGHT[6] = {0x31, 0xc0, 0x90, 0x90, 0x90, 0x90}; /* lightgfx: xor eax, eax */

static inline void gpb_rel(uint8_t *p, uint32_t next_insn, uint32_t to) {
    const int32_t r = (int32_t)(to - next_insn);
    memcpy(p, &r, 4);
}

/* the piece at eboot va; light: the site holds lightgfx's bytes */
static inline void gpb_build(uint8_t *c, uint32_t va, int light) {
    uint32_t o = 0;
    c[o++] = 0x48, c[o++] = 0x89, c[o++] = 0x1d; /* mov [rip + SLOT_PTR], rbx */
    gpb_rel(c + o, va + o + 4u, GPB_SLOT_PTR), o += 4u;
    c[o++] = 0x48, c[o++] = 0x8b, c[o++] = 0x05; /* mov rax, [rip + SLOT_CNT] */
    gpb_rel(c + o, va + o + 4u, GPB_SLOT_CNT), o += 4u;
    c[o++] = 0x48, c[o++] = 0x8d, c[o++] = 0x40, c[o++] = 0x01; /* lea rax, [rax + 1] (no flags) */
    c[o++] = 0x48, c[o++] = 0x89, c[o++] = 0x05; /* mov [rip + SLOT_CNT], rax */
    gpb_rel(c + o, va + o + 4u, GPB_SLOT_CNT), o += 4u;
    memcpy(c + o, light ? GPB_SITE_LIGHT : GPB_SITE_ORIG, 6), o += 6u; /* the game's read (or lightgfx's) */
    c[o++] = 0xe9; /* jmp back */
    gpb_rel(c + o, va + o + 4u, GPB_RET), o += 4u;
}

/* the site's 6 bytes: jmp to the piece, nop */
static inline void gpb_hook(uint8_t *h, uint32_t va) {
    h[0] = 0xe9;
    gpb_rel(h + 1, GPB_SITE + 5u, va);
    h[5] = 0x90;
}
