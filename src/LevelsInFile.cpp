// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LevelsInFile.h"

#include <FileLock.h>

#include <a3t/Reader.h>

namespace levelsinfile
{
namespace
{
// What the file must read back as: its a3t.json as before, now pointing to the levels, and the document itself.
bool holdsTheLevels(const juce::File& a3mkv, const a3t::A3tData& before, const juce::String& document, const Steps& steps)
{
    const auto readBack = a3t::openTrack(a3mkv);
    if (readBack.status != a3t::Status::ok)
        return false;
    auto expected = before;
    expected.analysis.levels = a3t::AttachmentRef{a3t::levelsAttachment, a3t::levelsVersion, {}};
    return readBack.data == expected && steps.readBack(a3mkv) == document;
}
} // namespace

juce::String store(const juce::File& a3mkv, const std::string& document, const StillTheSame& stillTheSame,
                   const Steps& steps)
{
    const auto name = a3mkv.getFileName();
    FileLock lock(setwrite::lockFileOf(a3mkv));
    if (const auto why = setwrite::whyNotLocked(lock); why.isNotEmpty())
        return name + " " + why;
    if (const auto why = stillTheSame(); why.isNotEmpty())
        return name + " " + why + "; its levels are not stored";
    const auto opened = a3t::openTrack(a3mkv);
    if (opened.status != a3t::Status::ok)
        return name + " does not read as a track (" + opened.error + ")";
    if (!opened.overLimit.isEmpty())
        return name + " holds more than this reader keeps (" + opened.overLimit.joinIntoString(", ")
               + "); a rewrite would drop the rest";

    const auto wayBack = setwrite::keepAWayBack(a3mkv, "levels-backup");
    if (!wayBack)
        return name + " cannot be kept for a way back (no link or copy could be made beside it)";
    const auto putBackAnd = [&](const juce::String& why) {
        if (!setwrite::putBack(*wayBack, a3mkv))
            return name + " " + why + "; it could not be put back, its old version is " + wayBack->getFullPathName();
        return name + " " + why + "; the file is as it was";
    };

    const auto text = juce::String::fromUTF8(document.data(), (int)document.size());
    a3t::AnalysisAttachments levels;
    levels.levels = text;
    if (const auto written = steps.rewrite(a3mkv, opened.data, levels); !written.ok)
        return putBackAnd("could not take its levels: " + written.error);
    if (!holdsTheLevels(a3mkv, opened.data, text, steps))
        return putBackAnd("did not read back with its levels");
    wayBack->deleteFile();
    return {};
}

Deferred::Deferred(const StemSet& s) : set(s), keyBefore(stemlevels::keyFor(s)) {}

stemlevels::A3mkvWriter Deferred::writer()
{
    return [this](const juce::File& target, const std::string& measured) -> juce::String {
        if (target != set.firstFile())
            return "the levels of " + set.firstFile().getFileName() + " were offered for " + target.getFileName();
        document = measured;
        return {};
    };
}

// The audio as before the measuring and as now: a file whose stems were replaced meanwhile is not written.
juce::String Deferred::whyOtherAudio() const
{
    const auto now = stemlevels::keyFor(set);
    if (!document || keyBefore.isEmpty() || now != keyBefore || document->find(now.toStdString()) == std::string::npos)
        return "holds other audio than the levels were measured from";
    return {};
}

juce::String Deferred::store(const Steps& steps)
{
    if (!document)
        return {};
    return levelsinfile::store(set.firstFile(), *document, [this] { return whyOtherAudio(); }, steps);
}

std::optional<juce::String> Deferred::forTheEventsWrite() const
{
    if (!document || whyOtherAudio().isNotEmpty())
        return std::nullopt;
    return juce::String::fromUTF8(document->data(), (int)document->size());
}
} // namespace levelsinfile
