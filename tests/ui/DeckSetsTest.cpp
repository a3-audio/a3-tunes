// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckSets.h"

#include <gtest/gtest.h>

namespace
{
LoadedTrack a3mkvTrack(int stems)
{
    LoadedTrack track;
    track.file = juce::File("/music/Artist - Song.a3mkv");
    track.open.status = a3t::Status::ok;
    track.open.layout.audioTracks = 1 + stems;
    track.open.layout.sampleRate = 44100;
    track.open.layout.lengthFrames = 441000;
    track.open.data.track.title = "Song";
    track.open.data.track.artist = "Artist";
    track.open.data.stems[0].label = "Drums";
    track.open.data.stems[1].label = "Bass";
    return track;
}
} // namespace

TEST(DeckSets, StemsOfAnA3mkv)
{
    const auto track = a3mkvTrack(3);
    const auto set = stemSetFor(track, StripMode::stems);
    EXPECT_TRUE(set.a3mkv);
    EXPECT_FALSE(set.a3mkvOriginal);
    EXPECT_EQ(set.numLoaded(), 3) << "slots 0..2, the fourth empty";
    for (int slot = 0; slot < 3; ++slot)
        EXPECT_EQ(set.files[(size_t)slot], track.file);
    EXPECT_FALSE(set.hasStem(3));
    EXPECT_EQ(set.stemNames[0], "Drums");
    EXPECT_EQ(set.stemNames[2], "3") << "no label: its number";
    EXPECT_EQ(set.name, "Song");
    EXPECT_EQ(set.artist, "Artist");
    EXPECT_DOUBLE_EQ(set.lengthSeconds, 10.0);
}

TEST(DeckSets, OriginalOfAnA3mkv)
{
    const auto track = a3mkvTrack(4);
    const auto set = stemSetFor(track, StripMode::original);
    EXPECT_TRUE(set.a3mkv);
    EXPECT_TRUE(set.a3mkvOriginal);
    EXPECT_EQ(set.numLoaded(), 1);
    EXPECT_EQ(set.files[0], track.file);
}

TEST(DeckSets, ADamagedA3mkvPlaysItsOriginal)
{
    auto track = a3mkvTrack(4);
    track.open.status = a3t::Status::damaged;
    track.open.data = {};
    const auto set = stemSetFor(track, StripMode::stems);
    EXPECT_TRUE(set.a3mkvOriginal);
    EXPECT_EQ(set.numLoaded(), 1);
    EXPECT_EQ(set.name, "Artist - Song") << "no title: the file's name";
}

TEST(DeckSets, APlainFileIsSlotZero)
{
    LoadedTrack track;
    track.file = juce::File("/music/plain.wav");
    track.source = TrackSource::originalOnly;
    track.open.layout.audioTracks = 1;
    track.open.layout.sampleRate = 44100;
    track.open.layout.lengthFrames = 44100;
    for (const auto mode : {StripMode::stems, StripMode::original})
    {
        const auto set = stemSetFor(track, mode);
        EXPECT_FALSE(set.a3mkv);
        EXPECT_FALSE(set.a3mkvOriginal);
        EXPECT_EQ(set.numLoaded(), 1);
        EXPECT_EQ(set.files[0], track.file);
    }
}
