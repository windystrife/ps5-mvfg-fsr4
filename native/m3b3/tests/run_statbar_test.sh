#!/bin/bash
# Host test of the F4z stats bar's layout (native/m3b3/menu_draw.h md_render_bar): every mix of fields present and
# absent, under ASan + UBSan. Needs g++ or clang++ with AVX2 (menu_draw.h's blends).
#   bash native/m3b3/tests/run_statbar_test.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CXX=${CXX:-c++}
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
"$CXX" -std=c++20 -O1 -g -mavx2 -Wall -Wextra -Werror -Wno-unused-function -fsanitize=address,undefined \
    -fno-sanitize-recover=all -o "$B/statbar_test" "$HERE/statbar_test.cpp"
"$B/statbar_test"
