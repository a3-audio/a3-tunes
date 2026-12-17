// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <A3mkvInfo.h>
#include <PlaylistM3u.h>

#include <atomic>
#include <functional>
#include <vector>

constexpr int maxLibraryFiles = 20000;
constexpr juce::int64 maxIndexBytes = 64 << 20;
constexpr int maxPlaylists = 1000;
constexpr int maxLibraryRoots = 256;
constexpr int libraryIndexVersion = 1;

// One file of the library as the index remembers it: a cache of what the file says, keyed by its
// uuid, so a moved file is found again and a vanished one stays listed as missing.
struct IndexedTrack
{
    juce::String uuid;           // a3t.json's; empty for a file without one
    juce::File file;
    juce::int64 size = 0, mtimeMs = 0;
    A3mkvInfo info;
    juce::StringArray tags;      // the track's own tags (myTags) and its genre, for the search
    juce::StringArray myTags;    // the track's own tags alone, for the TAGS filter
    bool missing = false;        // the file was not found by the last scan
    bool analyzed = false;       // a3t.json holds a schema-1 analysis (`a3tunes analyze`)
};

// The list's status word: "ok", "missing", "damaged", "newer format" or "unreadable".
juce::String statusText(const IndexedTrack&);
// The list's Status column: statusText, with " ANALYZED" after an "ok" whose file holds an analysis.
juce::String statusColumnText(const IndexedTrack&);

// What the index stores of one file, from one a3t::openTrack (no sidecar: a listing applies none).
// Never throws; a file that is no readable .a3mkv comes back with status none.
IndexedTrack readIndexedTrack(const juce::File&);

// Whether the track's title, artist or tags contain every word of `text`, case-insensitive; true
// for an empty text.
bool matchesSearch(const IndexedTrack&, const juce::String& text);

// The track of `tracks` a playlist entry means: by uuid first (a moved file; a present track
// before a missing one), then by path; -1 if none.
int resolveEntry(const std::vector<IndexedTrack>& tracks, const PlaylistEntry&);

// ~/.local/share/a3-tunes/library.json; playlists lie beside it in playlists/.
juce::File defaultIndexFile();

// A playlist name that is a plain file name: not empty, no path separator or control
// character, not starting with a dot, at most 128 characters.
bool isValidPlaylistName(const juce::String&);

// The library: the files under its roots (folders), the index file that remembers them between
// runs, and the playlists as standard M3U8 files. Not thread-safe: scan a copy on a worker thread
// and hand the copy back.
class LibraryIndex
{
public:
    using Reader = std::function<IndexedTrack(const juce::File&)>;

    explicit LibraryIndex(Reader reader = readIndexedTrack);

    void addRoot(const juce::File& folder);
    // Settings' Remove: the folder goes, and its tracks with it unless another root holds them
    // (they are not missing, Tunes no longer looks there). False when it was not a root.
    bool removeRoot(const juce::File& folder);
    // The settings own the roots (settings.json): the index takes them as they are, once each.
    void setRoots(const juce::Array<juce::File>& folders);
    const juce::Array<juce::File>& roots() const { return rootFolders; }

    // Walks the roots (no symbolic links, at most maxFiles files), keeps an entry whose path, size
    // and modification time match, reads the file otherwise, moves an entry whose uuid turns up at
    // a new path, and marks entries whose file is gone as missing instead of dropping them. Tracks
    // sort by path. False when cancelled, and then nothing has changed.
    bool rescan(const std::atomic<bool>& cancel);
    // One file read again (the TAGS page wrote it): its entry, found by path, takes what it now says. False when
    // the index has no entry at that path or the file is gone.
    bool refreshFile(const juce::File&);
    bool lastScanHitTheCap() const { return hitTheCap; }
    void setMaxFiles(int count) { maxFiles = count; }

    const std::vector<IndexedTrack>& tracks() const { return entries; }

    // Version 1 JSON, refused (false, `error`) when larger than maxIndexBytes (checked before
    // reading), unparsable or not of the expected shape; the index is unchanged then. A file that
    // does not exist is an empty library. Playlists are read from playlists/ beside it; one that
    // cannot be read is skipped and named in playlistProblems().
    bool load(const juce::File& indexJson, juce::String& error);
    // Writes the index (temp file and rename) and every playlist as playlists/NAME.m3u8.
    bool save(const juce::File& indexJson, juce::String& error) const;
    const juce::StringArray& playlistProblems() const { return problems; }
    static juce::File playlistFolder(const juce::File& indexJson);

    // Tracks whose title, artist or tags contain every word of `text`, case-insensitive; all for
    // an empty text.
    std::vector<int> find(const juce::String& text) const;

    // resolveEntry over this index's tracks.
    int resolve(const PlaylistEntry& entry) const { return resolveEntry(entries, entry); }
    // A playlist entry for track `index`, with its uuid, so it survives a move.
    PlaylistEntry entryFor(int index) const;

    std::vector<Playlist> playlists;

private:
    std::vector<juce::File> walk(const std::atomic<bool>& cancel, bool& cancelled);

    Reader read;
    juce::Array<juce::File> rootFolders;
    std::vector<IndexedTrack> entries;
    juce::StringArray problems;
    int maxFiles = maxLibraryFiles;
    bool hitTheCap = false;
};
