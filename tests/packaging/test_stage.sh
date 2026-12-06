#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Raphael Eismann
# SPDX-License-Identifier: GPL-3.0-or-later
# The Debian recipe (packaging/) without a build: `stage files` on a fake build tree, the control,
# the copyright file, the argument check. Exits non-zero on the first failure.
#   tests/packaging/test_stage.sh
set -euo pipefail

SRC="$(cd "$(dirname "$0")/../.." && pwd)"
STAGE_SCRIPT="$SRC/packaging/stage"
SCRATCH="$(mktemp -d)"
trap 'rm -rf "$SCRATCH"' EXIT

failures=0
fail() { echo "FAIL: $*" >&2; failures=$((failures + 1)); }
pass() { echo "ok: $*"; }

# Every file the package holds, with its mode.
EXPECTED="644 usr/share/applications/a3tunes.desktop
644 usr/share/doc/a3tunes/copyright
755 usr/bin/a3t
755 usr/bin/a3tunes
755 usr/bin/a3tunes-gui
755 usr/lib/a3tunes/setup-separator-venv.sh"

fake_build_tree() {
    local build=$1
    mkdir -p "$build/a3t/bin"
    for binary in a3tunes a3tunes-gui a3t/bin/a3t; do
        printf 'fake %s\n' "$binary" > "$build/$binary"
        chmod 600 "$build/$binary" # the recipe sets the modes, whatever the build left
    done
}

test_files_lays_out_exactly_the_package() {
    local build="$SCRATCH/build" stage="$SCRATCH/stage"
    fake_build_tree "$build"
    "$STAGE_SCRIPT" files "$SRC" "$build" "$stage"
    local actual
    actual="$(cd "$stage" && find . -type f -printf '%m %P\n' | sort)"
    if [[ "$actual" == "$EXPECTED" ]]; then
        pass "stage files lays out exactly the package's files with their modes"
    else
        fail "stage files laid out:"$'\n'"$actual"$'\n'"expected:"$'\n'"$EXPECTED"
    fi
}

test_files_writes_only_into_the_stage() {
    local build="$SCRATCH/build-only" stage="$SCRATCH/stage-only"
    fake_build_tree "$build"
    local before after
    before="$(cd "$SRC" && git status --porcelain --untracked-files=all)"
    "$STAGE_SCRIPT" files "$SRC" "$build" "$stage"
    after="$(cd "$SRC" && git status --porcelain --untracked-files=all)"
    [[ "$before" == "$after" ]] && pass "stage files writes nothing into the source tree" ||
        fail "stage files changed the source tree"
}

test_control_parses_and_names_the_package() {
    local control="$SRC/packaging/DEBIAN/control" root="$SCRATCH/control-root"
    mkdir -p "$root/DEBIAN"
    # As installer/package.py stamps it: a version, the libraries in place of the token.
    sed -e 's/^Version:.*/Version: 0.0+0/' -e 's/\${shlibs:Depends}/libc6/' "$control" > "$root/DEBIAN/control"
    if ! dpkg-deb --build --root-owner-group "$root" "$SCRATCH/control.deb" >/dev/null; then
        fail "dpkg-deb refused the control"
        return
    fi
    local name
    name="$(dpkg-deb --field "$SCRATCH/control.deb" Package)"
    [[ "$name" == a3tunes ]] && pass "control parses and names Package a3tunes" ||
        fail "control names Package '$name'"
    grep -q '^Depends: \${shlibs:Depends}, pipewire-jack, python3, libxcursor1, libxinerama1, libxi6, libxrandr2, libxss1$' "$control" &&
        pass "control depends on the libraries, pipewire-jack, python3 and the X libraries JUCE loads at run time" ||
        fail "control's Depends line is not '\${shlibs:Depends}, pipewire-jack, python3, libxcursor1, libxinerama1, libxi6, libxrandr2, libxss1'"
}

test_maintainer_scripts_exist_and_run() {
    local script
    for script in postinst prerm postrm; do # installer/package.py refuses a recipe without them
        local path="$SRC/packaging/DEBIAN/$script"
        if [[ -x "$path" ]] && sh "$path" configure >/dev/null; then
            pass "DEBIAN/$script is executable and exits 0"
        else
            fail "DEBIAN/$script is missing, not executable, or fails"
        fi
    done
}

test_copyright_names_the_licenses() {
    local copyright="$SCRATCH/stage/usr/share/doc/a3tunes/copyright"
    grep -q '^License: GPL-3.0-or-later$' "$copyright" &&
        pass "copyright names GPL-3.0-or-later" || fail "copyright does not name GPL-3.0-or-later"
    grep -q '^License: CC-BY-SA-4.0$' "$copyright" && grep -q '^ Creative Commons Attribution-ShareAlike 4.0 International$' "$copyright" &&
        pass "copyright carries the CC-BY-SA-4.0 text" || fail "copyright lacks the CC-BY-SA-4.0 text"
    if grep -n '^ $' "$copyright" >/dev/null; then
        fail "copyright has a blank continuation line (must be ' .')"
    else
        pass "copyright's license texts are valid continuation lines"
    fi
}

test_desktop_entry_starts_the_gui() {
    local entry="$SRC/packaging/a3tunes.desktop"
    grep -q '^Exec=a3tunes-gui$' "$entry" && grep -q '^Categories=AudioVideo;Audio;$' "$entry" &&
        pass "desktop entry starts a3tunes-gui in AudioVideo;Audio;" ||
        fail "desktop entry lacks Exec=a3tunes-gui or Categories=AudioVideo;Audio;"
    if command -v desktop-file-validate >/dev/null; then
        desktop-file-validate "$entry" && pass "desktop-file-validate accepts the entry" ||
            fail "desktop-file-validate refuses the entry"
    fi
}

test_the_deck_engine_is_a_submodule() {
    # The package builder exports the tree with its submodules and configures it without options,
    # so the GUI's deck engine must be the submodule, not a folder named from outside.
    local entry
    entry="$(git -C "$SRC" config --file "$SRC/.gitmodules" --get submodule.third_party/a3-deck.url || true)"
    [[ "$entry" == https://github.com/a3-audio/a3-deck ]] &&
        pass ".gitmodules names third_party/a3-deck at https://github.com/a3-audio/a3-deck" ||
        fail ".gitmodules names third_party/a3-deck at '$entry'"
    grep -q '^    set(A3TUNES_DECK_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/a3-deck$' "$SRC/CMakeLists.txt" &&
        pass "CMakeLists.txt takes the deck engine from third_party/a3-deck by default" ||
        fail "CMakeLists.txt does not default A3TUNES_DECK_DIR to third_party/a3-deck"
}

expect_usage_error() {
    local description=$1
    shift
    local status=0
    "$STAGE_SCRIPT" "$@" >/dev/null 2>&1 || status=$?
    [[ $status -eq 2 ]] && pass "stage refuses $description (exit 2)" ||
        fail "stage $description exited $status, expected 2"
}

test_stage_refuses_unknown_arguments() {
    expect_usage_error "no step"
    expect_usage_error "an unknown step" install "$SRC" "$SCRATCH/b" "$SCRATCH/s"
    expect_usage_error "build with an unknown flag" build "$SRC" "$SCRATCH/b" /nonexistent 2 --fast
    expect_usage_error "build with too few arguments" build "$SRC" "$SCRATCH/b"
    expect_usage_error "files with too many arguments" files "$SRC" "$SCRATCH/b" "$SCRATCH/s" extra
}

test_files_lays_out_exactly_the_package
test_files_writes_only_into_the_stage
test_control_parses_and_names_the_package
test_maintainer_scripts_exist_and_run
test_copyright_names_the_licenses
test_desktop_entry_starts_the_gui
test_stage_refuses_unknown_arguments
test_the_deck_engine_is_a_submodule

if [[ $failures -ne 0 ]]; then
    echo "test_stage.sh: $failures failed" >&2
    exit 1
fi
echo "test_stage.sh: all passed"
