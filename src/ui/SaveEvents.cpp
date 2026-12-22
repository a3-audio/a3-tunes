// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SaveEvents.h"

#include <FileLock.h>

#include <a3t/Json.h>
#include <a3t/Sidecar.h>
#include <a3t/Writer.h>


SaveBase saveBaseOf(const LoadedTrack& track)
{
    return {track.file, track.stamp, track.open.data.uuid, track.sidecar};
}

namespace
{
// Why the rig's sidecar stops a plain save into the file; empty when there is none.
juce::String sidecarRefusal(const SaveBase& base)
{
    switch (base.sidecar.state)
    {
        case RigSidecar::State::applied:
            return "is shown with the rig's sidecar " + base.sidecar.file.getFileName()
                   + "; Fold sidecar into file writes both into the file";
        case RigSidecar::State::untouched:
            return "has a sidecar beside it that Tunes does not touch (" + base.sidecar.note + ")";
        case RigSidecar::State::none:
            break;
    }
    const auto appeared = a3t::sidecarFileFor(base.file).existsAsFile()
                          || a3t::findSidecarByUuid(base.file.getParentDirectory(), base.uuid).has_value();
    return appeared ? juce::String("has a rig sidecar beside it since it was opened; open it again") : juce::String();
}

// setwrite::putEvents with the pads' cues and loops, when given, merged into the file's first.
juce::String putEvents(a3t::A3tData& data, std::vector<a3t::Event> events, int revision, const HotCues* hotCues,
                       const LoopModel* loops)
{
    if (loops != nullptr)
        data.loops = loops->mergedInto(data.loops, hotCues != nullptr ? *hotCues : HotCues(data.cues));
    if (hotCues != nullptr)
        data.cues = hotCues->mergedInto(data.cues);
    return setwrite::putEvents(data, std::move(events), revision);
}

// The one route of a save into the file: refused before anything is written as saveEvents says; `change` makes
// a3t.json's new form from the file's own (an error refuses), the revision goes up by one, the file is rewritten
// (rewriteMetadata) and read back; `holds` says whether the read-back holds what was meant.
SaveResult rewriteInPlace(const SaveBase& base, const std::function<juce::String(a3t::A3tData&)>& change,
                          const std::function<bool(const a3t::A3tData& readBack, const a3t::A3tData& meant)>& holds,
                          const juce::String& what)
{
    const auto refuse = [&base](const juce::String& why) {
        return SaveResult{"Not saved: " + base.file.getFileName() + " " + why, {}, {}};
    };
    if (const auto why = sidecarRefusal(base); why.isNotEmpty())
        return refuse(why);
    FileLock lock(setwrite::lockFileOf(base.file));
    if (!setwrite::lockForWriting(lock))
        return refuse(setwrite::lockedText);
    if (stampOf(base.file) != base.stamp)
        return refuse("changed on disk since it was opened; open it again to edit that version");

    const auto opened = a3t::openTrack(base.file);
    if (const auto why = setwrite::refusalFor(base, opened); why.isNotEmpty())
        return refuse(why);

    auto data = opened.data;
    if (const auto problem = change(data); problem.isNotEmpty())
        return refuse(problem);
    data.revision = opened.data.revision + 1;

    const auto written = a3t::rewriteMetadata(base.file, data);
    if (!written.ok)
        return refuse("(the file is unchanged): " + written.error);

    const auto readBack = a3t::openTrack(base.file);
    if (readBack.status != a3t::Status::ok || !holds(readBack.data, data))
        return {"Saved " + base.file.getFileName() + ", but reading it back gives other " + what + ": check it", {}, {}};
    return {{}, stampOf(base.file), {}};
}
} // namespace

SaveResult saveEvents(const SaveBase& base, std::vector<a3t::Event> events, const HotCues* hotCues, const LoopModel* loops)
{
    return rewriteInPlace(
        base,
        [&events, hotCues, loops](a3t::A3tData& data) {
            return putEvents(data, std::move(events), data.revision, hotCues, loops);
        },
        [hotCues, loops](const a3t::A3tData& readBack, const a3t::A3tData& meant) {
            return readBack.events == meant.events && (hotCues == nullptr || hotcues::same(readBack.cues, meant.cues))
                   && (loops == nullptr || cueloops::same(readBack.loops, meant.loops));
        },
        "events, cues or loops");
}

SaveResult saveTrackEdit(const SaveBase& base, const TrackEdit& edit)
{
    return rewriteInPlace(
        base,
        [&edit](a3t::A3tData& data) -> juce::String {
            edit.applyTo(data);
            if (const auto problem = a3t::checkValues(data); problem.isNotEmpty())
                return "because a value breaks the format: " + problem;
            return {};
        },
        [](const a3t::A3tData& readBack, const a3t::A3tData& meant) {
            // As the file holds it: every number rounded as the writer rounds it (a3t::quantised).
            return readBack == a3t::parse(a3t::serialise(meant)).data;
        },
        "track fields, stems or grid");
}

juce::String foldQuestion(const SaveBase& base)
{
    return "Fold the rig's sidecar into " + base.file.getFileName() + "?\n\n"
           + "The events as shown here (the rig's edits and yours) and the sidecar's grid and cue corrections "
             "are written into the file. The file is then read back and checked; only after that is the "
             "sidecar set aside: renamed to "
           + base.sidecar.file.getFileName()
           + ".folded-<date>-<time> beside it, so nothing is deleted. If any step fails, the file and the "
             "sidecar stay as they were.\n\nDo this only while no deck has this track loaded.";
}

SaveResult foldSidecar(const SaveBase& base, std::vector<a3t::Event> events, const FoldSteps& steps,
                       const HotCues* hotCues, const LoopModel* loops)
{
    const auto folded = fold::foldWith(
        base,
        [&events, hotCues, loops](a3t::A3tData& data, int fileRevision) {
            return putEvents(data, std::move(events), fileRevision, hotCues, loops);
        },
        steps);
    if (folded.kind != fold::Kind::folded)
        return {folded.text, {}, {}};
    return {{}, folded.stamp, folded.setAside};
}

SaveResult saveMyTags(const SaveBase& base, const juce::StringArray& myTags)
{
    return rewriteInPlace(
        base,
        [&myTags](a3t::A3tData& data) -> juce::String {
            data.track.myTags = myTags;
            if (const auto problem = a3t::checkValues(data); problem.isNotEmpty())
                return "because a value breaks the format: " + problem;
            return {};
        },
        [](const a3t::A3tData& readBack, const a3t::A3tData& meant) { return readBack.track.myTags == meant.track.myTags; },
        "tags");
}

SaveResult rewriteMyTags(const juce::File& file, const std::function<juce::StringArray(juce::StringArray)>& rewrite,
                         juce::StringArray& before)
{
    const auto opened = a3t::openTrack(file);
    if (opened.status != a3t::Status::ok)
        return {"Not saved: " + file.getFileName() + " cannot be read as a track", {}, {}};
    before = opened.data.track.myTags;
    const auto after = rewrite(before);
    const SaveBase base{file, stampOf(file), opened.data.uuid, {}};
    if (after == before)
        return {{}, base.stamp, {}};
    return saveMyTags(base, after);
}
