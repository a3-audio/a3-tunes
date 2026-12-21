// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SaveEvents.h"

#include <FileLock.h>

#include <a3t/Json.h>
#include <a3t/Sidecar.h>
#include <a3t/Writer.h>

#include <filesystem>
#include <optional>

SaveBase saveBaseOf(const LoadedTrack& track)
{
    return {track.file, track.stamp, track.open.data.uuid, track.sidecar};
}

namespace
{
// Each event as the file will hold it: fields its type does not store (a Pos set's seed, say) are
// dropped, so the read-back compares what was meant to be written.
std::vector<a3t::Event> asStored(const std::vector<a3t::Event>& events)
{
    std::vector<a3t::Event> stored;
    for (const auto& event : events)
        if (auto back = a3t::eventFromVar(a3t::toVar(event)))
            stored.push_back(std::move(*back));
        else
            stored.push_back(event);
    return stored;
}

juce::String refusalFor(const SaveBase& base, const a3t::OpenResult& opened)
{
    if (opened.status != a3t::Status::ok)
        return "its a3t.json cannot be read as it was (" + opened.error + ")";
    if (opened.data.uuid != base.uuid)
        return "it is no longer the track that was opened (another uuid)";
    if (!opened.overLimit.isEmpty())
        return "it holds more than this reader keeps (" + opened.overLimit.joinIntoString(", ")
               + "); saving would drop the rest";
    return {};
}

juce::MemoryBlock bytesOf(const juce::File& file)
{
    juce::MemoryBlock bytes;
    if (file.existsAsFile())
        file.loadFileAsData(bytes);
    return bytes;
}

std::filesystem::path pathOf(const juce::File& file)
{
    return file.getFullPathName().toStdString();
}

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

// `data` with `events` in place of its own and its revision one above `revision`, each event as
// the file will hold it; why not, when the events break the format (checked as given, before the
// reader's view could quietly mend anything).
juce::String putEvents(a3t::A3tData& data, std::vector<a3t::Event> events, int revision, const HotCues* hotCues,
                       const LoopModel* loops)
{
    if (loops != nullptr)
        data.loops = loops->mergedInto(data.loops, hotCues != nullptr ? *hotCues : HotCues(data.cues));
    if (hotCues != nullptr)
        data.cues = hotCues->mergedInto(data.cues);
    a3t::sortEvents(events);
    data.events = std::move(events);
    data.revision = revision + 1;
    if (const auto problem = a3t::checkValues(data); problem.isNotEmpty())
        return "because the events break the format: " + problem;
    data.events = asStored(data.events);
    return {};
}

// What a fold promises the file holds: the events and every section a sidecar carries over whole.
bool holdsWhatWasMeant(const a3t::OpenResult& readBack, const a3t::A3tData& meant)
{
    if (readBack.status != a3t::Status::ok)
        return false;
    auto expected = readBack.data;
    expected.uuid = meant.uuid;
    expected.revision = meant.revision;
    expected.events = meant.events;
    expected.cues = meant.cues;
    expected.loops = meant.loops;
    expected.phrases = meant.phrases;
    expected.stems = meant.stems;
    expected.analysis = meant.analysis;
    return readBack.data == expected;
}

// "<sidecar name>.folded-<date>-<time>" beside it, never a name that is taken. Not a sidecar name
// (*.a3events.json), so neither a reader nor StemDeck takes it up again.
juce::File setAsideNameFor(const juce::File& sidecar)
{
    const auto base = sidecar.getFileName() + ".folded-" + juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S");
    auto candidate = sidecar.getSiblingFile(base);
    for (int n = 2; candidate.exists(); ++n)
        candidate = sidecar.getSiblingFile(base + "-" + juce::String(n));
    return candidate;
}

// A second name for the file as it is, so a fold can put it back: a hard link (nothing is copied),
// or a copy with its modification time where the file system has no links.
std::optional<juce::File> keepAWayBack(const juce::File& file)
{
    const auto backup = file.getSiblingFile(file.getFileName() + ".fold-backup-" + juce::Uuid().toString());
    std::error_code error;
    std::filesystem::create_hard_link(pathOf(file), pathOf(backup), error);
    if (!error)
        return backup;
    if (file.copyFileTo(backup) && backup.setLastModificationTime(file.getLastModificationTime()))
        return backup;
    backup.deleteFile();
    return std::nullopt;
}

// The file as it was before the fold. When nothing replaced it, the backup is only a second name
// of the same file and that name goes; otherwise the backup is renamed over the file.
bool putBack(const juce::File& backup, const juce::File& file)
{
    std::error_code error;
    if (std::filesystem::equivalent(pathOf(backup), pathOf(file), error))
        return backup.deleteFile();
    std::filesystem::rename(pathOf(backup), pathOf(file), error);
    return !error;
}
} // namespace

namespace
{
// "<set>.lock", the lock a3t's addStems and a3-analysis take: held from the stamp check to the read-back, so no
// other writer replaces the file in between. Never waited for: a busy file refuses the save.
bool lockForWriting(FileLock& lock)
{
    return lock.tryAcquire() != FileLock::Result::heldElsewhere;
}

const juce::String lockedText = "is being written (its stems are being added); save again in a moment";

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
    FileLock lock(base.file.getSiblingFile(base.file.getFileName() + ".lock"));
    if (!lockForWriting(lock))
        return refuse(lockedText);
    if (stampOf(base.file) != base.stamp)
        return refuse("changed on disk since it was opened; open it again to edit that version");

    const auto opened = a3t::openTrack(base.file);
    if (const auto why = refusalFor(base, opened); why.isNotEmpty())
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

bool FoldSteps::renameWithoutReplacing(const juce::File& from, const juce::File& to)
{
    if (to.exists() || !from.existsAsFile())
        return false;
    std::error_code error;
    std::filesystem::rename(pathOf(from), pathOf(to), error);
    return !error;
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
    const auto refuse = [&base](const juce::String& why) {
        return SaveResult{"Not folded: " + base.file.getFileName() + " " + why
                              + "; the file and the sidecar are as they were",
                          {}, {}};
    };
    const auto& sidecarFile = base.sidecar.file;
    if (base.sidecar.state == RigSidecar::State::untouched)
        return refuse("has a sidecar beside it that Tunes does not touch (" + base.sidecar.note + ")");
    if (base.sidecar.state != RigSidecar::State::applied)
        return refuse("is shown without a rig sidecar: there is nothing to fold");
    FileLock lock(base.file.getSiblingFile(base.file.getFileName() + ".lock"));
    if (!lockForWriting(lock))
        return refuse(lockedText);
    if (stampOf(base.file) != base.stamp)
        return refuse("changed on disk since it was opened; open it again");
    if (bytesOf(sidecarFile) != base.sidecar.bytes)
        return refuse("has a sidecar that changed since it was opened (the rig wrote it); open it again");

    const auto opened = a3t::openTrack(base.file);
    if (const auto why = refusalFor(base, opened); why.isNotEmpty())
        return refuse(why);
    const auto loaded = a3t::loadSidecar(sidecarFile);
    if (loaded.status != a3t::Status::ok || loaded.sidecar.basedOnUuid != opened.data.uuid)
        return refuse("has a sidecar that no longer reads as this track's; open it again");
    // As `a3t merge` keeps such a sidecar: the file cannot hold what this a3t does not know.
    if (const auto unknown = loaded.sidecar.unknownKeyNames(); !unknown.isEmpty())
        return refuse("has a sidecar with keys this Tunes cannot carry into the file ("
                      + unknown.joinIntoString(", ") + ")");

    auto data = a3t::overlay(opened.data, loaded.sidecar);
    if (const auto problem = putEvents(data, std::move(events), opened.data.revision, hotCues, loops); problem.isNotEmpty())
        return refuse(problem);

    const auto backup = keepAWayBack(base.file);
    if (!backup)
        return refuse("cannot be kept for a way back (no link or copy could be made beside it)");
    // Every failure from here on puts the file back before it says so.
    const auto failed = [&](const juce::String& why) {
        if (!putBack(*backup, base.file))
            return SaveResult{"Fold failed: " + base.file.getFileName() + " " + why
                                  + "; the file could not be put back, its old version is "
                                  + backup->getFullPathName() + "; the sidecar is untouched",
                              {}, {}};
        return refuse(why);
    };

    const auto written = steps.rewrite(base.file, data);
    if (!written.ok)
        return failed("could not be rewritten: " + written.error);
    if (!holdsWhatWasMeant(steps.readBack(base.file), data))
        return failed("did not read back as written");
    if (bytesOf(sidecarFile) != base.sidecar.bytes)
        return failed("has a sidecar the rig wrote during the fold");
    const auto aside = setAsideNameFor(sidecarFile);
    if (!steps.setAside(sidecarFile, aside))
        return failed("has a sidecar that could not be renamed to " + aside.getFileName());

    // The fold holds: the backup is the replaced version only now (the link or copy made above).
    backup->deleteFile();
    return {{}, stampOf(base.file), aside};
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
