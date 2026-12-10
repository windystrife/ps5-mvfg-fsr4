#!/bin/bash
# Host test of /data/ps5-fg-game-graphics.txt's reader and writer (native/one/gamegfx_file.h, F4z2 part B), with
# kittygasm's real settings.ini (tests/data/settings.ini). Needs gcc or clang.
#   bash native/one/tests/run_gamegfx_file_test.sh
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CC=${CC:-cc}
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
"$CC" -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all \
  -o "$B/gamegfx_file_test" "$HERE/gamegfx_file_test.c"
mkdir "$B/scratch"
"$B/gamegfx_file_test" "$HERE/data/settings.ini" "$B/scratch" "$HERE/data"
# the same header as C++ (the module includes it through menu_draw.h)
echo '#include "gamegfx_file.h"' | "${CXX:-c++}" -std=c++20 -fsyntax-only -Wall -Wextra -Werror -I"$HERE/.." -x c++ -
