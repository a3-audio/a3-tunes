// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "LibraryIndex.h"

#include <vector>

// The library list's columns: every attribute the index keeps of a track, each one a column the DJ can show or
// hide (a right click on the list's header). One table, so the header, its menu, the settings and the sort all
// read the same names. Ids are fixed (the first four were the list's only columns before 2026-12-20).
namespace librarycolumns
{
enum Id : int
{
    title = 1,
    artist,
    length,
    status,
    album,
    albumArtist,
    genre,
    label,
    year,
    bpm,
    key,
    myTags,
    rating,
    comment,
    remixer,
    composer,
    trackNo,
    playCount,
    hotCues,
    events,
    stems,
    stemSource,
    loudness,
    bitrate,
    sampleRate,
    codec,
    dateAdded,
    fileName,
    folder,
    size,
    modified
};

struct Column
{
    Id id;
    const char* word;    // the settings' name: never changes, never shown
    const char* heading; // what the header shows
    float widthLines;    // the column's first width, in the list's rows
    bool shownAtFirst;   // before the DJ chose
    bool numeric;        // sorts by number, right aligned
};

// Every column, in the menu's order.
const std::vector<Column>& all();
const Column* find(int id);
// The columns shown before the DJ chose: Title, Artist, Length, Status.
juce::Array<int> shownAtFirst();

// What a cell shows; "" for a value the file does not hold.
juce::String text(const IndexedTrack&, int id);
// The order of two tracks in a column: by number for a numeric one (a value not known last), else naturally by
// text. Negative, zero or positive.
int compare(const IndexedTrack&, const IndexedTrack&, int id);

// The settings' words of these columns, and back: an unknown word is left out; none at all is shownAtFirst().
juce::StringArray wordsOf(const juce::Array<int>& ids);
juce::Array<int> idsOf(const juce::StringArray& words);

// The menu's tick on `id`: shown when hidden, hidden when shown, but never the last one shown.
juce::Array<int> toggled(const juce::Array<int>& shown, int id);
} // namespace librarycolumns
