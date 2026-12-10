#!/bin/bash
# Host test of the preset key's safety net (native/one/ssk_build.h, F4z3). Needs gcc or clang; on x86-64 it runs the
# piece.
#   bash native/one/tests/run_ssk_test.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CC=${CC:-cc}
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
"$CC" -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -o "$B/ssk_test" "$HERE/ssk_test.c"
"$B/ssk_test"
