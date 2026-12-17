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

// LOOK UP: asks the lookup (injected: no network here) with what the page shows and offers the answer; taking one
// fills the empty fields only and leaves SAVE to the DJ.
namespace
{
enrichment::Candidate candidate(const char* source, double score, const char* genre)
{
    enrichment::Candidate c;
    c.source = source;
    c.score = score;
    c.summary = "Artist - Album (2019)";
    c.fields.genres = {genre};
    c.fields.label = "Test Label";
    return c;
}
} // namespace

TEST(StemPage, LookUpAsksWithWhatThePageShowsAndNeedsArtistAndTitle)
{
    Track t;
    auto data = t.loaded->open.data;
    data.track.artist.clear();
    data.track.title.clear();
    TrackEdit edit(data);
    StemPage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    page.setTrack(t.loaded, &edit);
    int asked = 0;
    enrichment::TrackIdentity seen;
    juce::String said;
    page.onStatus = [&said](const juce::String& text) { said = text; };
    page.onLookup = [&](const enrichment::TrackIdentity& id, std::function<void(enrichment::LookupResult)>) {
        ++asked;
        seen = id;
    };

    ASSERT_TRUE(page.lookUpKey().isEnabled());
    page.lookUpKey().onClick();
    EXPECT_EQ(asked, 0) << "nothing to look up with";
    EXPECT_TRUE(said.contains("artist and title")) << said;

    page.typeInto(Field::artist, "Bec");
    page.typeInto(Field::title, "Humanoid");
    page.lookUpKey().onClick();
    EXPECT_EQ(asked, 1);
    EXPECT_EQ(seen.artist, "Bec");
    EXPECT_EQ(seen.title, "Humanoid");
    EXPECT_TRUE(said.contains("Looking up")) << said;
    EXPECT_FALSE(page.lookUpKey().isEnabled()) << "one lookup at a time";
}

TEST(StemPage, AnAnswerIsOfferedAndTakingOneFillsOnlyEmptyFields)
{
    Track t;
    auto data = t.loaded->open.data;
    data.track.label.clear();
    data.track.genre.clear();
    data.track.album = "Kept";
    TrackEdit edit(data);
    StemPage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    page.setTrack(t.loaded, &edit);
    int edits = 0;
    juce::String said;
    page.onEdited = [&edits] { ++edits; };
    page.onStatus = [&said](const juce::String& text) { said = text; };

    enrichment::LookupResult result;
    result.candidates = {candidate("Discogs", 0.9, "Electronic"), candidate("MusicBrainz", 0.5, "house")};
    page.setLookupResult(result);
    ASSERT_EQ(page.lookupCandidates().size(), 2u);
    EXPECT_TRUE(said.contains("2")) << said;
    EXPECT_FALSE(edit.fieldsDirty()) << "an offer changes nothing";

    page.takeCandidate(0);
    EXPECT_EQ(edit.text(Field::genre), "Electronic");
    EXPECT_EQ(edit.text(Field::label), "Test Label");
    EXPECT_EQ(edit.text(Field::album), "Kept");
    EXPECT_EQ(page.field(Field::genre).getText(), "Electronic") << "the page shows it";
    EXPECT_EQ(edits, 1);
    EXPECT_TRUE(said.contains("SAVE")) << said;
    EXPECT_TRUE(page.saveKey().getToggleState());
}

TEST(StemPage, NothingFoundAndAFailedServiceAreSaid)
{
    Track t;
    TrackEdit edit(t.loaded->open.data);
    StemPage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    page.setTrack(t.loaded, &edit);
    juce::String said;
    page.onStatus = [&said](const juce::String& text) { said = text; };

    page.setLookupResult({});
    EXPECT_TRUE(said.contains("Nothing found")) << said;
    enrichment::LookupResult busy;
    busy.error = "MusicBrainz is busy, try again in a moment";
    page.setLookupResult(busy);
    EXPECT_TRUE(said.contains("busy")) << said;
    EXPECT_TRUE(page.lookUpKey().isEnabled()) << "ready for the next try";
}

TEST(StemPage, LookUpIsOffWithoutAnEdit)
{
    Track t;
    StemPage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    page.setTrack(t.loaded, nullptr);
    EXPECT_FALSE(page.lookUpKey().isEnabled());
}

// A silent stem keeps its lane: the zero line, one pixel row across the wave, not an empty box.
TEST(StemPage, ASilentStemShowsItsBaseline)
{
    Track t;
    ASSERT_NE(t.loaded, nullptr);
    auto silent = std::make_shared<LoadedTrack>(*t.loaded);
    ASSERT_TRUE(silent->waveform.has_value());
    auto& waveform = *silent->waveform;
    ASSERT_GT(waveform.tracks, 2);
    const auto columns = (size_t)waveform.columns();
    const auto first = (size_t)2 * columns * 2;
    std::fill(waveform.peaks.begin() + (long)first, waveform.peaks.begin() + (long)(first + columns * 2), (std::int8_t)0);
    std::shared_ptr<const LoadedTrack> shown = silent;
    TrackEdit edit(shown->open.data);
    StemPage page;
    page.setLineHeight(line);
    page.setSize(width, height);
    page.setTrack(shown, &edit);
    const auto image = paint(page);

    const auto row = page.stemRowArea(1);
    ASSERT_FALSE(row.isEmpty());
    const auto colour = page.stemColour(1);
    int longRows = 0;
    for (int y = row.getY(); y < row.getBottom(); ++y)
        if (pixelsLike(image, row.withY(y).withHeight(1), colour) > row.getWidth() / 2)
            ++longRows;
    EXPECT_EQ(longRows, 1) << "the baseline is one pixel row across the lane";
}
