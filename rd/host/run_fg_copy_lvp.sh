#!/bin/bash
# run_fg_copy_lvp.sh - F6g: fg_copy.comp (the copy into P) on lavapipe - P = the source byte for byte at 3840x2160 and
# 1001x67 (random words: 8-bit and 2:10:10:10 alike), then the negative control (one group column fewer) must FAIL.
#   bash rd/host/run_fg_copy_lvp.sh
# Everything it builds goes to a temp dir, outside the repository.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ICD=/usr/share/vulkan/icd.d/lvp_icd.json
B=$(mktemp -d); trap 'rm -rf "$B"' EXIT
g++ -std=c++20 -O2 -g -Wall -Wextra -Werror -Wno-missing-field-initializers -o "$B/fg_copy_lvp_test" \
    "$HERE/fg_copy_lvp_test.cpp" -lvulkan
rc=0
VK_ICD_FILENAMES=$ICD "$B/fg_copy_lvp_test" > "$B/out.txt" 2>&1 || rc=$?
cat "$B/out.txt"
[ $rc -eq 0 ] || { echo "fg_copy_lvp: FAIL (rc $rc)"; exit 1; }
rc=0
VK_ICD_FILENAMES=$ICD "$B/fg_copy_lvp_test" neg > "$B/neg.txt" 2>&1 || rc=$?
nd=$(grep -c "^DIFF " "$B/neg.txt" || true)
if [ $rc -ne 1 ] || [ "${nd:-0}" -ne 2 ]; then
    echo "fg_copy_lvp: negative control FAIL (rc $rc, $nd sizes differing - one group column fewer must differ at both)"
    cat "$B/neg.txt"; exit 1
fi
echo "fg_copy_lvp: PASS (P = the source byte for byte at both sizes; the negative control differs at both, rc $rc)"
