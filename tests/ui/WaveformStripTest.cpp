// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/Palette.h"
#include "ui/WaveformStrip.h"
#include "TinyA3mkv.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

namespace
{
std::shared_ptr<const LoadedTrack> load(const juce::File& file)
{
    auto loaded = loadTrack(file);
    EXPECT_NE(loaded.track, nullptr) << loaded.error;
    return loaded.track;
}

juce::Image paint(WaveformStrip& strip)
{
    strip.setBounds(0, 0, 800, 300);
    return strip.createComponentSnapshot(strip.getLocalBounds(), false, 1.0f);
}

int pixelsNear(const juce::Image& image, juce::Rectangle<int> area, juce::Colour colour)
{
    const juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
    area = area.getIntersection(image.getBounds());
    int count = 0;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
        {
            const auto c = pixels.getPixelColour(x, y);
            if (std::abs(c.getRed() - colour.getRed()) + std::abs(c.getGreen() - colour.getGreen())
                    + std::abs(c.getBlue() - colour.getBlue()) < 12)
                ++count;
        }
    return count;
}

struct Strip : ::testing::Test
{
    tiny::TempDir temp;
    WaveformStrip strip;

    std::shared_ptr<const LoadedTrack> five(bool waveform = true)
    {
        tiny::Spec spec;
        spec.waveform = waveform;
        spec.events = {tiny::shot(1, 2.0)}; // stem 2, 0.5 + 2 x 0.5 = 1.5 s
        return load(tiny::write(temp.dir, waveform ? "five" : "bare", spec));
    }

    // The waveform part of a row: where the track's peaks are drawn.
    juce::Rectangle<int> waveOf(int row) const
    {
        return strip.rowArea(row).getIntersection(strip.waveArea());
    }
};
} // namespace

TEST_F(Strip, StemsModeDrawsOneRowPerStem)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    const auto image = paint(strip);

    ASSERT_EQ(strip.rowCount(), 4);
    for (int row = 0; row < 4; ++row)
        EXPECT_GT(uitest::pixelsUnlike(image, waveOf(row), palette::background), 100) << "row " << row;
    // Each row's peaks are in its own stem's colour.
    for (int row = 0; row < 4; ++row)
        EXPECT_GT(pixelsNear(image, waveOf(row), palette::stem(row)), 50) << "row " << row;
}

TEST_F(Strip, OriginalModeDrawsOneRow)
{
    strip.setTrack(five());
    strip.setMode(StripMode::original);
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    const auto image = paint(strip);

    ASSERT_EQ(strip.rowCount(), 1);
    EXPECT_EQ(strip.mode(), StripMode::original);
    EXPECT_EQ(strip.rowArea(0).getHeight(), strip.waveArea().getHeight());
    // Track 0's peaks (20 of 127) stay near the middle: the top fifth is empty.
    const auto wave = waveOf(0);
    EXPECT_GT(pixelsNear(image, wave, palette::original), 50);
    EXPECT_EQ(pixelsNear(image, wave.withHeight(wave.getHeight() / 5), palette::original), 0);
}

// The deck's look (EventMarkerView): the selected marker is outlined in white.
TEST_F(Strip, ASelectedEventIsOutlinedInWhite)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    paint(strip); // lays the strip out
    const auto x = juce::roundToInt(strip.xForSeconds(1.5));
    const auto row = waveOf(1);
    ASSERT_TRUE(strip.waveArea().contains(x, row.getCentreY()));
    const auto around = juce::Rectangle<int>(x - 60, row.getY(), 120, row.getHeight());
    EXPECT_EQ(pixelsNear(paint(strip), around, juce::Colours::white), 0) << "unselected: no outline";

    strip.setSelectedEvent(0);
    const auto image = paint(strip);
    EXPECT_GT(pixelsNear(image, around, juce::Colours::white), 10);
    // Not in the other rows.
    EXPECT_EQ(pixelsNear(image, waveOf(0).withTrimmedBottom(waveOf(0).getHeight() / 2), juce::Colours::white), 0);
}

TEST_F(Strip, WithoutWaveformTheRowsSaySo)
{
    strip.setTrack(five(false));
    strip.setEvents({}); // a marker is drawn in its stem's colour too
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    const auto image = paint(strip);

    ASSERT_EQ(strip.rowCount(), 4);
    for (int row = 0; row < 4; ++row)
    {
        const auto wave = waveOf(row);
        EXPECT_EQ(pixelsNear(image, wave, palette::stem(row)), 0) << "no peaks in row " << row;
        EXPECT_GT(uitest::pixelsUnlike(image, strip.noticeArea(row), palette::background), 20) << "text in row " << row;
    }
    EXPECT_TRUE(strip.notice().contains("no waveform"));
    EXPECT_FALSE(strip.noticeArea(0).contains(juce::roundToInt(strip.xForSeconds(1.0)), strip.noticeArea(0).getCentreY()))
        << "the text stays clear of the playhead";
}

TEST_F(Strip, ATwoStemFileShowsTwoRows)
{
    tiny::Spec spec;
    spec.stems = 2;
    strip.setTrack(load(tiny::write(temp.dir, "two", spec)));
    paint(strip);
    EXPECT_EQ(strip.rowCount(), 2);
}

TEST_F(Strip, AClickOnAMarkerSelectsIt)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    paint(strip);
    int selected = -2;
    double seeked = -1.0;
    strip.onSelectEvent = [&selected](int i) { selected = i; };
    strip.onSeek = [&seeked](double s) { seeked = s; };

    strip.clickAt({strip.xForSeconds(1.5) + 1.0f, (float)waveOf(1).getCentreY()});
    EXPECT_EQ(selected, 0);
    EXPECT_EQ(strip.selectedEvent(), 0);
    EXPECT_LT(seeked, 0.0) << "a marker click does not seek";
}

TEST_F(Strip, AClickBesideMarkersSeeks)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    paint(strip);
    double seeked = -1.0;
    strip.onSeek = [&seeked](double s) { seeked = s; };

    strip.clickAt({strip.xForSeconds(0.5), (float)waveOf(0).getCentreY()});
    EXPECT_NEAR(seeked, 0.5, 0.02);
}

TEST_F(Strip, TheWheelZoomsWithinItsSpan)
{
    strip.setTrack(five());
    strip.setSpanSeconds(16.0);
    strip.zoomBy(1.0f);
    EXPECT_LT(strip.spanSeconds(), 16.0);
    for (int i = 0; i < 100; ++i)
        strip.zoomBy(-1.0f);
    EXPECT_DOUBLE_EQ(strip.spanSeconds(), maxStripSpanSeconds);
}

TEST_F(Strip, RowsAreNamedStemNNotByTheFileLabels)
{
    strip.setTrack(five()); // the fixture labels its stems Drums, Bass, Other, Vocals
    ASSERT_EQ(strip.rowCount(), 4);
    EXPECT_EQ(strip.rowLabel(0), "Stem 1");
    EXPECT_EQ(strip.rowLabel(3), "Stem 4");
    strip.setMode(StripMode::original);
    EXPECT_EQ(strip.rowLabel(0), "Original");
}

TEST_F(Strip, SetEventsMovesTheMarkers)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    paint(strip);
    strip.setEvents({tiny::shot(1, 1.0)}); // 0.5 + 1 x 0.5 = 1.0 s
    int selected = -2;
    double seeked = -1.0;
    strip.onSelectEvent = [&selected](int i) { selected = i; };
    strip.onSeek = [&seeked](double s) { seeked = s; };

    strip.clickAt({strip.xForSeconds(1.5), (float)waveOf(1).getCentreY()});
    EXPECT_EQ(selected, -2) << "the old place has no marker";
    EXPECT_NEAR(seeked, 1.5, 0.02);
    strip.clickAt({strip.xForSeconds(1.0), (float)waveOf(1).getCentreY()});
    EXPECT_EQ(selected, 0);
}

namespace
{
a3t::Event event(a3t::EventType type, int stem, double beat)
{
    auto e = tiny::shot(stem, beat);
    e.type = type;
    return e;
}

float brightnessAt(const juce::Image& image, int x, int y)
{
    return image.getPixelAt(x, y).getBrightness();
}
} // namespace

// The run from a set event on: a translucent band on its lane's edge, the part its path covers
// brighter (StemDeck's EventMarkerView). Shown for every event, selected or not, as on the deck.
TEST_F(Strip, APathShowsItsSpan)
{
    strip.setTrack(five()); // 2 s long
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    auto pos = event(a3t::EventType::setpos, 1, 1.0); // 1.0 s
    pos.path = {{1.0, 40.0, 0.0}};                     // until 1.5 s; its run goes on to the track's end
    strip.setEvents({pos});
    const auto image = paint(strip);

    const auto y = waveOf(1).getY() + 2; // on the lane's top edge, inside the band
    const auto background = palette::background.getBrightness();
    const auto pathFrom = juce::roundToInt(strip.xForSeconds(1.0)) + 30, pathTo = juce::roundToInt(strip.xForSeconds(1.5)) - 3;
    const auto runFrom = pathTo + 6, runTo = juce::roundToInt(strip.xForSeconds(2.0)) - 3;
    ASSERT_LT(pathFrom, pathTo);
    for (int x = pathFrom; x < pathTo; x += 4)
        EXPECT_GT(brightnessAt(image, x, y), brightnessAt(image, runFrom + 2, y) + 0.02f) << "the path is brighter, x " << x;
    for (int x = runFrom; x < runTo; x += 4)
        EXPECT_GT(brightnessAt(image, x, y), background + 0.02f) << "the run is marked, x " << x;
    EXPECT_NEAR(brightnessAt(image, juce::roundToInt(strip.xForSeconds(2.0)) + 5, y), background, 0.01f)
        << "and ends with the track";
}

// Stem-coloured blocks with the event's letter, as on the deck.
TEST_F(Strip, AShotIsAStemColouredLetteredBlock)
{
    strip.setTrack(five()); // a shot of stem 2 at 1.5 s
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    const auto image = paint(strip);

    const auto x = juce::roundToInt(strip.xForSeconds(1.5));
    const auto row = waveOf(1);
    // Above the row's peaks (they reach 16 px from the middle), inside the block (90 % of the row).
    EXPECT_GT(pixelsNear(image, {x - 30, row.getY() + 5, 60, 10}, palette::stem(1)), 300);
    // The letter is cut out in the background's colour.
    EXPECT_GT(pixelsNear(image, {x - 20, row.getCentreY() - 15, 40, 30}, palette::background), 10);
}

TEST_F(Strip, APosMarkerStraddlesItsLaneTopEdge)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    strip.setEvents({event(a3t::EventType::setpos, 1, 1.0)}); // 1.0 s
    const auto image = paint(strip);

    const auto x = juce::roundToInt(strip.xForSeconds(1.0));
    const auto edge = waveOf(1).getY();
    EXPECT_GT(pixelsNear(image, {x - 20, edge - 11, 40, 9}, palette::stem(1)), 120) << "half in the lane above";
    EXPECT_GT(pixelsNear(image, {x - 20, edge + 3, 40, 9}, palette::stem(1)), 120) << "half in its own lane";
    EXPECT_EQ(pixelsNear(image, {x - 20, waveOf(1).getBottom() - 12, 40, 9}, palette::stem(1)), 0)
        << "nothing at the lane's bottom";
}

TEST_F(Strip, AWidthMarkerStraddlesItsLaneBottomEdge)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    strip.setEvents({event(a3t::EventType::setwidth, 1, 1.0)});
    const auto image = paint(strip);

    const auto x = juce::roundToInt(strip.xForSeconds(1.0));
    const auto edge = waveOf(1).getBottom();
    EXPECT_GT(pixelsNear(image, {x - 20, edge - 11, 40, 9}, palette::stem(1)), 120) << "half in its own lane";
    EXPECT_GT(pixelsNear(image, {x - 20, edge + 3, 40, 9}, palette::stem(1)), 120) << "half in the lane below";
    EXPECT_EQ(pixelsNear(image, {x - 20, waveOf(1).getY() + 3, 40, 9}, palette::stem(1)), 0)
        << "nothing at the lane's top";
}

TEST_F(Strip, AnInactiveMarkerIsDim)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    auto quiet = tiny::shot(1, 2.0); // 1.5 s
    quiet.active = false;
    strip.setEvents({quiet});
    const auto image = paint(strip);

    const auto x = juce::roundToInt(strip.xForSeconds(1.5));
    const juce::Rectangle<int> block{x - 30, waveOf(1).getY() + 5, 60, 10};
    EXPECT_EQ(pixelsNear(image, block, palette::stem(1)), 0) << "not in the full colour";
    EXPECT_GT(uitest::pixelsUnlike(image, block, palette::background), 300) << "but drawn";
}

// The selected marker comes last, so a shot on the same beat does not cover its outline.
TEST_F(Strip, TheSelectedMarkerIsDrawnLast)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    strip.setEvents({event(a3t::EventType::setpos, 1, 1.0), tiny::shot(1, 1.0)}); // a3t order: the pos first
    strip.setSelectedEvent(0);
    const auto image = paint(strip);

    const auto x = juce::roundToInt(strip.xForSeconds(1.0));
    // The pos marker's lower edge lies over the shot's block.
    EXPECT_GT(pixelsNear(image, {x - 25, waveOf(1).getY() + 12, 50, 9}, juce::Colours::white), 10);
}

// Above eventmarkers::maxLetteredMarkers in view the blocks go without letters (StemDeck's rule).
TEST_F(Strip, ManyMarkersGoWithoutLetters)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.5);
    strip.setSpanSeconds(4.0);
    const auto shotsOf = [](int stems) {
        std::vector<a3t::Event> shots;
        for (int stem = 0; stem < stems; ++stem)
            for (int i = 0; i < 17; ++i)
                shots.push_back(tiny::shot(stem, i * 0.25)); // 0.5 .. 2.5 s
        a3t::sortEvents(shots);
        return shots;
    };
    // Between the first and the last marker of stem 1, around its row's middle.
    paint(strip); // lays the strip out
    const auto from = juce::roundToInt(strip.xForSeconds(0.5)), to = juce::roundToInt(strip.xForSeconds(2.5));
    const juce::Rectangle<int> lane{from, waveOf(0).getCentreY() - 12, to - from, 24};

    strip.setEvents(shotsOf(1)); // 17 in view
    EXPECT_GT(pixelsNear(paint(strip), lane, palette::background), 20) << "lettered";
    strip.setEvents(shotsOf(4)); // 68 in view
    EXPECT_LT(pixelsNear(paint(strip), lane, palette::background), 5) << "no letters";
}

// Tunes edits every kind (the deck selects shots only): a click on a pos or width marker, which
// straddles its lane's edge, selects it even from the neighbouring lane.
TEST_F(Strip, AClickOnAPosOrWidthMarkerSelectsIt)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    strip.setEvents({event(a3t::EventType::setpos, 1, 1.0), event(a3t::EventType::resetwidth, 1, 2.0)});
    paint(strip);
    int selected = -2;
    double seeked = -1.0;
    strip.onSelectEvent = [&selected](int i) { selected = i; };
    strip.onSeek = [&seeked](double s) { seeked = s; };

    strip.clickAt({strip.xForSeconds(1.0), (float)waveOf(1).getY() - 6.0f});
    EXPECT_EQ(selected, 0);
    strip.clickAt({strip.xForSeconds(1.5), (float)waveOf(1).getBottom() + 6.0f});
    EXPECT_EQ(selected, 1);
    EXPECT_EQ(strip.selectedEvent(), 1);
    EXPECT_LT(seeked, 0.0) << "a marker click does not seek";
}

// The strip keeps a margin above the first row and below the last, so the markers that straddle
// the outer edges (Stem 1's pos, Stem 4's width) show whole, selection outline included.
TEST_F(Strip, TheOuterEdgeMarkersShowWhole)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    strip.setEvents({event(a3t::EventType::setpos, 0, 1.0), event(a3t::EventType::setwidth, 3, 3.0)});
    strip.setSelectedEvent(0);
    const auto image = paint(strip);

    const auto pos = juce::roundToInt(strip.xForSeconds(1.0)), width = juce::roundToInt(strip.xForSeconds(2.0));
    const auto top = waveOf(0).getY(), bottom = waveOf(3).getBottom();
    ASSERT_GT(top, 0) << "a margin above the first row";
    ASSERT_LT(bottom, image.getHeight()) << "and below the last";
    // The markers reach into the margins ...
    EXPECT_GT(pixelsNear(image, {pos - 20, 0, 40, top}, palette::stem(0)), 40);
    EXPECT_GT(pixelsNear(image, {width - 20, bottom, 40, image.getHeight() - bottom}, palette::stem(3)), 40);
    // ... but end before the strip's edge: the outermost line is clear, the outline too.
    const juce::Rectangle<int> firstLine{pos - 30, 0, 60, 1}, lastLine{width - 30, image.getHeight() - 1, 60, 1};
    EXPECT_EQ(pixelsNear(image, firstLine, palette::stem(0)) + pixelsNear(image, firstLine, juce::Colours::white), 0);
    EXPECT_EQ(pixelsNear(image, lastLine, palette::stem(3)), 0);
}

// The margin follows the marker's size, which follows the row: no fixed pixels.
TEST_F(Strip, TheMarginScalesWithTheStrip)
{
    strip.setTrack(five());
    strip.setBounds(0, 0, 800, 300);
    const auto small = waveOf(0).getY();
    strip.setBounds(0, 0, 800, 600);
    const auto large = waveOf(0).getY();
    EXPECT_GT(small, 0);
    EXPECT_NEAR(large, 2 * small, 1);
    strip.setMode(StripMode::original);
    EXPECT_EQ(waveOf(0).getY(), 0) << "the original row has no markers, so no margin";
}

// Plan 11, Task 5.5: the editor's selected stem has its markers outlined (eventmarkers::highlighted),
// in the colour the sphere rings that stem with; the other stems' markers stay as they were.
TEST_F(Strip, TheSelectedStemsMarkersAreHighlighted)
{
    tiny::Spec spec;
    spec.events = {tiny::shot(1, 2.0), tiny::shot(3, 2.0)}; // stems 2 and 4, at 1.5 s
    strip.setTrack(load(tiny::write(temp.dir, "two", spec)));
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    EXPECT_EQ(strip.selectedStem(), -1);
    const auto plain = paint(strip);
    const auto x = juce::roundToInt(strip.xForSeconds(1.5));
    const auto around = [&](int row) {
        const auto wave = waveOf(row);
        return juce::Rectangle<int>(x - 60, wave.getY(), 120, wave.getHeight());
    };
    EXPECT_EQ(pixelsNear(plain, around(1), palette::selected), 0);

    strip.setSelectedStem(1);
    EXPECT_EQ(strip.selectedStem(), 1);
    const auto highlighted = paint(strip);
    EXPECT_GT(pixelsNear(highlighted, around(1), palette::selected), 10) << "stem 2's marker is outlined";
    EXPECT_EQ(pixelsNear(highlighted, around(3), palette::selected), 0) << "stem 4's is not";
    EXPECT_EQ(pixelsNear(highlighted, around(3), juce::Colours::white), pixelsNear(plain, around(3), juce::Colours::white));
    EXPECT_EQ(pixelsNear(highlighted, around(1), juce::Colours::white), 0) << "highlighted is not selected";
}

// Plan 11, Task 5.3: the width marker of one stem and the pos marker of the next sit on the same
// line, and on one beat they cover each other. The click goes to the one whose lane holds the
// point (eventmarkers::hitMarkerAny), whatever the events' order.
TEST_F(Strip, ClickSelectsAWidthMarkerAtTheOverlap)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    int selected = -2;
    strip.onSelectEvent = [&selected](int i) { selected = i; };
    const auto width = event(a3t::EventType::setwidth, 1, 1.0), pos = event(a3t::EventType::setpos, 2, 1.0); // 1.0 s

    for (const auto widthFirst : {true, false})
    {
        strip.setEvents(widthFirst ? std::vector<a3t::Event>{width, pos} : std::vector<a3t::Event>{pos, width});
        paint(strip);
        const auto widthIndex = widthFirst ? 0 : 1, posIndex = 1 - widthIndex;
        const auto line = (float)waveOf(1).getBottom(), x = strip.xForSeconds(1.0);

        strip.clickAt({x, line - 4.0f});
        EXPECT_EQ(selected, widthIndex) << "inside stem 2's row: its width (width first: " << widthFirst << ")";
        strip.clickAt({x, line + 4.0f});
        EXPECT_EQ(selected, posIndex) << "inside stem 3's row: its pos (width first: " << widthFirst << ")";
    }
}

// What worked before the shared hit test still does: a shot in its row's middle, the nearer of a
// shot and a pos on one beat, a pos from the row above, and a click beside every marker seeks.
TEST_F(Strip, ClickBehaviourForShotsAndPosUnchanged)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    strip.setEvents({tiny::shot(1, 2.0), event(a3t::EventType::setpos, 1, 2.0), event(a3t::EventType::setpos, 2, 4.0)});
    paint(strip);
    int selected = -2;
    double seeked = -1.0;
    strip.onSelectEvent = [&selected](int i) { selected = i; };
    strip.onSeek = [&seeked](double s) { seeked = s; };

    strip.clickAt({strip.xForSeconds(1.5), (float)waveOf(1).getCentreY()});
    EXPECT_EQ(selected, 0) << "the shot in its row's middle";
    strip.clickAt({strip.xForSeconds(1.5), (float)waveOf(1).getY() + 2.0f});
    EXPECT_EQ(selected, 1) << "the pos on the same beat, nearer to the row's top";
    strip.clickAt({strip.xForSeconds(2.5), (float)waveOf(2).getY() - 5.0f});
    EXPECT_EQ(selected, 2) << "a pos from the row above";
    EXPECT_LT(seeked, 0.0);

    strip.clickAt({strip.xForSeconds(0.5), (float)waveOf(0).getCentreY()});
    EXPECT_NEAR(seeked, 0.5, 0.02) << "beside every marker: a seek";
}

// The editor's stem is chosen in the strip (the mockup has no stem keys): a press on a stem's lane,
// its name or its wave beside the markers, chooses that stem; on the wave it seeks as well.
TEST_F(Strip, AClickOnALaneChoosesItsStemAndSeeks)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    paint(strip);
    int chosen = -1;
    double seeked = -1.0;
    strip.onSelectStem = [&chosen](int stem) { chosen = stem; };
    strip.onSeek = [&seeked](double s) { seeked = s; };

    strip.clickAt({strip.xForSeconds(0.5), (float)waveOf(2).getCentreY()});
    EXPECT_EQ(chosen, 2);
    EXPECT_NEAR(seeked, 0.5, 0.02);
}

TEST_F(Strip, AClickOnALanesNameChoosesItsStemWithoutSeeking)
{
    strip.setTrack(five());
    strip.setSpanSeconds(4.0);
    paint(strip);
    int chosen = -1;
    double seeked = -1.0;
    strip.onSelectStem = [&chosen](int stem) { chosen = stem; };
    strip.onSeek = [&seeked](double s) { seeked = s; };

    const auto name = strip.rowArea(3).withRight(strip.waveArea().getX());
    strip.clickAt(name.getCentre().toFloat());
    EXPECT_EQ(chosen, 3);
    EXPECT_LT(seeked, 0.0);
}

TEST_F(Strip, AMarkerOrTheOriginalChoosesNoStemByItself)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    paint(strip);
    int chosen = -1;
    strip.onSelectStem = [&chosen](int stem) { chosen = stem; };
    strip.clickAt({strip.xForSeconds(1.5) + 1.0f, (float)waveOf(1).getCentreY()});
    EXPECT_EQ(chosen, -1) << "a marker selects its event; the window takes its stem from there";

    strip.setMode(StripMode::original);
    paint(strip);
    strip.clickAt({strip.xForSeconds(0.5), (float)waveOf(0).getCentreY()});
    strip.clickAt(strip.rowArea(0).withRight(strip.waveArea().getX()).getCentre().toFloat());
    EXPECT_EQ(chosen, -1) << "the original is no stem";
}

TEST_F(Strip, TheChosenStemsNameIsLit)
{
    strip.setTrack(five());
    strip.setSelectedStem(2);
    const auto image = paint(strip);
    const auto name = [this](int row) { return strip.rowArea(row).withRight(strip.waveArea().getX()).reduced(2); };
    EXPECT_GT(pixelsNear(image, name(2), palette::outline), name(2).getWidth() * name(2).getHeight() / 2);
    EXPECT_LT(pixelsNear(image, name(0), palette::outline), name(0).getWidth() * 2) << "only the chosen one";
}
