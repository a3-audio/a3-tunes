// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "A3mkvInfo.h"
#include "StemSet.h"

// One .a3mkv as the stem set the analysis reads (StemSet::a3mkv: every slot the same file), as a library scan
// lists it but without its place in the library.
inline StemSet a3mkvStemSet(const juce::File& file, const A3mkvInfo& info)
{
    StemSet set;
    set.a3mkv = true;
    set.name = info.title;
    set.files.fill(file);
    set.stemNames = info.stemNames;
    set.lengthSeconds = info.lengthSeconds;
    return set;
}
