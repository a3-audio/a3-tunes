// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeskLook.h"
#include "ui/Palette.h"

#include <gtest/gtest.h>

// The desk's knob is StemDeck's knob (its DJLookAndFeel::drawRotarySlider): a rounded ring with a full track
// and the value arc, a raised body lighter at the top, and a neutral pointer on it. Pixels, not promises.
namespace
{
struct Knob
{
    desk::KnobLook look;
    juce::Slider slider{juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox};

    Knob(int side, double value)
    {
        slider.setLookAndFeel(&look);
        slider.setRotaryParameters(juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
        slider.setRange(0.0, 1.0);
        slider.setValue(value, juce::dontSendNotification);
        slider.setColour(juce::Slider::rotarySliderFillColourId, palette::selected);
        slider.setColour(juce::Slider::rotarySliderOutlineColourId, palette::outline);
        slider.setColour(juce::Slider::thumbColourId, palette::text);
        slider.setBounds(0, 0, side, side);
    }
    ~Knob() { slider.setLookAndFeel(nullptr); }

    juce::Image picture()
    {
        juce::Image image(juce::Image::ARGB, slider.getWidth(), slider.getHeight(), true);
        juce::Graphics g(image);
        g.fillAll(palette::background);
        slider.paintEntireComponent(g, true);
        return image;
    }
};

int distance(juce::Colour a, juce::Colour b)
{
    return std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen()) + std::abs(a.getBlue() - b.getBlue());
}

int differing(const juce::Image& image)
{
    int n = 0;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
            n += distance(image.getPixelAt(x, y), palette::background) > 12 ? 1 : 0;
    return n;
}
} // namespace

TEST(DeskKnob, DrawsAtTheSmallestAndAtALargeSize)
{
    for (const int side : {25, 40, 120})
    {
        Knob knob(side, 0.5);
        const auto image = knob.picture();
        EXPECT_GT(differing(image), side * side / 4) << side << " px: ring, body and pointer, not a dot";
    }
}

TEST(DeskKnob, TheBodyIsLighterAtTheTop)
{
    Knob knob(120, 0.5);
    const auto image = knob.picture();
    // Off the pointer (straight up) and clear of the ring: the body's upper and lower third.
    const auto top = image.getPixelAt(50, 42).getBrightness();
    const auto bottom = image.getPixelAt(50, 78).getBrightness();
    EXPECT_GT(top, bottom + 0.03f);
}

TEST(DeskKnob, ThePointerIsTheNeutralThumbColourNotTheArcsColour)
{
    Knob knob(120, 0.5); // half way: the pointer stands straight up
    const auto image = knob.picture();
    EXPECT_LT(distance(image.getPixelAt(60, 40), palette::text), 30) << "on the pointer";
    EXPECT_GT(distance(image.getPixelAt(60, 40), palette::selected), 150);
}

TEST(DeskKnob, TheTrackRunsTheWholeSweepAndTheValueArcOnlyToTheValue)
{
    Knob knob(120, 0.0);
    const auto empty = knob.picture();
    knob.slider.setValue(1.0, juce::dontSendNotification);
    const auto full = knob.picture();
    int accent = 0, accentEmpty = 0;
    for (int y = 0; y < 120; ++y)
        for (int x = 0; x < 120; ++x)
        {
            accent += distance(full.getPixelAt(x, y), palette::selected) < 40 ? 1 : 0;
            accentEmpty += distance(empty.getPixelAt(x, y), palette::selected) < 40 ? 1 : 0;
        }
    EXPECT_GT(accent, 300) << "a full knob has its arc";
    EXPECT_LT(accentEmpty, accent / 8) << "an empty one has little of it (the round cap at the start)";
    int track = 0;
    for (int y = 0; y < 120; ++y)
        for (int x = 0; x < 120; ++x)
            track += distance(empty.getPixelAt(x, y), palette::outline) < 12 ? 1 : 0;
    EXPECT_GT(track, 300) << "the track is there with no value";
}

TEST(DeskKnob, ADisabledKnobIsTheSameKnobWithAFainterArc)
{
    Knob on(120, 0.8), off(120, 0.8);
    off.slider.setEnabled(false);
    const auto lit = on.picture(), dim = off.picture();
    EXPECT_GT(differing(dim), differing(lit) * 3 / 4) << "still a knob: track, body and pointer";
    const auto arc = [](const juce::Image& image) {
        int n = 0;
        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
                n += distance(image.getPixelAt(x, y), palette::selected) < 40 ? 1 : 0;
        return n;
    };
    EXPECT_GT(arc(lit), 300);
    EXPECT_LT(arc(dim), arc(lit) / 8) << "the accent is dimmed";
}

TEST(DeskKnob, ACentreTextKnobStillDrawsItsLetter)
{
    for (const int side : {25, 40, 120})
    {
        Knob plain(side, 0.5), lettered(side, 0.5);
        lettered.slider.getProperties().set(desk::centreText, "G");
        EXPECT_NE(plain.picture().getPixelAt(side / 2, side / 2), lettered.picture().getPixelAt(side / 2, side / 2))
            << side << " px";
        int changed = 0;
        const auto a = plain.picture(), b = lettered.picture();
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
                changed += a.getPixelAt(x, y) != b.getPixelAt(x, y) ? 1 : 0;
        EXPECT_GT(changed, side / 4) << side << " px: the letter is drawn";
    }
}
