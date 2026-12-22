// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SetWrite.h"

#include <FileLock.h>

#include <a3t/Cache.h>
#include <a3t/Json.h>
#include <a3t/Sidecar.h>
#include <a3t/Writer.h>

#include <filesystem>

namespace
{
constexpr int hashedHeadBytes = 1024 * 1024;

// FNV-1a over the first bytes: not a secret, only a change detector.
juce::uint64 hashOfHead(const juce::File& file)
{
    juce::FileInputStream stream(file);
    if (!stream.openedOk())
        return 0;
    juce::HeapBlock<juce::uint8> bytes(hashedHeadBytes);
    const auto count = stream.read(bytes, hashedHeadBytes);
    juce::uint64 hash = 14695981039346656037ull;
    for (int i = 0; i < count; ++i)
        hash = (hash ^ bytes[i]) * 1099511628211ull;
    return hash;
}

// Why Tunes leaves a sidecar alone, in StemDeck's words (TrackEvents::a3mkvNote); empty for one it
// shows and may fold.
juce::String whyUntouched(const a3t::LoadedSidecar& loaded, const a3t::A3tData& data)
{
    if (loaded.status == a3t::Status::damaged)
        return "damaged";
    if (loaded.status == a3t::Status::newer)
        return "from a newer version";
    if (!a3t::belongsTo(loaded.sidecar, data))
        return "of another track";
    // StemDeck's v1 events file knows shots only; overlaid whole it would hide the file's positions.
    if (loaded.sidecar.basedOnUuid.isEmpty())
        return "an old v1 events file (shots only)";
    return {};
}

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
} // namespace

FileStamp stampOf(const juce::File& file)
{
    if (!file.existsAsFile())
        return {};
    return {file.getSize(), file.getLastModificationTime().toMilliseconds(), hashOfHead(file)};
}

RigSidecar rigSidecarOf(const a3t::OpenResult& opened, const juce::File& beside, juce::MemoryBlock besideBytes)
{
    if (opened.status != a3t::Status::ok)
        return {};
    RigSidecar sidecar;
    sidecar.file = opened.appliedSidecar != juce::File() ? opened.appliedSidecar : beside;
    if (!sidecar.file.existsAsFile())
        return {};
    sidecar.bytes = sidecar.file == beside ? std::move(besideBytes) : setwrite::bytesOf(sidecar.file);
    const auto name = sidecar.file.getFileName();
    if (const auto why = whyUntouched(a3t::loadSidecar(sidecar.file), opened.data); why.isNotEmpty())
    {
        sidecar.state = RigSidecar::State::untouched;
        sidecar.note = "sidecar " + name + " " + why + ": the file's own events are shown; Tunes does not touch "
                       "it, edits are not saved";
        return sidecar;
    }
    sidecar.state = RigSidecar::State::applied;
    sidecar.note = "rig edits (sidecar) included: " + name + "; to save, Fold sidecar into file";
    return sidecar;
}

namespace setwrite
{
const char* const lockedText = "is being written (its stems are being added); save again in a moment";

juce::MemoryBlock bytesOf(const juce::File& file)
{
    juce::MemoryBlock bytes;
    if (file.existsAsFile())
        file.loadFileAsData(bytes);
    return bytes;
}

juce::File lockFileOf(const juce::File& set)
{
    return a3t::lockPathFor(set);
}

juce::String whyNotLocked(FileLock& lock)
{
    switch (lock.tryAcquire())
    {
        case FileLock::Result::acquired: return {};
        case FileLock::Result::heldElsewhere: return lockedText;
        case FileLock::Result::unavailable: break;
    }
    return "cannot be locked for writing outside the library (the cache folder " + a3t::cacheDir().getFullPathName()
           + " cannot be used); nothing written";
}

bool rigSidecarIsBeside(const juce::File& file, const juce::String& uuid)
{
    return a3t::sidecarFileFor(file).existsAsFile() || a3t::findSidecarByUuid(file.getParentDirectory(), uuid).has_value();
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

juce::String putEvents(a3t::A3tData& data, std::vector<a3t::Event> events, int revision)
{
    a3t::sortEvents(events);
    data.events = std::move(events);
    data.revision = revision + 1;
    if (const auto problem = a3t::checkValues(data); problem.isNotEmpty())
        return "because the events break the format: " + problem;
    data.events = asStored(data.events);
    return {};
}

namespace
{
std::filesystem::path pathOf(const juce::File& file)
{
    return file.getFullPathName().toStdString();
}
} // namespace

std::optional<juce::File> keepAWayBack(const juce::File& file, const juce::String& what)
{
    const auto wayBack = file.getSiblingFile(file.getFileName() + "." + what + "-" + juce::Uuid().toString());
    std::error_code error;
    std::filesystem::create_hard_link(pathOf(file), pathOf(wayBack), error);
    if (!error)
        return wayBack;
    if (file.copyFileTo(wayBack) && wayBack.setLastModificationTime(file.getLastModificationTime()))
        return wayBack;
    wayBack.deleteFile();
    return std::nullopt;
}

bool putBack(const juce::File& wayBack, const juce::File& file)
{
    std::error_code error;
    if (std::filesystem::equivalent(pathOf(wayBack), pathOf(file), error))
        return wayBack.deleteFile();
    std::filesystem::rename(pathOf(wayBack), pathOf(file), error);
    return !error;
}

juce::File setAsideNameFor(const juce::File& file)
{
    return a3t::foldedPathFor(file);
}
} // namespace setwrite
