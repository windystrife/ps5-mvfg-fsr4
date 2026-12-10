#!/bin/bash
# Host test of the in-game menu's Game graphics pages (native/m3b3/menu_draw.h md_build_gg_pages, F4z2 part B): page
# and row states, lower-only choices, help widths, labels, md_render of every page, under ASan + UBSan. Needs g++ or
# clang++ with AVX2 (menu_draw.h's blends).
#   bash native/m3b3/tests/run_menu_test.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CXX=${CXX:-c++}
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
"$CXX" -std=c++20 -O1 -g -mavx2 -Wall -Wextra -Werror -Wno-unused-function -fsanitize=address,undefined \
    -fno-sanitize-recover=all -o "$B/menu_test" "$HERE/menu_test.cpp"
"$B/menu_test"
