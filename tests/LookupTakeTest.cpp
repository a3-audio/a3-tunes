// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// What a lookup's answer does to the STEM page's edit: only empty fields are filled, the fields stay unsaved until
// SAVE, and a refused value changes nothing.
#include "ui/LookupTake.h"

#include <gtest/gtest.h>

using trackedit::Field;

namespace
{
a3t::A3tData sample()
{
    a3t::A3tData data;
    data.track.title = "Test Title";
    data.track.artist = "Test Artist";
    data.track.album = "Kept Album";
    return data;
}

enrichment::Fields found()
{
    enrichment::Fields f;
    f.genres = {"house", "disco"};
    f.styles = {"Deep House"};
    f.label = "Test Label";
    f.album = "Other Album";
    f.year = 2019;
    f.isrc = "QZABC1900001";
    return f;
}
} // namespace

TEST(LookupTake, TheIdentityIsWhatThePageShows)
{
    TrackEdit edit(sample());
    edit.setText(Field::isrc, "XX1234567890");
    const auto id = lookuptake::identityOf(edit);
    EXPECT_EQ(id.artist, "Test Artist");
    EXPECT_EQ(id.title, "Test Title");
    EXPECT_EQ(id.album, "Kept Album");
    EXPECT_EQ(id.isrc, "XX1234567890");
}

TEST(LookupTake, OnlyEmptyFieldsAreFilled)
{
    TrackEdit edit(sample());
    const auto taken = lookuptake::take(edit, found());
    EXPECT_EQ(edit.text(Field::genre), "house, disco, Deep House");
    EXPECT_EQ(edit.text(Field::label), "Test Label");
    EXPECT_EQ(edit.text(Field::year), "2019");
    EXPECT_EQ(edit.text(Field::isrc), "QZABC1900001");
    EXPECT_EQ(edit.text(Field::album), "Kept Album") << "it had one";
    EXPECT_EQ(taken.fields, (std::vector<std::string>{"genre", "label", "year", "isrc"}));
}

TEST(LookupTake, NothingIsSavedUntilSave)
{
    TrackEdit edit(sample());
    EXPECT_FALSE(edit.fieldsDirty());
    lookuptake::take(edit, found());
    EXPECT_TRUE(edit.fieldsDirty());
    edit.revert();
    EXPECT_EQ(edit.text(Field::genre), "") << "REVERT undoes a take";
}

TEST(LookupTake, AnAnswerWithNothingNewChangesNothing)
{
    auto data = sample();
    data.track.genre = "techno";
    data.track.label = "L";
    data.track.year = 2001;
    data.track.isrc = "XX1234567890";
    TrackEdit edit(data);
    const auto taken = lookuptake::take(edit, found());
    EXPECT_TRUE(taken.fields.empty());
    EXPECT_FALSE(edit.fieldsDirty());
}

TEST(LookupTake, TheOfferNamesWhatWouldChangeWithoutChangingIt)
{
    TrackEdit edit(sample());
    const auto offer = lookuptake::offered(edit, found());
    EXPECT_FALSE(offer.empty());
    EXPECT_FALSE(edit.fieldsDirty());
}

TEST(LookupTake, AMenuLabelNamesSourceMatchAndWhatItBrings)
{
    enrichment::Candidate c;
    c.source = "Discogs";
    c.score = 0.9;
    c.summary = "Test Artist - Test Album (2019)";
    c.fields.genres = {"Electronic"};
    c.fields.styles = {"Techno", "Minimal"};
    EXPECT_EQ(lookuptake::labelOf(c), "Discogs 90%  Test Artist - Test Album (2019)  Electronic, Techno, Minimal");
    c.fields.genres.clear();
    c.fields.styles.clear();
    EXPECT_EQ(lookuptake::labelOf(c), "Discogs 90%  Test Artist - Test Album (2019)");
}

TEST(LookupTake, AStatusSaysWhatWasTakenAndFromWhere)
{
    lookuptake::Taken taken;
    taken.fields = {"genre", "label"};
    EXPECT_EQ(lookuptake::statusOf(taken, "Discogs"), "Took genre, label from Discogs. SAVE keeps them");
    EXPECT_EQ(lookuptake::statusOf({}, "Discogs"), "Nothing new to take from Discogs");
    taken.refused = {"year: A whole number, or empty"};
    EXPECT_NE(lookuptake::statusOf(taken, "Discogs").find("year: A whole number"), std::string::npos);
}
