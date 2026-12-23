// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeskLook.h"
#include "ui/DeskMeter.h"
#include "ui/Palette.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

#include <cmath>
#include <set>

// The a3-desk's meter and fader as Tunes draws them (mockup play-mirrored): pixels, not promises.
namespace
{
int distance(juce::Colour a, juce::Colour b)
{
    return std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen()) + std::abs(a.getBlue() - b.getBlue());
}

juce::Image canvas(int w, int h, std::function<void(juce::Graphics&)> draw)
{
    juce::Image image(juce::Image::ARGB, w, h, true);
    juce::Graphics g(image);
    g.fillAll(juce::Colours::black);
    draw(g);
    return image;
}
} // namespace

TEST(DeskMeter, TheZonesRunGreenYellowOrangeRedBottomUp)
{
    constexpr int n = 50;
    EXPECT_EQ(deskdraw::zoneOf(0, n), deskdraw::Zone::green);
    EXPECT_EQ(deskdraw::zoneOf(28, n), deskdraw::Zone::green);
    EXPECT_EQ(deskdraw::zoneOf(30, n), deskdraw::Zone::yellow);
    EXPECT_EQ(deskdraw::zoneOf(40, n), deskdraw::Zone::orange);
    EXPECT_EQ(deskdraw::zoneOf(49, n), deskdraw::Zone::red);
    for (int i = 1; i < n; ++i)
        EXPECT_GE((int)deskdraw::zoneOf(i, n), (int)deskdraw::zoneOf(i - 1, n)) << "never back down, " << i;
}

// Fifty segments over 60 dB: each limit stands between two segments.
TEST(DeskMeter, TheZonesBeginAtTheirLimits)
{
    constexpr int n = 50;
    const auto first = [](deskdraw::Zone zone, const deskdraw::ZoneLimits& limits) {
        for (int i = 0; i < n; ++i)
            if (deskdraw::zoneOf(i, n, limits) == zone)
                return i;
        return -1;
    };
    using deskdraw::Zone;
    EXPECT_EQ(first(Zone::yellow, deskdraw::roundLimits), 30) << "-24 dB";
    EXPECT_EQ(first(Zone::orange, deskdraw::roundLimits), 40) << "-12 dB";
    EXPECT_EQ(first(Zone::red, deskdraw::roundLimits), 45) << "-6 dB";
    EXPECT_EQ(first(Zone::yellow, deskdraw::deskLimits), 29) << "-25.2 dB";
    EXPECT_EQ(first(Zone::orange, deskdraw::deskLimits), 37) << "-15.6 dB";
    EXPECT_EQ(first(Zone::red, deskdraw::deskLimits), 44) << "-7.2 dB";
}

// The header's short meters have the same limits.
TEST(DeskMeter, TenSegmentsHaveTheSameLimits)
{
    using deskdraw::Zone;
    const Zone expected[] = {Zone::green, Zone::green,  Zone::green,  Zone::green,  Zone::green,
                             Zone::green, Zone::yellow, Zone::yellow, Zone::orange, Zone::red};
    for (int i = 0; i < 10; ++i)
        EXPECT_EQ(deskdraw::zoneOf(i, 10, deskdraw::roundLimits), expected[i]) << i;
}

// A segment is one to four pixels high: between pixels it would lose its colour. The dark between two is always the
// same, so the bar has no pattern; the segments differ by one pixel at most.
TEST(DeskMeter, SegmentsStandOnWholePixels)
{
    for (const auto& [height, segments] : {std::pair{31.0f, 10}, {33.0f, 10}, {180.0f, 50}, {250.0f, 50}, {290.0f, 50}})
    {
        std::set<float> lights, darks;
        for (int i = 0; i < segments; ++i)
        {
            const auto area = deskdraw::segmentArea({4.0f, 7.0f, 11.0f, height}, segments, i);
            EXPECT_EQ(area.getY(), std::round(area.getY())) << height;
            EXPECT_EQ(area.getHeight(), std::round(area.getHeight())) << height;
            lights.insert(area.getHeight());
            if (i > 0)
                darks.insert(deskdraw::segmentArea({4.0f, 7.0f, 11.0f, height}, segments, i - 1).getY() - area.getBottom());
        }
        EXPECT_EQ(darks.size(), 1u) << height;
        EXPECT_GE(*darks.begin(), 1.0f) << height;
        EXPECT_GE(*lights.begin(), 1.0f) << height;
        EXPECT_LE(*lights.rbegin() - *lights.begin(), 1.0f) << height;
    }
}

TEST(DeskMeter, TheNumbersStandWhereTheirLevelLights)
{
    const juce::Rectangle<float> well(0.0f, 20.0f, 10.0f, 300.0f);
    for (const int db : {0, 6, 12, 18, 24, 36, 48})
    {
        const auto level = std::pow(10.0f, -(float)db / 20.0f);
        const auto top = deskdraw::segmentArea(well, 50, deskdraw::segmentsLit(level * 0.999f, 50) - 1).getY();
        EXPECT_NEAR(deskdraw::yOfDb(well, -(float)db), top, 300.0f / 50.0f) << db << " dB";
    }
    EXPECT_GT(deskdraw::yOfDb(well, -60.0f), well.getBottom() - 10.0f);
    EXPECT_GE(deskdraw::yOfDb(well, 0.0f), well.getY());
}

TEST(DeskMeter, AShortScaleHasFewerNumbers)
{
    EXPECT_EQ(deskdraw::dbMarks(208.0f, 9.0f), (std::vector<int>{0, 6, 12, 18, 24, 36, 48, 60}));
    EXPECT_EQ(deskdraw::dbMarks(80.0f, 9.0f), (std::vector<int>{0, 12, 24, 36, 48, 60}));
    for (const float height : {40.0f, 60.0f, 100.0f, 160.0f, 300.0f})
    {
        const auto marks = deskdraw::dbMarks(height, 9.0f);
        ASSERT_GE(marks.size(), 2u) << height;
        EXPECT_EQ(marks.front(), 0);
        EXPECT_EQ(marks.back(), 60);
        for (size_t i = 1; i < marks.size(); ++i)
            EXPECT_GE((float)(marks[i] - marks[i - 1]) * height / 60.0f, 9.0f) << height << ": " << marks[i];
    }
}

TEST(DeskMeter, ALevelLightsSegmentsOnTheDecibelScale)
{
    EXPECT_EQ(deskdraw::segmentsLit(0.0f, 40), 0);
    EXPECT_EQ(deskdraw::segmentsLit(1.0f, 40), 40) << "0 dBFS: all";
    EXPECT_EQ(deskdraw::segmentsLit(4.0f, 40), 40);
    EXPECT_EQ(deskdraw::segmentsLit(std::pow(10.0f, -30.0f / 20.0f), 40), 20) << "half the dB scale";
    EXPECT_EQ(deskdraw::segmentsLit(std::pow(10.0f, -59.0f / 20.0f), 40), 1) << "above the floor: one";
}

// Lit segments in their zone's colour, unlit ones a dark trace of it; the held peak above the lit ones.
TEST(DeskMeter, PaintsLitSegmentsInTheirColourAndTheRestAsATrace)
{
    constexpr int n = 20;
    const juce::Rectangle<float> well(10.0f, 10.0f, 30.0f, 200.0f);
    const auto image = canvas(50, 220, [&](juce::Graphics& g) { deskdraw::paintBar(g, well, n, 8, 12); });
    const auto colourAt = [&](int index) {
        return image.getPixelAt(juce::roundToInt(deskdraw::segmentArea(well, n, index).getCentreX()),
                                juce::roundToInt(deskdraw::segmentArea(well, n, index).getCentreY()));
    };
    EXPECT_LT(distance(colourAt(0), deskdraw::colourOf(deskdraw::Zone::green)), 10);
    EXPECT_LT(distance(colourAt(7), deskdraw::colourOf(deskdraw::Zone::green)), 10);
    EXPECT_GT(distance(colourAt(9), deskdraw::colourOf(deskdraw::Zone::green)), 200) << "unlit: a trace";
    EXPECT_LT(colourAt(9).getBrightness(), 0.3f);
    const auto held = deskdraw::segmentArea(well, n, 11);
    const auto heldColour = image.getPixelAt(juce::roundToInt(held.getCentreX()), juce::roundToInt(held.getY()));
    EXPECT_LT(distance(heldColour, deskdraw::colourOf(deskdraw::zoneOf(11, n))), 10) << "the held line";
    EXPECT_LT(deskdraw::segmentArea(well, n, 1).getBottom(), deskdraw::segmentArea(well, n, 0).getY() + 0.01f)
        << "bottom up, a dark gap between";
}

namespace
{
constexpr int capW = 28, capH = 40;

juce::Image capPicture(keyface::State state, juce::Colour deck = palette::deckB)
{
    return canvas(capW, capH, [&](juce::Graphics& g) {
        deskdraw::paintFaderCap(g, juce::Rectangle<int>(capW, capH).toFloat(), deck, state);
    });
}
} // namespace

// The maintainer's picture: band, groove, line, band, a groove that falls into shadow, in a black seat.
TEST(DeskMeter, TheCapIsBrushedMetalWithTheDecksLine)
{
    const auto image = capPicture(keyface::State::idle);
    const auto at = [&](int y) { return image.getPixelAt(capW / 2, y); };
    EXPECT_LT(distance(at(capH / 2), palette::deckB), 10) << "the line across the middle";
    EXPECT_LT(distance(at(capH / 2 - 1), palette::deckB), 10) << "two whole pixels of it";
    EXPECT_LT(at(capH / 2 - 2).getBrightness(), 0.2f) << "dark round the line";
    EXPECT_LT(at(capH / 2 + 1).getBrightness(), 0.2f);
    EXPECT_LT(image.getPixelAt(0, capH / 2).getBrightness(), 0.1f) << "the seat";
    const auto band = at(6).getBrightness(), groove = at(11).getBrightness(), lower = at(26).getBrightness(), foot = at(37).getBrightness();
    EXPECT_GT(band, 0.55f);
    EXPECT_LT(groove, band - 0.15f) << "the upper groove";
    EXPECT_GT(lower, groove + 0.15f) << "the lower band";
    EXPECT_LT(foot, lower - 0.2f) << "the lower groove in shadow";
}

TEST(DeskMeter, TheCapAnswersTheMouseAndTheHand)
{
    using keyface::State;
    const auto band = [](State s) { return capPicture(s).getPixelAt(capW / 2, 6).getBrightness(); };
    EXPECT_GT(band(State::hover), band(State::idle) + 0.03f);
    EXPECT_GT(band(State::pressed), band(State::hover) + 0.03f);
    EXPECT_LT(band(State::disabled), band(State::idle) - 0.2f);
    EXPECT_GT(distance(capPicture(State::disabled).getPixelAt(capW / 2, capH / 2), palette::deckB), 80)
        << "a disabled cap names no deck";
}

// Ticks on one side only, away from the meter; long ones at both ends and in the middle.
TEST(DeskMeter, TheSlotIsDarkWithTicksAwayFromTheMeter)
{
    for (const bool meterLeft : {true, false})
    {
        const auto tile = volumeTile({0.0f, 0.0f, 80.0f, 224.0f}, meterLeft);
        const auto image = canvas(80, 224, [&](juce::Graphics& g) {
            g.fillAll(palette::panel);
            deskdraw::paintFaderSlot(g, tile);
        });
        EXPECT_LT(image.getPixelAt((int)tile.slot.getCentreX(), 100).getBrightness(), 0.05f) << "the slot";
        const auto ticksAt = [&](float x) {
            int n = 0;
            for (int y = 0; y < image.getHeight(); ++y)
                n += image.getPixelAt((int)x, y).getBrightness() > 0.25f ? 1 : 0;
            return n;
        };
        const auto nearSlot = meterLeft ? tile.ticks.getX() + 1.0f : tile.ticks.getRight() - 2.0f;
        const auto farEnd = meterLeft ? tile.ticks.getRight() - 2.0f : tile.ticks.getX() + 1.0f;
        EXPECT_EQ(ticksAt(nearSlot), 11) << meterLeft;
        EXPECT_EQ(ticksAt(farEnd), 3) << "the long ones, " << meterLeft;
        EXPECT_EQ(ticksAt(tile.numbers.getCentreX()), 0) << "none on the meter's side";
    }
}

TEST(DeskMeter, NumbersAreWrittenBesideTheMeterOnly)
{
    for (const bool meterLeft : {true, false})
    {
        const auto tile = volumeTile({0.0f, 0.0f, 80.0f, 224.0f}, meterLeft);
        const auto image = canvas(80, 236, [&](juce::Graphics& g) {
            g.fillAll(palette::panel);
            deskdraw::paintNumbers(g, tile);
        });
        const auto column = tile.numbers.getSmallestIntegerContainer();
        EXPECT_GT(uitest::pixelsUnlike(image, column, palette::panel), 60) << "written";
        EXPECT_EQ(uitest::pixelsUnlike(image, tile.cap.getSmallestIntegerContainer().withHeight(236), palette::panel), 0)
            << "none under the cap";
        EXPECT_EQ(uitest::pixelsUnlike(image, tile.meter.toNearestInt(), palette::panel), 0) << "none on the meter";
        EXPECT_GT(uitest::pixelsUnlike(image, tile.numberTicks.getSmallestIntegerContainer(), palette::panel), 8 * 2) << "a line at each";
    }
}

TEST(DeskMeter, TheClipLampIsDarkRedAndLightsUp)
{
    const auto lamp = [](bool lit) {
        return canvas(12, 6, [lit](juce::Graphics& g) { deskdraw::paintClipLamp(g, {0.0f, 0.0f, 12.0f, 6.0f}, lit); }).getPixelAt(6, 3);
    };
    EXPECT_EQ(lamp(true), palette::clipLit);
    EXPECT_EQ(lamp(false), palette::clipDark);
}
