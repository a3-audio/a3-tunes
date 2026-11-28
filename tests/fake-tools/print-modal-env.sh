#!/bin/sh
# SPDX-FileCopyrightText: 2026 Raphael Eismann
# SPDX-License-Identifier: GPL-3.0-or-later
# Says which Modal credential variables reached it, never their values.
for name in MODAL_TOKEN_ID MODAL_TOKEN_SECRET MODAL_PROFILE; do
    eval "value=\${$name+x}"
    [ -n "$value" ] && echo "$name=set" || echo "$name=unset"
done
