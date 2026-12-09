#!/bin/bash
# Host test of the graphics settings probe's bytes (native/one/gfxprobe_build.h, F4z). Needs gcc or clang.
#   bash native/one/tests/run_gfxprobe_test.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CC=${CC:-cc}
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
"$CC" -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -o "$B/gfxprobe_test" "$HERE/gfxprobe_test.c"
"$B/gfxprobe_test"
