// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "FoldSidecar.h"

#include "AddWaveform.h"
#include "FoldLevels.h"

#include <FileLock.h>

#include <a3t/Sidecar.h>

#include <filesystem>
#include <map>
#include <optional>
#include <ostream>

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

// Why a rewrite with its way back stopped. `stranded`: the file could not be put back; its old version is there.
struct Stop
{
    fold::Kind kind = fold::Kind::failed;
    juce::String why;
    juce::File stranded;
};

// `data` into the file by `steps`, read back and compared, then `last` (empty: none), the caller's own last step; a link
// (or copy) made before is the way back, and every stop puts the file back before it says so. nullopt: done, and the
// way back is gone.
std::optional<Stop> rewriteKeepingAWayBack(const juce::File& file, const a3t::A3tData& data, const FoldSteps& steps,
                                           const std::function<std::optional<Stop>()>& last)
{
    const auto backup = keepAWayBack(file);
    if (!backup)
        return Stop{fold::Kind::failed, "cannot be kept for a way back (no link or copy could be made beside it)", {}};
    const auto putBackAnd = [&](fold::Kind kind, const juce::String& why) {
        if (!putBack(*backup, file))
            return Stop{fold::Kind::failed, why, *backup};
        return Stop{kind, why, {}};
    };

    const auto written = steps.rewrite(file, data);
    if (!written.ok)
        return putBackAnd(fold::Kind::failed, "could not be rewritten: " + written.error);
    if (!holdsWhatWasMeant(steps.readBack(file), data))
        return putBackAnd(fold::Kind::failed, "did not read back as written");
    if (last)
        if (const auto stop = last())
            return putBackAnd(stop->kind, stop->why);
    // It holds: the backup is the replaced version only now (the link or copy made above).
    backup->deleteFile();
    return std::nullopt;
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

    juce::File aside;
    const auto setSidecarAside = [&]() -> std::optional<Stop> {
        if (setwrite::bytesOf(sidecarFile) != base.sidecar.bytes)
            return Stop{Kind::refused, "has a sidecar the rig wrote during the fold", {}};
        aside = setAsideNameFor(sidecarFile);
        if (!steps.setAside(sidecarFile, aside))
            return Stop{Kind::failed, "has a sidecar that could not be renamed to " + aside.getFileName(), {}};
        return std::nullopt;
    };
    if (const auto stop = rewriteKeepingAWayBack(base.file, data, steps, setSidecarAside))
    {
        if (stop->stranded != juce::File())
            return {Kind::failed,
                    "Fold failed: " + base.file.getFileName() + " " + stop->why
                        + "; the file could not be put back, its old version is " + stop->stranded.getFullPathName()
                        + "; the sidecar is untouched",
                    {}, {}};
        return notFolded(stop->kind, stop->why);
    }
    return {Kind::folded, base.file.getFileName() + " holds the sidecar now; it is set aside as " + aside.getFileName(),
            stampOf(base.file), aside};
}

Result writeInto(const SaveBase& base, const Change& change, const FoldSteps& steps)
{
    const auto name = base.file.getFileName();
    const auto notWritten = [&name](Kind kind, const juce::String& why) {
        return Result{kind, "Not written: " + name + " " + why + "; the file is as it was", {}, {}};
    };
    const auto sidecarText = "has a rig sidecar beside it: the rig keeps its changes there";
    if (base.sidecar.state != RigSidecar::State::none)
        return notWritten(Kind::refused, sidecarText);

    FileLock lock(setwrite::lockFileOf(base.file));
    if (!setwrite::lockForWriting(lock))
        return notWritten(Kind::refused, setwrite::lockedText);
    if (stampOf(base.file) != base.stamp)
        return notWritten(Kind::refused, "changed on disk since it was read");
    if (setwrite::rigSidecarIsBeside(base.file, base.uuid))
        return notWritten(Kind::refused, sidecarText);
    const auto opened = a3t::openTrack(base.file);
    if (const auto why = setwrite::refusalFor(base, opened); why.isNotEmpty())
        return notWritten(Kind::failed, why);
    auto data = opened.data;
    if (const auto problem = change(data, opened.data.revision); problem.isNotEmpty())
        return notWritten(Kind::failed, problem);

    if (const auto stop = rewriteKeepingAWayBack(base.file, data, steps, {}))
    {
        if (stop->stranded != juce::File())
            return {Kind::failed,
                    "Write failed: " + name + " " + stop->why + "; the file could not be put back, its old version is "
                        + stop->stranded.getFullPathName(),
                    {}, {}};
        return notWritten(stop->kind, stop->why);
    }
    return {Kind::written, name + " holds the change", stampOf(base.file), {}};
}

namespace
{
constexpr int exitOk = 0, exitFailure = 2;

const char* wordFor(Kind kind)
{
    switch (kind)
    {
        case Kind::folded: return "folded";
        case Kind::wouldFold: return "would fold";
        case Kind::nothing: return "nothing";
        case Kind::refused: return "refused";
        case Kind::failed: return "failed";
        case Kind::written: return "written";
    }
    return "failed";
}

// The sets `paths` name: an .a3mkv, or every .a3mkv below a folder (findA3mkvFiles, as the other commands scan).
bool collectSets(const juce::StringArray& paths, std::vector<juce::File>& sets, std::ostream& err)
{
    for (const auto& path : paths)
    {
        const juce::File target(path);
        if (target.isDirectory())
            for (const auto& file : findA3mkvFiles(target))
                sets.push_back(file);
        else if (target.existsAsFile() && target.hasFileExtension("a3mkv"))
            sets.push_back(target);
        else
        {
            err << "a3tunes fold: neither an .a3mkv nor a folder: " << path << "\n";
            return false;
        }
    }
    return true;
}
} // namespace

// The stamp is taken and the sidecar's bytes read before the reader opens the file, so a write meanwhile shows up as a
// change.
std::optional<SaveBase> baseOf(const juce::File& set)
{
    SaveBase base;
    base.file = set;
    base.stamp = stampOf(set);
    const auto beside = a3t::sidecarFileFor(set);
    auto besideBytes = setwrite::bytesOf(beside);
    const auto opened = a3t::openTrackWithSidecar(set);
    if (opened.status != a3t::Status::ok)
        return std::nullopt;
    base.uuid = opened.data.uuid;
    base.sidecar = rigSidecarOf(opened, beside, std::move(besideBytes));
    return base;
}

Result foldSet(const juce::File& set, bool dryRun, const FoldSteps& steps)
{
    const auto base = baseOf(set);
    if (!base)
        return {Kind::failed, "Not folded: " + set.getFileName() + " cannot be read as a track", {}, {}};
    if (base->sidecar.state == RigSidecar::State::none)
        return {Kind::nothing, "nothing to fold: " + set.getFileName() + " has no rig sidecar", {}, {}};
    // The overlay's events as they are at the fold (the sidecar's bytes are checked to be the ones read): no edits.
    const auto overlayEvents = [](a3t::A3tData& data, int fileRevision) {
        return setwrite::putEvents(data, data.events, fileRevision);
    };
    return foldWith(*base, overlayEvents, steps, dryRun);
}

int run(const juce::StringArray& args, std::ostream& out, std::ostream& err)
{
    bool dryRun = false;
    juce::StringArray paths;
    for (const auto& arg : args)
    {
        if (arg == "--dry-run")
            dryRun = true;
        else if (arg.startsWith("--"))
        {
            err << "a3tunes fold: unknown option " << arg << "\n";
            return exitFailure;
        }
        else
            paths.add(arg);
    }
    if (paths.isEmpty())
    {
        err << "a3tunes fold: give .a3mkv files or folders\n";
        return exitFailure;
    }
    std::vector<juce::File> sets;
    if (!collectSets(paths, sets, err))
        return exitFailure;

    std::map<Kind, int> counts;
    std::map<foldlevels::Kind, int> levelCounts;
    for (const auto& set : sets)
    {
        // The levels first: whether they match is judged by the file's time, which the sidecar's fold changes.
        const auto levels = foldlevels::foldLevels(set, dryRun);
        ++levelCounts[levels.kind];
        if (levels.kind != foldlevels::Kind::nothing)
            out << "levels " << foldlevels::wordFor(levels.kind) << "  " << set.getFullPathName() << "  " << levels.text
                << "\n";
        const auto result = foldSet(set, dryRun);
        ++counts[result.kind];
        out << wordFor(result.kind) << "  " << set.getFullPathName() << "  " << result.text << "\n";
    }
    out << "sets: " << sets.size() << ", " << (dryRun ? "would fold: " : "folded: ")
        << counts[dryRun ? Kind::wouldFold : Kind::folded] << ", nothing to fold: " << counts[Kind::nothing]
        << ", refused: " << counts[Kind::refused] << ", failed: " << counts[Kind::failed] << "\n";
    if (const auto files = (int)sets.size() - levelCounts[foldlevels::Kind::nothing]; files > 0)
        out << "levels files: " << files << ", " << (dryRun ? "would fold: " : "folded: ")
            << levelCounts[dryRun ? foldlevels::Kind::wouldFold : foldlevels::Kind::folded]
            << ", mismatch (left): " << levelCounts[foldlevels::Kind::mismatch]
            << ", failed: " << levelCounts[foldlevels::Kind::failed] << "\n";
    return counts[Kind::failed] > 0 || levelCounts[foldlevels::Kind::failed] > 0 ? exitFailure : exitOk;
}
} // namespace fold
