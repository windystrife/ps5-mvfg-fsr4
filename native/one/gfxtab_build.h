/* gfxtab_build.h (included by cave.inc and gfxtab.inc; host-tested by tests/gfxtab_test.c) - the bytes of the game's
 * own Graphics settings page as the first tab of its Settings menu (V0.10 TEST 5V; /data/ps5-fg-patch-gfxtab =
 * the in-game menu's Upscaling > Graphics menu: ON, next launch). Pure: no game process here, gfxtab.inc writes them.
 *
 * THE PAGE. The game's settings code holds a whole Graphics page: a row for each member of its graphics settings (FSR
 * quality, sun and local shadow quality, global illumination, lighting, reflections, volumetrics, water, textures,
 * TAA, tessellation, a frame-rate target) and of its advanced graphics settings (ray-traced shadows, LOD scale,
 * motion blur, hair, terrain, trees and more), each tagged with the page "Graphics". A console never shows it: the
 * function that builds the Settings menu (eboot 0x51d1d60) adds its tabs one after the other from fixed code - Controls,
 * Inputs, Gameplay, Display, UI, Camera, Audio and, signed in, Account - and no tab names that page.
 *
 * THE TAB. Each tab is one block of that function: the list's count (the new tab's index), a 0x40-byte object (0x6b700,
 * set up by 0xab31a0, two vtables), a 16-byte descriptor at +0x28 - page, id, title label, pane kind - whether it is
 * the selected one at +0x38, and the list's add (0x21c6600). The Account tab's block is 0x51d2482..0x51d2513. Its
 * bytes, checked against the running game, are copied into the code padding with their five rip-relative operands
 * pointed back at the same functions and vtables and with a descriptor of ours: {Graphics, "graphics", our title, the
 * list pane the other tabs use}. The copy is called from right before the first tab's block (0x51d2055, "cmp qword
 * [r14 + 0xdd0], 0", 8 bytes, replaced by the call and done again at the copy's end: the "je" after it reads its
 * flags): the list is empty and r13 / [rbp - 0x58] are set by then, so the Graphics tab is the FIRST one, before
 * Control scheme (owner, 2026-12-09), and the one a fresh Settings menu opens on. rbx, r12 and r15, which every tab
 * block uses freely and rbx holds a value there, are saved around the copy; the call's return address and those three
 * keep the stack aligned for the calls inside. VI-Patch's own tab hooks the first block itself (0x51d207e), another
 * site: both can be on, ours then comes before theirs.
 *
 * NOTHING IN THE COPY IS READ. A console runs the game's code area execute-only: a load from it is a fatal
 * SYSTEM_XO_VIOLATION. TEST 5V's first build kept the descriptor behind the copy and loaded it as the block does - the
 * game closed the moment its Settings menu was built (owner, 2026-12-08; klog: the fault address was the descriptor,
 * rip the load). So the block's load (+0x3e, 8 bytes) is left out and its store (+0x7f, 7 bytes) is replaced by two
 * 64-bit immediates through rax, which the block is done with by then; no flags change, so the "sete" after it still
 * answers the block's "cmp".
 *
 * THE TEXT. The console's text files hold none of the page's labels: the tab and its rows came up without names (owner,
 * 2026-12-09: "the menu is there but the text is missing"). The game looks every label up through one function
 * (0x1f6b340: esi = the label's hash; back in rax, 0 or a TEXT OBJECT - 16 bytes, {the text class's method table
 * 0xa3b7d20, the text's address} - and the caller asks the object for its text through the table's third entry
 * (0x8bcdbe0: [out + 0x18] = [object + 8]). TEST 5V's second build returned the text itself: the game read "Graphics"
 * as a method table and closed when its Settings menu opened (klog 2026-12-09: rcx = the text's 8 letters). So our
 * table holds real objects of that class. The lookup's first 8 bytes become a jump to a few instructions of ours that
 * walk the table - a count, the hashes, one object for each, the texts - and return the object, or do the 8 bytes and
 * go on in the game's function for every label that is not ours. The table is data, so it cannot sit in the code area:
 * it goes into the zero padding after the game's read-only data (0x9ec8ec0..0x9ecc000, readable, never written by the
 * game: nothing frees or changes what the lookup returns). Its two addresses per object are the running game's, so it
 * is built once its place is known, and only if the class's method table is where this build has it. The texts are
 * gfxtext.h: the tab's title, the section names and, for each row that has a title label, the game's own name for the
 * setting, spaced, with a note naming the setting and its default. VI-Patch's "Unlock hidden settings" hooks the same
 * function for its own labels: with it on, ours is left alone and the tab has no names.
 *
 * THE ROWS WITHOUT A TITLE. Seven of the page's settings have no title label in the game's definitions (texture
 * streaming quality, the lens flares' resolution divider, the two ped texture qualities, sharpen, the water
 * reflection's two sizes): the game asks for no label, so no text can name them (owner, 2026-12-09: "some text is
 * still missing"). A row's title is fetched in two places (0x52c9f71 fills the row's item, 0x52f0b82 sets a title on
 * screen), both the same 20 bytes: "is there an attribute object (rdi); if so ask it for the title attribute; is there
 * one", then a "je" that skips the title. rax still holds the member's data there (its record - 0x18, what the member
 * object points at: [it] = the attribute object), so the 20 bytes become a call to a few instructions of ours that do
 * the same and, with no title, look the member's data up in a short list ({its address less the list's, a label of
 * ours}) and hand back that entry as the attribute - the "je" after the call reads the same flags. Every other
 * setting of the game gets what it got.
 *
 * Found by the shadow work's static reading of the eboot (2026-12-08); the rows and ranges agree with what HSgod's
 * unlocker (issue #20) and VI-Patch measured for the same settings. */
#pragma once
#include <stdint.h>
#include <string.h>

#include "gfxtext.h"

#define GT_BLOCK 0x51d2482u /* the Account tab's block */
#define GT_BLOCK_LEN 0x91u
#define GT_SITE 0x51d2055u /* right before the first tab's block */
#define GT_SITE_LEN 8u
static const uint8_t GT_SITE_ORIG[GT_SITE_LEN] = {0x49, 0x83, 0xbe, 0xd0, 0x0d, 0x00, 0x00, 0x00}; /* cmp qword [r14 + 0xdd0], 0 */
/* the block as 01.002.001 has it (its operands included: the same build, the same targets) */
static const uint8_t GT_BLOCK_ORIG[GT_BLOCK_LEN] = {
    0x49, 0x8b, 0x45, 0x00,                               /* mov rax, [r13]         the tab list */
    0x4c, 0x89, 0xef,                                     /* mov rdi, r13 */
    0xff, 0x90, 0x80, 0x00, 0x00, 0x00,                   /* call [rax + 0x80]      its count */
    0x48, 0x8b, 0x4d, 0xa8,                               /* mov rcx, [rbp - 0x58] */
    0xbf, 0x40, 0x00, 0x00, 0x00,                         /* mov edi, 0x40 */
    0x41, 0x89, 0xc7,                                     /* mov r15d, eax */
    0x8b, 0x19,                                           /* mov ebx, [rcx]         the tab to select */
    0xe8, 0x5e, 0x92, 0xe9, 0xfa,                         /* call 0x6b700           (+0x1c) */
    0x48, 0x85, 0xc0,                                     /* test rax, rax */
    0x74, 0x6c,                                           /* je the block's end */
    0x48, 0x89, 0xc7,                                     /* mov rdi, rax */
    0xc5, 0xf8, 0x57, 0xc0,                               /* vxorps xmm0, xmm0, xmm0 */
    0x31, 0xc9,                                           /* xor ecx, ecx */
    0xc5, 0xf8, 0x11, 0x00,                               /* vmovups [rax], xmm0 */
    0x48, 0x89, 0x48, 0x10,                               /* mov [rax + 0x10], rcx */
    0x49, 0x89, 0xc4,                                     /* mov r12, rax */
    0xe8, 0xe0, 0x0c, 0x8e, 0xfb,                         /* call 0xab31a0          (+0x3a) */
    0xc5, 0xf8, 0x10, 0x05, 0xb8, 0xf3, 0x8d, 0x04,       /* vmovups xmm0, [0x9ab1880]  the descriptor (+0x42) */
    0xb8, 0x00, 0x00, 0x00, 0x00,                         /* mov eax, 0 */
    0x44, 0x39, 0xfb,                                     /* cmp ebx, r15d */
    0x4c, 0x89, 0xef,                                     /* mov rdi, r13 */
    0x4c, 0x89, 0xe6,                                     /* mov rsi, r12 */
    0x49, 0x89, 0x44, 0x24, 0x18,                         /* mov [r12 + 0x18], rax */
    0x48, 0x8d, 0x05, 0xde, 0xb3, 0xf0, 0x04,             /* lea rax, [0xa0dd8c0]   (+0x5c) */
    0x41, 0xc7, 0x44, 0x24, 0x20, 0x00, 0x00, 0x00, 0x00, /* mov dword [r12 + 0x20], 0 */
    0x41, 0xc6, 0x44, 0x24, 0x24, 0x00,                   /* mov byte [r12 + 0x24], 0 */
    0x49, 0x89, 0x04, 0x24,                               /* mov [r12], rax */
    0x48, 0x8d, 0x05, 0x04, 0xaa, 0xef, 0x04,             /* lea rax, [0xa0ccf00]   (+0x76) */
    0x49, 0x89, 0x44, 0x24, 0x10,                         /* mov [r12 + 0x10], rax */
    0xc4, 0xc1, 0x78, 0x11, 0x44, 0x24, 0x28,             /* vmovups [r12 + 0x28], xmm0 */
    0x41, 0x0f, 0x94, 0x44, 0x24, 0x38,                   /* sete [r12 + 0x38] */
    0xe8, 0xed, 0x40, 0xff, 0xfc,                         /* call 0x21c6600         (+0x8d) */
};
/* the block's rip-relative operands that the copy keeps: where the 4 bytes are in the block, and what they must keep
 * reaching (the descriptor's load at +0x42 is not copied) */
static const struct {
    uint8_t off;
    uint32_t target;
} GT_REL[5] = {{0x1c, 0x6b700u}, {0x3a, 0xab31a0u}, {0x5c, 0xa0dd8c0u}, {0x76, 0xa0ccf00u}, {0x8d, 0x21c6600u}};
#define GT_LOAD 0x3eu      /* vmovups xmm0, [the descriptor] */
#define GT_LOAD_END 0x46u
#define GT_STORE 0x7fu     /* vmovups [r12 + 0x28], xmm0 */
#define GT_STORE_END 0x86u
#define GT_IMM 30u         /* mov rax, imm64; mov [r12 + 0x28], rax; mov rax, imm64; mov [r12 + 0x30], rax */
#define GT_JE 0x23u        /* the block's "je" to its end: 74 6c */
#define GT_HEAD 5u         /* push rbx; push r12; push r15 */
#define GT_TAIL (5u + GT_SITE_LEN + 1u) /* pop r15; pop r12; pop rbx; the site's cmp; ret */
#define GT_BODY (GT_BLOCK_LEN - (GT_LOAD_END - GT_LOAD) - (GT_STORE_END - GT_STORE) + GT_IMM)
#define GT_TAB_LEN (GT_HEAD + GT_BODY + GT_TAIL)
_Static_assert(GT_BODY - (GT_JE + 2u) <= 127u, "the copy's je does not reach its end");

/* the text lookup's jump and our instructions for it */
#define GX_SITE 0x1f6b340u
#define GX_SITE_LEN 8u
static const uint8_t GX_SITE_ORIG[GX_SITE_LEN] = {0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56}; /* push rbp; mov rbp, rsp; push r15; push r14 */
#define GX_CODE_LEN 53u
/* the game's text class: its method table, and the two entries a check reads (the first, and the one that gives the
 * text) */
#define GX_VT 0xa3b7d20u
#define GX_VT_FIRST 0x8bcdba0u
#define GX_VT_TEXT 0x8bcdbe0u
/* the table: +0 the count, +8 the hashes, then (8-aligned) one 16-byte object for each, then the texts */
#define GX_OBJ_OFF(n) ((8u + 4u * (uint32_t)(n) + 7u) & ~7u)
/* the text's place: the zero padding after the game's read-only data (its segment ends at 0x9ec8ec0, the next starts at
 * 0x9ecc000) */
#define GX_LO 0x9ec8f00u
#define GX_HI 0x9ecc000u
#define GX_MARGIN 32u
#define GX_ALIGN 0x40u
#define GX_DATA_MAX 8192u

/* the title fallback: its two sites, and our instructions for them */
#define GQ_SITES 2
#define GQ_SITE_LEN 20u
static const uint32_t GQ_SITE[GQ_SITES] = {0x52c9f71u, 0x52f0b82u};
/* test rdi, rdi; je +..; mov esi, [the title attribute's id]; mov rax, [rdi]; call [rax + 8]; test rax, rax */
static const uint8_t GQ_SITE_ORIG[GQ_SITES][GQ_SITE_LEN] = {
    {0x48, 0x85, 0xff, 0x74, 0x16, 0x8b, 0x35, 0x04, 0xf4, 0x4c, 0x09, 0x48, 0x8b, 0x07, 0xff, 0x50, 0x08, 0x48, 0x85, 0xc0},
    {0x48, 0x85, 0xff, 0x74, 0x23, 0x8b, 0x35, 0xf3, 0x87, 0x4a, 0x09, 0x48, 0x8b, 0x07, 0xff, 0x50, 0x08, 0x48, 0x85, 0xc0},
};
#define GQ_ATTR 0xe799380u /* where the game keeps the title attribute's id */
#define GQ_CODE_LEN 71u
/* the list: +0 the count, +8 one 16-byte entry for each - {the member's data less the list's address (64 bits), the
 * label, 0}; an entry's last 8 bytes are what a title attribute is: {label, 0} */
#define GQ_DATA_LEN (8u + 16u * (uint32_t)GX_NTITLE)

/* one piece of the code padding: the tab's copy, the text lookup's instructions, the title fallback's (cave.inc
 * places it) */
#define GT_LEN (GT_TAB_LEN + GX_CODE_LEN + GQ_CODE_LEN)
#define GT_PREF 0x8f6b9c0u

/* a test's descriptor (gfxtab.inc reads /data/ps5-fg-gfxtab-desc.txt): page, id, title, pane; 0 keeps ours */
static uint32_t g_gt_test[4];

/* where a byte of the block is in the copy's body (for the bytes that are copied) */
static uint32_t gt_at(uint32_t off) {
    return off < GT_LOAD    ? off
           : off < GT_STORE ? off - (GT_LOAD_END - GT_LOAD)
                            : off - (GT_LOAD_END - GT_LOAD) - (GT_STORE_END - GT_STORE) + GT_IMM;
}

/* the tab's copy for the place `at` (an eboot address, like GT_BLOCK): GT_TAB_LEN bytes of code */
static void gt_build(uint8_t *b, uint32_t at) {
    uint32_t desc[4] = {0x7a62ca2du /* the page: Graphics */, 0xbc098ed9u /* the tab's id: "graphics" */,
                        GX_TAB_TITLE /* our label */, 0xe4df46d5u /* the list pane, as Inputs .. Audio */};
    for (int i = 0; i < 4; i++)
        if (g_gt_test[i])
            desc[i] = g_gt_test[i];
    const uint8_t head[GT_HEAD] = {0x53, 0x41, 0x54, 0x41, 0x57};
    memcpy(b, head, GT_HEAD);
    uint8_t *body = b + GT_HEAD;
    memcpy(body, GT_BLOCK_ORIG, GT_LOAD);
    memcpy(body + gt_at(GT_LOAD_END), GT_BLOCK_ORIG + GT_LOAD_END, GT_STORE - GT_LOAD_END);
    uint8_t *im = body + gt_at(GT_LOAD_END) + (GT_STORE - GT_LOAD_END);
    for (int h = 0; h < 2; h++) { /* the descriptor's two halves, to [r12 + 0x28] and [r12 + 0x30] */
        const uint8_t mov[2] = {0x48, 0xb8}, st[5] = {0x49, 0x89, 0x44, 0x24, (uint8_t)(0x28 + 8 * h)};
        memcpy(im, mov, 2), memcpy(im + 2, &desc[2 * h], 8), memcpy(im + 10, st, 5);
        im += 15;
    }
    memcpy(body + gt_at(GT_STORE_END), GT_BLOCK_ORIG + GT_STORE_END, GT_BLOCK_LEN - GT_STORE_END);
    body[GT_JE + 1] = (uint8_t)(GT_BODY - (GT_JE + 2u)); /* to the pops, as the block's lands on what follows it */
    for (int i = 0; i < 5; i++) { /* each operand is relative to the end of its 4 bytes */
        const uint32_t p = GT_HEAD + gt_at(GT_REL[i].off);
        const int32_t d = (int32_t)(GT_REL[i].target - (at + p + 4u));
        memcpy(b + p, &d, 4);
    }
    uint8_t *t = b + GT_HEAD + GT_BODY;
    const uint8_t pops[5] = {0x41, 0x5f, 0x41, 0x5c, 0x5b};
    memcpy(t, pops, 5), memcpy(t + 5, GT_SITE_ORIG, GT_SITE_LEN), t[5 + GT_SITE_LEN] = 0xc3;
}

/* the call that replaces the site: call the copy at `at`; a three-byte nop */
static void gt_hook(uint8_t *h, uint32_t at) {
    const uint8_t hook[GT_SITE_LEN] = {0xe8, 0, 0, 0, 0, 0x0f, 0x1f, 0x00};
    memcpy(h, hook, GT_SITE_LEN);
    const int32_t d = (int32_t)(at - (GT_SITE + 5u));
    memcpy(h + 1, &d, 4);
}

/* the text lookup's instructions for the place `at`, with the table at `table` (both eboot addresses): GX_CODE_LEN
 * bytes. In: esi = the label. r10, r11 and rax are free at a function's entry. */
static void gx_code_build(uint8_t *b, uint32_t at, uint32_t table) {
    static const uint8_t code[GX_CODE_LEN] = {
        0x4c, 0x8d, 0x15, 0,    0,    0,    0,          /*  0 lea r10, [the table] */
        0x45, 0x8b, 0x1a,                               /*  7 mov r11d, [r10]              how many */
        0x31, 0xc0,                                     /* 10 xor eax, eax                 which one */
        0x44, 0x39, 0xd8,                               /* 12 cmp eax, r11d */
        0x73, 0x17,                                     /* 15 jae 40                       not ours */
        0x41, 0x3b, 0x74, 0x82, 0x08,                   /* 17 cmp esi, [r10 + rax*4 + 8]   its hash */
        0x74, 0x04,                                     /* 22 je 28 */
        0xff, 0xc0,                                     /* 24 inc eax */
        0xeb, 0xf0,                                     /* 26 jmp 12 */
        0xc1, 0xe0, 0x04,                               /* 28 shl eax, 4                   16 bytes an object */
        0x49, 0x8d, 0x84, 0x02, 0,    0,    0,    0,    /* 31 lea rax, [r10 + rax + the objects' offset] */
        0xc3,                                           /* 39 ret */
        0x55, 0x48, 0x89, 0xe5, 0x41, 0x57, 0x41, 0x56, /* 40 the site's 8 bytes */
        0xe9, 0,    0,    0,    0,                      /* 48 jmp the site's next instruction */
    };
    memcpy(b, code, GX_CODE_LEN);
    int32_t d = (int32_t)(table - (at + 7u));
    memcpy(b + 3, &d, 4);
    d = (int32_t)GX_OBJ_OFF(GX_NTEXT);
    memcpy(b + 35, &d, 4);
    d = (int32_t)(GX_SITE + GX_SITE_LEN - (at + GX_CODE_LEN));
    memcpy(b + 49, &d, 4);
}

/* the jump that replaces the lookup's first 8 bytes */
static void gx_hook(uint8_t *h, uint32_t at) {
    const uint8_t hook[GX_SITE_LEN] = {0xe9, 0, 0, 0, 0, 0x90, 0x90, 0x90};
    memcpy(h, hook, GX_SITE_LEN);
    const int32_t d = (int32_t)(at - (GX_SITE + 5u));
    memcpy(h + 1, &d, 4);
}

/* the title fallback's instructions for the place `at`, with its list at `list` (both eboot addresses): GQ_CODE_LEN
 * bytes. In, as the site's 20 bytes find them: rdi = the setting's attribute object or 0, rax = the member's data.
 * Out, as the site's 20 bytes leave them: rax = the title attribute or 0, the flags of "test rax, rax". The stack is
 * 16-aligned at the call inside (the site's call, one push). */
static void gq_code_build(uint8_t *b, uint32_t at, uint32_t list) {
    static const uint8_t code[GQ_CODE_LEN] = {
        0x49, 0x89, 0xc2,                   /*  0 mov r10, rax           the member's data */
        0x48, 0x85, 0xff,                   /*  3 test rdi, rdi */
        0x74, 0x15,                         /*  6 je 29                  no attributes at all */
        0x41, 0x52,                         /*  8 push r10 */
        0x8b, 0x35, 0,    0,    0,    0,    /* 10 mov esi, [the title attribute's id] */
        0x48, 0x8b, 0x07,                   /* 16 mov rax, [rdi] */
        0xff, 0x50, 0x08,                   /* 19 call [rax + 8]         the game's own answer */
        0x41, 0x5a,                         /* 22 pop r10 */
        0x48, 0x85, 0xc0,                   /* 24 test rax, rax */
        0x75, 0x26,                         /* 27 jne 67                 it has a title */
        0x4c, 0x8d, 0x1d, 0,    0,    0, 0, /* 29 lea r11, [the list] */
        0x4d, 0x29, 0xda,                   /* 36 sub r10, r11           the same for every game address */
        0x41, 0x8b, 0x0b,                   /* 39 mov ecx, [r11]         how many */
        0x49, 0x8d, 0x43, 0x08,             /* 42 lea rax, [r11 + 8]     the first entry */
        0x85, 0xc9,                         /* 46 test ecx, ecx */
        0x74, 0x12,                         /* 48 je 68                  not one of ours */
        0x4c, 0x3b, 0x10,                   /* 50 cmp r10, [rax] */
        0x74, 0x08,                         /* 53 je 63 */
        0x48, 0x83, 0xc0, 0x10,             /* 55 add rax, 16 */
        0xff, 0xc9,                         /* 59 dec ecx */
        0xeb, 0xef,                         /* 61 jmp 46 */
        0x48, 0x83, 0xc0, 0x08,             /* 63 add rax, 8             {our label, 0}; not zero, as the test's */
        0xc3,                               /* 67 ret */
        0x31, 0xc0,                         /* 68 xor eax, eax           zero, as the test's */
        0xc3,                               /* 70 ret */
    };
    memcpy(b, code, GQ_CODE_LEN);
    int32_t d = (int32_t)(GQ_ATTR - (at + 16u));
    memcpy(b + 12, &d, 4);
    d = (int32_t)(list - (at + 36u));
    memcpy(b + 32, &d, 4);
}

/* the call that replaces a title site's 20 bytes: call our instructions at `at`; three five-byte nops */
static void gq_hook(uint8_t *h, int site, uint32_t at) {
    static const uint8_t hook[GQ_SITE_LEN] = {0xe8, 0,    0,    0,    0,    0x0f, 0x1f, 0x44, 0x00, 0x00,
                                              0x0f, 0x1f, 0x44, 0x00, 0x00, 0x0f, 0x1f, 0x44, 0x00, 0x00};
    memcpy(h, hook, GQ_SITE_LEN);
    const int32_t d = (int32_t)(at - (GQ_SITE[site] + 5u));
    memcpy(h + 1, &d, 4);
}

/* the data for its place in the running game: the text table, then (8-aligned, at *titles from its start) the title
 * fallback's list. base = where the game's image is, dva = the data's eboot address (the length does not depend on
 * them, so 0, 0 measures it). Returns its length, 0 = it does not fit cap. */
static uint32_t gx_data_build(uint8_t *b, uint32_t cap, uint64_t base, uint32_t dva, uint32_t *titles) {
    const uint32_t n = (uint32_t)GX_NTEXT, obj = GX_OBJ_OFF(n);
    const uint64_t table = base + dva, vt = base + GX_VT;
    uint32_t at = obj + 16u * n;
    if (at > cap)
        return 0;
    memset(b, 0, at);
    memcpy(b, &n, 4);
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t l = (uint32_t)strlen(GX_TEXT[i].text) + 1u;
        if (at + l > cap)
            return 0;
        const uint64_t text = table + at;
        memcpy(b + 8 + 4 * i, &GX_TEXT[i].hash, 4);
        memcpy(b + obj + 16 * i, &vt, 8);
        memcpy(b + obj + 16 * i + 8, &text, 8);
        memcpy(b + at, GX_TEXT[i].text, l);
        at += l;
    }
    const uint32_t q = (at + 7u) & ~7u, nq = (uint32_t)GX_NTITLE;
    if (q + GQ_DATA_LEN > cap)
        return 0;
    memset(b + at, 0, q + GQ_DATA_LEN - at);
    memcpy(b + q, &nq, 4);
    for (uint32_t i = 0; i < nq; i++) {
        const int64_t delta = (int64_t)GX_TITLE[i].member - (int64_t)(dva + q);
        memcpy(b + q + 8 + 16 * i, &delta, 8);
        memcpy(b + q + 16 + 16 * i, &GX_TITLE[i].hash, 4);
    }
    if (titles)
        *titles = q;
    return q + GQ_DATA_LEN;
}

/* what the title fallback's instructions do, on a list at eboot address `lva`: the attribute for a member's data
 * (an eboot address), NULL = not ours (the host test's check of the list) */
__attribute__((unused)) static const uint8_t *gq_lookup(const uint8_t *list, uint32_t lva, uint32_t member) {
    uint32_t n;
    memcpy(&n, list, 4);
    for (uint32_t i = 0; i < n; i++) {
        int64_t d;
        memcpy(&d, list + 8 + 16 * i, 8);
        if (d == (int64_t)member - (int64_t)lva)
            return list + 16 + 16 * i;
    }
    return NULL;
}

/* what the instructions do, on a table: a label's object, NULL = not ours (the host test's check of the table) */
__attribute__((unused)) static const uint8_t *gx_lookup(const uint8_t *table, uint32_t hash) {
    uint32_t n, h;
    memcpy(&n, table, 4);
    for (uint32_t i = 0; i < n; i++) {
        memcpy(&h, table + 8 + 4 * i, 4);
        if (h == hash)
            return table + GX_OBJ_OFF(n) + 16u * i;
    }
    return NULL;
}

/* a place for `need` bytes in the data padding: area = its bytes now (area[0] at GX_LO, GX_HI - GX_LO of them), taken =
 * ranges other patches may still write (eboot addresses). Free = zero bytes, GX_MARGIN clear of anything else on both
 * sides. The first aligned place from the bottom; 0 = no room. */
static uint32_t gx_find(const uint8_t *area, const uint32_t *tva, const uint32_t *tlen, int nt, uint32_t need) {
    static uint8_t taken[GX_HI - GX_LO];
    const uint32_t n = GX_HI - GX_LO;
    if (!need || need > n)
        return 0;
    for (uint32_t i = 0; i < n; i++)
        taken[i] = area[i] != 0;
    for (int r = 0; r < nt; r++)
        for (uint64_t x = tva[r]; x < (uint64_t)tva[r] + tlen[r]; x++)
            if (x >= GX_LO && x < GX_HI)
                taken[x - GX_LO] = 1;
    uint32_t run = 0; /* free bytes up to and including i */
    for (uint32_t i = 0; i < n; i++) {
        run = taken[i] ? 0 : run + 1;
        /* a place [s, s + need) with the margin free before and after it (the area's two ends need none) */
        if (i + 1 < need)
            continue;
        const uint32_t e = i + 1, s = e - need;
        if (s % GX_ALIGN)
            continue;
        const uint32_t before = s < GX_MARGIN ? s : GX_MARGIN;
        if (run < need + before)
            continue;
        uint32_t after = 0;
        while (after < GX_MARGIN && e + after < n && !taken[e + after])
            after++;
        if (after == GX_MARGIN || e + after == n)
            return GX_LO + s;
    }
    return 0;
}
