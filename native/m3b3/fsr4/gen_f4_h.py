#!/usr/bin/env python3
"""F4 (FSR4 fork): build fsr4_f4_data.h - the student S3 as three chains: 1920x1080 -> 2560x1440 (S3_stuq, the
kernels F1c/F2b proved against lavapipe and on the game's frames), 1920x1080 -> 3840x2160 (S3_stu4) and 2560x1440 ->
3840x2160 (S3_stu4q) - the same network and weights with the sizes of a 4K output: generated, never run before F4.
The two 4K chains come out as the same SPIR-V (the render size reaches the kernels through the UBO and the
descriptors), so it is embedded once. Plus the two exposure kernels. All as C tables for fsr4_f4.inc.

usage: python3 -I gen_f4_h.py <chain dir> <exposure spv dir> <out .h>
  <chain dir>: m3/make_student_chain.py <dir> runs/s3_t7/best.pt --res stuq,stu4,stu4q --nf 1  (jobs.txt, spv/, in/w_*.bin)

Embedded: the SPIR-V kernels (26 distinct) and the 12 weight buffers (shared by both chains). NOT embedded: the frame inputs, the
UBO and the exposure - in F4 they are the game's own images, a UBO written per frame and a texture the exposure kernels
write. Each binding is named by its role, not by a file.
The generated header holds pieces of the owner's student network: it is gitignored, never committed.
"""
import os
import sys

CHAINS = (("S3_stuq", "1080p -> 1440p"), ("S3_stu4", "1080p -> 2160p"), ("S3_stu4q", "1440p -> 2160p"))
KERNELS = ("pre", "d1", "l2a0", "l2a1", "d2", "l30", "l31", "l32", "u3", "l2b0", "l2b1", "u2", "head")


def die(msg):
    sys.exit("gen_f4_h: " + msg)


def words(path):
    b = open(path, "rb").read()
    if len(b) % 4 or b[:4] != b"\x03\x02\x23\x07":
        die("not SPIR-V: " + path)
    return [int.from_bytes(b[i:i + 4], "little") for i in range(0, len(b), 4)]


def c_words(name, w):
    out = ["static const uint32_t %s[%d] = {" % (name, len(w))]
    for i in range(0, len(w), 12):
        out.append("    " + ", ".join("0x%08xu" % x for x in w[i:i + 12]) + ",")
    out.append("};")
    return "\n".join(out)


def c_bytes(name, b):
    out = ["alignas(16) static const uint8_t %s[%d] = {" % (name, len(b))]
    for i in range(0, len(b), 24):
        out.append("    " + ",".join("%d" % x for x in b[i:i + 24]) + ",")
    out.append("};")
    return "\n".join(out)


def role(chain, p, wt):
    """one binding token of a job line -> (number, kind, role, facts)"""
    n = int(p[0])
    if p[1] == "U":
        return n, "UBO", "F4R_UBO", None
    if p[1] == "S":
        return n, "SAMP", "F4R_SAMP", None
    if p[1] in ("T", "I"):
        w, h, fmt = int(p[2]), int(p[3]), p[4]
        tok = p[5] if p[5] != "-" else p[6]
        kind = "TEX" if p[1] == "T" else "SIMG"
        for suffix, r, want in (("_history.bin", "F4R_HIST", "rgba16f"), ("_reproj.bin", "F4R_REPROJ", "rgba16f"),
                                ("_recurrent.bin", "F4R_RECUR", "rgba8"), ("_out.bin", "F4R_OUT", "rgba16f"),
                                ("seq_velocity.bin", "F4R_VEL", "rg16f"), ("seq_depth.bin", "F4R_DEPTH", "r32f"),
                                ("seq_color.bin", "F4R_COLOR", "rgba16f"), ("seq_exp.bin", "F4R_EXP", "r32f")):
            if tok.endswith(suffix):
                if fmt != want:
                    die("%s: format %s, expected %s" % (tok, fmt, want))
                return n, kind, r, (w, h)
        die("unknown image " + tok)
    size = int(p[1], 0)
    tok = p[2] if p[2] != "-" else p[3]
    if tok.endswith(".scr"):
        return n, "SSBO", "F4R_SCRATCH", size
    if tok.startswith("in/w_"):
        if tok not in wt:
            wt.append(tok)
        return n, "SSBO", "F4R_W + %d" % wt.index(tok), None
    die("unknown buffer " + tok)


def main():
    if len(sys.argv) != 4:
        die(__doc__)
    run, toy, out_h = sys.argv[1:]
    lines = open(os.path.join(run, "jobs.txt")).read().splitlines()
    wt, spv_c, variants, seen = [], [], [], {}
    for chain, what in CHAINS:
        kern, dims, scratch = [], {}, 0
        for k in KERNELS:
            label = "%s_%s_f0" % (k, chain)
            ln = [x.split() for x in lines if x.startswith("run " + label + " ")]
            if len(ln) != 1:
                die("job line " + label)
            t = ln[0]
            if t[2] != "1" or t[4] != "main" or t[7] != "1":
                die("unexpected job line " + label)
            bl = []
            for tok in t[8:]:
                n, kind, r, fact = role(chain, tok.split(":"), wt)
                if r == "F4R_SCRATCH" and fact:
                    scratch = max(scratch, fact)
                if isinstance(fact, tuple):
                    if dims.setdefault(r, fact) != fact:
                        die("%s: %s is %s and %s" % (chain, r, dims[r], fact))
                bl.append((n, kind, r))
            if len(bl) > 12:
                die("more than 12 bindings in " + label)
            w = words(os.path.join(run, t[3]))
            name = seen.setdefault(tuple(w), "f4_spv_%s_%s" % (chain, k))  # the same words: one array
            if name == "f4_spv_%s_%s" % (chain, k):
                spv_c.append(c_words(name, w))
            kern.append((k, name, len(w), int(t[5]), int(t[6]), bl))
        ow, oh = dims["F4R_HIST"]
        lw, lh = dims["F4R_COLOR"]
        for r, want in (("F4R_REPROJ", (ow, oh)), ("F4R_RECUR", (ow, oh)), ("F4R_OUT", (ow, oh)), ("F4R_VEL", (lw, lh)),
                        ("F4R_DEPTH", (lw, lh)), ("F4R_EXP", (1, 1))):
            if dims.get(r) != want:
                die("%s: %s is %s, expected %s" % (chain, r, dims.get(r), want))
        if scratch == 0:
            die(chain + ": no scratch size")
        variants.append((chain, what, ow, oh, lw, lh, scratch, kern))
    if len(wt) != 12:
        die("expected 12 weight buffers, found %d" % len(wt))

    o = ["/* generated by native/m3b3/fsr4/gen_f4_h.py from the student S3 (chains S3_stuq and S3_stu4) - do not edit.",
         " * Holds pieces of the owner's student network: gitignored, never committed. */",
         "#pragma once", ""]
    o.append(c_words("f4_spv_exp_a", words(os.path.join(toy, "f4_exp_a.spv"))))
    o.append(c_words("f4_spv_exp_b", words(os.path.join(toy, "f4_exp_b.spv"))))
    o += spv_c
    wsum = 0
    for i, t in enumerate(wt):
        data = open(os.path.join(run, t), "rb").read()
        wsum += len(data)
        o.append(c_bytes("f4_w_%d" % i, data))
    o.append("")
    # which student this is: make_student_chain.py's own comment lines ("# S3: <best.pt>, step N")
    src = [x[2:].strip() for x in lines if x.startswith("# ") and ".pt" in x]
    if not src:
        die("jobs.txt does not name its checkpoint")
    note = "; ".join(src).replace(chr(92), "/").replace(chr(34), "'")
    o.append("#define F4_WEIGHTS %s%s%s" % (chr(34), note, chr(34)))
    o.append("#define F4_NW %d" % len(wt))
    o.append("#define F4_NKERN %d" % len(KERNELS))
    o.append("#define F4_NVAR %d" % len(variants))
    o.append("static const f4_blob f4_w_tab[F4_NW] = {")
    for i, t in enumerate(wt):
        o.append('    {"%s", f4_w_%d, (uint32_t)sizeof(f4_w_%d)},' % (os.path.basename(t), i, i))
    o.append("};")
    o.append("static const f4_variant f4_var_tab[F4_NVAR] = {")
    for chain, what, ow, oh, lw, lh, scratch, kern in variants:
        o.append('    {"%s", "%s", %du, %du, %du, %du, %du, {' % (chain, what, ow, oh, lw, lh, scratch))
        for k, name, nw, gx, gy, bl in kern:
            bs = ", ".join("{%d, F4K_%s, %s}" % b for b in bl)
            o.append('        {"%s", %s, %du, %du, %du, %du, {%s}},' % (k, name, nw, gx, gy, len(bl), bs))
        o.append("    }},")
    o.append("};")
    o.append("")
    open(out_h, "w").write("\n".join(o))
    print("gen_f4_h: %d chains x %d kernels (%d distinct SPIR-V), %d weight buffers (%d bytes) -> %s" % (
        len(variants), len(KERNELS), len(spv_c), len(wt), wsum, out_h))
    print("  weights: " + note)
    for chain, what, ow, oh, lw, lh, scratch, kern in variants:
        own = ow * oh * (8 + 8 + 4) + scratch
        print("  %-8s %s: scratch %d bytes, own images + scratch %.1f MB" % (chain, what, scratch, own / 1e6))


main()
