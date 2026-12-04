#!/bin/bash
# Host test of fsr4_f4_pm4.h (F4h): the PM4 walk of the game's upscaler words and the WAIT_REG_MEM rule of
# "Game TAA under FSR4 = SKIP".   bash native/m3b3/fsr4/tests/run_pm4_walk_test.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CXX=${CXX:-g++}
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
"$CXX" -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -o "$B/pm4_walk_test" "$HERE/pm4_walk_test.cpp"
"$B/pm4_walk_test"
