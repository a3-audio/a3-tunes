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

TEST(DeskKnob, ThePointerOfALetteredKnobStaysOffTheLetter)
{
    Knob knob(120, 0.5);
    knob.slider.getProperties().set(desk::centreText, "G");
    const auto image = knob.picture();
    // Straight up: the plain pointer would run from 13 to 30 px above the middle; with a letter only the outer part stays.
    EXPECT_LT(image.getPixelAt(60, 40).getBrightness(), 0.5f) << "nothing between the letter and the tick";
    EXPECT_GT(image.getPixelAt(60, 33).getBrightness(), 0.7f) << "the tick on the outer part";
}

TEST(DeskKnob, ACentreTextKnobStillDrawsItsLetter)
{
    for (const int side : {25, 40, 120})
    {
        Knob plain(side, 0.5), lettered(side, 0.5);
        lettered.slider.getProperties().set(desk::centreText, "G");
        int changed = 0;
        const auto a = plain.picture(), b = lettered.picture();
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x)
                changed += a.getPixelAt(x, y) != b.getPixelAt(x, y) ? 1 : 0;
        EXPECT_GT(changed, side / 4) << side << " px: the letter is drawn";
    }
}

TEST(DeskKnob, WithTicksTheRingLeavesThemRoom)
{
    const auto with = desk::knobGeometry(100.0f, true), without = desk::knobGeometry(100.0f, false);
    EXPECT_NEAR(with.ring + with.stroke * 0.5f, 37.0f, 0.01f) << "0.13 of the side round it";
    EXPECT_NEAR(without.ring + without.stroke * 0.5f, 46.0f, 0.01f);
    EXPECT_GT(with.tickFrom, with.ring + with.stroke * 0.5f);
    EXPECT_GT(with.tickShort, with.tickFrom);
    EXPECT_GT(with.tickLong, with.tickShort);
    EXPECT_LE(with.tickLong, 50.0f);
    EXPECT_EQ(without.tickLong, 0.0f);
    for (const auto& g : {with, without})
    {
        EXPECT_GT(g.seat, g.body);
        EXPECT_LT(g.seat, g.ring - g.stroke * 0.5f) << "a gap between the body and the ring";
    }
    EXPECT_FLOAT_EQ(desk::knobGeometry(50.0f, true).body * 2.0f, with.body) << "all of it shares of the side";
}

TEST(DeskKnob, ItsBodyLightensUnderTheMouseAndTurnsOverWhenHeld)
{
    using keyface::State;
    const auto idle = desk::knobBodyOf(State::idle), over = desk::knobBodyOf(State::hover), held = desk::knobBodyOf(State::pressed);
    EXPECT_EQ(idle.top, palette::knobBodyTop);
    EXPECT_EQ(idle.bottom, palette::knobBodyBottom);
    EXPECT_GT(over.top.getBrightness(), idle.top.getBrightness());
    EXPECT_GT(over.bottom.getBrightness(), idle.bottom.getBrightness());
    EXPECT_EQ(held.top, over.bottom);
    EXPECT_EQ(held.bottom, over.top);
}

namespace
{
juce::Image painted(const desk::Knob& knob, int side = 120)
{
    juce::Image image(juce::Image::ARGB, side, side, true);
    juce::Graphics g(image);
    g.fillAll(palette::background);
    desk::paintKnob(g, image.getBounds().toFloat(), knob);
    return image;
}

desk::Knob knobAt(float position)
{
    desk::Knob knob;
    knob.position = position;
    knob.startAngle = juce::MathConstants<float>::pi * 1.2f;
    knob.endAngle = juce::MathConstants<float>::pi * 2.8f;
    knob.value = palette::selected;
    knob.track = palette::outline;
    knob.pointer = palette::text;
    return knob;
}

// Pixels of the arc's colour left and right of the middle.
std::pair<int, int> arcSides(const juce::Image& image)
{
    std::pair<int, int> n;
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
            if (distance(image.getPixelAt(x, y), palette::selected) < 40)
                ++(x < image.getWidth() / 2 ? n.first : n.second);
    return n;
}
} // namespace

// FILTER and the tempo rest in the middle: the arc says which way and how far, and nothing when they are off.
TEST(DeskKnob, ABipolarKnobsArcStartsInTheMiddle)
{
    auto knob = knobAt(0.5f);
    knob.fromTheMiddle = true;
    EXPECT_EQ(arcSides(painted(knob)), (std::pair<int, int>{0, 0})) << "at rest: no arc";
    knob.position = 0.2f;
    const auto left = arcSides(painted(knob));
    knob.position = 0.8f;
    const auto right = arcSides(painted(knob));
    EXPECT_GT(left.first, 200);
    EXPECT_LT(left.second, left.first / 5) << "only the round end reaches over the middle";
    EXPECT_GT(right.second, 200);
    EXPECT_LT(right.first, right.second / 5);
    const auto plain = arcSides(painted(knobAt(0.8f)));
    EXPECT_GT(plain.first, 200) << "any other knob's arc starts at its left end";
}

TEST(DeskKnob, TheSliderSaysWhetherItsKnobIsBipolar)
{
    Knob knob(120, 0.5);
    EXPECT_GT(arcSides(knob.picture()).first, 200);
    knob.slider.getProperties().set(desk::bipolar, true);
    EXPECT_EQ(arcSides(knob.picture()), (std::pair<int, int>{0, 0}));
}

// EDIT's pots set only what their arc means: the pointer and the track are the look's, not JUCE's blue.
TEST(DeskKnob, AKnobWithoutColoursOfItsOwnIsInThePalette)
{
    desk::KnobLook look;
    juce::Slider slider{juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox};
    slider.setLookAndFeel(&look);
    EXPECT_EQ(slider.findColour(juce::Slider::thumbColourId), palette::text);
    EXPECT_EQ(slider.findColour(juce::Slider::rotarySliderOutlineColourId), palette::outline);
    EXPECT_EQ(slider.findColour(juce::Slider::rotarySliderFillColourId), palette::lit);
    slider.setLookAndFeel(nullptr);
}

TEST(DeskKnob, HasElevenTicksAndALetteredOneNone)
{
    const auto ticksRound = [](const juce::Image& image, const desk::Knob& knob) {
        const auto g = desk::knobGeometry(120.0f, true);
        const auto radius = (g.tickFrom + g.tickShort) * 0.5f;
        int n = 0;
        bool on = false;
        for (float a = knob.startAngle - 0.1f; a <= knob.endAngle + 0.1f; a += 0.005f)
        {
            const auto p = juce::Point<float>(60.0f, 60.0f).getPointOnCircumference(radius, a).toInt();
            const auto now = distance(image.getPixelAt(p.x, p.y), palette::background) > 60;
            n += now && !on ? 1 : 0;
            on = now;
        }
        return n;
    };
    auto knob = knobAt(0.5f);
    EXPECT_EQ(ticksRound(painted(knob), knob), 11);
    knob.text = "G"; // its ring is larger: past it there is only the ground
    const auto image = painted(knob);
    for (int x = 0; x < 120; ++x)
        EXPECT_LT(distance(image.getPixelAt(x, 1), palette::background), 12) << x;
}

// The whole knob fades, so a deck without a track does not look as if it could be turned.
TEST(DeskKnob, HeldHoveredAndDisabledLookDifferent)
{
    using keyface::State;
    const auto bodyAt = [](State state, int y) {
        auto knob = knobAt(0.5f);
        knob.state = state;
        return painted(knob).getPixelAt(46, y).getBrightness();
    };
    EXPECT_GT(bodyAt(State::hover, 48), bodyAt(State::idle, 48) + 0.03f);
    EXPECT_LT(bodyAt(State::pressed, 48), bodyAt(State::pressed, 74)) << "held: lighter below";
    EXPECT_LT(bodyAt(State::disabled, 48), bodyAt(State::idle, 48) - 0.03f);
}

// Not a check: with A3TUNES_TEST_PICTURES naming a folder, writes every knob state at the sizes Tunes uses, at 1x
// and enlarged four times (nearest, so the pixels are the ones on the screen).
TEST(DeskKnob, PicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    const std::vector<int> sides{25, 32, 40, 60, 120};
    struct Row
    {
        double value;
        bool enabled;
        const char* letter;
        bool bipolar = false;
    };
    const std::vector<Row> rows{{0.0, true, ""}, {0.5, true, ""}, {1.0, true, ""}, {0.7, false, ""}, {0.5, true, "G"}, {0.5, false, "W"},
                               {0.25, true, "", true}, {0.5, true, "", true}};
    constexpr int pad = 8, zoom = 4;
    int width = pad;
    for (const auto s : sides)
        width += s + pad;
    int height = pad;
    for (size_t r = 0; r < rows.size(); ++r)
        height += sides.back() + pad;
    juce::Image sheet(juce::Image::ARGB, width, height, true);
    {
        juce::Graphics g(sheet);
        g.fillAll(palette::background);
        int y = pad;
        for (const auto& row : rows)
        {
            int x = pad;
            for (const auto s : sides)
            {
                Knob knob(s, row.value);
                knob.slider.setEnabled(row.enabled);
                if (juce::String(row.letter).isNotEmpty())
                    knob.slider.getProperties().set(desk::centreText, row.letter);
                knob.slider.getProperties().set(desk::bipolar, row.bipolar);
                g.drawImageAt(knob.picture(), x, y + (sides.back() - s) / 2);
                x += s + pad;
            }
            y += sides.back() + pad;
        }
    }
    const auto write = [&](const juce::Image& image, const juce::String& name) {
        const auto out = juce::File(folder).getChildFile(name);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
    };
    write(sheet, "knob-states.png");
    juce::Image states(juce::Image::ARGB, 4 * 128, 128, true);
    {
        using keyface::State;
        juce::Graphics g(states);
        g.fillAll(palette::panel);
        int x = 4;
        for (const auto state : {State::idle, State::hover, State::pressed, State::disabled})
        {
            auto knob = knobAt(0.65f);
            knob.state = state;
            desk::paintKnob(g, juce::Rectangle<int>(x, 4, 120, 120).toFloat(), knob);
            x += 128;
        }
    }
    write(states, "knob-idle-hover-held-disabled.png");
    juce::Image big(juce::Image::ARGB, width * zoom, height * zoom, true);
    {
        juce::Graphics g(big);
        g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
        g.drawImage(sheet, 0, 0, big.getWidth(), big.getHeight(), 0, 0, width, height);
    }
    write(big, "knob-states@4x.png");
}
