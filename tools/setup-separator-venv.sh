#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 Raphael Eismann
# SPDX-License-Identifier: GPL-3.0-or-later
# Installs the stem separator a3tunes runs: a Python venv with the a3-stem-separator checkout.
#
#   tools/setup-separator-venv.sh <checkout> [venv]   default venv: ~/.local/share/a3-tunes/separator
#
# `a3tunes setup` runs this script, then deploys the Modal app itself. This script needs no
# credentials and reads none. Needs Python 3.12 or newer with venv (apt install python3-venv).
# The checkout is installed as a copy, not in editable mode, so moving the checkout later does not
# break the venv; run the setup again after updating the checkout.
set -euo pipefail

[ $# -ge 1 ] || { echo "usage: $0 <a3-stem-separator checkout> [venv]" >&2; exit 2; }
CHECKOUT="$1"
VENV="${2:-$HOME/.local/share/a3-tunes/separator}"

[ -f "$CHECKOUT/pyproject.toml" ] || { echo "$CHECKOUT is not an a3-stem-separator checkout (no pyproject.toml)" >&2; exit 1; }

PYTHON=""
for candidate in python3.12 python3.13 python3.14 python3; do
    if command -v "$candidate" >/dev/null &&
        "$candidate" -c 'import sys; sys.exit(0 if sys.version_info >= (3, 12) else 1)'; then
        PYTHON="$candidate"
        break
    fi
done
[ -n "$PYTHON" ] || { echo "Python 3.12 or newer is missing (install python3.12 and python3.12-venv)" >&2; exit 1; }

echo "python: $(command -v "$PYTHON")"
echo "venv:   $VENV"
"$PYTHON" -m venv "$VENV"
"$VENV/bin/pip" install --upgrade pip
"$VENV/bin/pip" install --upgrade "$CHECKOUT"
echo "Done: $VENV/bin/stemseparator"
