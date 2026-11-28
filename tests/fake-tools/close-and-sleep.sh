#!/bin/sh
# SPDX-FileCopyrightText: 2026 Raphael Eismann
# SPDX-License-Identifier: GPL-3.0-or-later
# Closes its output, then keeps running.
exec >&- 2>&-
sleep 30
