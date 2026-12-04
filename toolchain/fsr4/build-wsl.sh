#!/bin/bash
# FSR4 fork: build the module + the base-PS5 payloads in WSL (Ubuntu 24.04, clang/lld 18 from apt).
# One-time: bash toolchain/setup.sh (with PATH=/usr/lib/llvm-18/bin:$PATH) and a PS5SX2 checkout in toolchain/PS5SX2
# (git clone --depth 1 https://github.com/Swordpdf/PS5SX2 toolchain/PS5SX2).
# The checkout must have LF line endings: on Windows set core.autocrlf=false for this repo before checking out.
# Lossless.dll: the owner's own Lossless Scaling 3.2.2.0 copy at the repo root (git-ignored, never commit it).
# Output: native/one/ps5-fg.elf (DLL embedded) and native/one/ps5-fg-tester.elf, both SF_POOL_BYTES=0 (base PS5).
set -euo pipefail
export PATH=/usr/lib/llvm-18/bin:$PATH
R="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"; TC=$R/toolchain; M3=$R/native/m3b3
cd "$R"
[ -d "$TC/PS5SX2" ] && [ -d "$TC/sdk285" ] || { echo "run toolchain/setup.sh and clone PS5SX2 first"; exit 1; }
[ -f "$R/Lossless.dll" ] || { echo "put your Lossless.dll (3.2.2.0) at the repo root"; exit 1; }
(
  . "$TC/env.sh"
  export G6_MULTIGEN=1 G6_INLINE=1 G6_MVFG=1
  bash "$M3/gen_mvfg_spv_h.sh"
  bash "$M3/setup.sh" > /dev/null
  bash "$M3/build-lsfg.sh" > "$TC/module-build.log" 2>&1 || { tail -40 "$TC/module-build.log"; exit 1; }
  cp /tmp/g6mod/lsfg/mod-native.elf "$M3/vk.bin"
  (cd "$M3" && "$LLD" -m elf_x86_64 -r -b binary -o vk_blob.o vk.bin)
  cp "$R/Lossless.dll" "$M3/lossless.bin"   # embedded like build-m3b3c.sh step 2b
  (cd "$M3" && "$LLD" -m elf_x86_64 -r -b binary -o lossless_blob.o lossless.bin)
  echo "module $(sha256sum "$M3/vk.bin" | cut -c1-8) ($(stat -c %s "$M3/vk.bin") bytes)"
)
SF_POOL_BYTES=0 VARIANT=120 bash native/one/build.sh | tail -1
SF_POOL_BYTES=0 VARIANT=120 TESTER=1 bash native/one/build.sh | tail -1
