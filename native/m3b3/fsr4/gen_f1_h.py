#!/usr/bin/env python3
"""F1 (FSR4 fork): build fsr4_f1_data.h - the student chain S3_stuq (frame 0 of make_student_chain.py's run) plus the
three FP16 toy kernels, as C tables for fsr4_f1.inc.

usage: python3 -I gen_f1_h.py <run14 dir> <toy spv dir> <out .h>

What the chain reads:
  embedded in the module: the 13 SPIR-V kernels, their weights, the UBO and the exposure (all small);
  from the PS5's /data/fsr4/f1/ at run time: the three 1080p frame inputs (33 MB; zeros if a file is missing);
  zero-filled: the history, the recurrent state and the scratch buffer (the run's own `zeros` lines);
  written back: the chain's 1440p output, to /data/fsr4/f1/out.bin, to compare with the lavapipe run.
The generated header holds pieces of the owner's student network: it is gitignored, never committed.
"""
import os
import sys

FMT = {"rgba16f": ("VK_FORMAT_R16G16B16A16_SFLOAT", 8), "rg16f": ("VK_FORMAT_R16G16_SFLOAT", 4),
       "r32f": ("VK_FORMAT_R32_SFLOAT", 4), "rgba8": ("VK_FORMAT_R8G8B8A8_UNORM", 4),
       "rgba32f": ("VK_FORMAT_R32G32B32A32_SFLOAT", 16), "rg32f": ("VK_FORMAT_R32G32_SFLOAT", 8)}
PS5_DIR = "/data/fsr4/f1/"
FROM_FILE = {"in/q0/seq_color.bin", "in/q0/seq_velocity.bin", "in/q0/seq_depth.bin"}
DUMP_DIR = "/data/fsr4/f2/"  # F2 (F1c before): what the chain writes, read back after the first run
DUMP = {"st/S3_stuq_out.bin": "c_out.bin", "st/S3_stuq_reproj.bin": "c_reproj.bin",
        "st/S3_stuq_history.bin": "c_history.bin", "st/S3_stuq_recurrent.bin": "c_recurrent.bin"}
F1B_TESTS = ("fetch", "store16", "store8", "sample", "quad", "lds", "ubo")
USE = {"ssbo": 1, "ubo": 2, "simg": 4, "tex": 8, "samp": 16}


def die(msg):
    sys.exit("gen_f1_h: " + msg)


def parse_bind(tok):
    p = tok.split(":")
    n = int(p[0])
    if p[1] == "U":
        return dict(n=n, kind="ubo", path=p[2], out="-")
    if p[1] == "S":
        return dict(n=n, kind="samp", path=p[2], out="-")
    if p[1] in ("T", "I"):
        fmt = p[4]
        if fmt not in FMT:
            die("format " + fmt)
        return dict(n=n, kind="tex" if p[1] == "T" else "simg", w=int(p[2]), h=int(p[3]), fmt=fmt, path=p[5], out=p[6])
    return dict(n=n, kind="ssbo", size=int(p[1], 0), path=p[2], out=p[3])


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
    # 4-byte aligned (the module copies it into mapped memory with memcpy, any alignment works)
    out = ["alignas(16) static const uint8_t %s[%d] = {" % (name, len(b))]
    for i in range(0, len(b), 24):
        out.append("    " + ",".join("%d" % x for x in b[i:i + 24]) + ",")
    out.append("};")
    return "\n".join(out)


def main():
    if len(sys.argv) != 4:
        die(__doc__)
    run, toy, out_h = sys.argv[1:]
    lines = open(os.path.join(run, "jobs.txt")).read().splitlines()
    zeros = {}
    for ln in lines:
        t = ln.split()
        if len(t) == 3 and t[0] == "zeros":
            zeros[t[1]] = int(t[2])
    jobs, on = [], False
    for ln in lines:
        t = ln.split()
        if not t:
            continue
        if t[0] == "run" and t[1] == "pre_S3_stuq_f0":
            on = True
        if on and t[0] == "run":
            if t[2] != "1" or t[4] != "main":
                die("unexpected job line " + ln[:80])
            jobs.append(dict(label=t[1], spv=t[3], g=(int(t[5]), int(t[6]), int(t[7])), b=[parse_bind(x) for x in t[8:]]))
        if on and t[0] == "drop":
            break
    if len(jobs) != 13:
        die("expected 13 S3_stuq f0 jobs, found %d" % len(jobs))

    # resources by file token; an image or buffer is the same object wherever its token appears (in or out)
    res, order = {}, []

    def get(token, b):
        if token not in res:
            r = dict(token=token, use=0, init="none", bytes=0, w=0, h=0, fmt=None, type=None)
            res[token] = r
            order.append(token)
        r = res[token]
        r["use"] |= USE[b["kind"]]
        if b["kind"] in ("tex", "simg"):
            if r["type"] not in (None, "img") or (r["fmt"] and (r["fmt"], r["w"], r["h"]) != (b["fmt"], b["w"], b["h"])):
                die("inconsistent image " + token)
            r.update(type="img", fmt=b["fmt"], w=b["w"], h=b["h"], bytes=b["w"] * b["h"] * FMT[b["fmt"]][1])
        elif b["kind"] == "samp":
            r.update(type="samp")
        else:
            if r["type"] not in (None, "buf"):
                die("inconsistent buffer " + token)
            r["type"] = "buf"
            size = b.get("size", 0)
            if size == 0 and b["path"] != "-":
                size = os.path.getsize(os.path.join(run, b["path"])) if not b["path"].startswith("st/") else res[token]["bytes"]
            r["bytes"] = max(r["bytes"], size)
        return order.index(token)

    kern = []
    for j in jobs:
        bl = []
        for b in j["b"]:
            if b["kind"] == "samp":
                token = "sampler:" + b["path"]
            else:
                token = b["path"] if b["path"] != "-" else b["out"]
            if token == "-":
                die("binding with neither input nor output in " + j["label"])
            bl.append((b["n"], b["kind"], get(token, b)))
        kern.append((j, bl))

    blobs = []
    for t in order:
        r = res[t]
        if r["type"] == "samp":
            r["init"] = "none"
        elif t in zeros:
            r["init"] = "zero"
            if zeros[t] != r["bytes"]:
                die("zeros size %d != %d for %s" % (zeros[t], r["bytes"], t))
        elif t in FROM_FILE:
            r["init"] = "file"
            if os.path.getsize(os.path.join(run, t)) != r["bytes"]:
                die("size of " + t)
        elif t.startswith("in/"):
            data = open(os.path.join(run, t), "rb").read()
            if len(data) != r["bytes"]:
                die("size of %s: %d != %d" % (t, len(data), r["bytes"]))
            r["init"] = "embed"
            r["blob"] = "f1_dat_%d" % len(blobs)
            blobs.append((r["blob"], data))
        elif t.endswith(".scr"):
            r["init"] = "zero"  # the scratch: fsr4bench creates it zeroed (43:<size>:-:...)
        else:
            r["init"] = "none"  # written before it is read (reproj, out)

    spvs, spv_names = {}, []
    for j, _ in kern:
        if j["spv"] not in spvs:
            spvs[j["spv"]] = "f1_spv_%d" % len(spv_names)
            spv_names.append(j["spv"])

    o = ["/* generated by native/m3b3/fsr4/gen_f1_h.py from the student run (S3_stuq, frame 0) - do not edit.",
         " * Holds pieces of the owner's student network: gitignored, never committed. */",
         "#pragma once", ""]
    for name in ("num16", "tput16", "tput32"):
        o.append(c_words("f1_toy_%s" % name, words(os.path.join(toy, "f1_%s.spv" % name))))
    for name in F1B_TESTS:  # F1b: the image, subgroup, shared-memory and UBO checks
        o.append(c_words("f1b_spv_%s" % name, words(os.path.join(toy, "f1b_%s.spv" % name))))
    o.append(c_words("f2_spv_copy", words(os.path.join(toy, "f2_copy.spv"))))  # F2: the game's images into ours
    for p in spv_names:
        o.append(c_words(spvs[p], words(os.path.join(run, p))))
    for name, data in blobs:
        o.append(c_bytes(name, data))
    o.append("")
    o.append("static const f1_res f1_res_tab[] = {")
    for t in order:
        r = res[t]
        typ = {"buf": "F1R_BUF", "img": "F1R_IMG", "samp": "F1R_SAMP"}[r["type"]]
        init = {"none": "F1I_NONE", "zero": "F1I_ZERO", "embed": "F1I_EMBED", "file": "F1I_FILE"}[r["init"]]
        fmt = FMT[r["fmt"]][0] if r["fmt"] else "VK_FORMAT_UNDEFINED"
        path = '"%s%s"' % (PS5_DIR, os.path.basename(t)) if r["init"] == "file" else "nullptr"
        dump = '"%s%s"' % (DUMP_DIR, DUMP[t]) if t in DUMP else "nullptr"
        o.append('    {"%s", %s, %s, %du, %du, %du, %s, %uu, %s, %s, %s},' % (
            t, typ, init, r["use"], r["w"], r["h"], fmt, r["bytes"], r.get("blob", "nullptr"), path, dump))
    o.append("};")
    o.append("static const f1_kern f1_kern_tab[] = {")
    for j, bl in kern:
        bs = ", ".join("{%d, F1K_%s, %d}" % (n, k.upper(), ri) for n, k, ri in bl)
        o.append('    {"%s", %s, %d, %d, %d, %d, %d, {%s}},' % (
            j["label"], spvs[j["spv"]], len(words(os.path.join(run, j["spv"]))), j["g"][0], j["g"][1], j["g"][2], len(bl), bs))
    o.append("};")
    o.append("#define F1_NRES %d" % len(order))
    o.append("#define F1_NKERN %d" % len(kern))
    o.append("#define F1_MAXB %d" % max(len(bl) for _, bl in kern))
    o.append("")
    open(out_h, "w").write("\n".join(o))
    total = sum(r["bytes"] for r in res.values())
    print("gen_f1_h: %d kernels, %d resources (%.1f MB on the GPU), %d spv, %d embedded blobs (%d bytes) -> %s" % (
        len(kern), len(order), total / 1e6, len(spv_names), len(blobs), sum(len(d) for _, d in blobs), out_h))
    for t in order:
        r = res[t]
        print("  %-28s %-4s %-5s use=%2d %5dx%-5d %-8s %10d" % (t, r["type"], r["init"], r["use"], r["w"], r["h"],
                                                          r["fmt"] or "-", r["bytes"]))


main()
