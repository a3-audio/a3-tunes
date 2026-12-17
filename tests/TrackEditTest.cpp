// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The STEM page's model: the track's fields, the stems' labels and colours, and (through its BeatGridEdit) the tempo.
#include "ui/TrackEdit.h"

#include <gtest/gtest.h>

#include <set>

using trackedit::Field;
using trackedit::Group;

namespace
{
a3t::A3tData sample()
{
    a3t::A3tData data;
    data.track.title = "Humanoid";
    data.track.artist = "Bec";
    data.track.year = 2023;
    data.track.trackNo = 8;
    data.track.rating = 3;
    data.track.gainDb = -6.9;
    data.track.playCount = 4;
    data.track.myTags = {"peak", "dark"};
    data.track.tags = {{"title", "Humanoid", {}}, {"REPLAYGAIN_TRACK_GAIN", "-6.92", {}}};
    data.track.audio.codec = "flac";
    data.analysis.bpm = 135.0;
    data.analysis.key = a3t::Key{"8A", "Am", 0.8, {}};
    a3t::Grid grid;
    grid.bpm = 135.0;
    grid.firstBeat = 0.25;
    data.analysis.grid = grid;
    data.stems[0].label = "low";
    data.stems[2] = {"music", "#d8607c", {}};
    return data;
}
} // namespace

// Every field of track (format spec 5.1, without source and audio, which describe the file) plus the analysis'
// key and tempo, in the mockup's three groups.
TEST(TrackEdit, ListsEveryFieldOnceInItsGroup)
{
    const auto& fields = trackedit::fields();
    std::set<Field> seen;
    for (const auto& info : fields)
        EXPECT_TRUE(seen.insert(info.field).second) << info.name;
    EXPECT_EQ(fields.size(), (size_t)trackedit::fieldCount);
    EXPECT_EQ(fields.front().field, Field::title);
    EXPECT_TRUE(fields.front().wide);
    EXPECT_EQ(trackedit::info(Field::remixer).group, Group::credits);
    EXPECT_EQ(trackedit::info(Field::bpm).group, Group::dj);
    EXPECT_EQ(std::string(trackedit::info(Field::albumArtist).name), "ALBUM ARTIST");
}

TEST(TrackEdit, ShowsTheValuesAsText)
{
    const TrackEdit edit(sample());
    EXPECT_EQ(edit.text(Field::title), "Humanoid");
    EXPECT_EQ(edit.text(Field::year), "2023");
    EXPECT_EQ(edit.text(Field::discNo), "") << "0 is not set";
    EXPECT_EQ(edit.text(Field::playCount), "4");
    EXPECT_EQ(edit.text(Field::gainDb), "-6.9");
    EXPECT_EQ(edit.text(Field::myTags), "peak, dark");
    EXPECT_EQ(edit.text(Field::key), "8A Am");
    EXPECT_EQ(edit.text(Field::bpm), "135.00");
    EXPECT_EQ(edit.text(Field::rating), "3");
    EXPECT_FALSE(edit.dirty());
}

TEST(TrackEdit, TakesTypedValuesAndRefusesWhatTheFormatCannotHold)
{
    TrackEdit edit(sample());
    EXPECT_EQ(edit.setText(Field::artist, "  Bec  "), "");
    EXPECT_EQ(edit.text(Field::artist), "Bec") << "trimmed";
    EXPECT_FALSE(edit.dirty()) << "the same value again is no edit";
    EXPECT_EQ(edit.setText(Field::album, "Elevate"), "");
    EXPECT_TRUE(edit.dirty());
    EXPECT_NE(edit.setText(Field::year, "next year"), "");
    EXPECT_EQ(edit.text(Field::year), "2023") << "refused: the field keeps its value";
    EXPECT_NE(edit.setText(Field::rating, "6"), "") << "0 to 5";
    EXPECT_EQ(edit.setText(Field::rating, ""), "");
    EXPECT_EQ(edit.text(Field::rating), "0");
    EXPECT_EQ(edit.setText(Field::myTags, "a,  b ,,c"), "");
    EXPECT_EQ(edit.text(Field::myTags), "a, b, c");
    EXPECT_NE(edit.setText(Field::dateAdded, "yesterday"), "") << "ISO 8601";
    EXPECT_EQ(edit.setText(Field::dateAdded, "2026-12-12"), "");
    EXPECT_NE(edit.setText(Field::gainDb, "loud"), "");
}

TEST(TrackEdit, TheKeyTakesCamelotAndMusical)
{
    TrackEdit edit(sample());
    EXPECT_EQ(edit.setText(Field::key, "11B"), "");
    EXPECT_EQ(edit.text(Field::key), "11B");
    EXPECT_EQ(edit.setText(Field::key, "F#m 11A"), "");
    EXPECT_EQ(edit.text(Field::key), "11A F#m");
    EXPECT_EQ(edit.setText(Field::key, ""), "");
    EXPECT_EQ(edit.text(Field::key), "");
}

// The STEM page's BPM is the grid's tempo: one value, edited on either page, one undo history (the GRID page's).
TEST(TrackEdit, TheTempoIsTheGrids)
{
    TrackEdit edit(sample());
    EXPECT_EQ(edit.setText(Field::bpm, "136"), "");
    ASSERT_TRUE(edit.grid().grid().has_value());
    EXPECT_DOUBLE_EQ(edit.grid().grid()->bpm, 136.0);
    EXPECT_TRUE(edit.grid().grid()->corrected);
    EXPECT_TRUE(edit.dirty());
    EXPECT_NE(edit.setText(Field::bpm, "fast"), "");
    edit.grid().undo();
    EXPECT_FALSE(edit.dirty());
}

TEST(TrackEdit, StemsKeepLabelAndColour)
{
    TrackEdit edit(sample());
    EXPECT_EQ(edit.stemLabel(2), "music");
    EXPECT_EQ(edit.stemColour(2), "#d8607c");
    edit.setStemLabel(1, "tops");
    edit.setStemColour(1, "#38c0c8");
    EXPECT_TRUE(edit.dirty());
    edit.revert();
    EXPECT_EQ(edit.stemLabel(1), "");
    EXPECT_FALSE(edit.dirty());
}

// The original's tags are its own: never written, whatever the fields say.
TEST(TrackEdit, WritesFieldsStemsAndGridButNeverTheTags)
{
    TrackEdit edit(sample());
    edit.setText(Field::title, "Humanoid (Original Mix)");
    edit.setText(Field::key, "9A Em");
    edit.setStemLabel(3, "vocals");
    edit.grid().shiftBeats(1);

    auto file = sample();
    file.track.tags.push_back({"comment", "kept", {}});
    file.track.sourceService = "tidal";
    edit.applyTo(file);
    EXPECT_EQ(file.track.title, "Humanoid (Original Mix)");
    EXPECT_EQ(file.track.tags.size(), 3u) << "the file's tags as the file has them";
    EXPECT_EQ(file.track.sourceService, "tidal");
    EXPECT_EQ(file.track.audio.codec, "flac");
    EXPECT_EQ(file.analysis.key->camelot, "9A");
    EXPECT_EQ(file.analysis.key->musical, "Em");
    EXPECT_EQ(file.stems[3].label, "vocals");
    EXPECT_NEAR(file.analysis.grid->firstBeat, 0.25 + 60.0 / 135.0, 1e-9);
}

TEST(TrackEdit, MarkSavedMakesTheEditTheBaseline)
{
    TrackEdit edit(sample());
    edit.setText(Field::genre, "Techno");
    edit.grid().shiftBeats(1);
    edit.markSaved();
    EXPECT_FALSE(edit.dirty());
    edit.setText(Field::genre, "House");
    edit.revert();
    EXPECT_EQ(edit.text(Field::genre), "Techno");
}

TEST(TrackEdit, SaysHowTheStemsWereMade)
{
    a3t::StemSource source;
    source.method = "a3-stem-separator";
    source.modelSet = juce::String("space4");
    source.createdAt = juce::String("2026-11-17T15:27:10Z");
    EXPECT_EQ(trackedit::stemSourceText(source),
              "Stems made by a3-stem-separator, model set space4, 2026-11-17 15:27 UTC (one record for the file)");
    a3t::StemSource bare;
    bare.method = "unknown";
    EXPECT_EQ(trackedit::stemSourceText(bare), "Stems made by unknown (one record for the file)");
    EXPECT_EQ(trackedit::stemSourceText(std::nullopt), "How the stems were made is not recorded in this file");
}

TEST(TrackEdit, ReadsAStemColour)
{
    EXPECT_EQ(trackedit::colourOf("#d8607c"), std::optional<juce::uint32>(0xffd8607c));
    EXPECT_EQ(trackedit::colourOf("D8607C"), std::nullopt) << "the format's form only";
    EXPECT_EQ(trackedit::colourOf(""), std::nullopt);
    EXPECT_EQ(trackedit::hexOf(0xff38c0c8), "#38c0c8");
}

// The TAGS page wrote myTags into the file: the edit holds them as saved (not dirty), and a later SAVE writes them.
TEST(TrackEdit, TakeSavedMyTagsIsNotAnEdit)
{
    TrackEdit edit(sample());
    edit.takeSavedMyTags(juce::StringArray{"Peak", "rolling"});
    EXPECT_FALSE(edit.fieldsDirty());
    EXPECT_EQ(edit.text(Field::myTags), "Peak, rolling");
    a3t::A3tData data;
    edit.applyTo(data);
    EXPECT_EQ(data.track.myTags, (juce::StringArray{"Peak", "rolling"}));

    ASSERT_EQ(edit.setText(Field::title, "Other"), "");
    edit.takeSavedMyTags(juce::StringArray{"Peak"});
    EXPECT_TRUE(edit.fieldsDirty()) << "the typed title stays unsaved";
    EXPECT_EQ(edit.text(Field::title), "Other");
}
