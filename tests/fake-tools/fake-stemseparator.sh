#!/bin/sh
# SPDX-FileCopyrightText: 2026 Raphael Eismann
# SPDX-License-Identifier: GPL-3.0-or-later
# Stands in for `stemseparator <input> --library <dir> --models SET --title T --format flac`.
# Writes the set like the real tool: <library>/<parent folder>/<T> - N - <name>.flac, each a copy
# of $A3T_FAKE_STEM. A3T_FAKE_SEPARATOR_MODE: "fail" writes two stems, prints the token secret
# to stderr and exits 1; "missing" writes three stems and exits 0.
[ -n "$MODAL_TOKEN_ID" ] && [ -n "$MODAL_TOKEN_SECRET" ] || { echo "no token" >&2; exit 3; }
input=$1; shift
while [ $# -gt 0 ]; do
    case $1 in
        --library) library=$2; shift 2 ;;
        --models) models=$2; shift 2 ;;
        --title) title=$2; shift 2 ;;
        --format) shift 2 ;;
        *) echo "unexpected argument $1" >&2; exit 4 ;;
    esac
done
dir="$library/$(basename "$(dirname "$input")")"
mkdir -p "$dir" "$library/originals"
cp "$input" "$library/originals/"
count=4
[ "$A3T_FAKE_SEPARATOR_MODE" = fail ] && count=2
[ "$A3T_FAKE_SEPARATOR_MODE" = missing ] && count=3
n=1
for name in low tops music vocals; do
    [ $n -le $count ] && cp "$A3T_FAKE_STEM" "$dir/$title - $n - $name.flac"
    n=$((n + 1))
done
if [ "$A3T_FAKE_SEPARATOR_MODE" = fail ]; then
    echo "Modal rejected the token $MODAL_TOKEN_SECRET" >&2
    exit 1
fi
echo "separated with $models"
