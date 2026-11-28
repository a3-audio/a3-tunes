// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "InputTags.h"
#include "TestAudio.h"

#include <gtest/gtest.h>

namespace
{
a3t::TrackInfo applied(const InputTags& tags, const juce::String& fallbackTitle = "From File Name")
{
    a3t::TrackInfo track;
    track.title = fallbackTitle;
    applyInputTags(tags, track);
    return track;
}
} // namespace

TEST(InputTags, TheAeraTagsFillTheTrackBlock)
{
    const auto track = applied({{"major_brand", "isom"}, {"title", "Turn It Up"}, {"artist", "Aera"},
                                {"album", "Turn It Up EP"}, {"track", "1/3"}, {"disc", "1/1"},
                                {"date", "2025-06-06"}, {"URL", "https://tidal.com/browse/track/436205658"},
                                {"REPLAYGAIN_TRACK_GAIN", "-7.64"}, {"UPC", "810458019918"}, {"rating", "0"},
                                {"album_artist", "Aera"}, {"copyright", "Exit Strategy"}});
    EXPECT_EQ(track.title, "Turn It Up");
    EXPECT_EQ(track.artist, "Aera");
    EXPECT_EQ(track.album, "Turn It Up EP");
    EXPECT_EQ(track.albumArtist, "Aera");
    EXPECT_EQ(track.year, 2025);
    EXPECT_EQ(track.trackNo, 1);
    EXPECT_EQ(track.discNo, 1);
    EXPECT_EQ(track.rating, 0);
    EXPECT_EQ(track.gainDb, 0.0) << "ReplayGain is not carried";
    EXPECT_TRUE(track.genre.isEmpty() && track.label.isEmpty() && track.comment.isEmpty() && track.isrc.isEmpty());
    EXPECT_TRUE(track.sourceId.isEmpty()) << "URL and UPC are not carried";
}

TEST(InputTags, WithoutATitleTagTheFileNameStays)
{
    EXPECT_EQ(applied({{"artist", "Aera"}}).title, "From File Name");
    EXPECT_EQ(applied({{"title", "   "}, {"artist", "Aera"}}).title, "From File Name");
}

TEST(InputTags, NoTagsChangeNothing)
{
    const auto track = applied({});
    EXPECT_EQ(track.title, "From File Name");
    EXPECT_TRUE(track.artist.isEmpty());
    EXPECT_EQ(track.year, 0);
}

TEST(InputTags, EveryAliasMapsToItsField)
{
    const auto track = applied({{"albumartist", "AA"}, {"genre", "Techno"}, {"publisher", "Pub"},
                                {"composer", "Comp"}, {"lyrics-writer", "Lyr"}, {"remixed by", "Rmx"},
                                {"description", "Desc"}, {"isrc", "DEABC2500001"}, {"tracknumber", "7"},
                                {"discnumber", "2/3"}, {"originaldate", "1999-01-01"}, {"rating", "4"}});
    EXPECT_EQ(track.albumArtist, "AA");
    EXPECT_EQ(track.genre, "Techno");
    EXPECT_EQ(track.label, "Pub");
    EXPECT_EQ(track.composer, "Comp");
    EXPECT_EQ(track.lyricist, "Lyr");
    EXPECT_EQ(track.remixer, "Rmx");
    EXPECT_EQ(track.comment, "Desc");
    EXPECT_EQ(track.isrc, "DEABC2500001");
    EXPECT_EQ(track.trackNo, 7);
    EXPECT_EQ(track.discNo, 2);
    EXPECT_EQ(track.year, 1999);
    EXPECT_EQ(track.rating, 4);
    EXPECT_EQ(applied({{"album artist", "Spaced"}}).albumArtist, "Spaced");
    EXPECT_EQ(applied({{"organization", "Org"}}).label, "Org");
}

TEST(InputTags, NamesMatchWithoutRegardToCase)
{
    EXPECT_EQ(applied({{"TITLE", "Upper"}}).title, "Upper");
    EXPECT_EQ(applied({{"ArTiSt", "Mixed"}}).artist, "Mixed");
    EXPECT_EQ(applied({{"ALBUMARTIST", "X"}}).albumArtist, "X");
}

TEST(InputTags, TheFirstNonEmptyValueWins)
{
    EXPECT_EQ(applied({{"artist", ""}, {"ARTIST", "Second"}, {"artist", "Third"}}).artist, "Second");
    EXPECT_EQ(applied({{"label", "Label"}, {"publisher", "Pub"}}).label, "Label");
    EXPECT_EQ(applied({{"publisher", "Pub"}}).label, "Pub");
    EXPECT_EQ(applied({{"comment", "  "}, {"description", "Desc"}}).comment, "Desc");
}

TEST(InputTags, TrackAndDiscTakeThePartBeforeTheSlash)
{
    EXPECT_EQ(applied({{"track", "3/12"}}).trackNo, 3);
    EXPECT_EQ(applied({{"track", " 03 "}}).trackNo, 3);
    EXPECT_EQ(applied({{"track", "x/12"}}).trackNo, 0);
    EXPECT_EQ(applied({{"track", "-4"}}).trackNo, 0);
    EXPECT_EQ(applied({{"disc", "2/2"}}).discNo, 2);
    EXPECT_EQ(applied({{"disc", "99999999999"}}).discNo, 0);
}

TEST(InputTags, YearIsTheFirstFourDigitsWithinRange)
{
    EXPECT_EQ(applied({{"date", "2025"}}).year, 2025);
    EXPECT_EQ(applied({{"date", "2025-06-06"}}).year, 2025);
    EXPECT_EQ(applied({{"date", "June 2025"}}).year, 0);
    EXPECT_EQ(applied({{"date", "garbage"}}).year, 0);
    EXPECT_EQ(applied({{"date", "0000"}}).year, 0);
    EXPECT_EQ(applied({{"date", "99"}}).year, 0);
    EXPECT_EQ(applied({{"date", "garbage"}, {"year", "2001"}}).year, 0) << "the first non-empty name wins, even unparsable";
    EXPECT_EQ(applied({{"date", ""}, {"year", "2001"}}).year, 2001);
}

TEST(InputTags, RatingOnlyWithinZeroToFive)
{
    EXPECT_EQ(applied({{"rating", "5"}}).rating, 5);
    EXPECT_EQ(applied({{"rating", "6"}}).rating, 0);
    EXPECT_EQ(applied({{"rating", "255"}}).rating, 0) << "ID3 POPM scale is not ours";
    EXPECT_EQ(applied({{"rating", "-1"}}).rating, 0);
    EXPECT_EQ(applied({{"rating", "four"}}).rating, 0);
}

TEST(InputTags, ControlCharactersAreRemovedAndValuesTrimmed)
{
    EXPECT_EQ(applied({{"artist", std::string("  Ae\x01ra\n\t \x7f")}}).artist, "Aera");
    EXPECT_EQ(applied({{"artist", "\xC2\x85" "Ae\xC2\x9F" "ra"}}).artist, "Aera") << "C1 controls too";
    EXPECT_TRUE(applied({{"artist", std::string("\x01\x02 \n")}}).artist.isEmpty());
}

TEST(InputTags, OverLongValuesAreCutOnAUtf8Boundary)
{
    std::string text;
    for (int i = 0; i < 400; ++i)
        text += "\xC3\xA4"; // 800 bytes
    const auto track = applied({{"comment", text}});
    EXPECT_LE(track.comment.toRawUTF8() != nullptr ? (int)std::strlen(track.comment.toRawUTF8()) : 0, 512);
    EXPECT_EQ(track.comment.length(), 256);
    EXPECT_TRUE(juce::CharPointer_UTF8::isValidString(track.comment.toRawUTF8(), 512));

    EXPECT_EQ((int)std::strlen(applied({{"comment", std::string(5000, 'x')}}).comment.toRawUTF8()), 512);
}

TEST(InputTags, InvalidUtf8IsAbsentNotRepaired)
{
    EXPECT_TRUE(applied({{"artist", "Ae\xFFra"}}).artist.isEmpty());
    EXPECT_EQ(applied({{"artist", "Ae\xC3"}, {"ARTIST", "Fine"}}).artist, "Fine") << "the next candidate is used";
    EXPECT_EQ(applied({{"title", "\xC0\xAF"}}).title, "From File Name");
}

TEST(InputTags, ReadingAMissingOrNonAudioFileGivesNoTags)
{
    juce::TemporaryFile temp;
    EXPECT_TRUE(readInputTags(temp.getFile()).empty());
    ASSERT_TRUE(temp.getFile().replaceWithText("not audio"));
    EXPECT_TRUE(readInputTags(temp.getFile()).empty());
}

TEST(InputTags, ReadsTheVorbisCommentsOfAFlacAndTheInfoOfAWavAndAiff)
{
    juce::TemporaryFile temp;
    const auto root = temp.getFile();
    ASSERT_TRUE(root.createDirectory().wasOk());
    const auto plain = root.getChildFile("plain.wav");
    ASSERT_TRUE(testaudio::writeSine(plain, 0.5, 0.1f, {44100.0, 2, 16, false}));
    for (const char* extension : {"flac", "wav", "aiff"})
    {
        const auto tagged = root.getChildFile(juce::String("tagged.") + extension);
        if (!testaudio::tagWithFfmpeg(plain, tagged, {{"title", "T\xC3\xA4g Title"}, {"artist", "\xC3\x84rtist"}}))
            GTEST_SKIP() << "ffmpeg not available: cannot write tags to read back";

        const auto track = applied(readInputTags(tagged));
        EXPECT_EQ(track.title, juce::String(juce::CharPointer_UTF8("T\xC3\xA4g Title"))) << extension;
        if (juce::String(extension) != "aiff") // AIFF's own chunks have no artist, ffmpeg writes the title only
            EXPECT_EQ(track.artist, juce::String(juce::CharPointer_UTF8("\xC3\x84rtist"))) << extension;
    }
    root.deleteRecursively();
}
