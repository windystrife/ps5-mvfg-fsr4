#!/bin/bash
# F5 (THIET-KE-F5-X3-FSR3.md S7): the host test of f5_pick.h - Frame gen's memory tier beside FSR4 (x3 not asked =
# F4z2's rule to the byte; X3 only with 80 MiB left for the game) and the generated frames a block may carry.
#   bash native/m3b3/fsr4/tests/run_f5_test.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CXX=${CXX:-g++}
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
"$CXX" -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -o "$B/f5_pick_test" "$HERE/f5_pick_test.cpp"
"$B/f5_pick_test"
