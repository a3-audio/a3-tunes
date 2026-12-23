// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/Palette.h"
#include "ui/LoopBand.h"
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
    const auto block = strip.blockBounds(0).toNearestInt();
    ASSERT_FALSE(block.isEmpty());
    const auto around = block.expanded(4);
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

    strip.clickAt(strip.blockBounds(0).getCentre());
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

namespace
{
void wheel(WaveformStrip& strip, float deltaX, float deltaY, juce::ModifierKeys mods)
{
    juce::MouseWheelDetails details{};
    details.deltaX = deltaX;
    details.deltaY = deltaY;
    details.isSmooth = deltaX != 0.0f;
    const auto at = strip.waveArea().getCentre().toFloat();
    auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    const juce::MouseEvent event(mouse, at, mods,
                                 juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f, &strip, &strip,
                                 juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(), 0, false);
    strip.mouseWheelMove(event, details);
}

std::shared_ptr<const LoadedTrack> longTrack(const juce::File& dir, const char* name = "long")
{
    tiny::Spec spec;
    spec.seconds = 20.0;
    return load(tiny::write(dir, name, spec));
}
} // namespace

const juce::ModifierKeys plain;
const juce::ModifierKeys ctrl(juce::ModifierKeys::ctrlModifier);
constexpr float notch = 50.0f / 256.0f;

TEST_F(Strip, ThePlainWheelScrollsTheViewNotThePlayhead)
{
    strip.setTrack(longTrack(temp.dir));
    strip.setPlayheadSeconds(10.0);
    strip.setSpanSeconds(8.0);
    paint(strip);
    const auto playheadX = strip.xForSeconds(10.0);

    wheel(strip, 0.0f, -notch, plain);
    EXPECT_GT(strip.viewCentreSeconds(), 10.0) << "wheel down (two fingers up) looks later";
    EXPECT_DOUBLE_EQ(strip.playheadSeconds(), 10.0) << "the playhead stays where it is";
    EXPECT_DOUBLE_EQ(strip.spanSeconds(), 8.0) << "no zoom";
    EXPECT_LT(strip.xForSeconds(10.0), playheadX) << "the playhead moves left with its time";
}

TEST_F(Strip, CtrlAndTheWheelZoomWithoutScrolling)
{
    strip.setTrack(longTrack(temp.dir));
    strip.setPlayheadSeconds(10.0);
    strip.setSpanSeconds(8.0);
    paint(strip);

    wheel(strip, 0.0f, notch, ctrl);
    EXPECT_LT(strip.spanSeconds(), 8.0) << "Ctrl + wheel up zooms in";
    EXPECT_DOUBLE_EQ(strip.viewCentreSeconds(), 10.0) << "and never scrolls as well";
    wheel(strip, 0.2f, 0.0f, ctrl);
    EXPECT_DOUBLE_EQ(strip.viewCentreSeconds(), 10.0) << "not even sideways";
}

TEST_F(Strip, ShiftAndTheWheelScrollToo)
{
    strip.setTrack(longTrack(temp.dir));
    strip.setPlayheadSeconds(10.0);
    strip.setSpanSeconds(8.0);
    paint(strip);

    wheel(strip, 0.0f, -notch, juce::ModifierKeys(juce::ModifierKeys::shiftModifier));
    EXPECT_GT(strip.viewCentreSeconds(), 10.0);
    EXPECT_DOUBLE_EQ(strip.spanSeconds(), 8.0);
}

TEST_F(Strip, ASidewaysSwipeScrollsTheView)
{
    strip.setTrack(longTrack(temp.dir));
    strip.setPlayheadSeconds(10.0);
    strip.setSpanSeconds(8.0);
    paint(strip);

    wheel(strip, 0.2f, 0.0f, plain);
    EXPECT_LT(strip.viewCentreSeconds(), 10.0) << "fingers to the right look earlier";
    EXPECT_DOUBLE_EQ(strip.spanSeconds(), 8.0);
}

TEST_F(Strip, TheScrolledViewStaysWithinTheTrack)
{
    strip.setTrack(longTrack(temp.dir));
    strip.setPlayheadSeconds(10.0);
    strip.setSpanSeconds(8.0);
    paint(strip);

    for (int i = 0; i < 200; ++i)
        wheel(strip, 0.0f, -notch, plain);
    EXPECT_DOUBLE_EQ(strip.viewCentreSeconds(), 20.0) << "the end of the track, no further";
    for (int i = 0; i < 400; ++i)
        wheel(strip, 0.0f, notch, plain);
    EXPECT_DOUBLE_EQ(strip.viewCentreSeconds(), 0.0) << "the start of the track, no further";
}

TEST_F(Strip, TheScrolledViewTravelsWithThePlayheadUntilASeek)
{
    strip.setTrack(longTrack(temp.dir));
    strip.setPlayheadSeconds(4.0);
    strip.setSpanSeconds(8.0);
    paint(strip);
    wheel(strip, 0.0f, -notch, plain);
    const auto ahead = strip.viewCentreSeconds() - 4.0;
    ASSERT_GT(ahead, 0.0);

    strip.setPlayheadSeconds(5.0); // playing
    EXPECT_NEAR(strip.viewCentreSeconds(), 5.0 + ahead, 1e-9) << "the view follows at the distance the hand set";

    double seeked = -1.0;
    strip.onSeek = [&seeked](double s) { seeked = s; };
    strip.clickAt({strip.xForSeconds(7.0), (float)waveOf(0).getCentreY()});
    EXPECT_NEAR(seeked, 7.0, 0.05) << "a click seeks to the time under it, scrolled or not";
    strip.setPlayheadSeconds(seeked);
    EXPECT_DOUBLE_EQ(strip.viewCentreSeconds(), seeked) << "a seek centres the view on the playhead again";
}

TEST_F(Strip, ANewTrackStartsCentred)
{
    strip.setTrack(longTrack(temp.dir));
    strip.setPlayheadSeconds(10.0);
    strip.setSpanSeconds(8.0);
    paint(strip);
    wheel(strip, 0.0f, -notch, plain);
    strip.setTrack(longTrack(temp.dir, "other"));
    EXPECT_DOUBLE_EQ(strip.viewCentreSeconds(), 10.0);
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

    strip.clickAt({strip.xForSeconds(0.6), (float)waveOf(1).getCentreY()});
    EXPECT_EQ(selected, -2) << "before the block starts";
    EXPECT_NEAR(seeked, 0.6, 0.02);
    strip.clickAt({strip.xForSeconds(1.0) + 2.0f, strip.blockBounds(0).getCentreY()});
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

// Bright, nearly grey pixels: the chip's text (palette::text), which no stem colour is.
int chipPixels(const juce::Image& image, juce::Rectangle<int> area)
{
    const juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
    area = area.getIntersection(image.getBounds());
    int count = 0;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
        {
            const auto c = pixels.getPixelColour(x, y);
            if (c.getBrightness() > 0.6f && c.getSaturation() < 0.15f)
                ++count;
        }
    return count;
}

int pixelsNearColour(const juce::Image& image, juce::Rectangle<int> area, juce::Colour colour)
{
    int count = 0;
    const auto near = [](juce::uint8 a, juce::uint8 b) { return std::abs((int)a - (int)b) < 40; };
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
        {
            const auto p = image.getPixelAt(x, y);
            if (near(p.getRed(), colour.getRed()) && near(p.getGreen(), colour.getGreen()) && near(p.getBlue(), colour.getBlue()))
                ++count;
        }
    return count;
}

float brightnessAt(const juce::Image& image, int x, int y)
{
    return image.getPixelAt(x, y).getBrightness();
}
} // namespace

namespace
{
// Stem 0's pos block from 0.5 s to the track's end: wide, and clear of the stem's small peaks.
std::vector<a3t::Event> longPosOnStem0()
{
    return {event(a3t::EventType::setpos, 0, 0.0)};
}
} // namespace

// The mockup's look (2026-12-06): a thin block, its left edge the event's start, its width the
// event's length; the lane's waveform reads between the blocks.
TEST_F(Strip, ABlockRunsFromItsStartToItsEnd)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    strip.setEvents({event(a3t::EventType::setpos, 1, 1.0)}); // 1.0 s, to the track's end at 2.0 s
    paint(strip);
    const auto block = strip.blockBounds(0);
    EXPECT_NEAR(block.getX(), strip.xForSeconds(1.0), 1.0f);
    EXPECT_NEAR(block.getRight(), strip.xForSeconds(2.0), 1.0f);
    const auto row = strip.rowArea(1);
    EXPECT_LE(block.getHeight(), (float)row.getHeight() * eventmarkers::blockHeightShare + 1.0f) << "thin";
    EXPECT_GE(block.getY(), (float)row.getY());
    EXPECT_LE(block.getBottom(), (float)row.getBottom()) << "inside its own lane";
}

TEST_F(Strip, AnEventsWidthIsItsLength)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    // Two pos events of one stem: the first runs 1.0 s to the second, the second 0.5 s to the track's end.
    strip.setEvents({event(a3t::EventType::setpos, 1, 0.0), event(a3t::EventType::setpos, 1, 2.0)});
    paint(strip);
    EXPECT_NEAR(strip.blockBounds(0).getWidth(), 2.0f * strip.blockBounds(1).getWidth(), 1.5f);
}

TEST_F(Strip, ABlockIsDrawnInItsStemColourWithAChip)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(0.3); // before the block: nothing dimmed, and the playhead line clear of its chip
    strip.setSpanSeconds(4.0);
    strip.setEvents(longPosOnStem0());
    const auto image = paint(strip);
    const auto block = strip.blockBounds(0).toNearestInt();
    ASSERT_GT(block.getWidth(), 150);
    EXPECT_GT(uitest::pixelsUnlike(image, block, palette::background), block.getWidth() * block.getHeight() * 7 / 10)
        << "a translucent fill the waveform reads through";
    EXPECT_GT(uitest::pixelsUnlike(image, block.withHeight(3), palette::background), block.getWidth() / 2) << "outlined";
    EXPECT_GT(pixelsNearColour(image, block.withWidth(juce::roundToInt(block.getHeight() * 3.0f)).reduced(0, 2), palette::stem(0)), 0)
        << "the chip's icon in the stem's colour";
}

TEST_F(Strip, ATickCarriesNoChipText)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.5);
    strip.setSpanSeconds(4.0);
    strip.setEvents({event(a3t::EventType::resetpos, 0, 1.0)});
    const auto image = paint(strip);
    const auto tick = strip.blockBounds(0).toNearestInt();
    ASSERT_FALSE(tick.isEmpty());
    EXPECT_LT(tick.getWidth(), tick.getHeight());
    EXPECT_EQ(chipPixels(image, tick.expanded(10, 0)), 0);
}

// Pos, shot and width of one stem on one beat do not hide each other: a row each, inside the lane.
TEST_F(Strip, EachKindHasItsOwnRowInTheLane)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    strip.setEvents({event(a3t::EventType::setpos, 1, 1.0), tiny::shot(1, 1.0), event(a3t::EventType::setwidth, 1, 1.0)});
    paint(strip);
    const auto row = strip.rowArea(1).toFloat();
    float lastBottom = row.getY();
    for (const auto kind : {0, 1, 2}) // a3t order: setpos, shot, setwidth
    {
        const auto block = strip.blockBounds(kind);
        ASSERT_FALSE(block.isEmpty()) << kind;
        EXPECT_GE(block.getY(), lastBottom - 0.01f) << "no overlap, kind " << kind;
        EXPECT_LE(block.getBottom(), row.getBottom() + 0.01f);
        lastBottom = block.getBottom();
    }
}

// The run's brightness: the part before the playhead is dimmed, as the events that have passed.
TEST_F(Strip, ThePartBeforeThePlayheadIsDim)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.2);
    strip.setSpanSeconds(4.0);
    strip.setEvents(longPosOnStem0());
    const auto image = paint(strip);
    const auto block = strip.blockBounds(0);
    const auto y = juce::roundToInt(block.getBottom()) - 3;
    EXPECT_LT(brightnessAt(image, juce::roundToInt(strip.xForSeconds(0.9)), y) + 0.02f,
              brightnessAt(image, juce::roundToInt(strip.xForSeconds(1.6)), y));
}

TEST_F(Strip, TheBlockUnderThePlayheadCountsItsBarsDown)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.2);
    strip.setSpanSeconds(4.0);
    // Two pos events of one stem: 0.5 s to 1.8 s, then a short one from 1.8 s to the track's end.
    strip.setEvents({event(a3t::EventType::setpos, 1, 0.0), event(a3t::EventType::setpos, 1, 2.6)});
    paint(strip);
    EXPECT_GT(strip.countdownShown(0), 0);
    EXPECT_EQ(strip.countdownShown(1), 0) << "it starts after the playhead";
    strip.setPlayheadSeconds(1.8);
    paint(strip);
    EXPECT_EQ(strip.countdownShown(0), 0) << "the playhead is past its end";
    EXPECT_GT(strip.countdownShown(1), 0) << "a short block under the playhead keeps its label until it is through";
}

// A pos run on a block of one lane may be drawn over by a shorter one; the selected block is drawn last.
TEST_F(Strip, TheSelectedMarkerIsDrawnLast)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    strip.setEvents({tiny::shot(0, 0.0), tiny::shot(0, 1.0)}); // two shots of one stem: the second inside the first's run
    paint(strip);
    const auto outer = strip.blockBounds(0), inner = strip.blockBounds(1);
    ASSERT_GT(outer.getWidth(), inner.getWidth());
    strip.setSelectedEvent(0);
    const auto image = paint(strip);
    const auto top = juce::Rectangle<int>(juce::roundToInt(inner.getX()) + 4, juce::roundToInt(outer.getY()) - 2,
                                          juce::roundToInt(inner.getWidth()) - 8, 4);
    EXPECT_GT(pixelsNear(image, top, juce::Colours::white), top.getWidth() / 2) << "the outline over the shorter block";
}

// Above eventmarkers::maxLetteredMarkers in view the blocks go without chips (StemDeck's rule).
TEST_F(Strip, ManyMarkersGoWithoutChips)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.5);
    strip.setSpanSeconds(4.0);
    const auto shotsOf = [](int stems) {
        std::vector<a3t::Event> shots;
        for (int stem = 0; stem < stems; ++stem)
            for (int i = 0; i < 17; ++i)
                shots.push_back(tiny::shot(stem, i * 0.25)); // 0.5 .. 2.5 s, all in view
        a3t::sortEvents(shots);
        return shots;
    };
    paint(strip); // lays the strip out

    strip.setEvents(shotsOf(1)); // 17 in view
    paint(strip);
    EXPECT_TRUE(strip.chipsShown()) << "chips";
    strip.setEvents(shotsOf(4)); // 68 in view
    paint(strip);
    EXPECT_FALSE(strip.chipsShown()) << "no chips";
}

// Two shots of one stem whose blocks overlap in the shot row: only the one on top (the shorter, drawn
// later) keeps its chip and NOW tag; the covered one stays a plain block.
TEST_F(Strip, OverlappingBlocksOfARowShowOneChip)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(0.9);
    strip.setSpanSeconds(4.0);
    strip.setEvents({tiny::shot(0, 0.5), tiny::shot(0, 0.55)});
    paint(strip);
    const auto first = strip.blockBounds(0), second = strip.blockBounds(1);
    ASSERT_FALSE(first.isEmpty());
    ASSERT_FALSE(second.isEmpty());
    ASSERT_NEAR(first.getY(), second.getY(), 0.01f) << "one row";
    ASSERT_LT(second.getX() - first.getX(), first.getHeight() * 3.0f) << "the second starts inside the first's chip";
    const auto topmost = second.getWidth() <= first.getWidth() ? 1 : 0;
    EXPECT_TRUE(strip.chipShown(topmost));
    EXPECT_FALSE(strip.chipShown(1 - topmost)) << "covered";
    EXPECT_EQ(strip.countdownShown(1 - topmost), 0) << "a covered block has no NOW tag either";
}

// Events outside the window have no block; they must not hide the chips of those in view.
TEST_F(Strip, BlocksOutOfViewCoverNothing)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(1.0);
    strip.setEvents({tiny::shot(1, 0.5), tiny::shot(1, 40.0), tiny::shot(2, 41.0), tiny::shot(3, 42.0), tiny::shot(1, 43.0)});
    paint(strip);
    ASSERT_FALSE(strip.blockBounds(0).isEmpty());
    EXPECT_TRUE(strip.chipShown(0));
}

TEST_F(Strip, BlocksInDifferentRowsKeepTheirChips)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    strip.setEvents({event(a3t::EventType::setpos, 1, 1.0), tiny::shot(1, 1.0), event(a3t::EventType::setwidth, 1, 1.0)});
    paint(strip);
    for (int i = 0; i < 3; ++i)
        EXPECT_TRUE(strip.chipShown(i)) << i;
}

// The chip sits on a dark pill of its own, so it reads over the lane's densest peaks (the shot row is in the
// middle): the pixel just left of the text is darker with the chip than without.
TEST_F(Strip, TheChipHasADarkBackingOverLoudPeaks)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(0.2);
    strip.setSpanSeconds(4.0);
    const auto probe = [&](std::vector<a3t::Event> events) {
        strip.setEvents(std::move(events));
        const auto image = paint(strip);
        const auto block = strip.blockBounds(0);
        const auto x = juce::roundToInt(block.getX() + block.getHeight() * 0.3f * 0.5f);
        return std::pair<float, bool>(brightnessAt(image, x, juce::roundToInt(block.getCentreY())), strip.chipShown(0));
    };
    const auto withChip = probe({tiny::shot(1, 0.5)});
    std::vector<a3t::Event> crowded{tiny::shot(1, 0.5)};
    for (const auto stem : {0, 2, 3})
        for (int i = 0; i < 25; ++i)
            crowded.push_back(tiny::shot(stem, 0.6 + i * 0.05));
    a3t::sortEvents(crowded);
    const auto withoutChip = probe(crowded);
    ASSERT_TRUE(withChip.second);
    ASSERT_FALSE(withoutChip.second) << "too many in view: no chips";
    EXPECT_LT(withChip.first + 0.02f, withoutChip.first);
}

namespace
{
a3t::Event shotOf(int stem, double beat, double bars)
{
    auto e = tiny::shot(stem, beat);
    e.bars = bars;
    return e;
}
} // namespace

// The stem 4 picture: a 4-bar orbit on top of an 8-bar one, both under the playhead: the upper one speaks.
TEST_F(Strip, OnlyTheUpperOfTwoOverlappingBlocksCarriesTheLabel)
{
    tiny::Spec spec;
    spec.seconds = 6.0;
    spec.events = {shotOf(3, 0.0, 1.0), shotOf(3, 2.25, 0.5)}; // 0.5 .. 2.5 s and 1.625 .. 2.625 s at 120 BPM
    strip.setTrack(load(tiny::write(temp.dir, "cut", spec)));
    strip.setPlayheadSeconds(2.0);
    strip.setSpanSeconds(4.0);
    paint(strip);
    const auto below = strip.blockBounds(0), top = strip.blockBounds(1);
    ASSERT_FALSE(below.isEmpty());
    ASSERT_FALSE(top.isEmpty());
    ASSERT_NEAR(below.getY(), top.getY(), 0.01f) << "one row";
    ASSERT_LT(below.getRight(), top.getRight()) << "the lower block ends short of the upper block's end";
    EXPECT_GT(strip.countdownShown(1), 0) << "the upper block's label stays with the playhead";
    EXPECT_EQ(strip.countdownShown(0), 0) << "covered by the block on top";
}

// Two blocks of a row under the playhead: only the one on top speaks, even where the lower one's tag is clear.
TEST_F(Strip, OnlyTheTopBlockAtThePlayheadCarriesNow)
{
    tiny::Spec spec;
    spec.seconds = 8.0;
    spec.events = {shotOf(3, 0.0, 2.0), shotOf(3, 1.5, 0.5)}; // 0.5 .. 4.5 s and 1.25 .. 2.25 s
    strip.setTrack(load(tiny::write(temp.dir, "top", spec)));
    strip.setPlayheadSeconds(1.5);
    strip.setSpanSeconds(6.0);
    paint(strip);
    ASSERT_FALSE(strip.blockBounds(0).isEmpty());
    EXPECT_GT(strip.countdownShown(1), 0);
    EXPECT_EQ(strip.countdownShown(0), 0);
}

// The label stays with the playhead while the event runs under it: the glyph in the stem's colour and the bars
// still to come, from the playhead on, on a dark pill of its own (over the lane's densest peaks it stays
// readable); the chip at the block's start is not drawn then.
TEST_F(Strip, TheLabelTravelsLeftOfThePlayheadWithTheBarsStillToCome)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    strip.setEvents({tiny::shot(1, 0.5)});
    const auto image = paint(strip);
    ASSERT_GT(strip.countdownShown(0), 0);
    const auto block = strip.blockBounds(0);
    const auto playheadX = (float)strip.waveArea().getX() + (float)strip.waveArea().getWidth() * 0.5f;
    ASSERT_LT(block.getX(), playheadX) << "the block began before the playhead";
    const auto y = juce::roundToInt(block.getCentreY());
    const auto inside = brightnessAt(image, juce::roundToInt(playheadX - block.getHeight() * 0.5f), y);
    const auto outside = brightnessAt(image, juce::roundToInt(playheadX + block.getHeight() * 0.5f), y);
    EXPECT_LT(inside + 0.02f, outside) << "the pill is dark where the label stands, left of the playhead";
    const auto glyphArea = juce::Rectangle<int>(juce::roundToInt(playheadX - block.getHeight() * 3.0f), juce::roundToInt(block.getY()),
                                                juce::roundToInt(block.getHeight() * 3.0f), juce::roundToInt(block.getHeight()));
    EXPECT_GT(pixelsNearColour(image, glyphArea, palette::stem(1)), 0) << "the icon in the stem's colour, left of the playhead";
}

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

    strip.clickAt(strip.blockBounds(0).getCentre());
    EXPECT_EQ(selected, 0);
    strip.clickAt({strip.blockBounds(1).getX() + 1.0f, strip.blockBounds(1).getCentreY()});
    EXPECT_EQ(selected, 1);
    EXPECT_EQ(strip.selectedEvent(), 1);
    EXPECT_LT(seeked, 0.0) << "a marker click does not seek";
}

// The blocks stay inside their lanes (no overhang), so the lanes fill the strip below the label strip.
TEST_F(Strip, TheLanesFillTheStripBelowTheLabelStrip)
{
    strip.setTrack(five());
    paint(strip);
    const auto labels = strip.labelArea();
    EXPECT_GT(labels.getHeight(), 0);
    EXPECT_EQ(strip.rowArea(0).getY(), labels.getBottom());
    EXPECT_EQ(strip.rowArea(3).getBottom(), strip.getHeight());
}

// The label strip follows the strip's size, no fixed pixels.
TEST_F(Strip, TheLabelStripScalesWithTheStrip)
{
    strip.setTrack(five());
    strip.setBounds(0, 0, 800, 300);
    const auto small = strip.labelArea().getHeight();
    strip.setBounds(0, 0, 800, 600);
    const auto large = strip.labelArea().getHeight();
    EXPECT_GT(small, 0);
    EXPECT_NEAR(large, 2 * small, 1);
    strip.setMode(StripMode::original);
    EXPECT_EQ(strip.labelArea().getHeight(), 0) << "the original row has no events, so no label strip";
    EXPECT_EQ(strip.rowArea(0).getY(), 0);
}

TEST_F(Strip, TheLabelStripNumbersTheBars)
{
    strip.setTrack(five()); // 120 BPM from 0.5 s: bar 1 at 0.5 s
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    const auto image = paint(strip);
    const auto labels = strip.labelArea().withTrimmedLeft(strip.waveArea().getX());
    EXPECT_GT(uitest::pixelsUnlike(image, labels, palette::background), 20) << "bar numbers";
    EXPECT_FALSE(strip.barLabelsShown().empty());
    EXPECT_EQ(strip.barLabelsShown().front().bar, 1);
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

        strip.clickAt(strip.blockBounds(widthIndex).getCentre());
        EXPECT_EQ(selected, widthIndex) << "stem 2's width (width first: " << widthFirst << ")";
        strip.clickAt(strip.blockBounds(posIndex).getCentre());
        EXPECT_EQ(selected, posIndex) << "stem 3's pos (width first: " << widthFirst << ")";
    }
}

TEST_F(Strip, ClickBehaviourForShotsAndPos)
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

    // a3t order: the pos of stem 2 (index 1 of the list as given) keeps its place; find blocks by index.
    strip.clickAt(strip.blockBounds(0).getCentre());
    EXPECT_EQ(selected, 0) << "the shot in its row";
    strip.clickAt(strip.blockBounds(1).getCentre());
    EXPECT_EQ(selected, 1) << "the pos of the same beat, in the row above";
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
    strip.clickAt(strip.blockBounds(0).getCentre());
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

// Hot cues: a flag in the cue's colour on the label strip and a line through the lanes at its time.
TEST_F(Strip, HotCuesShowAsAColouredFlagAndALineAtTheirTime)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    const auto cueColour = juce::Colour(0xff2040ff);
    const auto plain = paint(strip);
    EXPECT_EQ(pixelsNear(plain, strip.labelArea(), cueColour), 0);

    a3t::Cue cue;
    cue.kind = a3t::Cue::Kind::hot;
    cue.slot = 0;
    cue.time = 1.25;
    cue.colour = "#2040ff";
    strip.setCues({cue});
    const auto image = paint(strip);
    EXPECT_GT(pixelsNear(image, strip.labelArea(), cueColour), 30) << "the flag";
    const auto x = juce::roundToInt(strip.xForSeconds(1.25));
    const auto line = juce::Rectangle<int>(x - 2, strip.rowArea(0).getY(), 5, strip.rowArea(3).getBottom() - strip.rowArea(0).getY());
    int bluish = 0;
    for (int y = line.getY(); y < line.getBottom(); ++y)
        for (int xx = line.getX(); xx < line.getRight(); ++xx)
            if (const auto c = image.getPixelAt(xx, y); c.getBlue() > c.getRed() + 60 && c.getBlue() > c.getGreen() + 30)
                ++bluish;
    EXPECT_GT(bluish, line.getHeight() / 2) << "the line in the cue's colour";
    ASSERT_EQ(strip.cueLinesShown().size(), 1u);
    EXPECT_NEAR(strip.cueLinesShown().front(), strip.xForSeconds(1.25), 0.5f);
}

TEST_F(Strip, ACueOutsideTheViewDrawsNoLineButStaysInTheModel)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    a3t::Cue cue;
    cue.kind = a3t::Cue::Kind::hot;
    cue.slot = 0;
    cue.time = 50.0;
    strip.setCues({cue});
    paint(strip);
    EXPECT_TRUE(strip.cueLinesShown().empty());
    EXPECT_EQ(strip.flagCount(), 1);
}

TEST_F(Strip, SettingCuesReplacesTheTracksCues)
{
    tiny::Spec spec;
    a3t::Cue old;
    old.kind = a3t::Cue::Kind::memory;
    old.time = 0.5;
    spec.cues = {old};
    strip.setTrack(load(tiny::write(temp.dir, "flags", spec)));
    EXPECT_EQ(strip.flagCount(), 1);
    strip.setCues({});
    EXPECT_EQ(strip.flagCount(), 0);
}

// The PLAY page's deck lanes (mockup play-mirrored): a 3D event fills its stem's lane (translucent, the
// waves read through it), a loop is a blue overlay over every stem. The EDIT strip keeps its rows.
TEST_F(Strip, OnTheDeckLanesAnEventFillsItsStemsLane)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    strip.setEvents({event(a3t::EventType::setpos, 1, 1.0)});
    strip.setDeckLanes(true);
    paint(strip);
    const auto block = strip.blockBounds(0);
    const auto row = strip.rowArea(1).toFloat();
    EXPECT_NEAR(block.getY(), row.getY(), 1.5f);
    EXPECT_NEAR(block.getHeight(), row.getHeight(), 1.5f) << "the lane's whole height";
    strip.setDeckLanes(false);
    EXPECT_LE(strip.blockBounds(0).getHeight(), row.getHeight() * eventmarkers::blockHeightShare + 1.0f);
}

TEST_F(Strip, OnTheDeckLanesALoopIsABlueOverlayOverEveryStem)
{
    tiny::Spec spec;
    a3t::Loop loop;
    loop.slot = 0;
    loop.in = 0.5;
    loop.out = 1.5;
    spec.loops = {loop};
    strip.setTrack(load(tiny::write(temp.dir, "looped", spec)));
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    EXPECT_TRUE(strip.loopAreas().empty()) << "the EDIT strip: none";
    strip.setDeckLanes(true);
    const auto image = paint(strip);
    const auto areas = strip.loopAreas();
    ASSERT_EQ(areas.size(), 1u);
    const auto area = areas[0];
    EXPECT_NEAR(area.getX(), strip.xForSeconds(0.5), 1.0f);
    EXPECT_NEAR(area.getRight(), strip.xForSeconds(1.5), 1.0f);
    EXPECT_NEAR(area.getY(), (float)strip.rowArea(0).getY(), 1.0f);
    EXPECT_NEAR(area.getBottom(), (float)strip.rowArea(strip.rowCount() - 1).getBottom(), 1.0f) << "over every stem";
    const auto inside = image.getPixelAt(juce::roundToInt(area.getX() + 3.0f), strip.rowArea(0).getY() + 2);
    const auto outside = image.getPixelAt(juce::roundToInt(area.getX() - 30.0f), strip.rowArea(0).getY() + 2);
    EXPECT_GT(inside.getBlue(), outside.getBlue() + 10) << "blue over the lane";
}

// A chip is the icon alone: no event name, no length (the pinned label adds the counter).
TEST_F(Strip, AChipIsTheIconAloneWithoutTheEventName)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(0.3);
    strip.setSpanSeconds(4.0);
    strip.setEvents(longPosOnStem0());
    const auto image = paint(strip);
    const auto block = strip.blockBounds(0).toNearestInt();
    const auto beyondIcon = block.withTrimmedLeft(juce::roundToInt(block.getHeight() * 2.0f)).reduced(0, 2);
    EXPECT_EQ(chipPixels(image, beyondIcon), 0) << "nothing spelled out after the icon";
}

// Loops (slice 4): the window's loops, each a filled band along the top of the lanes between two edges, in its
// pad's colour; the running one also veils the lanes between its edges. Not the 3D event bar's look: a loop that
// does not run leaves the lanes' middle as it is.
TEST_F(Strip, ALoopIsABandWithEdgesAndOnlyTheRunningOneVeilsTheLanes)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    strip.setDeckLanes(true);
    const auto red = juce::Colour(0xffe0609c);
    strip.setLoops({{0.4, 0.9, red, false}, {1.2, 1.8, red, true}});
    const auto image = paint(strip);
    const auto areas = strip.loopAreas();
    ASSERT_EQ(areas.size(), 2u);
    const auto lanes = strip.rowArea(0).getUnion(strip.rowArea(strip.rowCount() - 1));
    for (const auto& area : areas)
    {
        const auto band = loopband::bandOf(area).toNearestInt();
        EXPECT_LT(band.getHeight(), lanes.getHeight() / 4) << "a band, not a box";
        const auto inBand = image.getPixelAt(band.getCentreX(), band.getCentreY());
        EXPECT_GT(inBand.getRed(), inBand.getGreen() + 40) << "the pad's colour";
        const auto edge = image.getPixelAt(juce::roundToInt(area.getX()), lanes.getCentreY());
        EXPECT_GT(edge.getRed(), edge.getGreen() + 40) << "an edge down through the lanes";
    }
    // The lanes' middle in the idle loop against the same lane outside any loop.
    const auto y = strip.rowArea(strip.rowCount() - 1).getBottom() - 2;
    const auto idleMiddle = image.getPixelAt(juce::roundToInt(areas[0].getCentreX()), y);
    const auto outside = image.getPixelAt(juce::roundToInt(strip.xForSeconds(1.05)), y);
    EXPECT_EQ(idleMiddle, outside) << "no veil on a loop that does not run";
    const auto runningMiddle = image.getPixelAt(juce::roundToInt(areas[1].getCentreX()), y);
    EXPECT_NE(runningMiddle, outside) << "the running loop veils its lanes";
}

// The deck lanes' event look (2026-12-13): the length mark's bottom corners are square, the chip's icon sits in the
// lower third exactly in the block's bottom-left corner; the playhead takes it along at the first contact, so it
// stays at the playhead's left (a following event cannot cover it), with bar.beat beside it counting the event down.
TEST_F(Strip, TheLaneBlockHasSquareBottomCornersAndItsIconInTheLowerThird)
{
    strip.setDeckLanes(true);
    strip.setTrack(five());
    strip.setPlayheadSeconds(0.3);
    strip.setSpanSeconds(4.0);
    strip.setEvents(longPosOnStem0());
    const auto image = paint(strip);
    const auto block = strip.blockBounds(0);
    const auto chip = strip.laneChipBounds(0);
    ASSERT_FALSE(chip.isEmpty());
    EXPECT_NEAR(chip.getX(), block.getX(), 0.6f) << "in the corner";
    EXPECT_NEAR(chip.getBottom(), block.getBottom(), 0.6f);
    EXPECT_LE(chip.getHeight(), block.getHeight() / 3.0f + 0.6f) << "the lower third only";
    const auto corner = juce::Point<int>(juce::roundToInt(block.getX()) + 1, juce::roundToInt(block.getBottom()) - 2);
    EXPECT_GT(uitest::pixelsUnlike(image, juce::Rectangle<int>(corner.x, corner.y, 1, 1), palette::background), 0)
        << "the bottom-left corner is filled, not cut away by a round corner";
}

TEST_F(Strip, ThePlayheadTakesTheLaneIconAlongAtFirstContact)
{
    strip.setDeckLanes(true);
    strip.setTrack(five());
    strip.setSpanSeconds(4.0);
    strip.setEvents(longPosOnStem0());
    strip.setPlayheadSeconds(0.3);
    paint(strip);
    const auto block = strip.blockBounds(0);
    EXPECT_NEAR(strip.laneChipBounds(0).getX(), block.getX(), 0.6f) << "before contact: at the corner";
    EXPECT_TRUE(strip.countdownTextShown(0).isEmpty());
    strip.setPlayheadSeconds(1.2);
    const auto picture = paint(strip);
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isNotEmpty())
    {
        juce::PNGImageFormat png;
        juce::FileOutputStream out(juce::File(folder).getChildFile("strip-lane-look.png"));
        if (out.openedOk())
            png.writeImageToStream(picture, out);
    }
    const auto playheadX = strip.xForSeconds(1.2);
    const auto taken = strip.laneChipBounds(0);
    const auto countdown = strip.countdownBounds(0);
    EXPECT_NEAR(countdown.getRight(), playheadX, 0.6f) << "the label ends at the playhead, to its left: a following event cannot cover it";
    EXPECT_GE(taken.getX(), strip.blockBounds(0).getX() - 0.6f) << "never left of its block";
    EXPECT_NEAR(taken.getBottom(), strip.blockBounds(0).getBottom(), 0.6f);
    EXPECT_FALSE(strip.countdownTextShown(0).isEmpty()) << "bar.beat beside it";
    EXPECT_GT(countdown.getX(), taken.getX()) << "to the icon's right";
    // First contact: the playhead just past the block's start; the label has not run away from the corner.
    strip.setPlayheadSeconds(0.52);
    paint(strip);
    EXPECT_NEAR(strip.laneChipBounds(0).getX(), strip.blockBounds(0).getX(), 0.6f) << "still in the corner";
    EXPECT_GT(strip.countdownBounds(0).getRight(), strip.xForSeconds(0.52)) << "it reaches over the playhead until there is room";
}

// Short events carry their icon too (2026-12-13): a tick and a block narrower than its icon still show it in the
// lane look, reaching out to the right of the block.
TEST_F(Strip, ShortEventsKeepTheirLaneIcon)
{
    strip.setDeckLanes(true);
    strip.setTrack(five());
    strip.setPlayheadSeconds(0.8);
    strip.setSpanSeconds(4.0);
    strip.setEvents({event(a3t::EventType::resetpos, 0, 1.0), tiny::shot(1, 2.0)});
    const auto image = paint(strip);
    for (int i = 0; i < 2; ++i)
    {
        const auto block = strip.blockBounds(i);
        ASSERT_FALSE(block.isEmpty()) << i;
        EXPECT_TRUE(strip.chipShown(i)) << "event " << i << " has its icon";
        const auto icon = strip.laneChipBounds(i);
        EXPECT_NEAR(icon.getX(), block.getX(), 0.6f) << i;
        EXPECT_NEAR(icon.getBottom(), block.getBottom(), 0.6f) << i;
        EXPECT_GT(pixelsNearColour(image, icon.toNearestInt(), palette::stem(i == 0 ? 0 : 1)), 0) << "drawn, " << i;
    }
}

// On the label strip, a hot cue is the same flag as on the overview (CueFlag.h): its colour, its letter in ink.
TEST_F(Strip, AHotCuesFlagCarriesItsLetter)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    a3t::Cue cue;
    cue.kind = a3t::Cue::Kind::hot;
    cue.slot = 1;
    cue.time = 1.25;
    cue.name = "DROP";
    strip.setCues({cue});
    const auto image = paint(strip);
    const auto flags = strip.cueFlagsShown();
    ASSERT_EQ(flags.size(), 1u);
    EXPECT_TRUE(strip.labelArea().toFloat().contains(flags[0].getCentre()));
    EXPECT_NEAR(flags[0].getX(), strip.xForSeconds(1.25), 0.5f);
    const auto box = flags[0].toNearestInt();
    EXPECT_GT(pixelsNear(image, box, juce::Colour(0xffff2d2d)), box.getWidth() * box.getHeight() / 4) << "DROP is red";
    EXPECT_GT(pixelsNear(image, box, palette::background), 5) << "its letter in ink";
}

// What the lanes show of the track, for the frame in the deck's overview.
TEST_F(Strip, ShownSecondsAreTheViewsEdges)
{
    strip.setBounds(0, 0, 800, 300);
    strip.setTrack(five());
    strip.setSpanSeconds(4.0);
    strip.setPlayheadSeconds(1.5);
    const auto shown = strip.shownSeconds();
    EXPECT_NEAR(shown.getStart(), -0.5, 0.02) << "before the track: nothing of it there";
    EXPECT_NEAR(shown.getEnd(), 3.5, 0.02);
    strip.scrollBy(0.25);
    EXPECT_NEAR(strip.shownSeconds().getStart(), -0.25, 0.02) << "a scrolled view, not the playhead's";
    EXPECT_NEAR(strip.shownSeconds().getLength(), 4.0, 0.02);
}
