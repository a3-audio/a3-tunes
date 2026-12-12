// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The editor's STEM page: it paints the stems, the track's fields and the original's tags, and edits its TrackEdit.
#include "TrackPagesFixture.h"
#include "ui/Palette.h"
#include "ui/StemPage.h"

#include <gtest/gtest.h>

using namespace pagetest;
using trackedit::Field;

TEST(StemPage, PaintsTheStemsTheFieldsAndTheTags)
{
    Track t;
    ASSERT_NE(t.loaded, nullptr);
    TrackEdit edit(t.loaded->open.data);
    StemPage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    page.setTrack(t.loaded, &edit);
    const auto image = paint(page);

    EXPECT_EQ(page.stemLabel(0).getText(), "low");
    EXPECT_EQ(page.stemLabel(1).getText(), "no label");
    EXPECT_EQ(page.stemColour(2), juce::Colour(0xffd8607c)) << "the stem's own colour";
    EXPECT_EQ(page.stemColour(1), palette::stem(1)) << "else the palette's";
    for (int stem = 0; stem < a3t::numStems; ++stem)
    {
        const auto row = page.stemRowArea(stem);
        ASSERT_FALSE(row.isEmpty());
        EXPECT_GT(pixelsLike(image, row, page.stemColour(stem)), row.getHeight()) << "stem " << stem << ": its waveform";
    }
    EXPECT_EQ(page.tagRows(), 3);
    EXPECT_TRUE(page.tagList().isVisible());
    EXPECT_EQ(page.field(Field::title).getText(), t.loaded->open.data.track.title);
    EXPECT_FALSE(page.field(Field::title).getBounds().isEmpty());
    EXPECT_FALSE(page.field(Field::myTags).getBounds().isEmpty());
    EXPECT_LE(page.field(Field::myTags).getBottom(), page.bar().getY()) << "every field fits above the toolbar";
    EXPECT_EQ(page.bar().getHeight(), TrackPageBar::heightFor(line));
    EXPECT_GT(uitest::distinctColours(image, page.bar().getBounds()), 3) << "the bar paints its keys";
}

TEST(StemPage, FieldsEditTheTrackAndRefusalsSayWhy)
{
    Track t;
    TrackEdit edit(t.loaded->open.data);
    StemPage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    page.setTrack(t.loaded, &edit);
    int edits = 0;
    juce::String said;
    page.onEdited = [&edits] { ++edits; };
    page.onStatus = [&said](const juce::String& text) { said = text; };

    EXPECT_FALSE(page.saveKey().getToggleState());
    page.typeInto(Field::artist, "Bec");
    EXPECT_EQ(edits, 1);
    EXPECT_TRUE(edit.dirty());
    EXPECT_TRUE(page.saveKey().getToggleState()) << "SAVE is lit while there is something to save";
    EXPECT_TRUE(page.revertKey().isEnabled());

    page.typeInto(Field::year, "soon");
    EXPECT_EQ(edits, 1);
    EXPECT_TRUE(said.contains("YEAR")) << said;
    EXPECT_EQ(page.field(Field::year).getText(), "") << "the refused text goes back";
}

TEST(StemPage, RenameAndColourTheSelectedStem)
{
    Track t;
    TrackEdit edit(t.loaded->open.data);
    StemPage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    page.setTrack(t.loaded, &edit);
    page.selectStem(3);
    EXPECT_TRUE(page.bar().title().startsWith("Stem 4"));
    page.renameStem(3, "vocals");
    EXPECT_EQ(edit.stemLabel(3), "vocals");
    EXPECT_TRUE(page.bar().title().contains("vocals"));
    page.colourStem(3, trackedit::hexOf(palette::deckB.getARGB()));
    EXPECT_EQ(page.stemColour(3), palette::deckB);
    page.colourStem(3, {});
    EXPECT_EQ(page.stemColour(3), palette::stem(3));
}

TEST(StemPage, WithoutAnEditEverythingIsShownAndNothingChanges)
{
    Track t;
    StemPage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    page.setTrack(t.loaded, nullptr);
    paint(page);
    EXPECT_TRUE(page.field(Field::title).isReadOnly());
    EXPECT_FALSE(page.renameKey().isEnabled());
    EXPECT_FALSE(page.saveKey().isEnabled());
    page.renameStem(0, "x");
    EXPECT_EQ(page.tagRows(), 3);
}
