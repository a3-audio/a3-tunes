// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Where a separated track lands in the library folder, and how it gets there without a half file
// ever carrying an .a3mkv name in it: the finished file is moved beside its target under a hidden
// part name the library scan does not match, then renamed onto the target in one step. Replacing is
// a rename over the old file; any other name is taken only if nobody has it (no clobbering, also
// against a file that appeared while the job ran).
#pragma once

#include <juce_core/juce_core.h>

// What the user chose when the track's name was already taken in the library folder.
enum class PlaceChoice
{
    newName, // no collision was seen: the plain name, or the next free one should it appear meanwhile
    replace, // the existing file goes, the new one takes its name
    keepBoth // the new one takes the first free "<name> (2).a3mkv", "<name> (3).a3mkv", ...
};

// <folder>/<input's name without extension>.a3mkv
juce::File libraryTargetFor(const juce::File& folder, const juce::File& input);
// The first of "<base> (2).a3mkv", "<base> (3).a3mkv", ... that does not exist in `folder`.
juce::File keepBothTargetFor(const juce::File& folder, const juce::String& base);

struct Placed
{
    bool ok = false;
    juce::File file;      // where the track is now
    bool tookAnotherName = false; // newName, and the plain name appeared while the job ran
    juce::String problem; // !ok: why; `staged` is then where it was, or gone with its part file
};

// Moves `staged` (a finished, verified .a3mkv anywhere) into `folder` as `base`.a3mkv by `choice`.
// On failure nothing new is left in `folder`.
Placed placeInLibrary(const juce::File& staged, const juce::File& folder, const juce::String& base, PlaceChoice choice);
