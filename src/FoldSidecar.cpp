// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "FoldSidecar.h"

#include <FileLock.h>

#include <a3t/Sidecar.h>

#include <filesystem>
#include <optional>

namespace
{
std::filesystem::path pathOf(const juce::File& file)
{
    return file.getFullPathName().toStdString();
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

// Every check of a fold before its first write, all of them reads: the stamps and bytes as `base` read them, the file
// and the sidecar still this track's, a sidecar this a3t can carry whole; `data` gets the file with the sidecar over it
// and `change` applied. A refusal's Kind and why; nullopt when the fold may go on.
std::optional<fold::Result> checkBeforeWriting(const SaveBase& base, const fold::Change& change, a3t::A3tData& data)
{
    const auto refuse = [](fold::Kind kind, const juce::String& why) { return fold::Result{kind, why, {}, {}}; };
    if (stampOf(base.file) != base.stamp)
        return refuse(fold::Kind::refused, "changed on disk since it was opened; open it again");
    if (setwrite::bytesOf(base.sidecar.file) != base.sidecar.bytes)
        return refuse(fold::Kind::refused, "has a sidecar that changed since it was opened (the rig wrote it); open it again");

    const auto opened = a3t::openTrack(base.file);
    if (const auto why = setwrite::refusalFor(base, opened); why.isNotEmpty())
        return refuse(fold::Kind::failed, why);
    const auto loaded = a3t::loadSidecar(base.sidecar.file);
    if (loaded.status != a3t::Status::ok || loaded.sidecar.basedOnUuid != opened.data.uuid)
        return refuse(fold::Kind::refused, "has a sidecar that no longer reads as this track's; open it again");
    // As `a3t merge` keeps such a sidecar: the file cannot hold what this a3t does not know.
    if (const auto unknown = loaded.sidecar.unknownKeyNames(); !unknown.isEmpty())
        return refuse(fold::Kind::refused, "has a sidecar with keys this Tunes cannot carry into the file ("
                                               + unknown.joinIntoString(", ") + ")");

    data = a3t::overlay(opened.data, loaded.sidecar);
    if (const auto problem = change(data, opened.data.revision); problem.isNotEmpty())
        return refuse(fold::Kind::failed, problem);
    return std::nullopt;
}
} // namespace

bool FoldSteps::renameWithoutReplacing(const juce::File& from, const juce::File& to)
{
    if (to.exists() || !from.existsAsFile())
        return false;
    std::error_code error;
    std::filesystem::rename(pathOf(from), pathOf(to), error);
    return !error;
}

namespace fold
{
Result foldWith(const SaveBase& base, const Change& change, const FoldSteps& steps, bool dryRun)
{
    const auto notFolded = [&base](Kind kind, const juce::String& why) {
        return Result{kind,
                      "Not folded: " + base.file.getFileName() + " " + why + "; the file and the sidecar are as they were",
                      {}, {}};
    };
    const auto& sidecarFile = base.sidecar.file;
    if (base.sidecar.state == RigSidecar::State::untouched)
        return notFolded(Kind::refused, "has a sidecar beside it that Tunes does not touch (" + base.sidecar.note + ")");
    if (base.sidecar.state != RigSidecar::State::applied)
        return notFolded(Kind::nothing, "is shown without a rig sidecar: there is nothing to fold");

    a3t::A3tData data;
    if (dryRun)
    {
        if (const auto refusal = checkBeforeWriting(base, change, data))
            return notFolded(refusal->kind, refusal->text);
        return {Kind::wouldFold, sidecarFile.getFileName() + " passes every check before the first write; nothing written",
                {}, {}};
    }

    FileLock lock(setwrite::lockFileOf(base.file));
    if (!setwrite::lockForWriting(lock))
        return notFolded(Kind::refused, setwrite::lockedText);
    if (const auto refusal = checkBeforeWriting(base, change, data))
        return notFolded(refusal->kind, refusal->text);

    const auto backup = keepAWayBack(base.file);
    if (!backup)
        return notFolded(Kind::failed, "cannot be kept for a way back (no link or copy could be made beside it)");
    // Every failure from here on puts the file back before it says so.
    const auto putBackAnd = [&](Kind kind, const juce::String& why) {
        if (!putBack(*backup, base.file))
            return Result{Kind::failed,
                          "Fold failed: " + base.file.getFileName() + " " + why
                              + "; the file could not be put back, its old version is " + backup->getFullPathName()
                              + "; the sidecar is untouched",
                          {}, {}};
        return notFolded(kind, why);
    };

    const auto written = steps.rewrite(base.file, data);
    if (!written.ok)
        return putBackAnd(Kind::failed, "could not be rewritten: " + written.error);
    if (!holdsWhatWasMeant(steps.readBack(base.file), data))
        return putBackAnd(Kind::failed, "did not read back as written");
    if (setwrite::bytesOf(sidecarFile) != base.sidecar.bytes)
        return putBackAnd(Kind::refused, "has a sidecar the rig wrote during the fold");
    const auto aside = setAsideNameFor(sidecarFile);
    if (!steps.setAside(sidecarFile, aside))
        return putBackAnd(Kind::failed, "has a sidecar that could not be renamed to " + aside.getFileName());

    // The fold holds: the backup is the replaced version only now (the link or copy made above).
    backup->deleteFile();
    return {Kind::folded, base.file.getFileName() + " holds the sidecar now; it is set aside as " + aside.getFileName(),
            stampOf(base.file), aside};
}

} // namespace fold
