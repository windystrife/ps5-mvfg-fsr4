#!/bin/bash
# Host test of rstat_pm4.h + rstat_gpu.h (the overlay's DRAWS and GPU TIME from inside the game):
#   bash native/m3b3/fsr4/tests/run_rstat_test.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CXX=${CXX:-g++}
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
"$CXX" -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -o "$B/rstat_walk_test" "$HERE/rstat_walk_test.cpp"
"$B/rstat_walk_test"
