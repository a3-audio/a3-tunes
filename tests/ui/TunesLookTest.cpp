// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "UiTestImages.h"
#include "ui/DeskLook.h"
#include "ui/EditPage.h"
#include "ui/KeyFace.h"
#include "ui/Palette.h"
#include "ui/TunesLook.h"

#include <gtest/gtest.h>

#include <functional>

namespace
{
constexpr int width = 100, height = 38;

struct Key
{
    juce::TextButton button{"KEY"};

    explicit Key(const std::function<void(juce::TextButton&)>& setUp = {})
    {
        button.setBounds(0, 0, width, height);
        if (setUp)
            setUp(button);
    }

    juce::Image picture()
    {
        juce::Image image(juce::Image::ARGB, button.getWidth(), button.getHeight(), true);
        juce::Graphics g(image);
        g.fillAll(palette::panel);
        button.paintEntireComponent(g, true);
        return image;
    }
};

// The face left of the letters, near its upper and near its lower edge.
juce::Colour topOf(const juce::Image& image) { return image.getPixelAt(8, 4); }
juce::Colour bottomOf(const juce::Image& image) { return image.getPixelAt(8, image.getHeight() - 5); }

bool near(juce::Colour a, juce::Colour b)
{
    return std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen()) + std::abs(a.getBlue() - b.getBlue()) < 24;
}

float brightestIn(const juce::Image& image)
{
    float most = 0.0f;
    for (int y = height / 4; y < height * 3 / 4; ++y)
        for (int x = width / 4; x < width * 3 / 4; ++x)
            most = std::max(most, image.getPixelAt(x, y).getBrightness());
    return most;
}

void light(juce::TextButton& b, juce::Colour colour)
{
    b.setColour(juce::TextButton::buttonOnColourId, colour);
    b.setToggleState(true, juce::dontSendNotification);
}
} // namespace

TEST(TunesLook, IsTheDefaultLook)
{
    EXPECT_NE(dynamic_cast<TunesLook*>(&juce::LookAndFeel::getDefaultLookAndFeel()), nullptr);
}

TEST(TunesLook, APlainKeyIsRaisedInTheMockupsGreys)
{
    const auto image = Key().picture();
    EXPECT_TRUE(near(topOf(image), palette::keyTop)) << topOf(image).toString();
    EXPECT_TRUE(near(bottomOf(image), palette::key)) << bottomOf(image).toString();
    EXPECT_GT(topOf(image).getBrightness(), bottomOf(image).getBrightness());
    EXPECT_GT(brightestIn(image), 0.7f) << "its letters";
}

TEST(TunesLook, AnOwnersGreyGroundIsStillThePlainKey)
{
    const auto plain = topOf(Key().picture());
    for (const auto grey : {palette::panel, palette::key})
        EXPECT_EQ(topOf(Key([&](auto& b) { b.setColour(juce::TextButton::buttonColourId, grey); }).picture()), plain);
}

TEST(TunesLook, HoverIsLighterAndHeldIsTurnedOver)
{
    const auto idle = Key().picture();
    const auto over = Key([](auto& b) { b.setState(juce::Button::buttonOver); }).picture();
    EXPECT_GT(topOf(over).getBrightness(), topOf(idle).getBrightness());
    const auto held = Key([](auto& b) { b.setState(juce::Button::buttonDown); }).picture();
    EXPECT_LT(topOf(held).getBrightness(), bottomOf(held).getBrightness());
}

TEST(TunesLook, ALitKeyTakesItsOnColourAndDarkLetters)
{
    const auto image = Key([](auto& b) { light(b, palette::deckB); }).picture();
    const auto face = keyface::faceOf(keyface::State::lit, palette::deckB);
    EXPECT_TRUE(near(topOf(image), face.top)) << topOf(image).toString();
    EXPECT_TRUE(near(bottomOf(image), face.bottom)) << bottomOf(image).toString();
    int dark = 0;
    for (int x = width / 4; x < width * 3 / 4; ++x)
        dark += image.getPixelAt(x, height / 2).getBrightness() < 0.4f ? 1 : 0;
    EXPECT_GT(dark, 3) << "its letters";
    EXPECT_GT(topOf(image).getBrightness(), bottomOf(image).getBrightness());
}

TEST(TunesLook, AGreyOnColourMeansYouAreHere)
{
    const auto image = Key([](auto& b) { light(b, palette::outline); }).picture();
    EXPECT_TRUE(near(topOf(image), palette::keyHereTop)) << topOf(image).toString();
    EXPECT_TRUE(near(bottomOf(image), palette::keyHereBottom)) << bottomOf(image).toString();
    EXPECT_GT(brightestIn(image), 0.95f) << "white letters";
}

TEST(TunesLook, AColouredGroundIsAKeyThatIsAlwaysLit)
{
    const auto image = Key([](auto& b) { b.setColour(juce::TextButton::buttonColourId, palette::section); }).picture();
    EXPECT_TRUE(near(image.getPixelAt(8, height / 2), palette::section));
}

TEST(TunesLook, TheDarkHalfOfABlinkIsThePlainKey)
{
    const auto dark = Key([](auto& b) {
        light(b, palette::play);
        b.getProperties().set(TunesLook::blinkDark, true);
    });
    const auto image = const_cast<Key&>(dark).picture();
    EXPECT_TRUE(near(topOf(image), palette::keyTop));
    EXPECT_GT(brightestIn(image), 0.7f) << "light letters on the dark half";
}

TEST(TunesLook, ADisabledKeyIsFlatAndFaintWhateverItsColour)
{
    const auto plain = Key([](auto& b) { b.setEnabled(false); }).picture();
    EXPECT_EQ(topOf(plain), bottomOf(plain));
    EXPECT_LT(brightestIn(plain), 0.6f);
    const auto coloured = Key([](auto& b) {
        b.setColour(juce::TextButton::buttonColourId, palette::section);
        b.setEnabled(false);
    }).picture();
    EXPECT_EQ(topOf(coloured), topOf(plain));
}

TEST(TunesLook, TheOwnersInkStaysAtRest)
{
    auto image = Key([](auto& b) { b.setColour(juce::TextButton::textColourOffId, juce::Colours::red); }).picture();
    int red = 0;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            red += image.getPixelAt(x, y).getRed() > image.getPixelAt(x, y).getBlue() + 80 ? 1 : 0;
    EXPECT_GT(red, 10);
}

// The looks for one kind of control are TunesLooks too: a key that inherits or wears one is the same key.
TEST(TunesLook, TheKnobsAndTheEditPagesLooksPaintTheSameKey)
{
    const auto plain = topOf(Key().picture());
    desk::KnobLook knobs;
    editpage::KeyLook letters;
    for (juce::LookAndFeel* look : {(juce::LookAndFeel*)&knobs, (juce::LookAndFeel*)&letters})
    {
        Key key([look](auto& b) { b.setLookAndFeel(look); });
        EXPECT_EQ(topOf(key.picture()), plain);
        key.button.setLookAndFeel(nullptr);
    }
}

// Letters keep JUCE's size in this step: no key's text moves.
TEST(TunesLook, TheLettersKeepTheirSize)
{
    juce::LookAndFeel_V4 v4;
    TunesLook tunes;
    juce::TextButton key;
    for (const int h : {18, 23, 38, 60})
        EXPECT_FLOAT_EQ(tunes.getTextButtonFont(key, h).getHeight(), v4.getTextButtonFont(key, h).getHeight()) << h;
}

// Not a check: with A3TUNES_TEST_PICTURES naming a folder, the mockup's table of keys (idle, hover, held, lit, disabled)
// as key-states.png and four times enlarged, and what a key costs to paint beside JUCE's own.
TEST(TunesLook, PicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    struct Row
    {
        const char* text;
        int width, height;
        juce::Colour on;
        juce::Colour ink;
    };
    const std::vector<Row> rows{{"SYNC", 47, 35, palette::deckA, palette::text}, {"CUE", 101, 35, palette::cue, palette::cue},
                                {"PLAY", 101, 35, palette::play, palette::play}, {"M", 26, 18, palette::rec, palette::text},
                                {"S", 26, 18, palette::lit, palette::text},      {"GRID", 52, 34, palette::outline, palette::text},
                                {"QUANTIZE", 108, 34, palette::lit, palette::text}, {"DELETE", 108, 34, palette::rec, palette::deleteInk}};
    constexpr int columns = 5, cell = 120, line = 48, zoom = 4;
    juce::Image sheet(juce::Image::ARGB, columns * cell, (int)rows.size() * line, true);
    {
        juce::Graphics g(sheet);
        g.fillAll(palette::panel);
        for (size_t r = 0; r < rows.size(); ++r)
            for (int c = 0; c < columns; ++c)
            {
                const auto& row = rows[r];
                Key key([&](auto& b) {
                    b.setButtonText(row.text);
                    b.setSize(row.width, row.height);
                    b.setColour(juce::TextButton::textColourOffId, row.ink);
                    if (c == 1)
                        b.setState(juce::Button::buttonOver);
                    if (c == 2)
                        b.setState(juce::Button::buttonDown);
                    if (c == 3)
                        light(b, row.on);
                    b.setEnabled(c != 4);
                });
                g.drawImageAt(key.picture(), c * cell + 6, (int)r * line + (line - row.height) / 2);
            }
    }
    const auto write = [&](const juce::Image& image, const juce::String& name) {
        const auto file = juce::File(folder).getChildFile(name);
        file.deleteFile();
        juce::FileOutputStream stream(file);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
    };
    write(sheet, "key-states.png");
    write(sheet.rescaled(sheet.getWidth() * zoom, sheet.getHeight() * zoom, juce::Graphics::lowResamplingQuality), "key-states@4x.png");

    juce::LookAndFeel_V4 v4;
    const auto microseconds = [](juce::LookAndFeel* look) {
        Key key([look](auto& b) { b.setLookAndFeel(look); });
        constexpr int times = 2000;
        const auto from = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < times; ++i)
            key.picture();
        key.button.setLookAndFeel(nullptr);
        return (juce::Time::getMillisecondCounterHiRes() - from) * 1000.0 / times;
    };
    const auto before = microseconds(&v4), after = microseconds(nullptr);
    std::printf("[ measure  ] one key: JUCE's %.1f us, Tunes' %.1f us\n", before, after);
}
