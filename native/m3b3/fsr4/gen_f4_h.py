#!/usr/bin/env python3
"""F4 / F4c (FSR4 fork): build fsr4_f4_data.h - the chains fsr4_f4.inc can put on screen, as C tables.

The STUDENT S3 (menu: FSR4), 13 kernels: 1920x1080 -> 2560x1440 (S3_stuq, the kernels F1c/F2b proved against lavapipe
and on the game's frames), 1920x1080 -> 3840x2160 (S3_stu4) and 2560x1440 -> 3840x2160 (S3_stu4q).
The TEACHER, FSR4-Lite FP16 fp16P5h (menu: FSR4 FULL), 14 kernels: the same three pairs (P5h_q, P5h_4, P5h_4q).
In both families the two 4K chains come out as the same SPIR-V (the render size reaches the kernels through the UBO
and the descriptors), and identical SPIR-V is embedded once. Plus the exposure kernel (F4f: one, f4_exp.comp).

usage: python3 -I gen_f4_h.py <student dir> <teacher dir> <exposure spv dir> <out .h>
  <student dir>: m3/make_student_chain.py <dir> runs/s3_t7/best.pt --res
                 stuq,stu4,stu4q,stu60,stu55,stu52,stu33,stu4u,stu460,stu455,stu452,stun --nf 1 --keep-alpha  (jobs.txt, spv/, in/w_*.bin)
  <teacher dir>: fsr4/make_teacher_chain.py <dir> --keep-alpha                                    (the same three)
  --keep-alpha (F4e): each chain's last kernel keeps the alpha the game's TAA wrote into its output this frame (it
  stored 0 up to F4d); nothing here depends on it - the output image was a storage image before and still is.

Embedded: the SPIR-V kernels and the weight buffers of both families. NOT embedded: the frame inputs, the UBO and the
exposure - in F4 they are the game's own images, a UBO written per frame and a texture the exposure kernels write.
Each binding is named by its role, not by a file; a binding of a job line that the kernel itself does not declare is
left out, one the kernel declares without a job token stops the build.
The generated header holds pieces of the owner's student network and of FSR4: it is gitignored, never committed.
"""
import os
import sys

SK = ("pre", "d1", "l2a0", "l2a1", "d2", "l30", "l31", "l32", "u3", "l2b0", "l2b1", "u2", "head")
TK = ("pre",) + tuple("p%d" % i for i in range(1, 13)) + ("post",)
# family (0 student, 1 teacher), chain, what, its kernels in run order
CHAINS = ((0, "S3_stuq", "1080p -> 1440p", SK), (0, "S3_stu4", "1080p -> 2160p", SK), (0, "S3_stu4q", "1440p -> 2160p", SK),
          (1, "P5h_q", "1080p -> 1440p", TK), (1, "P5h_4", "1080p -> 2160p", TK), (1, "P5h_4q", "1440p -> 2160p", TK),
          # F4d: the game's launch render profiles (BALANCED 2240x1260, FAST 2112x1188, PERF 1984x1116) -> 1440p
          (0, "S3_stu60", "1260p -> 1440p", SK), (0, "S3_stu55", "1188p -> 1440p", SK), (0, "S3_stu52", "1116p -> 1440p", SK),
          (1, "P5h_60", "1260p -> 1440p", TK), (1, "P5h_55", "1188p -> 1440p", TK), (1, "P5h_52", "1116p -> 1440p", TK),
          # F4g: 1280x720 in (the launch value PERF 720P, or the live Render row's 720P) -> 1440p, 2.0x
          (0, "S3_stu33", "720p -> 1440p", SK), (1, "P5h_33", "720p -> 1440p", TK),
          # ... and -> 4K, 3.0x (FSR4's Ultra Performance ratio; the live path's QUALITY launch + Output 4K + Render
          # 720P). The student was trained for 1.333x-2.0x: its 3.0x chain runs outside that range (fsr4_f4.inc says so)
          (0, "S3_stu4u", "720p -> 2160p", SK), (1, "P5h_4u", "720p -> 2160p", TK),
          # F4j: the launch render profiles -> 4K (the live Output row opens at every launch, upscale_live.inc)
          (0, "S3_stu460", "1260p -> 2160p", SK), (0, "S3_stu455", "1188p -> 2160p", SK),
          (0, "S3_stu452", "1116p -> 2160p", SK),
          (1, "P5h_460", "1260p -> 2160p", TK), (1, "P5h_455", "1188p -> 2160p", TK), (1, "P5h_452", "1116p -> 2160p", TK),
          # F4m: render = output 1440p - FSR4 as native AA (QUALITY 1440P launch, Render 1440P); same kernels as *_q
          (0, "S3_stun", "1440p -> 1440p (native AA)", SK), (1, "P5h_n", "1440p -> 1440p (native AA)", TK))


def die(msg):
    sys.exit("gen_f4_h: " + msg)


def words(path):
    b = open(path, "rb").read()
    if len(b) % 4 or b[:4] != b"\x03\x02\x23\x07":
        die("not SPIR-V: " + path)
    return [int.from_bytes(b[i:i + 4], "little") for i in range(0, len(b), 4)]


def spv_bindings(w):
    """the binding numbers a SPIR-V module declares (OpDecorate ... Binding n)"""
    out, i = set(), 5
    while i < len(w):
        n, op = w[i] >> 16, w[i] & 0xffff
        if n == 0:
            die("bad SPIR-V")
        if op == 71 and n >= 4 and w[i + 2] == 33:
            out.add(w[i + 3])
        i += n
    return out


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


def role(run, p, wt):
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
        if (run, tok) not in wt:
            wt.append((run, tok))
        return n, "SSBO", "F4R_W + %d" % wt.index((run, tok)), None
    die("unknown buffer " + tok)


def main():
    if len(sys.argv) != 5:
        die(__doc__)
    runs, toy, out_h = sys.argv[1:3], sys.argv[3], sys.argv[4]
    jobs = [open(os.path.join(r, "jobs.txt")).read().splitlines() for r in runs]
    wt, spv_c, variants, seen = [], [], [], {}
    for fam, chain, what, kernels in CHAINS:
        run, lines = runs[fam], jobs[fam]
        kern, dims, scratch = [], {}, 0
        for k in kernels:
            label = "%s_%s_f0" % (k, chain)
            ln = [x.split() for x in lines if x.startswith("run " + label + " ")]
            if len(ln) != 1:
                die("job line " + label)
            t = ln[0]
            if t[2] != "1" or t[4] != "main" or t[7] != "1":
                die("unexpected job line " + label)
            w = words(os.path.join(run, t[3]))
            declared = spv_bindings(w)
            bl = []
            for tok in t[8:]:
                if int(tok.split(":")[0]) not in declared:
                    continue  # a bench binding the kernel does not use
                n, kind, r, fact = role(run, tok.split(":"), wt)
                if r == "F4R_SCRATCH" and fact:
                    scratch = max(scratch, fact)
                if isinstance(fact, tuple):
                    if dims.setdefault(r, fact) != fact:
                        die("%s: %s is %s and %s" % (chain, r, dims[r], fact))
                bl.append((n, kind, r))
            if declared != set(b[0] for b in bl):
                die("%s: the kernel declares bindings %s, the job line gives %s" % (label, sorted(declared),
                                                                                  sorted(b[0] for b in bl)))
            if len(bl) > 12:
                die("more than 12 bindings in " + label)
            name = seen.setdefault(tuple(w), "f4_spv_%s_%s" % (chain, k))  # the same words: one array
            if name == "f4_spv_%s_%s" % (chain, k):
                spv_c.append(c_words(name, w))
            kern.append((k, name, len(w), int(t[5]), int(t[6]), bl))
        # only the first and the last kernel may touch the images and the UBO (fsr4_f4.inc: their sets are per block)
        for k, name, nw, gx, gy, bl in kern[1:-1]:
            if any(not (b[2] == "F4R_SCRATCH" or b[2].startswith("F4R_W")) for b in bl):
                die("%s %s: a middle kernel with more than scratch and weights" % (chain, k))
        ow, oh = dims["F4R_HIST"]
        lw, lh = dims["F4R_COLOR"]
        for r, want in (("F4R_REPROJ", (ow, oh)), ("F4R_RECUR", (ow, oh)), ("F4R_OUT", (ow, oh)), ("F4R_VEL", (lw, lh)),
                        ("F4R_DEPTH", (lw, lh)), ("F4R_EXP", (1, 1))):
            if dims.get(r) != want:
                die("%s: %s is %s, expected %s" % (chain, r, dims.get(r), want))
        if scratch == 0:
            die(chain + ": no scratch size")
        variants.append((chain, what, fam, ow, oh, lw, lh, scratch, kern))
    nstu = len([1 for run, t in wt if run == runs[0]])
    if nstu == 0 or nstu % 12:   # 12 per checkpoint: 24 when the native AA chain has its own (--native-ckpt, t10n)
        die("expected 12 or 24 student weight buffers, found %d" % nstu)
    maxk = max(len(v[8]) for v in variants)

    o = ["/* generated by native/m3b3/fsr4/gen_f4_h.py from the student S3 and the FSR4-Lite FP16 teacher - do not edit.",
         " * Holds pieces of the owner's student network and of FSR4: gitignored, never committed. */",
         "#pragma once", ""]
    o.append(c_words("f4_spv_exp", words(os.path.join(toy, "f4_exp.spv"))))
    o.append(c_words("f4_spv_rcas", words(os.path.join(toy, "f4_rcas.spv"))))  # F4l: FSR4's own RCAS
    o += spv_c
    wsum = [0, 0]
    for i, (run, t) in enumerate(wt):
        data = open(os.path.join(run, t), "rb").read()
        wsum[runs.index(run)] += len(data)
        o.append(c_bytes("f4_w_%d" % i, data))
    o.append("")
    # which networks these are: the generators' own comment lines ("# S3: <best.pt>, step N", "# FULL: ...")
    notes = []
    for lines, key in ((jobs[0], ".pt"), (jobs[1], "# FULL:")):
        src = [x[2:].strip() for x in lines if x.startswith("# ") and key in x]
        if not src:
            die("jobs.txt does not name its source")
        notes.append("; ".join(src).replace(chr(92), "/").replace(chr(34), "'"))
    o.append("#define F4_WEIGHTS %s%s%s" % (chr(34), notes[0], chr(34)))
    o.append("#define F4_TEACHER %s%s%s" % (chr(34), notes[1], chr(34)))
    # F4m native AA (make_teacher_chain.py --native-n): P5h_n runs FSR4's own Native AA model (its kernels are n_*.spv)
    nat = [x for x in jobs[1] if x.startswith("run pre_P5h_n_f0 ")]
    o.append("#define F4_TEACHER_NATIVE_N %d" % (1 if nat and nat[0].split()[3].startswith("spv/n_") else 0))
    # ... and a student checkpoint was trained at render scale 1.0 too (make_student_chain.py: "trained scales 1/...", the
    # one checkpoint or the native AA chain's own --native-ckpt)
    sc = [x for part in notes[0].split("trained scales ")[1:] for x in part.split(",")[0].split(";")[0].split("/")]
    o.append("#define F4_STU_NATIVE %d" % (1 if any(abs(float(x) - 1.0) < 1e-6 for x in sc) else 0))
    o.append("#define F4_NW %d" % len(wt))
    o.append("#define F4_MAXK %d" % maxk)
    o.append("#define F4_NVAR %d" % len(variants))
    o.append("static const f4_blob f4_w_tab[F4_NW] = {")
    for i, (run, t) in enumerate(wt):
        o.append('    {"%s", f4_w_%d, (uint32_t)sizeof(f4_w_%d)},' % (os.path.basename(t), i, i))
    o.append("};")
    o.append("static const f4_variant f4_var_tab[F4_NVAR] = {")
    for chain, what, fam, ow, oh, lw, lh, scratch, kern in variants:
        o.append('    {"%s", "%s", %d, %du, %du, %du, %du, %du, %d, {' % (chain, what, fam, ow, oh, lw, lh, scratch, len(kern)))
        for k, name, nw, gx, gy, bl in kern:
            bs = ", ".join("{%d, F4K_%s, %s}" % b for b in bl)
            o.append('        {"%s", %s, %du, %du, %du, %du, {%s}},' % (k, name, nw, gx, gy, len(bl), bs))
        o.append("    }},")
    o.append("};")
    o.append("")
    open(out_h, "w").write("\n".join(o))
    print("gen_f4_h: %d chains (%d distinct SPIR-V), weight buffers: student %d (%d bytes), teacher %d (%d bytes) -> %s" % (
        len(variants), len(spv_c), nstu, wsum[0], len(wt) - nstu, wsum[1], out_h))
    print("  student weights: " + notes[0])
    print("  teacher: " + notes[1])
    for chain, what, fam, ow, oh, lw, lh, scratch, kern in variants:
        own = ow * oh * (8 + 8 + 4) + scratch
        print("  %-8s %s: %d kernels, scratch %d bytes, own images + scratch %.1f MB (%.1f MiB)" % (
            chain, what, len(kern), scratch, own / 1e6, own / 1048576.0))


main()
