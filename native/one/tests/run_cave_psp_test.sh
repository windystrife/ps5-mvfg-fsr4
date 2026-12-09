#!/bin/bash
# Host test of cave.inc's rule for the PS Patch System's lines in the game's code padding (issue #2). Needs gcc or clang.
#   bash native/one/tests/run_cave_psp_test.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CC=${CC:-cc}
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
"$CC" -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -o "$B/cave_psp_test" \
  "$HERE/cave_psp_test.c"
"$B/cave_psp_test"
