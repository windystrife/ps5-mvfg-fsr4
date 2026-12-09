#!/bin/bash
# Host test of the Graphics settings tab's bytes (native/one/gfxtab_build.h). Needs gcc or clang.
#   bash native/one/tests/run_gfxtab_test.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CC=${CC:-cc}
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
"$CC" -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -o "$B/gfxtab_test" "$HERE/gfxtab_test.c"
"$B/gfxtab_test"
