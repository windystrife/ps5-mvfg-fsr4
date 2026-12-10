#!/bin/bash
# Host test of the Series S settings' piece and table (native/one/seriess_build.h, F4z2), and that seriess_rows.h is
# what seriess.json makes. Needs gcc or clang and python3; on x86-64 it runs the piece.
#   bash native/one/tests/run_seriess_test.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CC=${CC:-cc}
python3 "$HERE/../../tools/gen_seriess.py" --check
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
"$CC" -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -o "$B/seriess_test" "$HERE/seriess_test.c"
"$B/seriess_test"
