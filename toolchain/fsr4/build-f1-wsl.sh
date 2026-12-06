#!/bin/bash
# FSR4 fork, F1: the module with the FP16 + student-chain test in place of frame generation (G6_FSR4_F1=1,
# native/m3b3/fsr4/fsr4_f1.inc), and its base-PS5 payload. Same one-time setup as build-wsl.sh, plus:
#   RUN14 (default ~/ps5vk/run14): the student run from m3/run14_build.sh (jobs.txt, spv/, in/) - the chain's
#   kernels, weights and UBO are embedded from there (fsr4/gen_f1_h.py -> fsr4_f1_data.h, gitignored);
#   glslangValidator + spirv-val (apt: glslang-tools spirv-tools) for the three toy kernels.
# Output: native/one/$F1_OUT (SF_POOL_BYTES=0, DLL embedded). The F0 payload (ps5-fg.elf) is kept as
# native/one/ps5-fg-f0.elf the first time and restored after the build.
#
# G6_FSR4_F4=1: F4 instead - the FULL module (menu, live upscaler, frame generation forced off) with the student chain
#   over the game's TAA output (native/m3b3/fsr4/fsr4_f4.inc) -> native/one/ps5-fg-f4.elf. Its three chains come from
#   $RUN14/f4 (m3/make_student_chain.py <dir> runs/s3_t7/best.pt --res stuq,stu4,stu4q --nf 1) through fsr4/gen_f4_h.py
#   -> fsr4_f4_data.h (gitignored). Log: toolchain/module-build-f4.log.
#   F4c: + the teacher's chains (fsr4/make_teacher_chain.py, from ps5-fsr4-lite/p2).
#   F4d: + both families for the launch render profiles; the student from $RUN14/f4d (make_student_chain.py ... --res
#   stuq,stu4,stu4q,stu60,stu55,stu52 --nf 1), the teacher from $RUN14/f4dt (made here when it is not there).
#   F4e: the last kernel of every chain keeps the alpha of the game's TAA output (it used to store 0): the student
#   from $RUN14/f4e (the same command + --keep-alpha), the teacher from $RUN14/f4et (make_teacher_chain.py
#   --keep-alpha, made here when it is not there). f4d/ and f4dt/ stay F4d's.
#   F4g: + 1280x720 in (720p -> 1440p, 720p -> 4K) for both families: the student from $RUN14/f4g (the same command
#   with --res stuq,stu4,stu4q,stu60,stu55,stu52,stu33,stu4u), the teacher from $RUN14/f4gt (made here when it is
#   not there). f4e/ and f4et/ stay F4e's / F4f's: every kernel and weight file they hold is byte for byte in f4g/ f4gt/.
#   F4j: + 1260p / 1188p / 1116p -> 4K for both families (the live Output row opens at every launch): the student from
#   $RUN14/f4j (the same command with --res stuq,stu4,stu4q,stu60,stu55,stu52,stu33,stu4u,stu460,stu455,stu452), the
#   teacher from $RUN14/f4jt (made here when it is not there). f4g/ and f4gt/ stay F4g's - F4i's.
#   F4k t9 (the owner's, 2026-12-05): the student chains come from $RUN14/$F4_STU, default f4j_t9 = the same command
#   with runs/s3_t9/best.pt (step 3000) in place of s3_t7 (step 3500); F4_STU=f4j builds the t7 student as F4b..F4k.
#   F4m: + 2560x1440 -> 2560x1440 (FSR4 as native AA, QUALITY 1440P launch + Render 1440P) for both families: the
#   student from $RUN14/f4m_t9 (the f4j_t9 command + stun in --res), the teacher from $RUN14/f4mt (made here when it is
#   not there). f4j_t9/ and f4jt/ stay F4k's / F4l's: every file they hold is byte for byte in f4m_t9/ f4mt/.
#   F4m t10a (2026-12-05, the ghost fix, THIET-KE-GHOST-HOC-SINH.md): the student from $RUN14/f4m_t10a1500 = the f4m_t9
#   command with runs/s3_t10a/step_1500.pt; only the weights and the pre kernels (they hold the student's pre layer)
#   differ from f4m_t9. F4_STU=f4m_t9 builds the t9 student as F4m part A.
#   F4n (2026-12-05, the owner: "Gop native AA"; THIET-KE-F4M-NATIVE-AA-FSR3.md 4.2-4.3): the teacher from $RUN14/$F4_TEA,
#   default f4nt = make_teacher_chain.py --keep-alpha --native-n (the native AA pair P5h_n runs FSR4's own Native AA
#   model from ps5-fsr4-lite/p2/model_native; every other pair's files byte for byte as f4mt/); F4_TEA=f4mt builds the
#   quality model at 1.0x as F4m. The student's native AA chain counts as trained when its checkpoint says
#   "trained scales 1/..." (gen_f4_h.py F4_STU_NATIVE).
#   F4n final (2026-12-05, the last ghost fix + native AA student): the student from $RUN14/f4n_b1500n1500 = the f4m_t9
#   command with runs/s3_t10b/step_1500.pt (ghost fix round 2, every pair but native AA) and --native-ckpt
#   runs/s3_t10n/step_1500.pt (the native AA chain S3_stun only: trained at 1.0x against FSR4's Native AA model, own
#   weights in/w_S3n_*.bin, 24 student weight buffers); F4_STU=f4m_t10a1500 builds F4m t10a's student.
set -euo pipefail
export PATH=/usr/lib/llvm-18/bin:$PATH
R="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"; TC=$R/toolchain; M3=$R/native/m3b3; F=$M3/fsr4
RUN14=${RUN14:-$HOME/ps5vk/run14}
F1_OUT=${F1_OUT:-ps5-fg-f2b.elf}  # F2b/F3: the chain on the game's own frames, nothing held, + the TAA log (fsr4_f2.inc)
cd "$R"
[ -d "$TC/PS5SX2" ] && [ -d "$TC/sdk285" ] || { echo "run toolchain/setup.sh and clone PS5SX2 first"; exit 1; }
[ -f "$R/Lossless.dll" ] || { echo "put your Lossless.dll (3.2.2.0) at the repo root"; exit 1; }
[ -f "$RUN14/jobs.txt" ] || { echo "no student run at $RUN14 (m3/run14_build.sh)"; exit 1; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
if [ "${G6_FSR4_F4:-0}" = 1 ]; then
  F4_OUT=${F4_OUT:-ps5-fg-f4.elf}
  # F4e: the chains whose last kernel keeps the output's alpha -> $RUN14/f4e (student) and $RUN14/f4et (teacher);
  # f4d/ and f4dt/ stay F4d's (the launch-profile pairs, alpha 0), f4/ and f4t/ F4c's
  F4_STU=${F4_STU:-f4n_b1500n1500}
  [ -f "$RUN14/$F4_STU/jobs.txt" ] || { echo "no F4j chains at $RUN14/$F4_STU (see this script's header)"; exit 1; }
  # F4c: the teacher (FSR4-Lite FP16 fp16P5h, menu "FSR4 FULL"): its kernels and weights from ps5-fsr4-lite/p2, copied to
  # $RUN14/f4t by fsr4/make_teacher_chain.py (made here when it is not there yet; delete the folder to remake it)
  F4_TEA=${F4_TEA:-f4nt}
  [ -f "$RUN14/f4mt/jobs.txt" ] || python3 "$F/make_teacher_chain.py" "$RUN14/f4mt" --keep-alpha
  [ -f "$RUN14/f4nt/jobs.txt" ] || python3 "$F/make_teacher_chain.py" "$RUN14/f4nt" --keep-alpha --native-n
  [ -f "$RUN14/$F4_TEA/jobs.txt" ] || { echo "no teacher chains at $RUN14/$F4_TEA"; exit 1; }
  for n in f4_exp f4_rcas; do   # F4f: the exposure is one kernel (f4_exp_a + f4_exp_b up to F4e); F4l: RCAS
    glslangValidator -V --target-env vulkan1.1 -o "$T/$n.spv" "$F/$n.comp" > /dev/null
    spirv-val --target-env vulkan1.1 "$T/$n.spv"
  done
  python3 -I "$F/gen_f4_h.py" "$RUN14/$F4_STU" "$RUN14/$F4_TEA" "$T" "$F/fsr4_f4_data.h"
  [ -f native/one/ps5-fg.elf ] && [ ! -f native/one/ps5-fg-f0.elf ] && cp native/one/ps5-fg.elf native/one/ps5-fg-f0.elf
  (
    . "$TC/env.sh"
    export G6_MULTIGEN=1 G6_INLINE=1 G6_MVFG=1 G6_FSR4_F1=0 G6_FSR4_F2=0 G6_FSR4_F4=1 G6_FSR4_FG=${G6_FSR4_FG:-1}
    bash "$M3/gen_mvfg_spv_h.sh"
    if [ "$G6_FSR4_FG" = 1 ]; then # F4i: MOTION's passes at its 1920x1080 ring beside FSR4
      MVFG_RW=1920 MVFG_RH=1080 MVFG_OUT=mvfg_spv_f4i.h bash "$M3/gen_mvfg_spv_h.sh"
      # F4s: FSR3's passes for a 960x540 vector field (MOTION's level 1 at that ring); setup.sh takes them in place of
      # fsr3_spv.h. fsr3_spv.h itself is not regenerated here (its words are the build toolchain's, glslang 16.2.0)
      FSR3_MW=960 FSR3_MH=540 FSR3_SRW=1920 FSR3_SRH=1080 FSR3_OUT=fsr3_spv_f4s.h bash "$M3/fsr3/gen_fsr3_spv_h.sh" > /dev/null
    fi
    bash "$M3/setup.sh" > /dev/null
    bash "$M3/build-lsfg.sh" > "$TC/module-build-f4.log" 2>&1 || { tail -60 "$TC/module-build-f4.log"; exit 1; }
    if grep -n "error:" "$TC/module-build-f4.log"; then exit 1; fi
    grep -n "fsr4_f4\|menu\.inc\|mvview\.inc" "$TC/module-build-f4.log" | head -30 || true
    cp /tmp/g6mod/lsfg/mod-native.elf "$M3/vk.bin"
    (cd "$M3" && "$LLD" -m elf_x86_64 -r -b binary -o vk_blob.o vk.bin)
    cp "$R/Lossless.dll" "$M3/lossless.bin"
    (cd "$M3" && "$LLD" -m elf_x86_64 -r -b binary -o lossless_blob.o lossless.bin)
    grep -aqF 'F4 (FSR4 fork)' "$M3/vk.bin" || { echo "the module does not hold the F4 code"; exit 1; }
    echo "module F4 $(sha256sum "$M3/vk.bin" | cut -c1-8) ($(stat -c %s "$M3/vk.bin") bytes)"
  )
  G6_FSR4_F1=0 SF_POOL_BYTES=0 VARIANT=120 bash native/one/build.sh | tail -1
  mv native/one/ps5-fg.elf "native/one/$F4_OUT"
  [ -f native/one/ps5-fg-f0.elf ] && cp native/one/ps5-fg-f0.elf native/one/ps5-fg.elf
  echo "$F4_OUT $(sha256sum "native/one/$F4_OUT" | cut -c1-8) ($(stat -c %s "native/one/$F4_OUT") bytes)"
  exit 0
fi
for n in f1_num16 f1_tput16 f1_tput32 f1b_fetch f1b_store16 f1b_store8 f1b_sample f1b_quad f1b_lds f1b_ubo f2_copy; do
  glslangValidator -V --target-env vulkan1.1 -o "$T/$n.spv" "$F/$n.comp" > /dev/null
  spirv-val --target-env vulkan1.1 "$T/$n.spv"
done
python3 -I "$F/gen_f1_h.py" "$RUN14" "$T" "$F/fsr4_f1_data.h" | head -1
[ -f native/one/ps5-fg.elf ] && [ ! -f native/one/ps5-fg-f0.elf ] && cp native/one/ps5-fg.elf native/one/ps5-fg-f0.elf
(
  . "$TC/env.sh"
  export G6_MULTIGEN=1 G6_INLINE=1 G6_MVFG=1 G6_FSR4_F1=1 G6_FSR4_F2=${G6_FSR4_F2:-1}
  bash "$M3/gen_mvfg_spv_h.sh"
  bash "$M3/setup.sh" > /dev/null
  bash "$M3/build-lsfg.sh" > "$TC/module-build-f1.log" 2>&1 || { tail -40 "$TC/module-build-f1.log"; exit 1; }
  if grep -n "error:" "$TC/module-build-f1.log"; then exit 1; fi
  grep -n "fsr4_f1" "$TC/module-build-f1.log" | head -20 || true
  cp /tmp/g6mod/lsfg/mod-native.elf "$M3/vk.bin"
  (cd "$M3" && "$LLD" -m elf_x86_64 -r -b binary -o vk_blob.o vk.bin)
  cp "$R/Lossless.dll" "$M3/lossless.bin"
  (cd "$M3" && "$LLD" -m elf_x86_64 -r -b binary -o lossless_blob.o lossless.bin)
  echo "module F1 $(sha256sum "$M3/vk.bin" | cut -c1-8) ($(stat -c %s "$M3/vk.bin") bytes)"
)
G6_FSR4_F1=1 SF_POOL_BYTES=0 VARIANT=120 bash native/one/build.sh | tail -1
mv native/one/ps5-fg.elf native/one/$F1_OUT
[ -f native/one/ps5-fg-f0.elf ] && cp native/one/ps5-fg-f0.elf native/one/ps5-fg.elf
echo "$F1_OUT $(sha256sum native/one/$F1_OUT | cut -c1-8) ($(stat -c %s native/one/$F1_OUT) bytes)"
