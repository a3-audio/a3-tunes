#!/bin/sh
# SPDX-FileCopyrightText: 2026 Raphael Eismann
# SPDX-License-Identifier: GPL-3.0-or-later
# Starts a grandchild, records its pid in $1, then hangs.
sleep 60 &
echo $! > "$1"
wait
