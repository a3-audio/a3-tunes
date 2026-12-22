// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <a3t/Cache.h>
#include <a3t/Sidecar.h>

#include <juce_core/juce_core.h>

// Where a fold put what it took into a set: <cacheDir>/folded/<key of the original path>-<name>.folded-<stamp>. The
// key ties a file there to the path it came from, so a test finds its own among those of the other tests of the run.
namespace foldedincache
{
inline juce::Array<juce::File> foldedFrom(const juce::File& original)
{
    const auto prefix = a3t::pathKey(original) + "-" + original.getFileName() + ".folded-";
    return a3t::cacheDir().getChildFile("folded").findChildFiles(juce::File::findFiles, false, prefix + "*");
}

// The rig sidecars of every .a3mkv below `library` that a fold moved into the cache.
inline juce::Array<juce::File> sidecarsFoldedFrom(const juce::File& library)
{
    juce::Array<juce::File> found;
    for (const auto& set : library.findChildFiles(juce::File::findFiles, true, "*.a3mkv"))
        found.addArray(foldedFrom(a3t::sidecarFileFor(set)));
    return found;
}

// The names of every file and folder below `dir`, relative to it, sorted.
inline juce::StringArray namesBelow(const juce::File& dir)
{
    juce::StringArray names;
    for (const auto& f : dir.findChildFiles(juce::File::findFilesAndDirectories, true))
        names.add(f.getRelativePathFrom(dir));
    names.sort(false);
    return names;
}
} // namespace foldedincache
