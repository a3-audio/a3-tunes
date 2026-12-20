// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LibraryColumns.h"

#include <cmath>
#include <optional>

namespace librarycolumns
{
namespace
{
juce::String minutesSeconds(double seconds)
{
    if (!(seconds > 0.0))
        return "-";
    const auto whole = (int)std::lround(seconds);
    return juce::String(whole / 60) + ":" + juce::String(whole % 60).paddedLeft('0', 2);
}

juce::String count(int value)
{
    return value > 0 ? juce::String(value) : juce::String();
}

juce::String stemNames(const IndexedTrack& track)
{
    juce::StringArray names;
    for (const auto& name : track.info.stemNames)
        names.add(name);
    return names.joinIntoString(", ");
}

// A numeric column's value; nullopt for a value the file does not hold (and for a text column).
std::optional<double> numberOf(const IndexedTrack& track, int id)
{
    const auto& d = track.details;
    const auto known = [](double value) { return value != 0.0 ? std::optional<double>(value) : std::nullopt; };
    switch (id)
    {
        case length: return known(track.info.lengthSeconds);
        case year: return known(d.year);
        case bpm: return known(d.bpm);
        case rating: return known(d.rating);
        case trackNo: return known(d.trackNo);
        case playCount: return known(d.playCount);
        case hotCues: return known(d.hotCues);
        case events: return known(d.events);
        case loudness: return known(d.lufs);
        case bitrate: return known((double)d.bitrate);
        case sampleRate: return known(d.sampleRate);
        case size: return known((double)track.size);
        case modified: return known((double)track.mtimeMs);
        default: return std::nullopt;
    }
}
} // namespace

const std::vector<Column>& all()
{
    // Widths in rows: the first four as the list had them (400, 300, 100, 140 px at a 24 px row, roughly).
    static const std::vector<Column> columns{
        {title, "title", "Title", 16.0f, true, false},
        {artist, "artist", "Artist", 12.0f, true, false},
        {length, "length", "Length", 4.0f, true, true},
        {status, "status", "Status", 6.0f, true, false},
        {album, "album", "Album", 10.0f, false, false},
        {albumArtist, "albumArtist", "Album artist", 9.0f, false, false},
        {genre, "genre", "Genre", 8.0f, false, false},
        {label, "label", "Label", 8.0f, false, false},
        {year, "year", "Year", 3.0f, false, true},
        {bpm, "bpm", "BPM", 3.5f, false, true},
        {key, "key", "Key", 3.0f, false, false},
        {myTags, "myTags", "My tags", 10.0f, false, false},
        {rating, "rating", "Rating", 3.5f, false, true},
        {comment, "comment", "Comment", 10.0f, false, false},
        {remixer, "remixer", "Remixer", 8.0f, false, false},
        {composer, "composer", "Composer", 8.0f, false, false},
        {trackNo, "trackNo", "Track no.", 3.5f, false, true},
        {playCount, "playCount", "Plays", 3.0f, false, true},
        {hotCues, "hotCues", "Hot cues", 3.5f, false, true},
        {events, "events", "3D events", 4.0f, false, true},
        {stems, "stems", "Stems", 10.0f, false, false},
        {stemSource, "stemSource", "Stems made by", 7.0f, false, false},
        {loudness, "loudness", "Loudness", 5.0f, false, true},
        {bitrate, "bitrate", "Bitrate", 5.0f, false, true},
        {sampleRate, "sampleRate", "Sample rate", 5.0f, false, true},
        {codec, "codec", "Codec", 4.0f, false, false},
        {dateAdded, "dateAdded", "Date added", 6.0f, false, false},
        {fileName, "fileName", "File", 12.0f, false, false},
        {folder, "folder", "Folder", 14.0f, false, false},
        {size, "size", "Size", 4.0f, false, true},
        {modified, "modified", "Modified", 7.0f, false, true},
    };
    return columns;
}

const Column* find(int id)
{
    for (const auto& column : all())
        if (column.id == id)
            return &column;
    return nullptr;
}

juce::Array<int> shownAtFirst()
{
    juce::Array<int> ids;
    for (const auto& column : all())
        if (column.shownAtFirst)
            ids.add(column.id);
    return ids;
}

juce::String text(const IndexedTrack& track, int id)
{
    const auto& d = track.details;
    switch (id)
    {
        case title: return track.info.title;
        case artist: return track.info.artist;
        case length: return minutesSeconds(track.info.lengthSeconds);
        case status: return statusColumnText(track);
        case album: return d.album;
        case albumArtist: return d.albumArtist;
        case genre: return d.genre;
        case label: return d.label;
        case year: return count(d.year);
        case bpm: return d.bpm > 0.0 ? juce::String(d.bpm, 1) : juce::String();
        case key: return d.key;
        case myTags: return track.myTags.joinIntoString(", ");
        case rating: return count(d.rating);
        case comment: return d.comment;
        case remixer: return d.remixer;
        case composer: return d.composer;
        case trackNo: return count(d.trackNo);
        case playCount: return count(d.playCount);
        case hotCues: return count(d.hotCues);
        case events: return count(d.events);
        case stems: return stemNames(track);
        case stemSource: return d.stemSource;
        case loudness: return d.lufs != 0.0 ? juce::String(d.lufs, 1) + " LUFS" : juce::String();
        case bitrate: return d.bitrate > 0 ? juce::String(juce::roundToInt((double)d.bitrate / 1000.0)) + " kbit/s" : juce::String();
        case sampleRate: return d.sampleRate > 0 ? juce::String((double)d.sampleRate / 1000.0, 1) + " kHz" : juce::String();
        case codec: return d.codec;
        case dateAdded: return d.dateAdded;
        case fileName: return track.file.getFileName();
        case folder: return track.file.getParentDirectory().getFullPathName();
        case size: return track.size > 0 ? juce::String((double)track.size / (1024.0 * 1024.0), 1) + " MB" : juce::String();
        case modified: return track.mtimeMs > 0 ? juce::Time(track.mtimeMs).formatted("%Y-%m-%d %H:%M") : juce::String();
        default: return {};
    }
}

int compare(const IndexedTrack& a, const IndexedTrack& b, int id)
{
    const auto* column = find(id);
    if (column == nullptr)
        return 0;
    if (!column->numeric)
        return text(a, id).compareNatural(text(b, id));
    const auto x = numberOf(a, id), y = numberOf(b, id);
    if (!x || !y)
        return x ? -1 : (y ? 1 : 0);
    return *x < *y ? -1 : (*y < *x ? 1 : 0);
}

juce::StringArray wordsOf(const juce::Array<int>& ids)
{
    juce::StringArray words;
    for (const auto id : ids)
        if (const auto* column = find(id))
            words.add(column->word);
    return words;
}

juce::Array<int> idsOf(const juce::StringArray& words)
{
    juce::Array<int> ids;
    for (const auto& word : words)
        for (const auto& column : all())
            if (word == column.word)
                ids.addIfNotAlreadyThere(column.id);
    return ids.isEmpty() ? shownAtFirst() : ids;
}

juce::Array<int> toggled(const juce::Array<int>& shown, int id)
{
    if (find(id) == nullptr || (shown.size() == 1 && shown.contains(id)))
        return shown;
    juce::Array<int> next;
    for (const auto& column : all())
    {
        const auto isShown = shown.contains(column.id);
        if (column.id == id ? !isShown : isShown)
            next.add(column.id);
    }
    return next;
}
} // namespace librarycolumns
