// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// `a3tunes server set <url>` and `a3tunes server check`: the separation server's address, stored and
// tried. Neither ever prints the token.
#pragma once

#include "SeparationServer.h"

#include <juce_core/juce_core.h>

#include <ostream>

// `args` are the words after "server set": exactly one address. Stores it normalised.
int runServerSet(const juce::StringArray& args, const juce::File& home, std::ostream& out, std::ostream& err);

// Reads the stored address and the token, asks the server for /v1/info and prints what it serves.
// 0 when the server answers and is compatible, 2 otherwise.
int runServerCheck(const juce::StringPairArray& environment, const juce::File& home,
                   const SeparationClientFactory& makeClient, std::ostream& out, std::ostream& err);
