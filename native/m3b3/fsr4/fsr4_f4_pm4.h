/* fsr4_f4_pm4.h - F4f / F4h (FSR4 fork): what the game's upscaler recorded, read as PM4 packets.
 * Included by fsr4_f4.inc; nothing here touches the console (plain C++ over an array of words), so the host test
 * native/m3b3/fsr4/tests/pm4_walk_test.cpp runs it as it is.
 *
 * The words between the command buffer's write pointer before the game's apply and the point our block is inserted at
 * are the TAA's own commands. f4_taa_walk splits them into packets the way the rest of this module does
 * (dcbprobe.inc's dcbp_follow, the driver's ps5vk_hang_note_step: a type-2 packet and 0xffff1000 are one word, the
 * others COUNT + 2 words, only type 3 has an opcode, in bits 8..15) and sorts every type-3 packet:
 *   kept      state and events - NOP 0x10, SET_BASE 0x11, the SET_*_REG family 0x68 0x69 0x76 0x77 0x79 0x7a 0x9b, the
 *             register-table loads 0x63 0x64 0x9f (dcbprobe.inc), EVENT_WRITE 0x46 / _EOP 0x47 / _EOS 0x48,
 *             RELEASE_MEM 0x49, ACQUIRE_MEM 0x58; F4h: DMA_DATA 0x50 of seven words (the command processor's own
 *             copy / fill: it runs as recorded) and a WAIT_REG_MEM 0x3c that passes the rule below
 *   dispatch  DISPATCH_DIRECT 0x15 (5 words), DISPATCH_INDIRECT 0x16 (3 words)
 *   refused   by name: INDIRECT_BUFFER 0x3f / 0x33 (a call into words this walk does not see), any other
 *             WAIT_REG_MEM 0x3c and the 64-bit wait the driver's barrier uses, 0x93, WRITE_DATA 0x37, COPY_DATA 0x40,
 *             CP_DMA 0x41, COND_EXEC 0x22 / PRED_EXEC 0x23 (they make the packets after them conditional), the draws;
 *             and everything else, as unknown. A type-0 packet and a dispatch of another length are unknown too.
 *
 * ---- F4h: the wait rule. SKIP turns the dispatch packets into NOPs, so nothing a shader of this range would have
 * written is written. A wait that only such a write could satisfy would hold the command processor for ever - a GPU
 * hang. A WAIT_REG_MEM is therefore kept only when ALL of this holds, on the words of this very frame:
 *   1. it is the seven-word packet, its control word has only the bits Mesa's header defines (function, memory
 *      space, engine) with a function of ==, != or >=, it waits on MEMORY (not a register), its address is 4-byte
 *      aligned;
 *   2. a packet EARLIER IN THE SAME RANGE, one SKIP keeps, writes that address by the command processor itself:
 *      RELEASE_MEM (eight words) with a 32- or 64-bit VALUE to memory, or DMA_DATA with immediate DATA to memory;
 *   3. the LAST kept packet before the wait that may write the address is one of those. Every kept packet that can
 *      write memory counts as a writer, the ones whose value or place is not known as "anything, anywhere": a
 *      DMA_DATA copying from memory, a RELEASE_MEM writing a timestamp or with an unnamed destination selector,
 *      EVENT_WRITE_EOP / _EOS, an EVENT_WRITE with an address (a counter sample) - after one of them over the
 *      address, the wait is refused;
 *   4. that value satisfies the wait: (value & mask) <function> reference.
 * Then the wait is satisfied by packets that still run, in the order the game recorded them, whatever the dispatches
 * would have done. Anything else - a register wait, an address nobody in the range writes (so a shader, or an earlier
 * part of the frame, has to), a field out of the known layout - refuses the frame: the TAA runs as recorded.
 * The driver's own in-stream barrier is this pattern (RELEASE_MEM writing a fence value, then a wait on it;
 * driver/ps5vk_private.h ps5vk_encode_gpu_barrier), and it has run on the console with the wait on the PFP and on the ME.
 *
 * ---- where each field comes from (Mesa: the copy this driver was built from, PS5_Mesa/src/amd)
 *   WAIT_REG_MEM 0x3c, 7 words (Mesa common/sid.h:90-95 WAIT_REG_MEM_EQUAL 3, NOT_EQUAL 4, GREATER_OR_EQUAL 5,
 *   MEM_SPACE (x & 3) << 4, PFP 1 << 8; common/ac_cmdbuf_cp.c:94-100 writes: control, address low, address high,
 *   reference, mask, poll interval. The other functions and the OPERATION field: Linux amdgpu nvd.h / soc15d.h
 *   PACKET3_WAIT_REG_MEM, quoted from memory - not in the Mesa copy):
 *     control  bits 0-2 FUNCTION (3 ==, 4 !=, 5 >=; Linux: 0 always, 1 <, 2 <=, 6 >), bits 4-5 MEM_SPACE
 *              (0 register, 1 memory), bit 8 ENGINE (0 ME, 1 PFP); Linux: bits 6-7 OPERATION (0 wait_reg_mem,
 *              1 wr_wait_wr_reg). Bits 25-26 are the cache policy the console's own 64-bit wait 0x93 carries (the
 *              driver's PS5VK_GPU_BARRIER_WAIT_GEQUAL 0x06000115 = function 5 | memory | PFP | policy 3) - not
 *              known for 0x3c. Kept: functions 3-5 with only the Mesa bits set; anything else is refused.
 *     the wait passes when (the 32 bits at the address & mask) FUNCTION reference (the driver's barrier: GEQUAL with
 *     a rising fence value).
 *   RELEASE_MEM 0x49, 8 words on this console (driver/ps5vk_query.c: "a RELEASE_MEM of seven is refused by the
 *   runner's own framing check"; ps5vk_encode_trace_timestamp / ps5vk_encode_gpu_barrier; Mesa common/sid.h:157-168
 *   EOP_*, vulkan/radv_cmd_buffer.c:11283-11290: event word, selector word (DST_SEL, INT_SEL, DATA_SEL), address
 *   low, high, data low, high, interrupt context id):
 *     word 1   bits 0-5 EVENT_TYPE, bits 8-11 EVENT_INDEX, the rest the gfx10 cache actions (GCR)
 *     word 2   bits 16-17 DST_SEL (0 memory, 1 TC_L2), bits 24-26 INT_SEL, bits 29-31 DATA_SEL (0 discard,
 *              1 the 32-bit value, 2 the 64-bit value, 3 the timestamp) - the driver's barrier: 0x20000000 = a 32-bit
 *              value to memory; its timestamp: 0x63000000 = timestamp, INT_SEL 3
 *   DMA_DATA 0x50, 7 words (driver/ps5vk_private.h ps5vk_encode_dma_copy; Mesa common/sid.h:176-183: "CP_SYNC [31]
 *   | SRC_SEL [30:29] | DST_SEL [21:20] | ENGINE [0]", then the source address or DATA, the destination, "COMMAND
 *   [29:22] | BYTE_COUNT [20:0]"): control, source address low or the DATA, source high, destination low, high, command.
 *     control  bit 0 ENGINE, bits 20-21 DST_SEL (0 address, 1 GDS, 3 address through L2), bits 29-30 SRC_SEL
 *              (0 address, 1 GDS, 2 DATA: word 2 is the 32-bit value written over the range, 3 address through L2),
 *              bit 31 CP_SYNC
 *     command  the byte count: bits 0-20 in sid.h's comment, bits 0-25 as the driver writes it (GFX9 and later,
 *              ps5vk_encode_dma_copy: bytes & 0x3ffffff). Where the two readings differ, the value is taken as
 *              unknown (and the larger range as possibly written).
 *   EVENT_WRITE 0x46: word 1 bits 0-5 EVENT_TYPE, bits 8-11 EVENT_INDEX (Mesa sid.h:128-137; the driver's occlusion
 *   event 0xc0024600 / 0x00000115). ACQUIRE_MEM 0x58: word 1 CP_COHER_CNTL, then size low / high, base low / high, the
 *   poll interval, and on gfx10 an eighth word, GCR_CNTL (Mesa common/ac_cmdbuf_cp.c:420-427). Both only for the
 *   census' text. The event names in the text are Mesa's (registers/gfx10.json: CS_PARTIAL_FLUSH 7, ..._TS_EVENT 20,
 *   BOTTOM_OF_PIPE_TS 40, FLUSH_AND_INV_CB_DATA_TS 45); the driver has run 20, 40 and 45 on the console. */
#pragma once
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifndef F4_NOP1
#define F4_NOP1 0xffff1000u /* a one-word type-3 NOP */
#endif

enum { F4W_OK = 0, F4W_LONG, F4W_BROKEN, F4W_REFUSED, F4W_NODISP, F4W_MANYDISP };
static const char *const k_f4w_name[6] = {"ok: every packet is on the list",
                                          "empty, or longer than this walk goes",
                                          "not packets: a type-1 header, or a packet running past the end",
                                          "a packet that is not on the list",
                                          "no dispatch packet in it",
                                          "more dispatch packets than this code lists"};
enum
{
    F4WF_IB = 1u << 0,
    F4WF_WAIT = 1u << 1,
    F4WF_WRITE = 1u << 2,
    F4WF_COPY = 1u << 3,
    F4WF_DMA = 1u << 4,
    F4WF_EVENT = 1u << 5,
    F4WF_RELEASE = 1u << 6,
    F4WF_ACQUIRE = 1u << 7,
    F4WF_DRAW = 1u << 8,
    F4WF_COND = 1u << 9,
    F4WF_UNKNOWN = 1u << 10,
    F4WF_TYPE0 = 1u << 11
};
static const char *const k_f4wf_name[12] = {"INDIRECT_BUFFER", "WAIT_REG_MEM / WAIT_MEM", "WRITE_DATA", "COPY_DATA",
                                            "DMA_DATA",        "EVENT_WRITE*",            "RELEASE_MEM", "ACQUIRE_MEM",
                                            "a draw",          "COND_EXEC / PRED_EXEC",   "unknown",     "type-0"};
#define F4_TAA_MAX_WORDS 16384u
#define F4_TAA_MAX_DISP 16u
#define F4_TAA_MAX_WAIT 4u /* WAIT_REG_MEM packets a range may hold; more: refused */
#define F4_TAA_MAX_WR 8u   /* the command processor's memory writes remembered (the last ones) */

/* a WAIT_REG_MEM's verdict (F4Q_OK: kept) */
enum
{
    F4Q_OK = 0,
    F4Q_SIZE,     /* not the seven-word packet (0x93, the 64-bit wait, is refused by name) */
    F4Q_CTL,      /* a control bit outside Mesa's three fields, or a function other than ==, != or >= */
    F4Q_REG,      /* waits on a register */
    F4Q_ADDR,     /* an address that is not 4-byte aligned (its low bits are not address bits) */
    F4Q_NOWRITER, /* no kept packet earlier in the range writes the address */
    F4Q_UNKVAL,   /* the last writer's value is not known from the words (a copy from memory, a timestamp) */
    F4Q_NOTSAT,   /* the value written does not satisfy the wait */
    F4Q_MANY      /* more waits than F4_TAA_MAX_WAIT */
};
static const char *const k_f4q_name[9] = {
    "kept: a kept packet earlier in the range writes a value that satisfies it",
    "not the 7-word WAIT_REG_MEM",
    "its control word is outside what this code is sure of (only function ==, != or >=, memory, engine)",
    "it waits on a REGISTER",
    "its address is not 4-byte aligned",
    "NO kept packet earlier in this range writes its address (a shader, or something before the range, has to)",
    "the last writer of its address before it does not write a value known from the words",
    "the value the last writer before it writes does NOT satisfy it",
    "more waits in the range than this code lists"};
struct f4_taa_wait
{
    uint32_t at, ctl, ref, mask, poll, why;
    uint64_t addr;
    uint32_t wr_at, wr_op, wr_val; /* the writer the verdict stands on (wr_op 0: none found) */
};
struct f4_taa_rec
{
    uint64_t call;
    uint32_t words, walked, packets, type0, type2, nop1;
    uint32_t verdict, why_h, why_at, flags; /* why: the first packet that is not kept and not a dispatch */
    uint32_t ndisp;                         /* every dispatch packet found; the first F4_TAA_MAX_DISP are listed */
    uint32_t disp_at[F4_TAA_MAX_DISP], disp_h[F4_TAA_MAX_DISP], disp_w[F4_TAA_MAX_DISP][4];
    uint32_t nib, ib[4][3]; /* the first INDIRECT_BUFFER packets' three words */
    uint32_t nwait;         /* every WAIT_REG_MEM 0x3c found; the first F4_TAA_MAX_WAIT are listed */
    f4_taa_wait wait[F4_TAA_MAX_WAIT];
    uint16_t hist[256]; /* type-3 packets by opcode (saturating) */
    /* F4r (THIET-KE-F4R P4): the first DMA_DATA of seven words - the TAA's 208-byte constants come in through it */
    uint32_t ndma, dma_ctl, dma_bytes;
    uint64_t dma_src;
};

/* ---- the fields (see the head of this file) */
/* the control bits a kept wait may have: FUNCTION 0-2, MEM_SPACE 4-5, ENGINE 8 - the ones Mesa's sid.h defines. Any
 * other bit refuses, the OPERATION field (6-7) and the cache policy the console's 64-bit wait carries (25-26) included:
 * nothing at hand says what they mean in this packet */
#define F4PM_WAIT_CTL_KNOWN 0x00000137u
static inline uint32_t f4pm_wait_func(uint32_t ctl) { return ctl & 7u; }
static inline uint32_t f4pm_wait_space(uint32_t ctl) { return (ctl >> 4) & 3u; }
static inline uint32_t f4pm_wait_oper(uint32_t ctl) { return (ctl >> 6) & 3u; }
static inline uint32_t f4pm_wait_engine(uint32_t ctl) { return (ctl >> 8) & 1u; }
static inline uint32_t f4pm_rel_event(uint32_t w1) { return w1 & 0x3fu; }
static inline uint32_t f4pm_rel_index(uint32_t w1) { return (w1 >> 8) & 0xfu; }
static inline uint32_t f4pm_rel_dst(uint32_t w2) { return (w2 >> 16) & 3u; }
static inline uint32_t f4pm_rel_int(uint32_t w2) { return (w2 >> 24) & 7u; }
static inline uint32_t f4pm_rel_data(uint32_t w2) { return (w2 >> 29) & 7u; }
static inline uint32_t f4pm_dma_dst(uint32_t ctl) { return (ctl >> 20) & 3u; }
static inline uint32_t f4pm_dma_src(uint32_t ctl) { return (ctl >> 29) & 3u; }
static const char *const k_f4pm_func[8] = {"always", "<", "<=", "==", "!=", ">=", ">", "(7: undefined)"};

/* does `v` satisfy a wait: (v & mask) function ref, unsigned. Function 7 is not defined: never */
static inline bool f4pm_wait_passes(uint32_t func, uint32_t v, uint32_t mask, uint32_t ref)
{
    const uint32_t m = v & mask;
    switch (func)
    {
    case 0u:
        return true;
    case 1u:
        return m < ref;
    case 2u:
        return m <= ref;
    case 3u:
        return m == ref;
    case 4u:
        return m != ref;
    case 5u:
        return m >= ref;
    case 6u:
        return m > ref;
    default:
        return false;
    }
}

/* a memory write the command processor itself makes, from a kept packet's words */
struct f4_cp_write
{
    uint32_t at, op;
    uint64_t addr;
    uint64_t span;  /* bytes that MAY be written (the larger reading of the fields) */
    uint64_t sure;  /* bytes whose value is known from the words (0: none) */
    uint32_t lo, hi; /* RELEASE_MEM: the value's two halves; DMA_DATA fill: lo, repeated */
    bool fill;
};
/* a kept packet -> the memory write it makes; false: it writes no memory. EVERY kept packet that may write memory has
 * to come back true here: the wait rule stands on the LAST writer of an address, so a writer this function missed
 * would leave an older value standing in the walk's eyes. What is not known exactly is taken wide and unknown:
 * span ~0 = every address, sure 0 = no value known - a wait after it is refused. */
static inline bool f4pm_cp_write(const uint32_t *p, uint32_t op, uint32_t size, uint32_t at, f4_cp_write *o)
{
    memset(o, 0, sizeof(*o));
    o->at = at;
    o->op = op;
    if (op == 0x47u || op == 0x48u)
    {
        /* EVENT_WRITE_EOP / _EOS: both carry an address and write data or a counter there at the end of the pipe.
         * Their layouts are not checked here (the census never showed one): anywhere, anything */
        o->span = ~0ull;
        return true;
    }
    if (op == 0x46u)
    {
        if (size <= 2u)
            return false; /* the event alone: no address, nothing written */
        /* with an address (ZPASS_DONE, SAMPLE_PIPELINESTAT, SAMPLE_STREAMOUTSTATS: Mesa writes the event word, then
         * the address low / high): counters are written there, how many bytes depends on the event. Of 4 words:
         * that address, a page of it, value unknown; any other length: anywhere */
        if (size == 4u)
        {
            o->addr = (uint64_t)p[2] | ((uint64_t)p[3] << 32);
            o->span = 4096u;
        }
        else
            o->span = ~0ull;
        return true;
    }
    if (op == 0x49u)
    {
        if (size != 8u)
        {
            /* not the layout this console's packets have: where and what it writes is not known. Every address */
            o->addr = 0u;
            o->span = ~0ull;
            return true;
        }
        const uint32_t dst = f4pm_rel_dst(p[2]), data = f4pm_rel_data(p[2]);
        if (data == 0u)
            return false; /* discard: the event alone */
        if (dst >= 2u)
        {
            /* a destination selector Mesa does not name: what the address words mean is not known. Anywhere */
            o->span = ~0ull;
            return true;
        }
        o->addr = (uint64_t)p[3] | ((uint64_t)p[4] << 32);
        o->span = 8u;
        if (data == 1u) /* memory / TC_L2, the 32-bit value */
            o->span = 4u, o->sure = 4u, o->lo = p[5];
        else if (data == 2u) /* the 64-bit value */
            o->sure = 8u, o->lo = p[5], o->hi = p[6];
        /* a timestamp, a counter: something is written there, the value is not known */
        return true;
    }
    if (op == 0x50u && size == 7u)
    {
        const uint32_t dst = f4pm_dma_dst(p[1]), src = f4pm_dma_src(p[1]);
        if (dst == 1u)
            return false; /* GDS: not memory */
        if (dst == 2u)
        {
            /* a selector the header does not define: where it writes is not known. Anywhere */
            o->span = ~0ull;
            return true;
        }
        const uint64_t n26 = p[6] & 0x3ffffffu, n21 = p[6] & 0x1fffffu;
        o->addr = (uint64_t)p[4] | ((uint64_t)p[5] << 32);
        o->span = n26;
        if ((dst == 0u || dst == 3u) && src == 2u && n26 == n21) /* immediate DATA to memory, one byte count */
            o->sure = n21, o->lo = p[2], o->fill = true;
        return n26 != 0u;
    }
    return false;
}
/* the 32 bits `w` leaves at `addr` (4-byte aligned), when known */
static inline bool f4pm_value_at(const f4_cp_write *w, uint64_t addr, uint32_t *v)
{
    if (addr < w->addr || addr - w->addr > w->sure || w->sure - (addr - w->addr) < 4u)
        return false;
    const uint64_t off = addr - w->addr;
    if (w->fill)
    {
        if (off & 3u)
            return false;
        *v = w->lo;
        return true;
    }
    if (off == 0u)
        *v = w->lo;
    else if (off == 4u)
        *v = w->hi;
    else
        return false;
    return true;
}
static inline bool f4pm_overlaps(const f4_cp_write *w, uint64_t addr)
{
    if (w->span == ~0ull)
        return true;
    return addr + 4u > w->addr && addr < w->addr + w->span;
}
/* one WAIT_REG_MEM against the writers before it (wr[0..nwr), in record order) */
static inline void f4pm_judge_wait(const uint32_t *p, uint32_t size, uint32_t at, const f4_cp_write *wr, uint32_t nwr,
                                   f4_taa_wait *q)
{
    memset(q, 0, sizeof(*q));
    q->at = at;
    q->ctl = size > 1u ? p[1] : 0u;
    if (size != 7u)
    {
        q->why = F4Q_SIZE;
        return;
    }
    q->addr = (uint64_t)p[2] | ((uint64_t)p[3] << 32);
    q->ref = p[4];
    q->mask = p[5];
    q->poll = p[6];
    const uint32_t ctl = p[1];
    /* the functions Mesa names: 3 ==, 4 !=, 5 >=. The others (always, <, <=, >) are only in the Linux header as this
     * file's author remembers it: refused */
    const uint32_t fn = f4pm_wait_func(ctl);
    if ((ctl & ~F4PM_WAIT_CTL_KNOWN) != 0u || fn < 3u || fn > 5u || f4pm_wait_space(ctl) > 1u)
    {
        q->why = F4Q_CTL;
        return;
    }
    if (f4pm_wait_space(ctl) != 1u)
    {
        q->why = F4Q_REG;
        return;
    }
    if (q->addr & 3u)
    {
        q->why = F4Q_ADDR;
        return;
    }
    q->why = F4Q_NOWRITER;
    for (uint32_t k = nwr; k-- > 0u;) /* the LAST writer before the wait decides */
    {
        if (!f4pm_overlaps(&wr[k], q->addr))
            continue;
        q->wr_at = wr[k].at;
        q->wr_op = wr[k].op;
        uint32_t v = 0;
        if (!f4pm_value_at(&wr[k], q->addr, &v))
            q->why = F4Q_UNKVAL;
        else
        {
            q->wr_val = v;
            q->why = f4pm_wait_passes(f4pm_wait_func(ctl), v, q->mask, q->ref) ? F4Q_OK : F4Q_NOTSAT;
        }
        return;
    }
}

/* 0 kept as it is, 1 a compute dispatch, 2 refused by name, 3 unknown. WAIT_REG_MEM 0x3c comes back refused here;
 * f4_taa_walk keeps the ones that pass f4pm_judge_wait */
static inline uint32_t f4_pm4_class(uint32_t op, uint32_t size, uint32_t *flags)
{
    switch (op)
    {
    case 0x15u: /* DISPATCH_DIRECT: x, y, z, the initiator */
        if (size == 5u)
            return 1u;
        break;
    case 0x16u: /* DISPATCH_INDIRECT: the offset, the initiator */
        if (size == 3u)
            return 1u;
        break;
    case 0x10u: /* NOP */
    case 0x11u: /* SET_BASE */
    case 0x68u: /* SET_CONFIG_REG */
    case 0x69u: /* SET_CONTEXT_REG */
    case 0x76u: /* SET_SH_REG */
    case 0x77u: /* SET_SH_REG_OFFSET */
    case 0x79u: /* SET_UCONFIG_REG */
    case 0x7au: /* SET_UCONFIG_REG_INDEX */
    case 0x9bu: /* SET_SH_REG_INDEX */
    case 0x63u: /* the register-table loads (dcbprobe.inc) */
    case 0x64u:
    case 0x9fu:
        return 0u;
    case 0x46u: /* EVENT_WRITE */
    case 0x47u: /* EVENT_WRITE_EOP */
    case 0x48u: /* EVENT_WRITE_EOS */
        *flags |= F4WF_EVENT;
        return 0u;
    case 0x49u:
        *flags |= F4WF_RELEASE;
        return 0u;
    case 0x58u:
        *flags |= F4WF_ACQUIRE;
        return 0u;
    case 0x3fu:
    case 0x33u:
        *flags |= F4WF_IB;
        return 2u;
    case 0x3cu:
    case 0x93u:
        *flags |= F4WF_WAIT;
        return 2u;
    case 0x37u:
        *flags |= F4WF_WRITE;
        return 2u;
    case 0x40u:
        *flags |= F4WF_COPY;
        return 2u;
    case 0x50u: /* DMA_DATA: F4h - kept in its seven-word form (the command processor's own copy / fill) */
        *flags |= F4WF_DMA;
        return size == 7u ? 0u : 2u;
    case 0x41u: /* CP_DMA, the older packet: not seen, its layout not checked here */
        *flags |= F4WF_DMA;
        return 2u;
    case 0x22u:
    case 0x23u:
        *flags |= F4WF_COND;
        return 2u;
    case 0x24u: /* DRAW_INDIRECT */
    case 0x25u: /* DRAW_INDEX_INDIRECT */
    case 0x27u: /* DRAW_INDEX_2 */
    case 0x2cu: /* DRAW_INDIRECT_MULTI */
    case 0x2du: /* DRAW_INDEX_AUTO */
    case 0x2eu: /* DRAW_INDEX_IMMD */
    case 0x30u: /* DRAW_INDEX_MULTI_AUTO */
    case 0x35u: /* DRAW_INDEX_OFFSET_2 */
    case 0x38u: /* DRAW_INDEX_INDIRECT_MULTI */
        *flags |= F4WF_DRAW;
        return 2u;
    default:
        break;
    }
    *flags |= F4WF_UNKNOWN;
    return 3u;
}
static inline void f4_taa_walk(const uint32_t *w, uint64_t n64, f4_taa_rec *r)
{
    memset(r, 0, sizeof(*r));
    r->words = n64 > 0xffffffffull ? 0xffffffffu : (uint32_t)n64;
    if (n64 == 0u || n64 > F4_TAA_MAX_WORDS)
    {
        r->verdict = F4W_LONG;
        return;
    }
    const uint32_t n = (uint32_t)n64;
    uint32_t i = 0;
    bool refused = false;
    f4_cp_write wr[F4_TAA_MAX_WR]; /* the last F4_TAA_MAX_WR writes, oldest first (an older one that fell out can only
                                    * turn a wait into "no writer": refused) */
    uint32_t nwr = 0;
    while (i < n)
    {
        const uint32_t h = w[i];
        const uint32_t type = h >> 30;
        const uint32_t size = (type == 2u || h == F4_NOP1) ? 1u : ((h >> 16) & 0x3fffu) + 2u;
        if (type == 1u || size > n - i)
        {
            r->verdict = F4W_BROKEN;
            r->why_h = h;
            r->why_at = i;
            r->walked = i;
            return;
        }
        r->packets++;
        uint32_t cls = 0u;
        if (h == F4_NOP1)
            r->nop1++;
        else if (type == 2u)
            r->type2++;
        else if (type == 0u)
        {
            r->type0++;
            r->flags |= F4WF_TYPE0;
            cls = 3u;
        }
        else
        {
            const uint32_t op = (h >> 8) & 0xffu;
            if (r->hist[op] != 0xffffu)
                r->hist[op]++;
            if (op == 0x50u && size == 7u) /* F4r: words 2-3 the source, word 6 the byte count */
            {
                if (r->ndma == 0u)
                {
                    r->dma_ctl = w[i + 1u];
                    r->dma_src = (uint64_t)w[i + 2u] | ((uint64_t)w[i + 3u] << 32);
                    r->dma_bytes = w[i + 6u];
                }
                r->ndma++;
            }
            cls = f4_pm4_class(op, size, &r->flags);
            if (cls == 1u)
            {
                if (r->ndisp < F4_TAA_MAX_DISP)
                {
                    r->disp_at[r->ndisp] = i;
                    r->disp_h[r->ndisp] = h;
                    for (uint32_t j = 0; j + 1u < size && j < 4u; j++)
                        r->disp_w[r->ndisp][j] = w[i + 1u + j];
                }
                r->ndisp++;
            }
            else if ((op == 0x3fu || op == 0x33u) && size >= 4u && r->nib < 4u)
            {
                r->ib[r->nib][0] = w[i + 1u];
                r->ib[r->nib][1] = w[i + 2u];
                r->ib[r->nib][2] = w[i + 3u];
                r->nib++;
            }
            else if (op == 0x3cu) /* F4h: kept only when the rule at the head of this file holds */
            {
                f4_taa_wait q;
                f4pm_judge_wait(w + i, size, i, wr, nwr, &q);
                if (r->nwait >= F4_TAA_MAX_WAIT)
                    q.why = F4Q_MANY;
                else
                    r->wait[r->nwait] = q;
                r->nwait++;
                cls = q.why == F4Q_OK ? 0u : 2u;
            }
            else if (cls == 0u && (op == 0x49u || op == 0x50u || op == 0x46u || op == 0x47u || op == 0x48u))
            /* a kept packet that may write memory: every one of them (f4pm_cp_write) */
            {
                f4_cp_write cw;
                if (f4pm_cp_write(w + i, op, size, i, &cw))
                {
                    if (nwr == F4_TAA_MAX_WR)
                    {
                        memmove(&wr[0], &wr[1], sizeof(wr[0]) * (F4_TAA_MAX_WR - 1u));
                        nwr--;
                    }
                    wr[nwr++] = cw;
                }
            }
        }
        if (cls >= 2u && !refused)
        {
            refused = true;
            r->why_h = h;
            r->why_at = i;
        }
        i += size;
    }
    r->walked = n;
    r->verdict = refused ? F4W_REFUSED : r->ndisp == 0u ? F4W_NODISP : r->ndisp > F4_TAA_MAX_DISP ? F4W_MANYDISP : F4W_OK;
}

/* F4q (THIET-KE-F4Q-4K-FG-KIT.md 6.4): the range has the shape a plain frame's has - every packet on the list, exactly
 * two DIRECT dispatches, the render's grid of 8x8 then the output's (240x135 + 320x180 at 1080p -> 1440p, 320x180 +
 * 480x270 at 1440p -> 4K). Worked out from the pair now running, never learnt from a first frame: a chain can come up
 * in the middle of the game's Focus, whose third pass (half the render, /8) makes it three */
static inline bool f4q_shape_ok(const f4_taa_rec *r, uint32_t lw, uint32_t lh, uint32_t ow, uint32_t oh)
{
    if (r->verdict != F4W_OK || r->ndisp != 2u)
        return false;
    const uint32_t g[2][3] = {{(lw + 7u) / 8u, (lh + 7u) / 8u, 1u}, {(ow + 7u) / 8u, (oh + 7u) / 8u, 1u}};
    for (uint32_t d = 0; d < 2u; d++)
    {
        if (((r->disp_h[d] >> 8) & 0xffu) != 0x15u) /* DISPATCH_DIRECT: x, y, z, initiator */
            return false;
        for (uint32_t j = 0; j < 3u; j++)
            if (r->disp_w[d][j] != g[d][j])
                return false;
    }
    return true;
}

/* ---- the census' text (a log only; nothing is decided from it) */
static inline void f4pm_cat(char *buf, size_t cap, size_t *len, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
static inline void f4pm_cat(char *buf, size_t cap, size_t *len, const char *fmt, ...)
{
    if (*len + 1u >= cap)
        return;
    va_list ap;
    va_start(ap, fmt);
    const int k = vsnprintf(buf + *len, cap - *len, fmt, ap);
    va_end(ap);
    if (k > 0)
        *len = *len + (size_t)k < cap ? *len + (size_t)k : cap - 1u;
}
static inline const char *f4pm_event_name(uint32_t e)
{
    switch (e)
    {
    case 0x07u:
        return "CS_PARTIAL_FLUSH";
    case 0x0fu:
        return "VS_PARTIAL_FLUSH";
    case 0x10u:
        return "PS_PARTIAL_FLUSH";
    case 0x14u:
        return "CACHE_FLUSH_AND_INV_TS_EVENT";
    case 0x16u:
        return "CACHE_FLUSH_AND_INV_EVENT";
    case 0x28u:
        return "BOTTOM_OF_PIPE_TS";
    case 0x2bu:
        return "FLUSH_AND_INV_DB_DATA_TS";
    case 0x2cu:
        return "FLUSH_AND_INV_DB_META";
    case 0x2du:
        return "FLUSH_AND_INV_CB_DATA_TS";
    case 0x2eu:
        return "FLUSH_AND_INV_CB_META";
    default:
        return "?";
    }
}
static inline const char *f4pm_op_name(uint32_t op)
{
    switch (op)
    {
    case 0x10u:
        return "NOP";
    case 0x11u:
        return "SET_BASE";
    case 0x15u:
        return "DISPATCH_DIRECT";
    case 0x16u:
        return "DISPATCH_INDIRECT";
    case 0x3cu:
        return "WAIT_REG_MEM";
    case 0x46u:
        return "EVENT_WRITE";
    case 0x47u:
        return "EVENT_WRITE_EOP";
    case 0x48u:
        return "EVENT_WRITE_EOS";
    case 0x49u:
        return "RELEASE_MEM";
    case 0x50u:
        return "DMA_DATA";
    case 0x58u:
        return "ACQUIRE_MEM";
    case 0x63u:
    case 0x64u:
    case 0x9fu:
        return "register-table load";
    case 0x68u:
        return "SET_CONFIG_REG";
    case 0x69u:
        return "SET_CONTEXT_REG";
    case 0x76u:
        return "SET_SH_REG";
    case 0x77u:
        return "SET_SH_REG_OFFSET";
    case 0x79u:
        return "SET_UCONFIG_REG";
    case 0x7au:
        return "SET_UCONFIG_REG_INDEX";
    case 0x93u:
        return "WAIT_REG_MEM64 (the console's)";
    case 0x9bu:
        return "SET_SH_REG_INDEX";
    default:
        return "?";
    }
}
/* one packet (p[0..size), at word `at` of the range) as a line of text; `q`: its verdict when it is a listed wait */
static inline void f4pm_packet_text(const uint32_t *p, uint32_t size, uint32_t at, const f4_taa_wait *q, char *out, size_t cap)
{
    size_t n = 0;
    out[0] = 0;
    const uint32_t h = p[0], type = h >> 30;
    if (h == F4_NOP1 || type == 2u)
    {
        f4pm_cat(out, cap, &n, "word %u: %08x one-word %s", at, h, h == F4_NOP1 ? "NOP" : "type-2 filler");
        return;
    }
    if (type != 3u)
    {
        f4pm_cat(out, cap, &n, "word %u: %08x type-%u packet, %u words", at, h, type, size);
        return;
    }
    const uint32_t op = (h >> 8) & 0xffu;
    f4pm_cat(out, cap, &n, "word %u: %08x %s (opcode %02x, %u words)", at, h, f4pm_op_name(op), op, size);
    if (op == 0x3cu && size == 7u)
    {
        const uint32_t c = p[1];
        f4pm_cat(out, cap, &n,
                 " | control %08x: function %u (%s), mem space %u (%s), operation %u, engine %u (%s)%s | address "
                 "%08x%08x | reference %08x | mask %08x | poll %u",
                 c, f4pm_wait_func(c), k_f4pm_func[f4pm_wait_func(c)], f4pm_wait_space(c),
                 f4pm_wait_space(c) == 0u ? "REGISTER" : f4pm_wait_space(c) == 1u ? "memory" : "?", f4pm_wait_oper(c),
                 f4pm_wait_engine(c), f4pm_wait_engine(c) ? "PFP" : "ME",
                 (c & ~F4PM_WAIT_CTL_KNOWN) ? ", + bits outside the known layout" : "", p[3], p[2], p[4], p[5], p[6]);
        if (q)
        {
            f4pm_cat(out, cap, &n, " | for SKIP: %s", k_f4q_name[q->why < 9u ? q->why : 2u]);
            if (q->wr_op)
                f4pm_cat(out, cap, &n, " - writer: %s at word %u%s", f4pm_op_name(q->wr_op), q->wr_at,
                         q->why == F4Q_UNKVAL ? "" : ", value");
            if (q->wr_op && q->why != F4Q_UNKVAL)
                f4pm_cat(out, cap, &n, " %08x", q->wr_val);
        }
    }
    else if (op == 0x49u && size == 8u)
        f4pm_cat(out, cap, &n,
                 " | event word %08x: event %u (%s), index %u | selector %08x: DST_SEL %u (%s), INT_SEL %u, DATA_SEL %u "
                 "(%s) | address %08x%08x | data %08x %08x (low, high) | word 7 %08x",
                 p[1], f4pm_rel_event(p[1]), f4pm_event_name(f4pm_rel_event(p[1])), f4pm_rel_index(p[1]), p[2],
                 f4pm_rel_dst(p[2]), f4pm_rel_dst(p[2]) == 0u ? "memory" : f4pm_rel_dst(p[2]) == 1u ? "TC_L2" : "?",
                 f4pm_rel_int(p[2]), f4pm_rel_data(p[2]),
                 f4pm_rel_data(p[2]) == 0u   ? "discard"
                 : f4pm_rel_data(p[2]) == 1u ? "the 32-bit value"
                 : f4pm_rel_data(p[2]) == 2u ? "the 64-bit value"
                 : f4pm_rel_data(p[2]) == 3u ? "the timestamp"
                                             : "?",
                 p[4], p[3], p[5], p[6], p[7]);
    else if (op == 0x46u && size >= 2u)
        f4pm_cat(out, cap, &n, " | event word %08x: event %u (%s), index %u", p[1], p[1] & 0x3fu,
                 f4pm_event_name(p[1] & 0x3fu), (p[1] >> 8) & 0xfu);
    else if (op == 0x50u && size == 7u)
        f4pm_cat(out, cap, &n,
                 " | control %08x: engine %u, DST_SEL %u (%s), SRC_SEL %u (%s)%s | source %08x%08x%s | destination "
                 "%08x%08x | command %08x: %u bytes (bits 0-25; %u in bits 0-20)",
                 p[1], p[1] & 1u, f4pm_dma_dst(p[1]),
                 f4pm_dma_dst(p[1]) == 0u ? "address" : f4pm_dma_dst(p[1]) == 1u ? "GDS" : f4pm_dma_dst(p[1]) == 3u ? "address via L2" : "?",
                 f4pm_dma_src(p[1]),
                 f4pm_dma_src(p[1]) == 0u ? "address" : f4pm_dma_src(p[1]) == 1u ? "GDS" : f4pm_dma_src(p[1]) == 2u ? "DATA" : "address via L2",
                 (p[1] >> 31) ? ", CP_SYNC" : "", p[3], p[2], f4pm_dma_src(p[1]) == 2u ? " (word 2 is the value)" : "", p[5],
                 p[4], p[6], p[6] & 0x3ffffffu, p[6] & 0x1fffffu);
    else if (op == 0x58u && size >= 7u)
    {
        f4pm_cat(out, cap, &n, " | CP_COHER_CNTL %08x | size %08x%08x | base %08x%08x | poll %u", p[1], p[3], p[2], p[5],
                 p[4], p[6]);
        if (size >= 8u)
            f4pm_cat(out, cap, &n, " | GCR_CNTL %08x", p[7]);
    }
    else if (op == 0x15u && size == 5u)
        f4pm_cat(out, cap, &n, " | %u x %u x %u, initiator %08x", p[1], p[2], p[3], p[4]);
    else if ((op == 0x76u || op == 0x79u || op == 0x69u || op == 0x68u) && size >= 3u)
        f4pm_cat(out, cap, &n, " | register offset %#x, %u value%s", p[1] & 0xffffu, size - 2u, size == 3u ? "" : "s");
}
