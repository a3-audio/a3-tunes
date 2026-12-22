// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "FoldLevels.h"

#include "A3mkvStemSet.h"
#include "FoldSidecar.h"

#include <StemLevelsFile.h>
#include <a3t/Cache.h>
#include <TempoAnalysis.h>

namespace foldlevels
{
Result foldLevels(const juce::File& a3mkv, bool dryRun, const levelsinfile::Steps& steps)
{
    const auto info = readA3mkvInfo(a3mkv);
    const auto set = a3mkvStemSet(a3mkv, info);
    const auto beside = stemlevels::besideFileFor(a3mkv);
    if (!beside.existsAsFile())
        return {Kind::nothing, "no levels file beside " + a3mkv.getFileName(), {}};
    const auto name = beside.getFileName();
    const auto left = [&name](Kind kind, const juce::String& why) {
        return Result{kind, name + " " + why + "; it is left as it is", {}};
    };
    if (info.status != a3t::Status::ok)
        return left(Kind::failed, "lies beside a file that does not read as a track");

    // The key it was written under is the file's name, size and time then: it matches only the file as it is now.
    const auto asRead = stampOf(a3mkv);
    const auto windows = stemlevels::read(beside, AnalysisCache::keyFor(set));
    if (!windows)
        return left(Kind::mismatch, "does not match " + a3mkv.getFileName()
                                        + " as it is now (written for an earlier state of it, or damaged)");
    if (dryRun)
        return {Kind::wouldFold, name + " matches " + a3mkv.getFileName() + "; nothing written", {}};

    const bool holdsItsOwn = stemlevels::read(set).has_value();
    if (!holdsItsOwn)
    {
        const auto key = stemlevels::keyFor(set);
        if (key.isEmpty())
            return left(Kind::failed, "cannot be keyed: the audio of " + a3mkv.getFileName() + " does not read");
        const auto stillAsRead = [&]() -> juce::String {
            return stampOf(a3mkv) == asRead ? juce::String() : juce::String("changed on disk since its levels file was read");
        };
        if (const auto why = levelsinfile::store(a3mkv, stemlevels::documentFor(key, *windows), stillAsRead, steps);
            why.isNotEmpty())
            return left(Kind::failed, "not folded: " + why);
    }
    const auto aside = setwrite::setAsideNameFor(beside);
    if (const auto why = a3t::moveIntoCache(beside, aside); why.isNotEmpty())
        return left(Kind::failed, "is in " + a3mkv.getFileName() + " now but could not be moved out of the library: " + why);
    return {Kind::folded,
            (holdsItsOwn ? a3mkv.getFileName() + " holds its own levels already; "
                         : a3mkv.getFileName() + " holds the levels now; ")
                + name + " is set aside as " + aside.getFullPathName(),
            aside};
}

const char* wordFor(Kind kind)
{
    switch (kind)
    {
        case Kind::folded: return "folded";
        case Kind::wouldFold: return "would fold";
        case Kind::nothing: return "nothing";
        case Kind::mismatch: return "mismatch";
        case Kind::failed: return "failed";
    }
    return "failed";
}
} // namespace foldlevels
