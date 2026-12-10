#!/bin/bash
# Host test of the module's graphics settings reader (native/m3b3/gfxset.inc, F4z). Needs g++ or clang++.
#   bash native/m3b3/tests/run_gfxset_test.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CXX=${CXX:-c++}
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
"$CXX" -std=c++20 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -o "$B/gfxset_test" "$HERE/gfxset_test.cpp"
(cd "$B" && "$B/gfxset_test")
