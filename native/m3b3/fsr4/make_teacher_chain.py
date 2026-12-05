#!/usr/bin/env python3
"""F4c (FSR4 fork): the TEACHER chain's job lines and files for gen_f4_h.py - FSR4-Lite FP16, chain fp16P5h of
ps5-fsr4-lite/p2/ps5/make_ps5_bench.py (CHAINS: ConvNeXt W2, FasterNet g0L, conv2s2 g0L, post g0Ld, pre g5h), as
size pairs: 1920x1080 -> 2560x1440 (P5h_q: exactly the bench's fp16P5hq, measured on the console), 1920x1080 ->
3840x2160 (P5h_4), 2560x1440 -> 3840x2160 (P5h_4q), and (F4d) 2240x1260 / 2112x1188 / 1984x1116 -> 2560x1440
(P5h_60 / P5h_55 / P5h_52: the game's launch render profiles), and (F4g) 1280x720 -> 2560x1440 (P5h_33) and
-> 3840x2160 (P5h_4u).

All three use the passes_2160 kernels: their tensors are laid out for a 3840x2160 output (scratch 82,944,000 bytes),
and the FSR4 runtime dispatches them over the output's region only - 2/3 of the grid at 1440p (the bench), all of it at
2160p (never run before F4c). Every kernel returns outside its own tensor (p.x >= W || p.y >= H), pre and post outside
the UBO's width / height, so a grid rounded up to whole tiles writes nothing out of place.

Nothing is run and no frame inputs are made: gen_f4_h.py reads jobs.txt, spv/ and in/w_*.bin only. make_ps5_bench.py
is imported, not changed; its kern() / pre_kernel() / post_kernel() / wts() choose the files.

--keep-alpha (F4e): the post kernel keeps the alpha the output image holds - the chain overwrites the game's own TAA
output, whose alpha the game filled this frame. The kernel is generated again by p2/gen_convnext_fp16.py with the
arguments p2/run_2160.sh made post2160_g0Ld with, plus --keep-alpha, and compiled here (glslangValidator, spirv-val;
it keeps its file name, so the job lines stay the same). Checked on the way: the generator without the flag still
writes the bench's post2160_g0Ld.comp and weights byte for byte. Every other kernel and all weights are copied as before.

--native-n (F4m native AA, 12-05, the owner: "Gop native AA"): the native AA pair P5h_n runs FSR4's own Native AA model
(fsr4_model_v07_i8_native) instead of the quality model: its 14 kernels and weights come from p2/model_native/ (made by
p2/run_model_2160.sh MODEL=native OUT=model_native: the same generator commands as the quality model's files, which
that script reproduces byte for byte with MODEL=quality), named n_<kernel>.spv / w_n_<name>.bin here. Every other pair
keeps the quality model.

usage (WSL): python3 make_teacher_chain.py <out dir> [<ps5-fsr4-lite root>] [--keep-alpha] [--native-n]
"""
import hashlib
import os
import shutil
import subprocess
import sys

KEEP_ALPHA = '--keep-alpha' in sys.argv[1:]
NATIVE_N = '--native-n' in sys.argv[1:]
MODEL_DIR = {'quality': '', 'native': 'model_native/'}   # each model's kernels and weights, relative to p2/
ARGS = [x for x in sys.argv[1:] if not x.startswith('--')]
ROOT = ARGS[1] if len(ARGS) > 1 else '/mnt/d/Claude/portable-setup/ps5-fsr4-lite'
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
         ('P5h_52', 2560, 1440, 1984, 1116, 2.0 / 3.0),
         # F4g: 1280x720 in (the launch value PERF 720P, or the live Render row's 720P) -> 1440p, 2.0x. As P5h_q
         ('P5h_33', 2560, 1440, 1280, 720, 2.0 / 3.0),
         # ... and -> 4K, 3.0x (FSR4's own Ultra Performance ratio). As P5h_4 / P5h_4q: all of the 4K grid
         ('P5h_4u', 3840, 2160, 1280, 720, 1.0),
         # F4j: the launch render profiles (BALANCED, FAST, PERF 1116P) -> 4K: the live Output row opens at every
         # launch (upscale_live.inc). As P5h_4: all of the 4K grid
         ('P5h_460', 3840, 2160, 2240, 1260, 1.0),
         ('P5h_455', 3840, 2160, 2112, 1188, 1.0),
         ('P5h_452', 3840, 2160, 1984, 1116, 1.0),
         # F4m: render = output 1440p, FSR4 as native AA (QUALITY 1440P launch, Render 1440P). The same kernels and
         # grids as P5h_q: the grid share follows the OUTPUT size (2/3 of 4K), not the ratio. Up to F4m FSR4's own
         # Native AA model (fsr4_model_v07_i8_native) was not used (BASE, the quality model, as for every pair);
         # --native-n: it is, from p2/model_native/
         ('P5h_n', 2560, 1440, 2560, 1440, 2.0 / 3.0))


def model_of(c):
    return 'native' if NATIVE_N and c == 'P5h_n' else 'quality'


def name_in(path, model):
    """the job line's / out dir's name of p2 file `path` (spv/x.spv, in/w_x.bin) for that model"""
    if model == 'quality':
        return path
    d, b = os.path.split(path)
    return os.path.join(d, 'w_n_' + b[2:] if b.startswith('w_') else 'n_' + b)


def post_keep_alpha(post, out, model='quality', dst=None):
    """the bench's post kernel `post` (spv/post2160_g0Ld.spv, relative to p2/ or to the model's MODEL_DIR) with
    --keep-alpha -> out/spv/, same name (or `dst`, relative to out)"""
    name = os.path.basename(post)[:-4]
    q = os.path.join(ROOT, 'ext/fsr4-leak/Kits/FidelityFX/upscalers/fsr4/internal/shaders/fsr4_model_v07_i8_' + model)
    md = MODEL_DIR[model]
    tmp = os.path.join(out, 'tmp_post')
    os.makedirs(tmp, exist_ok=True)
    gen = [sys.executable, 'gen_convnext_fp16.py', os.path.join(q, 'passes_2160.hlsl'), '13']
    # 1. without the flag: the bench's own source and weights, byte for byte (the generator's default is unchanged)
    subprocess.run(gen + [f'{tmp}/base.comp', f'{tmp}/base.json', '--post', '--loop', f'{tmp}/base_w.bin', '--direct'],
                   check=True, stdout=subprocess.DEVNULL)
    for a, b in ((f'{tmp}/base.comp', f'{md}spv/{name}.comp'), (f'{tmp}/base_w.bin', f'{md}data/w_{name}.bin')):
        if open(a, 'rb').read() != open(b, 'rb').read():
            sys.exit(f'make_teacher_chain: the generator no longer reproduces {b}')
    # 2. with it
    comp, spv = f'{tmp}/{name}.comp', os.path.join(out, dst or os.path.join('spv', name + '.spv'))
    subprocess.run(gen + [comp, f'{tmp}/ka.json', '--post', '--loop', f'{tmp}/ka_w.bin', '--direct', '--keep-alpha'],
                   check=True, stdout=subprocess.DEVNULL)
    if open(f'{tmp}/ka_w.bin', 'rb').read() != open(f'{md}data/w_{name}.bin', 'rb').read():
        sys.exit('make_teacher_chain: --keep-alpha changed the weights')
    subprocess.run(['glslangValidator', '-V', '--target-env', 'vulkan1.3', '-o', spv, comp], check=True,
                   stdout=subprocess.DEVNULL)
    subprocess.run(['spirv-val', '--target-env', 'vulkan1.3', spv], check=True)
    shutil.copy(comp, spv[:-4] + '.keep-alpha.comp')   # the source, to read (not a kernel)
    shutil.rmtree(tmp)
    return spv


def main():
    if len(ARGS) < 1:
        sys.exit(__doc__)
    out = os.path.abspath(ARGS[0])
    os.chdir(os.path.join(ROOT, 'p2'))   # make_ps5_bench.py's paths (data/, spv/) are relative to p2/
    sys.path.insert(0, os.path.join(ROOT, 'p2', 'ps5'))
    import make_ps5_bench as B
    for d in ('spv', 'in'):
        os.makedirs(os.path.join(out, d), exist_ok=True)
    kernels, weights, lines = set(), set(), []
    for c, OW, OH, LW, LH, frac in PAIRS:
        m, md = model_of(c), MODEL_DIR[model_of(c)]
        r = dict(B.RES[1440], OW=OW, OH=OH, LW=LW, LH=LH, frac=frac)   # T = R = '2160', SCR 82944000
        assert r['T'] == '2160' and OH % 16 == 0
        gx, gy = -(-OW // 16), -(-OH // 16)
        S, IN = f'st/{c}', 'in/x0'
        pre = B.pre_kernel(BASE, r)
        kernels.add((md + pre, name_in(pre, m), m))
        pre = name_in(pre, m)
        lines.append(
            f'run pre_{c}_f0 1 {pre} main {gx} {gy} 1 0:T:{OW}:{OH}:rgba16f:{S}_history.bin:- '
            f'1:T:{LW}:{LH}:rg16f:{IN}/seq_velocity.bin:- 2:T:{LW}:{LH}:r32f:{IN}/seq_depth.bin:- '
            f'3:T:{LW}:{LH}:rgba16f:{IN}/seq_color.bin:- 4:T:{OW}:{OH}:rgba8:{S}_recurrent.bin:- '
            f'6:T:1:1:r32f:in/seq_exp.bin:- 35:I:{OW}:{OH}:rgba16f:-:{S}_reproj.bin '
            f'43:{r["SCR"]}:-:{S}.scr 64:U:{IN}/seq_ubo.bin 80:S:linear')
        for p in range(1, 13):
            spv, entry, (px, py) = B.kern(BASE, p, r)
            assert entry == 'main'
            kernels.add((md + spv, name_in(spv, m), m))
            w = B.wts(spv)
            assert w and os.path.exists(md + w[1]), spv
            weights.add((name_in(w[0], m), md + w[1]))
            lines.append(f'run p{p}_{c}_f0 1 {name_in(spv, m)} main {px} {py} 1 70:0:{name_in(w[0], m)}:- 3:0:{S}.scr:{S}.scr')
        post = B.post_kernel(BASE, r)
        kernels.add((md + post, name_in(post, m), m))
        w = B.wts(post)
        assert w and os.path.exists(md + w[1]), post
        weights.add((name_in(w[0], m), md + w[1]))
        lines.append(
            f'run post_{c}_f0 1 {name_in(post, m)} main {gx} {gy} 1 70:0:{name_in(w[0], m)}:- 43:0:{S}.scr:- '
            f'3:T:{LW}:{LH}:rgba16f:{IN}/seq_color.bin:- 6:T:1:1:r32f:in/seq_exp.bin:- '
            f'9:T:{OW}:{OH}:rgba16f:{S}_reproj.bin:- 33:I:{OW}:{OH}:rgba16f:-:{S}_history.bin '
            f'34:I:{OW}:{OH}:rgba16f:-:{S}_out.bin 38:I:{OW}:{OH}:rgba8:-:{S}_recurrent.bin 64:U:{IN}/seq_ubo.bin')
    h = hashlib.sha256()
    for k, rel, m in sorted(kernels):
        dst = os.path.join(out, rel)
        if KEEP_ALPHA and os.path.basename(k).startswith('post'):
            assert post_keep_alpha(k[len(MODEL_DIR[m]):], out, m, rel) == dst
        else:
            shutil.copy(k, dst)
        h.update(open(dst, 'rb').read())
    wbytes = 0
    for dst, src in sorted(weights):
        shutil.copy(src, os.path.join(out, dst))
        h.update(open(src, 'rb').read())
        wbytes += os.path.getsize(src)
    head = ['# fsr4bench-style jobs: the FSR4-Lite FP16 teacher for F4c, chains %s (native/m3b3/fsr4/make_teacher_chain.py)'
            % ','.join(p[0] for p in PAIRS),
            '# FULL: FSR4-Lite FP16 teacher %s (make_ps5_bench.py: %s; FSR4 v07 i8 quality model%s, passes_2160 kernels%s), '
            '%d kernels + %d weight buffers of %d bytes, sha256 %s, from %s/p2'
            % (BASE, ' / '.join(B.CHAINS[BASE][:5]), ', native AA pair P5h_n: v07 i8 native model' if NATIVE_N else '',
               '; post keeps the output alpha' if KEEP_ALPHA else '', len(kernels), len(weights), wbytes,
               h.hexdigest()[:8], ROOT)]
    open(os.path.join(out, 'jobs.txt'), 'w').write('\n'.join(head + lines) + '\n')
    print(head[1][2:])
    print(f'{out}: {len(lines)} job lines, {len(kernels)} kernels, {len(weights)} weight buffers ({wbytes} bytes)')


main()
