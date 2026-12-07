#!/bin/bash
# Host test of f4v_pick.h (F4v: take_buffer skipping the pinned display buffer, the kind filter):
#   bash native/m3b3/fsr4/tests/run_f4v_test.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CXX=${CXX:-g++}
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
"$CXX" -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -o "$B/f4v_pick_test" "$HERE/f4v_pick_test.cpp"
"$B/f4v_pick_test"
