// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <a3t/Events.h>
#include <a3t/Reader.h>

#include <juce_core/juce_core.h>

#include <optional>
#include <vector>

class FileLock;

// What a write into an .a3mkv needs to know of the file as it was read, without any UI: its stamp, the rig's sidecar
// beside it as found, and the checks every route into the file shares (saveEvents, the fold).

// What a file was when it was read: a save refuses when it is no longer that (someone else wrote it).
struct FileStamp
{
    juce::int64 size = -1;
    juce::int64 modifiedMs = 0;
    // Of the first bytes of the file (where the head with a3t.json lies): a save writes the head in place, so the length
    // stays and the time can fall in the same clock tick as another writer's.
    juce::uint64 headHash = 0;

    bool operator==(const FileStamp& other) const
    {
        return size == other.size && modifiedMs == other.modifiedMs && headHash == other.headHash;
    }
    bool operator!=(const FileStamp& other) const { return !(*this == other); }
};

FileStamp stampOf(const juce::File&);

// The rig's sidecar beside an .a3mkv (a3t::sidecarFileFor, or the one in the folder naming the
// file's uuid), as the loader found it. StemDeck writes its edits there and never into the file;
// Tunes shows them with the file's own and leaves the file alone while one is there.
struct RigSidecar
{
    enum class State
    {
        none,     // no sidecar: Tunes saves into the file
        applied,  // the shown data is the file with this sidecar over it; it can be folded into the file
        untouched // damaged, newer, another track's, or StemDeck's old v1 file: not read, never touched
    };
    State state = State::none;
    juce::File file;
    juce::MemoryBlock bytes; // applied: as read, so a sidecar the rig rewrote since is never set aside
    juce::String note;       // what the window shows about it; empty without one
};

// The sidecar of a file opened with a3t::openTrackWithSidecar as `opened`: the one the reader applied, else the one
// named for it (`beside`). `besideBytes` are that one's bytes read before the reader opened the file, so a sidecar the
// rig rewrites meanwhile shows up as changed when it is folded. None unless `opened` is ok.
RigSidecar rigSidecarOf(const a3t::OpenResult& opened, const juce::File& beside, juce::MemoryBlock besideBytes);

// What a save needs to know of the file the events were read from.
struct SaveBase
{
    juce::File file;
    FileStamp stamp;            // as read; the file must still be that
    juce::String uuid;
    RigSidecar sidecar;          // as loaded; applied: the shown events include it
};

namespace setwrite
{
// The file's bytes; empty when there is none.
juce::MemoryBlock bytesOf(const juce::File&);

// The set's lock in the cache (a3t::lockPathFor), the one a3t's addStems takes too: held from the stamp check to the
// read-back, so no other writer replaces the file in between. Never a file beside the set; juce::File() when the cache
// folder cannot be made (the lock is then unavailable and the write refused).
juce::File lockFileOf(const juce::File& set);

// Takes `lock` without waiting: empty when it is held, else why the write is refused (lockedText for a set another
// writer holds; no write lock outside the library when the lock file cannot be opened).
juce::String whyNotLocked(FileLock&);

// Why a write refuses a file that is being written by another.
extern const char* const lockedText;

// Whether a rig sidecar is beside `file` now: the one named for it, or one in its folder naming `uuid`.
bool rigSidecarIsBeside(const juce::File& file, const juce::String& uuid);

// Why the file as `opened` now cannot be written as `base` read it; empty when it can.
juce::String refusalFor(const SaveBase& base, const a3t::OpenResult& opened);

// `data` with `events` in place of its own and its revision one above `revision`, each event as
// the file will hold it; why not, when the events break the format (checked as given, before the
// reader's view could quietly mend anything).
juce::String putEvents(a3t::A3tData& data, std::vector<a3t::Event> events, int revision);

// The way back of a write that replaces the file and reads it back: a second name of it as it is now (a hard link,
// nothing copied; or a copy with its time where the file system has no links), "<name>.<what>-<uuid>" beside it.
std::optional<juce::File> keepAWayBack(const juce::File& file, const juce::String& what);

// The file as it was before the write: the way back renamed over it, or, when nothing replaced it, its second name
// removed. False when that failed (the way back is still there).
bool putBack(const juce::File& wayBack, const juce::File& file);

// Where a folded file is set aside: <cacheDir>/folded/<key>-<name>.folded-<date>-<time> (a3t::foldedPathFor), outside
// the library, never a name that is taken.
juce::File setAsideNameFor(const juce::File& file);
} // namespace setwrite
