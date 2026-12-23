// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckOverview.h"
#include "ui/LoopBand.h"
#include "ui/Palette.h"
#include "TinyA3mkv.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

namespace
{
struct Overview : ::testing::Test
{
    tiny::TempDir temp;
    DeckOverview overview;

    Overview() { overview.setSize(600, 60); }

    std::shared_ptr<const LoadedTrack> track(bool waveform = true, bool flat = false)
    {
        tiny::Spec spec;
        spec.flatWaveform = flat;
        spec.seconds = 8.0;
        spec.waveform = waveform;
        const auto loaded = loadTrack(tiny::write(temp.dir, waveform ? "wave" : "bare", spec));
        EXPECT_NE(loaded.track, nullptr) << loaded.error;
        return loaded.track;
    }

    juce::Image picture() { return overview.createComponentSnapshot(overview.getLocalBounds(), false, 1.0f); }

    static int near(const juce::Image& image, juce::Rectangle<int> area, juce::Colour colour)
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
};
} // namespace

TEST_F(Overview, TheWholeTrackSpansTheWidth)
{
    overview.setTrack(track());
    EXPECT_NEAR(overview.lengthSeconds(), 8.0, 0.01);
    EXPECT_FLOAT_EQ(overview.xForSeconds(0.0), 0.0f);
    EXPECT_NEAR(overview.xForSeconds(4.0), 300.0f, 0.5f);
    EXPECT_NEAR(overview.xForSeconds(8.0), 600.0f, 0.5f);
    EXPECT_NEAR(overview.secondsAtX(150.0f), 2.0, 0.01);
    EXPECT_NEAR(overview.secondsAtX(-20.0f), 0.0, 1e-9) << "outside the strip: held inside the track";
    EXPECT_NEAR(overview.secondsAtX(900.0f), 8.0, 0.01);
}

TEST_F(Overview, AClickSeeksToThatPointOfTheTrack)
{
    overview.setTrack(track());
    std::vector<double> seeks;
    overview.onSeek = [&](double seconds) { seeks.push_back(seconds); };
    overview.clickAt({450.0f, 30.0f});
    ASSERT_EQ(seeks.size(), 1u);
    EXPECT_NEAR(seeks[0], 6.0, 0.02);
}

TEST_F(Overview, WithoutATrackAClickDoesNothing)
{
    std::vector<double> seeks;
    overview.onSeek = [&](double seconds) { seeks.push_back(seconds); };
    overview.clickAt({450.0f, 30.0f});
    EXPECT_TRUE(seeks.empty());
    EXPECT_NEAR(overview.xForSeconds(3.0), 0.0f, 1e-6f);
}

TEST_F(Overview, DrawsThePeaksAndThePlayheadOnTheirOwnColours)
{
    overview.setTrack(track());
    overview.setPlayheadSeconds(4.0);
    const auto image = picture();
    EXPECT_GT(uitest::pixelsUnlike(image, overview.getLocalBounds(), palette::panel), 100) << "the track's wave";
    EXPECT_GT(near(image, {298, 0, 5, 60}, palette::playhead), 20) << "the playhead line at the middle";
}

TEST_F(Overview, SilenceStillDrawsTheZeroLine)
{
    overview.setTrack(track(true, true));
    const auto image = picture();
    const auto line = near(image, {0, 28, 600, 4}, palette::original);
    EXPECT_GT(line, 500) << "a silent track is a line along the middle, not a gap";
    EXPECT_LT(line, 4 * 600 / 2) << "and only a line";
}

TEST_F(Overview, TheDoneHalfIsDimmerThanTheToCome)
{
    overview.setTrack(track());
    overview.setPlayheadSeconds(4.0);
    const auto image = picture();
    const auto lit = [&](juce::Rectangle<int> area) { return near(image, area, palette::original); };
    EXPECT_GT(lit({302, 0, 290, 60}), lit({5, 0, 290, 60})) << "ahead of the playhead the wave is at full colour";
}

TEST_F(Overview, ACueShowsAsATickInItsColour)
{
    overview.setTrack(track());
    a3t::Cue cue;
    cue.kind = a3t::Cue::Kind::hot;
    cue.slot = 0;
    cue.time = 2.0;
    cue.colour = "#ff0000";
    overview.setCues({cue});
    ASSERT_EQ(overview.cueTicks().size(), 1u);
    EXPECT_NEAR(overview.cueTicks()[0], 150.0f, 0.5f);
    EXPECT_GT(near(picture(), {146, 0, 9, 20}, juce::Colour(0xffff0000)), 3);
}

TEST_F(Overview, ATrackWithoutAWaveformSaysSoAndStillSeeks)
{
    overview.setTrack(track(false));
    const auto image = picture();
    EXPECT_EQ(overview.notice(), "no waveform");
    std::vector<double> seeks;
    overview.onSeek = [&](double seconds) { seeks.push_back(seconds); };
    overview.clickAt({300.0f, 30.0f});
    EXPECT_EQ(seeks.size(), 1u);
}

// A real set stores no peaks for track 0 (the original) in its waveform: the overview must not be
// empty then; it takes the stems' envelope.
TEST_F(Overview, ASetWhoseOriginalHasNoStoredPeaksShowsTheStemsEnvelope)
{
    auto copy = std::make_shared<LoadedTrack>(*track());
    ASSERT_TRUE(copy->waveform.has_value());
    const auto columns = (size_t)copy->waveform->columns();
    std::fill(copy->waveform->peaks.begin(), copy->waveform->peaks.begin() + (long)(columns * 2), (std::int8_t)0);
    overview.setTrack(copy);
    overview.setPlayheadSeconds(0.0);
    EXPECT_GT(uitest::pixelsUnlike(picture(), overview.getLocalBounds(), palette::panel), 100);
}

// Loops (slice 4): a band along the overview's bottom between the loop's edges, in its colour.
TEST_F(Overview, ALoopIsABandBetweenItsEdges)
{
    overview.setTrack(track());
    const auto blue = juce::Colour(0xff4da3ff);
    overview.setLoops({{2.0, 4.0, blue, true}});
    const auto areas = overview.loopAreas();
    ASSERT_EQ(areas.size(), 1u);
    EXPECT_NEAR(areas[0].getX(), overview.xForSeconds(2.0), 1.0f);
    EXPECT_NEAR(areas[0].getRight(), overview.xForSeconds(4.0), 1.0f);
    const auto image = picture();
    const auto band = loopband::bandOf(areas[0]).toNearestInt();
    EXPECT_GT(near(image, band, blue), band.getWidth() * band.getHeight() / 2) << "the band in its colour";
    const auto beside = band.withX(juce::roundToInt(overview.xForSeconds(6.0)));
    EXPECT_EQ(near(image, beside, blue), 0) << "none outside the loop";
}

// The whole track's cue marker (CueFlag.h): a flag in the cue's colour with its pad letter, not a tick alone.
TEST_F(Overview, ACueShowsAsAFlagWithItsLetter)
{
    overview.setTrack(track());
    a3t::Cue cue;
    cue.kind = a3t::Cue::Kind::hot;
    cue.slot = 3;
    cue.time = 2.0;
    cue.colour = "#ff2d2d";
    overview.setCues({cue});
    const auto flags = overview.cueFlags();
    ASSERT_EQ(flags.size(), 1u);
    const auto box = flags[0].toNearestInt();
    EXPECT_NEAR(flags[0].getX(), 150.0f, 0.5f);
    EXPECT_EQ(flags[0].getY(), 0.0f) << "at the top of the strip";
    EXPECT_GE(flags[0].getHeight(), 60.0f * 0.35f) << "a share of the strip's height";
    const auto image = picture();
    EXPECT_GT(near(image, box, juce::Colour(0xffff2d2d)), box.getWidth() * box.getHeight() / 3) << "the flag's colour";
    EXPECT_GT(near(image, box, palette::background), 5) << "the letter D in dark ink";
}

TEST_F(Overview, TwoCuesCloseTogetherKeepBothLetters)
{
    overview.setTrack(track());
    a3t::Cue a;
    a.kind = a3t::Cue::Kind::hot;
    a.slot = 0;
    a.time = 2.0;
    a3t::Cue b = a;
    b.slot = 1;
    b.time = 2.05;
    overview.setCues({a, b});
    const auto flags = overview.cueFlags();
    ASSERT_EQ(flags.size(), 2u);
    EXPECT_FALSE(flags[0].intersects(flags[1]) && flags[0].getIntersection(flags[1]).getWidth() > 0.01f
                 && flags[0].getIntersection(flags[1]).getHeight() > 0.01f);
}

// The end warning's edge: two phases, two pictures, and only the edge differs.
TEST_F(Overview, TheEdgeBlinksByThePhaseGiven)
{
    overview.setTrack(track());
    overview.setPlayheadSeconds(4.0);
    const auto without = picture();
    overview.setEndEdge(true);
    const auto lit = picture();
    overview.setEndEdge(false);
    const auto dark = picture();
    const auto inside = overview.getLocalBounds().reduced(6);
    int onTheEdge = 0;
    for (int y = 0; y < overview.getHeight(); ++y)
        for (int x = 0; x < overview.getWidth(); ++x)
        {
            ASSERT_EQ(dark.getPixelAt(x, y), without.getPixelAt(x, y));
            if (lit.getPixelAt(x, y) == without.getPixelAt(x, y))
                continue;
            ASSERT_FALSE(inside.contains(x, y)) << x << "," << y;
            ++onTheEdge;
        }
    EXPECT_GT(onTheEdge, 2 * 600);
    for (const auto at : {juce::Point<int>(0, 0), juce::Point<int>(599, 59), juce::Point<int>(0, 30), juce::Point<int>(300, 59)})
        EXPECT_EQ(lit.getPixelAt(at.x, at.y), palette::endWarning) << at.toString();
}
