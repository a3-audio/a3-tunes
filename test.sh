#!/bin/bash
# SPDX-FileCopyrightText: 2026 Raphael Eismann
# SPDX-License-Identifier: GPL-3.0-or-later
# test.sh — build the unit-test runners, then run them; prints when each was built,
# so a green claim can be checked (ctest runs, it does not build).
#   ./test.sh [gtest args]
# JUCE is found via CMAKE_PREFIX_PATH (default ~/local/juce); JOBS sets build parallelism; A3TUNES_NICE the
# build's niceness (default 19, so a build never starves a live Core; 0 on a machine without audio).
# The GUI runner (built unless the tree was configured with -DA3TUNES_GUI=OFF) needs an X
# display: DISPLAY defaults to :2, the Xvfb of the build host.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
BUILD="${A3TUNES_BUILD:-$HERE/build}"
RUNNER="$BUILD/a3tunes-tests"
GUI_RUNNER="$BUILD/a3tunes-gui-tests"

# The Debian recipe needs no build: checked first.
# It reads git (status, .gitmodules): a mirror of the tree without .git (wt/nuc-test.sh) cannot run it, and says so.
echo "=== packaging/stage ==="
if git -C "$HERE" rev-parse --git-dir > /dev/null 2>&1; then
    "$HERE/tests/packaging/test_stage.sh"
else
    echo "SKIPPED: $HERE is not a git checkout; run this part where the tree has its .git"
fi

# A3TUNES_DECK_DIR: another checkout of the deck engine than the submodule third_party/a3-deck;
# once given, the build keeps it.
cmake -S "$HERE" -B "$BUILD" \
    -DCMAKE_PREFIX_PATH="${CMAKE_PREFIX_PATH:-$HOME/local/juce}" \
    ${A3TUNES_DECK_DIR:+-DA3TUNES_DECK_DIR="$A3TUNES_DECK_DIR"}
GUI=OFF
grep -q '^A3TUNES_GUI:BOOL=ON' "$BUILD/CMakeCache.txt" && GUI=ON
TARGETS=(a3tunes-tests)
[ "$GUI" = ON ] && TARGETS+=(a3tunes-gui-tests a3tunes-gui)
nice -n "${A3TUNES_NICE:-19}" cmake --build "$BUILD" --target "${TARGETS[@]}" -j"${JOBS:-2}"

echo "=== a3tunes-tests built $(date -r "$RUNNER" '+%F %T') ==="
"$RUNNER" "$@"
if [ "$GUI" = ON ]; then
    echo "=== a3tunes-gui-tests built $(date -r "$GUI_RUNNER" '+%F %T') ==="
    DISPLAY="${DISPLAY:-:2}" "$GUI_RUNNER" "$@"
fi
