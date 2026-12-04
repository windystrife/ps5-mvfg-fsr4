#!/usr/bin/env python3
"""F4c (FSR4 fork): the TEACHER chain's job lines and files for gen_f4_h.py - FSR4-Lite FP16, chain fp16P5h of
ps5-fsr4-lite/p2/ps5/make_ps5_bench.py (CHAINS: ConvNeXt W2, FasterNet g0L, conv2s2 g0L, post g0Ld, pre g5h), as
size pairs: 1920x1080 -> 2560x1440 (P5h_q: exactly the bench's fp16P5hq, measured on the console), 1920x1080 ->
3840x2160 (P5h_4), 2560x1440 -> 3840x2160 (P5h_4q), and (F4d) 2240x1260 / 2112x1188 / 1984x1116 -> 2560x1440
(P5h_60 / P5h_55 / P5h_52: the game's launch render profiles).

All three use the passes_2160 kernels: their tensors are laid out for a 3840x2160 output (scratch 82,944,000 bytes),
and the FSR4 runtime dispatches them over the output's region only - 2/3 of the grid at 1440p (the bench), all of it at
2160p (never run before F4c). Every kernel returns outside its own tensor (p.x >= W || p.y >= H), pre and post outside
the UBO's width / height, so a grid rounded up to whole tiles writes nothing out of place.

Nothing is run and no frame inputs are made: gen_f4_h.py reads jobs.txt, spv/ and in/w_*.bin only. make_ps5_bench.py
is imported, not changed; its kern() / pre_kernel() / post_kernel() / wts() choose the files.

usage (WSL): python3 make_teacher_chain.py <out dir> [<ps5-fsr4-lite root>]
"""
import hashlib
import os
import shutil
import sys

ROOT = sys.argv[2] if len(sys.argv) > 2 else '/mnt/d/Claude/portable-setup/ps5-fsr4-lite'
BASE = 'fp16P5h'
# name, output, render, the share of the 4K grid the passes run over
PAIRS = (('P5h_q', 2560, 1440, 1920, 1080, 2.0 / 3.0),
         ('P5h_4', 3840, 2160, 1920, 1080, 1.0),
         ('P5h_4q', 3840, 2160, 2560, 1440, 1.0),
         # F4d: 1440p output from the game's launch render profiles (native/one/patches.inc gp_res_profile: BALANCED,
         # FAST, PERF). The same kernels and grids as P5h_q: the render size reaches pre / post through the UBO
         # (width_lr, height_lr, the scales) and the descriptors only
         ('P5h_60', 2560, 1440, 2240, 1260, 2.0 / 3.0),
         ('P5h_55', 2560, 1440, 2112, 1188, 2.0 / 3.0),
         ('P5h_52', 2560, 1440, 1984, 1116, 2.0 / 3.0))


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    out = os.path.abspath(sys.argv[1])
    os.chdir(os.path.join(ROOT, 'p2'))   # make_ps5_bench.py's paths (data/, spv/) are relative to p2/
    sys.path.insert(0, os.path.join(ROOT, 'p2', 'ps5'))
    import make_ps5_bench as B
    for d in ('spv', 'in'):
        os.makedirs(os.path.join(out, d), exist_ok=True)
    kernels, weights, lines = set(), set(), []
    for c, OW, OH, LW, LH, frac in PAIRS:
        r = dict(B.RES[1440], OW=OW, OH=OH, LW=LW, LH=LH, frac=frac)   # T = R = '2160', SCR 82944000
        assert r['T'] == '2160' and OH % 16 == 0
        gx, gy = -(-OW // 16), -(-OH // 16)
        S, IN = f'st/{c}', 'in/x0'
        pre = B.pre_kernel(BASE, r)
        kernels.add(pre)
        lines.append(
            f'run pre_{c}_f0 1 {pre} main {gx} {gy} 1 0:T:{OW}:{OH}:rgba16f:{S}_history.bin:- '
            f'1:T:{LW}:{LH}:rg16f:{IN}/seq_velocity.bin:- 2:T:{LW}:{LH}:r32f:{IN}/seq_depth.bin:- '
            f'3:T:{LW}:{LH}:rgba16f:{IN}/seq_color.bin:- 4:T:{OW}:{OH}:rgba8:{S}_recurrent.bin:- '
            f'6:T:1:1:r32f:in/seq_exp.bin:- 35:I:{OW}:{OH}:rgba16f:-:{S}_reproj.bin '
            f'43:{r["SCR"]}:-:{S}.scr 64:U:{IN}/seq_ubo.bin 80:S:linear')
        for p in range(1, 13):
            spv, entry, (px, py) = B.kern(BASE, p, r)
            assert entry == 'main'
            kernels.add(spv)
            w = B.wts(spv)
            assert w, spv
            weights.add(w)
            lines.append(f'run p{p}_{c}_f0 1 {spv} main {px} {py} 1 70:0:{w[0]}:- 3:0:{S}.scr:{S}.scr')
        post = B.post_kernel(BASE, r)
        kernels.add(post)
        w = B.wts(post)
        assert w, post
        weights.add(w)
        lines.append(
            f'run post_{c}_f0 1 {post} main {gx} {gy} 1 70:0:{w[0]}:- 43:0:{S}.scr:- '
            f'3:T:{LW}:{LH}:rgba16f:{IN}/seq_color.bin:- 6:T:1:1:r32f:in/seq_exp.bin:- '
            f'9:T:{OW}:{OH}:rgba16f:{S}_reproj.bin:- 33:I:{OW}:{OH}:rgba16f:-:{S}_history.bin '
            f'34:I:{OW}:{OH}:rgba16f:-:{S}_out.bin 38:I:{OW}:{OH}:rgba8:-:{S}_recurrent.bin 64:U:{IN}/seq_ubo.bin')
    h = hashlib.sha256()
    for k in sorted(kernels):
        shutil.copy(k, os.path.join(out, 'spv', os.path.basename(k)))
        h.update(open(k, 'rb').read())
    wbytes = 0
    for dst, src in sorted(weights):
        shutil.copy(src, os.path.join(out, dst))
        h.update(open(src, 'rb').read())
        wbytes += os.path.getsize(src)
    head = ['# fsr4bench-style jobs: the FSR4-Lite FP16 teacher for F4c, chains %s (native/m3b3/fsr4/make_teacher_chain.py)'
            % ','.join(p[0] for p in PAIRS),
            '# FULL: FSR4-Lite FP16 teacher %s (make_ps5_bench.py: %s; FSR4 v07 i8 quality model, passes_2160 kernels), '
            '%d kernels + %d weight buffers of %d bytes, sha256 %s, from %s/p2'
            % (BASE, ' / '.join(B.CHAINS[BASE][:5]), len(kernels), len(weights), wbytes, h.hexdigest()[:8], ROOT)]
    open(os.path.join(out, 'jobs.txt'), 'w').write('\n'.join(head + lines) + '\n')
    print(head[1][2:])
    print(f'{out}: {len(lines)} job lines, {len(kernels)} kernels, {len(weights)} weight buffers ({wbytes} bytes)')


main()
