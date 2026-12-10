/* ssk_build.h - F4z3: the preset key's safety net (ps5-fsr4-lite THIET-KE-F4Z3-FULL-GFX.md v2, 1.4). Pure bytes, no
 * process access: the host test builds and runs them too (native/one/tests/ssk_test.c).
 *
 * Only with the test switch /data/ps5-fg-test-preset-key-x: the start-up's `mov esi, 0xcafed00d` (0x3f72d02) asks the
 * preset file for the Series X key 0xbeefbabe instead. The loader 0x3f72db0(rdi = manager, esi = key, rdx = block)
 * returns al = 1 when the key is in the file (the node applied to the block), al = 0 when not (the block untouched);
 * the boot function ignores al, and no instruction runs between its `ret` and the Series S site 0x3f72d1d. So the site
 * calls this piece first: on a hit it notes KEYHIT = 1 and goes on to the Series S piece; on a miss it puts the base
 * key back in the block, loads the base preset as the game itself would, notes KEYHIT = 2 and goes on. rbx (the
 * manager) and r12 (the block) are callee-saved; every other register is dead at this call boundary (0x3f71360 takes
 * no arguments). `push rax` keeps the stack 16-aligned for the loader's call. */
#pragma once
#include <stdint.h>
#include <string.h>

#define SSK_LEN 51u
#define SSK_LOAD 0x3f72db0u   /* the preset loader */
#define SSK_KEYHIT 0xe7c7bf0u /* u32: 0 = not run, 1 = the key was found, 2 = not found, the base preset loaded again */
#define SSK_PREF 0x8f6bc40u   /* its usual place: after the Series S piece's (0x8f6bb80 + 181) */

static const uint8_t SSK_CODE[SSK_LEN] = {
    0x84, 0xc0,                                     /* +00 test al, al */
    0x75, 0x23,                                     /* +02 jne hit */
    0x50,                                           /* +04 push rax */
    0x48, 0x89, 0xdf,                               /* +05 mov rdi, rbx (the manager) */
    0xbe, 0x0d, 0xd0, 0xfe, 0xca,                   /* +08 mov esi, 0xcafed00d */
    0x4c, 0x89, 0xe2,                               /* +0d mov rdx, r12 (the block) */
    0x41, 0x89, 0xb4, 0x24, 0x98, 0x06, 0x00, 0x00, /* +10 mov [r12+0x698], esi (the base key back in the block) */
    0xe8, 0, 0, 0, 0,                               /* +18 call 0x3f72db0 */
    0x58,                                           /* +1d pop rax */
    0xc6, 0x05, 0, 0, 0, 0, 0x02,                   /* +1e mov byte [rip+KEYHIT], 2 */
    0xeb, 0x07,                                     /* +25 jmp go */
    0xc6, 0x05, 0, 0, 0, 0, 0x01,                   /* +27 hit: mov byte [rip+KEYHIT], 1 */
    0xe9, 0, 0, 0, 0,                               /* +2e go: jmp <the Series S piece> */
};
/* the rel32s: where, and where the instruction ends (two have an imm8 after the rel32: rel = to - (va + at + 5)) */
enum { SSK_REL_LOAD = 0x19, SSK_REL_MISS = 0x20, SSK_REL_HIT = 0x29, SSK_REL_GO = 0x2f };

static inline void ssk_rel_end(uint8_t *c, uint32_t va, uint32_t at, uint32_t end, uint32_t to) {
    const int32_t r = (int32_t)(to - (va + end));
    memcpy(c + at, &r, 4);
}
/* a rel32 followed by an imm8 */
static inline void ssk_rel8(uint8_t *c, uint32_t va, uint32_t at, uint32_t to) {
    ssk_rel_end(c, va, at, at + 5u, to);
}

/* the piece at `va` with its loader, KEYHIT word and go-on target at the given addresses (the host test runs it in its
 * own memory) */
static inline void ssk_build_at(uint8_t *c, uint32_t va, uint32_t load_va, uint32_t keyhit_va, uint32_t go_va) {
    memcpy(c, SSK_CODE, SSK_LEN);
    ssk_rel_end(c, va, SSK_REL_LOAD, SSK_REL_LOAD + 4u, load_va);
    ssk_rel8(c, va, SSK_REL_MISS, keyhit_va);
    ssk_rel8(c, va, SSK_REL_HIT, keyhit_va);
    ssk_rel_end(c, va, SSK_REL_GO, SSK_REL_GO + 4u, go_va);
}
static inline void ssk_build(uint8_t *c, uint32_t va, uint32_t go_va) {
    ssk_build_at(c, va, SSK_LOAD, SSK_KEYHIT, go_va);
}
/* the go-on target of an SSK at eboot `va` (its own jmp) */
static inline uint32_t ssk_go_target(const uint8_t *c, uint32_t va) {
    int32_t r;
    memcpy(&r, c + SSK_REL_GO, 4);
    return (uint32_t)((int64_t)va + SSK_REL_GO + 4 + r);
}
/* is c (SSK_LEN bytes read at `va`) our piece? Rebuilt there with the target it names itself */
static inline int ssk_is_ours(const uint8_t *c, uint32_t va) {
    uint8_t want[SSK_LEN];
    ssk_build(want, va, ssk_go_target(c, va));
    return memcmp(want, c, SSK_LEN) == 0;
}

/* its word, checked like the Series S words (seriess_build.h ss_words_hit_rng) */
static const uint32_t SSK_RNG[1][2] = {{SSK_KEYHIT, SSK_KEYHIT + 4u}};
