/* rstat_pm4.h - the overlay's DRAWS, counted from inside the game (design onionhen-mod/THIET-KE-STAT-UNIT-GTAVI.md
 * section 2, step F1): one frame's command chain walked from its kick, read only, its draw packets counted.
 *
 * The game submits one ~20-word kick a frame (sceAgcDriverSubmitDcb, from the flip thread) whose tail is a CHAIN into
 * the frame's first buffer; job buffers, barrier buffers and glue buffers chain on from there (dcbprobe.inc probe 5/6).
 * The walk, as dcbp_walk_chain / uiauto_scan_kick that ran on the console:
 *   - packets as dcbp_follow: type 2 and 0xffff1000 one word, type 1 ends the buffer, else COUNT + 2 words;
 *   - in a buffer, an INDIRECT_BUFFER (0x3F / 0x33) WITH the CHAIN bit (20) goes on to the next link - the link's LAST
 *     one (more than one is counted: assumption A2); WITHOUT it the buffer is called, walked in place (4 levels deep);
 *   - the walk ends at a CHAIN to 0, a link without a CHAIN, a link seen before (a loop), or another kick's first
 *     buffer (the next frame); it is cut (the sample dropped) past RS_MAX_LINKS links, RS_MAX_WORDS words,
 *     RS_MAX_DRAWS draws, or the caller's time budget, and at a buffer that is not readable.
 * Draw opcodes (BAO-CAO-PERF-STATS.md 2, design 2.3): 0x27 0x2D 0x35 0x24 0x25 one draw each; the multi draws 0x2C /
 * 0x38 their packet's count (the count in memory when COUNT_INDIRECT is set: the smaller of the two, read through the
 * callback; not readable = 1 and not sure); 0x30 one; 0x9C / 0x9D one, not sure. 0x26 0x2F 0x34 0x36 0x13 0x11 are not
 * draws. Dispatches 0x15 / 0x16 are counted apart (a log only).
 * The multi-draw layout is Mesa radv's (PKT3 count 8 for both): data offset, base vertex reg, start instance reg,
 * draw-index reg | DRAW_INDEX_ENABLE (31) | COUNT_INDIRECT_ENABLE (30), count, count address lo / hi, stride, initiator.
 *
 * PRIMS (design 4.1, step F3), in the same walk: the state the GPU carries through the frame - the primitive type
 * (VGT_PRIMITIVE_TYPE, uconfig 0x242: SET_UCONFIG_REG 0x79, SET_UCONFIG_REG_INDEX 0x7A, AGC's uconfig table load 0x64
 * whose records are {u16 register, u16 pad, u32 value}), the instance count (NUM_INSTANCES 0x2F, uconfig 0x24D) and the
 * indirect arguments' base (SET_BASE 0x11, base index 1). A direct draw: its index / vertex count (0x2D word 1, 0x27
 * word 4, 0x35 word 3) x the instance count; an indirect one: {count, instances} read at base + data offset (the multi
 * draws: count records, stride apart); primitives by type (triangle list / rect count / 3, strips and fans count - 2,
 * lines, points...). Guessed (counted in papx_draws, by draws): the type not set yet in the frame (taken as a triangle
 * list), a patch or unknown type, arguments not readable or out of reason, 0x30 / 0x9C / 0x9D. Indirect arguments may be
 * written by the GPU: they come through read_gpu (the console flushes the CPU cache first).
 *
 * Plain C++ over the words: memory comes through a callback (on the console: fsr4_rstat.inc's mapping check), so a host
 * test runs it (fsr4/tests/rstat_walk_test.cpp). Nothing here writes anything but the walk's own struct. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define RS_MAX_LINKS 4096u
#define RS_MAX_WORDS (2u << 20)
#define RS_MAX_DRAWS 20000u
#define RS_MIN_LINKS 16u
#define RS_CALL_DEPTH 4
#define RS_BUF_MAX_WORDS (1u << 20) /* one buffer (dcbprobe.inc DCBP_CALL_MAX, 4 MiB) */
#define RS_MULTI_MAX 4096u          /* one multi-draw packet's draws at most */
#define RS_SEEN 8192u               /* the links seen (open addressing, twice RS_MAX_LINKS) */
#define RS_KICK_MAX 64u             /* a kick's words kept at submit */
#define RS_NOP1 0xffff1000u
#define RS_UC_PRIM_TYPE 0x242u     /* VGT_PRIMITIVE_TYPE, uconfig space */
#define RS_UC_NUM_INSTANCES 0x24Du /* VGT_NUM_INSTANCES */
#define RS_TABLE_MAX 1024u         /* one uconfig table's records read at most */
#define RS_PRIM_COUNT_MAX (1u << 26) /* one draw's index / vertex count past this: out of reason (guessed, 0 added) */
#define RS_PRIM_INST_MAX (1u << 20)  /* likewise its instances */
#define RS_PRIMS_CAP 4000000000u     /* the status key's ceiling (design 7) */

/* [addr, addr + nwords * 4) readable: its words, or nullptr */
typedef const uint32_t *(*rs_read_fn)(void *ctx, uint64_t addr, uint64_t nwords);
/* the caller's time budget spent */
typedef bool (*rs_late_fn)(void *ctx);

enum rs_end
{
    RS_END_NONE = 0,
    RS_END_ZERO,       /* a CHAIN to 0 */
    RS_END_NOCHAIN,    /* a link without a CHAIN */
    RS_END_LOOP,       /* a link seen before */
    RS_END_KICK,       /* another kick's first buffer: the next frame */
    RS_END_UNREADABLE, /* cut: a link not readable */
    RS_END_LINKS,      /* cut: RS_MAX_LINKS */
    RS_END_WORDS,      /* cut: RS_MAX_WORDS */
    RS_END_DRAWS,      /* cut: RS_MAX_DRAWS */
    RS_END_TIME,       /* cut: the time budget */
    RS_END_COUNT
};
enum rs_drop
{
    RS_KEPT = 0,
    RS_DROP_KICK,       /* the kick's words changed since its submit (its buffer used again) */
    RS_DROP_SHORT,      /* fewer than RS_MIN_LINKS links */
    RS_DROP_BUDGET,     /* cut by a limit */
    RS_DROP_TRUNC,      /* packets running past their buffer's end in more than 1 % of the links */
    RS_DROP_UNREADABLE, /* the kick or a link not readable */
    RS_DROP_RACED,      /* the caller's: a newer kick came while the frame was walked (its memory may be reused) */
    RS_DROP_COUNT
};

struct rs_walk
{
    /* in */
    rs_read_fn read;
    rs_read_fn read_gpu; /* memory the GPU may write (indirect arguments, draw counts); nullptr = read */
    rs_late_fn late;     /* may be nullptr */
    void *ctx;
    const uint64_t *stop; /* other kicks' first buffers */
    uint32_t nstop;
    /* out */
    uint32_t draws;       /* draws (a multi draw: its count) */
    uint32_t packets;     /* draw packets */
    uint32_t apx;         /* draw packets whose draw count is not sure */
    uint32_t dispatches;  /* 0x15 / 0x16 */
    uint32_t links;       /* the kick counts as link 0 */
    uint32_t calls;       /* buffers called (no CHAIN bit) */
    uint32_t multi_chain; /* links with more than one CHAIN (A2) */
    uint32_t truncated;   /* links whose last packet ran past the end */
    uint32_t count_reads, count_fails; /* multi draws' counts read from memory */
    /* PRIMS */
    uint64_t prims;          /* primitives sent (before culling) */
    uint32_t papx_draws;     /* draws whose primitives were guessed */
    uint32_t ptype_sets;     /* VGT_PRIMITIVE_TYPE writes seen (packets and table records) */
    uint32_t ptype_seen;     /* bit t: type t seen (t < 32) */
    uint32_t inst_sets;      /* NUM_INSTANCES / VGT_NUM_INSTANCES writes */
    uint32_t base_sets, base_other; /* SET_BASE with base index 1 / another index */
    uint32_t args_reads, args_fails; /* indirect arguments read / not readable or no base */
    uint32_t tables_uc, tables_fail; /* uconfig tables read / not readable */
    uint32_t ptype, ninst;   /* the state carried through the frame */
    uint64_t ibase;
    bool ptype_known, ibase_known;
    uint64_t words;
    int end, drop;
    uint32_t hist[256]; /* type-3 packets by opcode (the first walk's go to the log) */
    uint64_t seen[RS_SEEN];
};

static inline uint64_t rs_pkt_size(uint32_t h)
{
    const uint32_t type = h >> 30;
    if (type == 1)
        return 0;
    return (type == 2 || h == RS_NOP1) ? 1u : ((h >> 16) & 0x3fffu) + 2u;
}
static inline bool rs_is_chain(const uint32_t *p, uint64_t size)
{
    const uint32_t op = (p[0] >> 8) & 0xffu;
    return (p[0] >> 30) == 3u && (op == 0x3fu || op == 0x33u) && size >= 4 && (p[3] & (1u << 20));
}
/* seen before? (and remember it) - when full, everything counts as seen (the walk ends as a loop) */
static inline bool rs_seen(rs_walk *w, uint64_t a)
{
    uint64_t h = (a >> 2) * 0x9E3779B97F4A7C15ull;
    for (uint32_t probe = 0; probe < RS_SEEN; probe++)
    {
        uint64_t *const s = &w->seen[(h >> 51) & (RS_SEEN - 1u)];
        if (*s == a)
            return true;
        if (*s == 0)
        {
            *s = a;
            return false;
        }
        h += 0x9E3779B97F4A7C15ull;
    }
    return true;
}
static inline bool rs_stopped(const rs_walk *w, uint64_t a)
{
    for (uint32_t i = 0; i < w->nstop; i++)
        if (w->stop[i] == a)
            return true;
    return false;
}

/* the primitives of c vertices / indices drawn as type t (VGT_PRIMITIVE_TYPE's DI_PT_*); *sure cleared for a guess */
static inline uint64_t rs_prims_of(uint32_t t, uint64_t c, bool *sure)
{
    switch (t)
    {
    case 0x01u: /* point list */
    case 0x12u: /* line loop */
        return c;
    case 0x02u: /* line list */
        return c / 2u;
    case 0x03u: /* line strip */
        return c > 1u ? c - 1u : 0u;
    case 0x04u: /* triangle list */
    case 0x11u: /* rect list */
        return c / 3u;
    case 0x05u: /* triangle fan */
    case 0x06u: /* triangle strip */
    case 0x15u: /* polygon */
        return c > 2u ? c - 2u : 0u;
    case 0x0Au: /* line list, adjacency */
    case 0x13u: /* quad list */
        return c / 4u;
    case 0x0Bu: /* line strip, adjacency */
        return c > 3u ? c - 3u : 0u;
    case 0x0Cu: /* triangle list, adjacency */
        return c / 6u;
    case 0x0Du: /* triangle strip, adjacency */
        return c >= 6u ? (c - 4u) / 2u : 0u;
    case 0x14u: /* quad strip */
        return c >= 4u ? (c - 2u) / 2u : 0u;
    default: /* patches, unknown: as a triangle list, guessed */
        *sure = false;
        return c / 3u;
    }
}
/* one draw of `count` vertices / indices x `inst` instances (sure: both known) */
static inline void rs_prim_add(rs_walk *w, uint64_t count, uint64_t inst, bool sure)
{
    if (count > RS_PRIM_COUNT_MAX || inst > RS_PRIM_INST_MAX)
    {
        w->papx_draws++; /* garbage (arguments not written yet, or not arguments at all): nothing added */
        return;
    }
    bool s = sure && w->ptype_known;
    const uint64_t p = rs_prims_of(w->ptype_known ? w->ptype : 0x04u, count, &s) * inst;
    w->prims = w->prims + p > RS_PRIMS_CAP ? RS_PRIMS_CAP : w->prims + p;
    if (!s)
        w->papx_draws++;
}
/* an indirect draw's {count, instances} at the base + off (false: not readable, or no base yet) */
static inline bool rs_args(rs_walk *w, uint64_t off, uint64_t nrec, uint64_t stride, const uint32_t **out)
{
    w->args_reads++;
    const uint64_t a = w->ibase + off;
    const uint64_t nwords = ((nrec - 1u) * stride + 8u) / 4u;
    const uint32_t *const m = (w->ibase_known && w->ibase && !(a & 3u))
                                  ? (w->read_gpu ? w->read_gpu : w->read)(w->ctx, a, nwords)
                                  : nullptr;
    if (!m)
        w->args_fails++;
    *out = m;
    return m != nullptr;
}
/* a register write in uconfig space */
static inline void rs_uconfig(rs_walk *w, uint32_t reg, uint32_t v)
{
    if (reg == RS_UC_PRIM_TYPE)
    {
        w->ptype = v & 0x3fu;
        w->ptype_known = true;
        w->ptype_sets++;
        if (w->ptype < 32u)
            w->ptype_seen |= 1u << w->ptype;
    }
    else if (reg == RS_UC_NUM_INSTANCES)
    {
        w->ninst = v;
        w->inst_sets++;
    }
}
/* a state packet the PRIMS walk follows (b = its words after the header, size = header included) */
static inline void rs_state_pkt(rs_walk *w, uint32_t op, const uint32_t *b, uint64_t size)
{
    switch (op)
    {
    case 0x79u: /* SET_UCONFIG_REG */
    case 0x7Au: /* SET_UCONFIG_REG_INDEX */
        if (size >= 3)
        {
            const uint32_t reg = b[0] & 0xffffu;
            for (uint64_t k = 0; k + 2u < size; k++)
                rs_uconfig(w, reg + (uint32_t)k, b[1 + k]);
        }
        return;
    case 0x64u: /* AGC's uconfig table: address lo / hi, ?, records */
        if (size >= 5)
        {
            const uint64_t ta = (uint64_t)(b[1] & 0xffffu) << 32 | (b[0] & ~3u);
            const uint32_t n = b[3];
            const uint32_t *const t = (ta && n && n <= RS_TABLE_MAX) ? w->read(w->ctx, ta, (uint64_t)n * 2u) : nullptr;
            if (!t)
            {
                w->tables_fail++;
                return;
            }
            w->tables_uc++;
            for (uint32_t r = 0; r < n; r++)
                rs_uconfig(w, t[2u * r] & 0xffffu, t[2u * r + 1u]);
        }
        return;
    case 0x2Fu: /* NUM_INSTANCES */
        if (size >= 2)
        {
            w->ninst = b[0];
            w->inst_sets++;
        }
        return;
    case 0x11u: /* SET_BASE */
        if (size >= 4)
        {
            if ((b[0] & 0xfu) == 1u)
            {
                w->ibase = (uint64_t)(b[2] & 0xffffu) << 32 | (b[1] & ~7u);
                w->ibase_known = true;
                w->base_sets++;
            }
            else
                w->base_other++;
        }
        return;
    default:
        return;
    }
}

/* one draw packet (b = its words after the header, size = header included): DRAWS and PRIMS */
static inline void rs_draw(rs_walk *w, uint32_t op, const uint32_t *b, uint64_t size)
{
    switch (op)
    {
    case 0x2Du: /* DRAW_INDEX_AUTO: vertex count, initiator */
        w->draws++;
        w->packets++;
        rs_prim_add(w, size >= 3 ? b[0] : 0u, w->ninst, size >= 3);
        return;
    case 0x27u: /* DRAW_INDEX_2: max size, index base lo / hi, index count, initiator */
        w->draws++;
        w->packets++;
        rs_prim_add(w, size >= 6 ? b[3] : 0u, w->ninst, size >= 6);
        return;
    case 0x35u: /* DRAW_INDEX_OFFSET_2: max size, index offset, index count, initiator */
        w->draws++;
        w->packets++;
        rs_prim_add(w, size >= 5 ? b[2] : 0u, w->ninst, size >= 5);
        return;
    case 0x24u: /* DRAW_INDIRECT: data offset, ... -> {vertex count, instances, ...} */
    case 0x25u: /* DRAW_INDEX_INDIRECT: data offset, ... -> {index count, instances, ...} */
    {
        w->draws++;
        w->packets++;
        const uint32_t *m = nullptr;
        if (size >= 2 && rs_args(w, b[0], 1u, 8u, &m))
            rs_prim_add(w, m[0], m[1], true);
        else
            w->papx_draws++;
        return;
    }
    case 0x30u: /* DRAW_INDEX_MULTI_AUTO: its primitive count, not checked on the console */
        w->draws++;
        w->packets++;
        w->papx_draws++;
        if (size >= 2)
            w->prims = w->prims + b[0] > RS_PRIMS_CAP ? RS_PRIMS_CAP : w->prims + b[0];
        return;
    case 0x9Cu:
    case 0x9Du:
        w->draws++;
        w->packets++;
        w->apx++;
        w->papx_draws++;
        return;
    case 0x2Cu:
    case 0x38u:
    {
        w->packets++;
        if (size < 8)
        {
            w->draws++;
            w->apx++;
            w->papx_draws++;
            return;
        }
        uint32_t count = b[4];
        bool sure = true;
        if (count > RS_MULTI_MAX)
        {
            count = RS_MULTI_MAX;
            sure = false;
        }
        if (b[3] & (1u << 30)) /* COUNT_INDIRECT_ENABLE: the real count is in memory */
        {
            const uint64_t ca = (uint64_t)(b[6] & 0xffffu) << 32 | (b[5] & ~3u);
            const uint32_t *const m = ca ? (w->read_gpu ? w->read_gpu : w->read)(w->ctx, ca, 1) : nullptr;
            w->count_reads++;
            if (m)
                count = *(const volatile uint32_t *)m < count ? *(const volatile uint32_t *)m : count;
            else
            {
                w->count_fails++;
                count = 1;
                sure = false;
            }
        }
        w->draws += count;
        if (!sure)
            w->apx++;
        /* PRIMS: count records {count, instances, ...}, stride apart */
        const uint32_t stride = size >= 9 ? b[7] : 0u;
        const uint32_t *m = nullptr;
        if (count && stride >= 8u && stride <= 256u && (stride & 3u) == 0 && rs_args(w, b[0], count, stride, &m))
            for (uint32_t r = 0; r < count; r++)
                rs_prim_add(w, m[r * (stride / 4u)], m[r * (stride / 4u) + 1u], sure);
        else
            w->papx_draws += count;
        return;
    }
    default:
        rs_state_pkt(w, op, b, size);
        return;
    }
}

/* the packets of one buffer: draws counted, calls walked in place, the last CHAIN's target out (*chains = how many) */
static void rs_scan(rs_walk *w, const uint32_t *p, uint64_t n, int depth, uint64_t *next, uint64_t *next_n,
                    uint32_t *chains, bool *trunc)
{
    uint64_t i = 0;
    w->words += n;
    while (i < n)
    {
        const uint32_t h = p[i];
        const uint64_t size = rs_pkt_size(h);
        if (size == 0)
            break;
        if (size > n - i)
        {
            *trunc = true;
            break;
        }
        if ((h >> 30) == 3u && h != RS_NOP1)
        {
            const uint32_t op = (h >> 8) & 0xffu;
            const uint32_t *const b = p + i + 1;
            w->hist[op]++;
            if (op == 0x3fu || op == 0x33u)
            {
                if (size >= 4 && (b[2] & (1u << 20)))
                {
                    if (chains)
                    {
                        *next = (uint64_t)(b[1] & 0xffffu) << 32 | (b[0] & ~3u);
                        *next_n = b[2] & 0xfffffu;
                        (*chains)++;
                    }
                }
                else if (size >= 4 && depth < RS_CALL_DEPTH && w->words < RS_MAX_WORDS)
                {
                    const uint64_t a = (uint64_t)(b[1] & 0xffffu) << 32 | (b[0] & ~3u);
                    const uint64_t cn = b[2] & 0xfffffu;
                    const uint32_t *const c = (a && cn && cn <= RS_BUF_MAX_WORDS) ? w->read(w->ctx, a, cn) : nullptr;
                    if (c)
                    {
                        w->calls++;
                        bool t = false;
                        rs_scan(w, c, cn, depth + 1, nullptr, nullptr, nullptr, &t); /* its chains are not the walk's */
                    }
                }
            }
            else if (op == 0x15u || op == 0x16u)
                w->dispatches++;
            else
                rs_draw(w, op, b, size);
        }
        i += size;
    }
}

/* the kick's live words against its copy at submit, CHAIN packets left out (the game relinks them); true = the same */
static inline bool rs_kick_same(const uint32_t *live, const uint32_t *copy, uint64_t n)
{
    uint64_t i = 0;
    while (i < n)
    {
        const uint64_t size = rs_pkt_size(copy[i]);
        if (size == 0 || size > n - i)
            return memcmp(live + i, copy + i, (size_t)(n - i) * 4u) == 0;
        if (!rs_is_chain(copy + i, size) && memcmp(live + i, copy + i, (size_t)size * 4u) != 0)
            return false;
        i += size;
    }
    return true;
}

/* the first buffer a kick's words chain to (its last CHAIN), 0 = none */
static inline uint64_t rs_kick_target(const uint32_t *w, uint64_t n)
{
    uint64_t i = 0, t = 0;
    while (i < n)
    {
        const uint64_t size = rs_pkt_size(w[i]);
        if (size == 0 || size > n - i)
            break;
        if (rs_is_chain(w + i, size))
            t = (uint64_t)(w[i + 2] & 0xffffu) << 32 | (w[i + 1] & ~3u);
        i += size;
    }
    return t;
}

/* one frame from its kick (addr, n words; copy = its words at submit, n <= RS_KICK_MAX). w's in fields set by the
 * caller, the rest cleared here. Returns true when the sample is kept (w->drop == RS_KEPT). */
static bool rs_walk_frame(rs_walk *w, uint64_t addr, uint32_t n, const uint32_t *copy)
{
    memset(&w->draws, 0, sizeof(*w) - offsetof(rs_walk, draws));
    w->ninst = 1u;
    if (!addr || n == 0 || n > RS_KICK_MAX)
    {
        w->drop = RS_DROP_UNREADABLE;
        return false;
    }
    const uint32_t *p = w->read(w->ctx, addr, n);
    if (!p)
    {
        w->drop = RS_DROP_UNREADABLE;
        return false;
    }
    if (!rs_kick_same(p, copy, n))
    {
        w->drop = RS_DROP_KICK;
        return false;
    }
    uint64_t a = addr, nw = n;
    (void)rs_seen(w, a);
    for (;;)
    {
        if (w->links >= RS_MAX_LINKS)
        {
            w->end = RS_END_LINKS;
            break;
        }
        w->links++;
        uint64_t next = 0, next_n = 0;
        uint32_t chains = 0;
        bool trunc = false;
        rs_scan(w, p, nw, 0, &next, &next_n, &chains, &trunc);
        if (trunc)
            w->truncated++;
        if (chains > 1)
            w->multi_chain++;
        if (w->draws > RS_MAX_DRAWS)
        {
            w->end = RS_END_DRAWS;
            break;
        }
        if (w->words > RS_MAX_WORDS)
        {
            w->end = RS_END_WORDS;
            break;
        }
        if (chains == 0)
        {
            w->end = RS_END_NOCHAIN;
            break;
        }
        if (next == 0 || next_n == 0)
        {
            w->end = RS_END_ZERO;
            break;
        }
        if (rs_stopped(w, next))
        {
            w->end = RS_END_KICK;
            break;
        }
        if (rs_seen(w, next))
        {
            w->end = RS_END_LOOP;
            break;
        }
        if ((w->links & 31u) == 0 && w->late && w->late(w->ctx))
        {
            w->end = RS_END_TIME;
            break;
        }
        p = next_n <= RS_BUF_MAX_WORDS ? w->read(w->ctx, next, next_n) : nullptr;
        if (!p)
        {
            w->end = RS_END_UNREADABLE;
            break;
        }
        a = next;
        nw = next_n;
    }
    (void)a;
    if (w->end == RS_END_UNREADABLE)
        w->drop = RS_DROP_UNREADABLE;
    else if (w->end >= RS_END_LINKS)
        w->drop = RS_DROP_BUDGET;
    else if (w->links < RS_MIN_LINKS)
        w->drop = RS_DROP_SHORT;
    else if (w->truncated * 100u > w->links)
        w->drop = RS_DROP_TRUNC;
    else
        w->drop = RS_KEPT;
    return w->drop == RS_KEPT;
}

/* the frame to walk (its flip number, the tag its kicks were kept with): the newest tag below the newest kick's - the
 * newest frame is still being recorded, and the ones before the one picked are what the game writes the newest over
 * (F4u: a frame 3 flips back was already cut after 60-90 of its ~430 links). 0 = none, or older than `fresh` flips. */
static inline uint64_t rs_pick_frame(const uint64_t *tag, const bool *ok, uint32_t n, uint64_t fs, uint64_t fresh)
{
    uint64_t newest = 0, want = 0;
    for (uint32_t i = 0; i < n; i++)
        if (ok[i] && tag[i] > newest)
            newest = tag[i];
    for (uint32_t i = 0; i < n; i++)
        if (ok[i] && tag[i] < newest && tag[i] > want)
            want = tag[i];
    return (want != 0 && want + fresh >= fs) ? want : 0u;
}

/* the share (%) of draw packets whose count is not sure */
static inline uint32_t rs_apx_pct(const rs_walk *w)
{
    return w->packets ? (w->apx * 100u + w->packets / 2u) / w->packets : 0u;
}
/* the share (%) of draws whose primitives were guessed */
static inline uint32_t rs_papx_pct(uint32_t papx_draws, uint32_t draws)
{
    if (!draws)
        return 0u;
    const uint32_t p = (uint32_t)(((uint64_t)papx_draws * 100u + draws / 2u) / draws);
    return p > 100u ? 100u : p;
}
