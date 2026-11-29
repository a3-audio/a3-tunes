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

TEST_F(Strip, ASelectedEventHasTheHighlightColour)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    strip.setSelectedEvent(0);
    const auto image = paint(strip);

    const auto x = juce::roundToInt(strip.xForSeconds(1.5));
    const auto row = waveOf(1);
    ASSERT_TRUE(strip.waveArea().contains(x, row.getCentreY()));
    EXPECT_GT(pixelsNear(image, juce::Rectangle<int>(x - 1, row.getY(), 3, row.getHeight()), palette::selected), 10);
    // Not in the other rows.
    EXPECT_EQ(pixelsNear(image, waveOf(0), palette::selected), 0);
}

TEST_F(Strip, WithoutWaveformTheRowsSaySo)
{
    strip.setTrack(five(false));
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

TEST_F(Strip, ASelectedPathShowsItsSpan)
{
    strip.setTrack(five());
    strip.setPlayheadSeconds(1.0);
    strip.setSpanSeconds(4.0);
    a3t::Event pos;
    pos.type = a3t::EventType::setpos;
    pos.stem = 1;
    pos.beat = 1.0;                  // 1.0 s
    pos.path = {{2.0, 40.0, 0.0}};   // until 2.0 s
    strip.setEvents({pos});
    const auto plain = paint(strip);
    strip.setSelectedEvent(0);
    const auto selected = paint(strip);

    const auto row = waveOf(1);
    const auto from = juce::roundToInt(strip.xForSeconds(1.0)) + 4, to = juce::roundToInt(strip.xForSeconds(2.0));
    int changed = 0;
    for (int x = from; x < to; ++x)
        changed += plain.getPixelAt(x, row.getCentreY()) != selected.getPixelAt(x, row.getCentreY()) ? 1 : 0;
    EXPECT_GT(changed, (to - from) / 2) << "the span from the event to its last path point is marked";
    EXPECT_EQ(pixelsNear(selected, waveOf(2), palette::selected), 0);
}
