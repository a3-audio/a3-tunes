// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/LibraryColumns.h"

#include <gtest/gtest.h>

#include <set>

namespace
{
IndexedTrack detailed()
{
    IndexedTrack t;
    t.file = juce::File("/music/house/glow.a3mkv");
    t.info.title = "Glow";
    t.info.artist = "Bec";
    t.info.lengthSeconds = 245.0;
    t.info.status = a3t::Status::ok;
    t.info.stemNames = {"Drums", "Bass", "Other", "Vocals"};
    t.myTags = juce::StringArray{"Peak", "rolling"};
    t.size = 3 * 1024 * 1024;
    t.mtimeMs = juce::Time(2026, 11, 20, 18, 30).toMilliseconds();
    auto& d = t.details;
    d.album = "Lights";
    d.albumArtist = "Various";
    d.genre = "Deep House";
    d.label = "Dial";
    d.year = 2019;
    d.bpm = 124.0;
    d.key = "8A";
    d.rating = 4;
    d.comment = "warm";
    d.remixer = "Rmx";
    d.composer = "Comp";
    d.trackNo = 3;
    d.playCount = 7;
    d.hotCues = 5;
    d.events = 12;
    d.stemSource = "a3-stem-separator";
    d.lufs = -8.4;
    d.bitrate = 320000;
    d.sampleRate = 44100;
    d.codec = "flac";
    d.dateAdded = "2026-12-01";
    return t;
}
} // namespace

// Every attribute the index keeps is a column, with a heading and a settings word of its own.
TEST(LibraryColumns, EveryAttributeIsAColumnWithItsOwnNames)
{
    const auto& columns = librarycolumns::all();
    EXPECT_EQ(columns.size(), (size_t)librarycolumns::modified) << "ids 1..modified, none left out";
    std::set<juce::String> words, headings;
    for (const auto& column : columns)
    {
        EXPECT_TRUE(words.insert(column.word).second) << column.word;
        EXPECT_TRUE(headings.insert(column.heading).second) << column.heading;
        EXPECT_GT(column.widthLines, 0.0f) << column.word;
        EXPECT_EQ(librarycolumns::find(column.id), &column);
    }
    EXPECT_EQ(librarycolumns::find(0), nullptr);
    EXPECT_EQ(librarycolumns::shownAtFirst(),
              (juce::Array<int>{librarycolumns::title, librarycolumns::artist, librarycolumns::length, librarycolumns::status}));
}

TEST(LibraryColumns, ACellShowsTheTracksValue)
{
    using namespace librarycolumns;
    const auto t = detailed();
    const std::pair<Id, const char*> expected[] = {
        {title, "Glow"},         {artist, "Bec"},        {length, "4:05"},      {status, "ok"},
        {album, "Lights"},       {albumArtist, "Various"}, {genre, "Deep House"}, {label, "Dial"},
        {year, "2019"},          {bpm, "124.0"},         {key, "8A"},           {myTags, "Peak, rolling"},
        {rating, "4"},           {comment, "warm"},      {remixer, "Rmx"},      {composer, "Comp"},
        {trackNo, "3"},          {playCount, "7"},       {hotCues, "5"},        {events, "12"},
        {stems, "Drums, Bass, Other, Vocals"},           {stemSource, "a3-stem-separator"},
        {loudness, "-8.4 LUFS"}, {bitrate, "320 kbit/s"}, {sampleRate, "44.1 kHz"}, {codec, "flac"},
        {dateAdded, "2026-12-01"}, {fileName, "glow.a3mkv"}, {folder, "/music/house"}, {size, "3.0 MB"},
        {modified, "2026-12-20 18:30"}};
    for (const auto& [id, text] : expected)
        EXPECT_EQ(librarycolumns::text(t, id), juce::String(text)) << find(id)->word;

    IndexedTrack bare;
    bare.file = juce::File("/x.a3mkv");
    for (const auto id : {year, bpm, rating, trackNo, playCount, loudness, bitrate, sampleRate})
        EXPECT_EQ(librarycolumns::text(bare, id), "") << "a value the file does not hold: " << find(id)->word;
}

// A numeric column sorts by number (9 before 10), a value not known last.
TEST(LibraryColumns, NumbersSortAsNumbers)
{
    auto a = detailed(), b = detailed(), unknown = detailed();
    a.details.bpm = 90.0;
    b.details.bpm = 124.0;
    unknown.details.bpm = 0.0;
    EXPECT_LT(librarycolumns::compare(a, b, librarycolumns::bpm), 0);
    EXPECT_GT(librarycolumns::compare(b, a, librarycolumns::bpm), 0);
    EXPECT_LT(librarycolumns::compare(b, unknown, librarycolumns::bpm), 0) << "not known: last";
    a.info.title = "Track 9";
    b.info.title = "Track 10";
    EXPECT_LT(librarycolumns::compare(a, b, librarycolumns::title), 0) << "natural order";
}

TEST(LibraryColumns, TheSettingsWordsGoBothWays)
{
    using namespace librarycolumns;
    const juce::Array<int> shown{title, bpm, key, folder};
    EXPECT_EQ(wordsOf(shown), (juce::StringArray{"title", "bpm", "key", "folder"}));
    EXPECT_EQ(idsOf(wordsOf(shown)), shown);
    EXPECT_EQ(idsOf({"title", "no-such-column", "bpm"}), (juce::Array<int>{title, bpm}));
    EXPECT_EQ(idsOf({}), shownAtFirst());
    EXPECT_EQ(idsOf({"nothing"}), shownAtFirst());
}

TEST(LibraryColumns, ATickShowsOrHidesButNeverTheLastColumn)
{
    using namespace librarycolumns;
    EXPECT_EQ(toggled({title, artist}, bpm), (juce::Array<int>{title, artist, bpm}));
    EXPECT_EQ(toggled({title, artist, bpm}, artist), (juce::Array<int>{title, bpm}));
    EXPECT_EQ(toggled({bpm, title}, key), (juce::Array<int>{title, bpm, key})) << "in the menu's order";
    EXPECT_EQ(toggled({title}, title), juce::Array<int>{title}) << "the last one stays";
    EXPECT_EQ(toggled({title}, 999), juce::Array<int>{title}) << "no such column";
}
