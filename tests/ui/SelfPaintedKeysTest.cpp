// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The controls that paint themselves (pads, gear, S|O, chips, HOLD TO DELETE, tag tiles) are the same keys as every text
// key: they take their faces from KeyFace.h and their wells from Surface.h.
#include "ui/DeskMeter.h"
#include "ui/GearKey.h"
#include "ui/HoldKey.h"
#include "ui/HotCuePads.h"
#include "ui/KeyFace.h"
#include "ui/ModeSwitch.h"
#include "ui/OnScreenKeyboard.h"
#include "ui/Palette.h"
#include "ui/Surface.h"
#include "ui/TagChip.h"
#include "ui/TagEditor.h"

#include <gtest/gtest.h>

#include <functional>

namespace
{
constexpr int tolerance = 24; // of the summed channels: a gradient's step or two

int distance(juce::Colour a, juce::Colour b)
{
    return std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen()) + std::abs(a.getBlue() - b.getBlue());
}

juce::Image paint(juce::Component& component)
{
    juce::Image image(juce::Image::ARGB, component.getWidth(), component.getHeight(), true);
    juce::Graphics g(image);
    g.fillAll(palette::panel);
    component.paintEntireComponent(g, true);
    return image;
}

// Near the key's left edge, clear of its words: near its upper and near its lower edge.
juce::Colour topOf(const juce::Image& image, juce::Rectangle<int> key) { return image.getPixelAt(key.getX() + 7, key.getY() + 4); }
juce::Colour bottomOf(const juce::Image& image, juce::Rectangle<int> key)
{
    return image.getPixelAt(key.getX() + 7, key.getBottom() - 5);
}

void expectFace(const juce::Image& image, juce::Rectangle<int> key, keyface::State state, juce::Colour colour, const char* what)
{
    const auto face = keyface::faceOf(state, colour);
    EXPECT_LT(distance(topOf(image, key), face.top), tolerance) << what << ": top " << topOf(image, key).toString();
    EXPECT_LT(distance(bottomOf(image, key), face.bottom), tolerance) << what << ": bottom " << bottomOf(image, key).toString();
}

float brightestIn(const juce::Image& image, juce::Rectangle<int> area)
{
    float most = 0.0f;
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            most = std::max(most, image.getPixelAt(x, y).getBrightness());
    return most;
}

juce::MouseEvent mouseAt(juce::Component& component, juce::Point<float> at)
{
    const auto now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),
            juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f, &component, &component, now, at, now, 1, false};
}

const juce::Colour cueColour{0xff3560dc};

// PLAY's HOTCUE tile with pad D (3) set.
struct Pads
{
    HotCuePads pads{"A"};
    HotCues hot;

    explicit Pads(bool loaded = true)
    {
        a3t::Cue cue;
        cue.kind = a3t::Cue::Kind::hot;
        cue.slot = 3;
        cue.time = 87.0;
        cue.colour = "#3560dc";
        hot = HotCues({cue});
        pads.setSize(154, 188);
        pads.setTileGrid(68, 38, 6);
        pads.show(hot, loaded);
    }

    juce::MouseEvent at(int pad) { return mouseAt(pads, pads.padArea(pad).getCentre().toFloat()); }
    void expect(int pad, keyface::State state, const char* what)
    {
        expectFace(paint(pads), pads.padArea(pad), state, cueColour, what);
    }
};
} // namespace

using keyface::State;

// ---- The hot cue pads -------------------------------------------------------------------------------------------

TEST(HotCuePadFaces, AnEmptyPadIsAPlainKeyAndASetOneIsLitInItsCuesColour)
{
    Pads p;
    p.expect(2, State::idle, "empty");
    p.expect(3, State::lit, "set");
    EXPECT_GT(brightestIn(paint(p.pads), p.pads.letterArea(2)), 0.7f) << "an empty pad's letter reads as a key's word";
}

TEST(HotCuePadFaces, APressedPadPaintsPressedUntilItIsLetGo)
{
    for (const int pad : {2, 3})
    {
        Pads p;
        int presses = 0;
        p.pads.onPad = [&](int) { ++presses; };
        p.pads.mouseDown(p.at(pad));
        EXPECT_EQ(presses, 1) << "a pad acts when it is touched, not when it is let go";
        p.expect(pad, State::pressed, "held");
        p.expect(4, State::idle, "its neighbour");
        p.pads.mouseUp(p.at(pad));
        EXPECT_EQ(presses, 1);
        p.pads.mouseExit(p.at(pad));
        p.expect(pad, pad == 3 ? State::lit : State::idle, "let go");
    }
}

TEST(HotCuePadFaces, TheMouseOverAPadMakesOnlyThatOneHover)
{
    Pads p;
    p.pads.mouseMove(p.at(2));
    p.expect(2, State::hover, "under the mouse");
    p.expect(4, State::idle, "beside it");
    p.pads.mouseMove(p.at(4));
    p.expect(2, State::idle, "left");
    p.expect(4, State::hover, "entered");
    p.pads.mouseExit(p.at(4));
    p.expect(4, State::idle, "the mouse is gone");
}

TEST(HotCuePadFaces, AnEmptyDecksPadsAreDisabledAndNotHeld)
{
    Pads p(false);
    p.expect(2, State::disabled, "at rest");
    p.pads.mouseMove(p.at(2));
    p.pads.mouseDown(p.at(2));
    p.expect(2, State::disabled, "touched");
}

TEST(HotCuePadFaces, TheRowsDeleteIsAKeyLitRedWhileArmed)
{
    HotCuePads pads("A");
    pads.setSize(900, 40);
    HotCues hot;
    pads.show(hot, true);
    expectFace(paint(pads), pads.deleteArea(), State::idle, {}, "DELETE");
    hot.setDeleteArmed(true);
    pads.show(hot, true);
    expectFace(paint(pads), pads.deleteArea(), State::lit, palette::rec, "armed");
    pads.mouseDown(mouseAt(pads, pads.deleteArea().getCentre().toFloat()));
    expectFace(paint(pads), pads.deleteArea(), State::pressed, {}, "held");
}

// ---- Gear, S|O, chips, HOLD ---------------------------------------------------------------------------------------

TEST(GearKeyFace, IsTheSameKey)
{
    GearKey gear;
    gear.setSize(47, 47);
    expectFace(paint(gear), gear.getLocalBounds(), State::idle, {}, "idle");
    gear.setState(juce::Button::buttonOver);
    expectFace(paint(gear), gear.getLocalBounds(), State::hover, {}, "hover");
    gear.setState(juce::Button::buttonDown);
    expectFace(paint(gear), gear.getLocalBounds(), State::pressed, {}, "held");
}

TEST(ModeSwitchFace, IsAWellWithTheChannelsLitKeyOnTheSideThatPlays)
{
    ModeSwitch mode(palette::deckB);
    mode.setSize(92, 40);
    const auto pill = mode.pillArea();
    const auto face = keyface::faceOf(State::lit, palette::deckB);
    const auto near = [&](const juce::Image& image, float shareOfWidth, float shareOfHeight) {
        return image.getPixelAt(juce::roundToInt(pill.getX() + pill.getWidth() * shareOfWidth),
                                juce::roundToInt(pill.getY() + pill.getHeight() * shareOfHeight));
    };
    for (const bool original : {false, true})
    {
        mode.setToggleState(original, juce::dontSendNotification);
        const auto image = paint(mode);
        const auto lit = original ? 0.9f : 0.1f, dark = original ? 0.1f : 0.9f;
        EXPECT_LT(distance(near(image, dark, 0.5f), palette::well), 6) << original;
        EXPECT_LT(distance(near(image, lit, 0.5f), palette::deckB), 40) << original;
        EXPECT_GT(near(image, original ? 0.6f : 0.4f, 0.2f).getBrightness(), near(image, original ? 0.6f : 0.4f, 0.85f).getBrightness())
            << "raised";
    }
    mode.setEnabled(false);
    EXPECT_LT(near(paint(mode), 0.9f, 0.5f).getSaturation(), 0.2f) << "disabled: no colour";
}

TEST(TagChipFace, ATagIsAKeyThatLightsUpNeutral)
{
    TagChip chip("Techno");
    chip.setSize(120, 40);
    expectFace(paint(chip), chip.getLocalBounds(), State::idle, {}, "off");
    chip.setState(juce::Button::buttonOver);
    expectFace(paint(chip), chip.getLocalBounds(), State::hover, {}, "hover");
    chip.setState(juce::Button::buttonDown);
    expectFace(paint(chip), chip.getLocalBounds(), State::pressed, {}, "held");
    chip.setState(juce::Button::buttonNormal);
    chip.setOn(true);
    expectFace(paint(chip), chip.getLocalBounds(), State::lit, palette::lit, "on");
}

// A tag no row has: faint like a disabled key, but a tap still works, so it answers the mouse and the finger.
TEST(TagChipFace, ADimmedTagLooksDisabledUntilItIsTouched)
{
    TagChip chip("Techno");
    chip.setSize(120, 40);
    chip.setCount(0);
    chip.setDimmed(true);
    expectFace(paint(chip), chip.getLocalBounds(), State::disabled, {}, "dimmed");
    chip.setState(juce::Button::buttonOver);
    expectFace(paint(chip), chip.getLocalBounds(), State::hover, {}, "hover");
    chip.setState(juce::Button::buttonNormal);
    chip.setOn(true);
    expectFace(paint(chip), chip.getLocalBounds(), State::lit, palette::lit, "on, its count 0");
}

TEST(TagChipFace, AnAddChipIsADashedOutlineAndAKeyUnderTheFinger)
{
    for (const auto kind : {TagChip::Kind::add, TagChip::Kind::suggestion})
    {
        TagChip chip("+ tag", kind);
        chip.setSize(120, 40);
        EXPECT_EQ(paint(chip).getPixelAt(60, 4), palette::panel) << "no ground at rest";
        chip.setState(juce::Button::buttonDown);
        expectFace(paint(chip), chip.getLocalBounds(), State::pressed, {}, "held");
    }
}

TEST(HoldKeyFace, IsAPlainKeyWithRedLettersAndFillsRedWhileHeld)
{
    HoldKey key("HOLD TO DELETE");
    double now = 0.0;
    key.setSize(400, 60);
    key.setHoldMs(1000);
    key.clock = [&] { return now; };
    expectFace(paint(key), key.getLocalBounds(), State::idle, {}, "at rest");
    key.setState(juce::Button::buttonDown);
    now = 500.0;
    key.tick();
    const auto image = paint(key);
    EXPECT_GT(topOf(image, key.getLocalBounds()).getSaturation(), 0.4f) << "the held part is red";
    EXPECT_LT(distance(image.getPixelAt(390, 5), palette::keyTop), tolerance) << "the rest is still the key";
    key.setState(juce::Button::buttonNormal);
    key.setEnabled(false);
    expectFace(paint(key), key.getLocalBounds(), State::disabled, {}, "disabled");
}

// With nothing to hold for it is a plain key: held, it is pressed in.
TEST(HoldKeyFace, WithoutAHoldItPressesLikeEveryKey)
{
    HoldKey key("DELETE");
    key.setSize(400, 60);
    key.setHoldMs(0);
    key.setState(juce::Button::buttonDown);
    expectFace(paint(key), key.getLocalBounds(), State::pressed, {}, "held");
}

TEST(OnScreenKeyboardFace, ShiftLightsUpNeutral)
{
    OnScreenKeyboard keys;
    keys.setSize(900, 300);
    keys.press(keyboard::shift);
    const auto* shift = keys.key(keyboard::shift);
    ASSERT_NE(shift, nullptr);
    expectFace(paint(keys), shift->getBounds(), State::lit, palette::lit, "SHIFT");
}

// ---- Wells --------------------------------------------------------------------------------------------------------

TEST(DeskMeterFace, StandsInTheSameWellAsEverythingSunken)
{
    juce::Image image(juce::Image::ARGB, 40, 200, true);
    {
        juce::Graphics g(image);
        g.fillAll(palette::panel);
        deskdraw::paintBar(g, image.getBounds().toFloat(), 40, 0, 0);
    }
    EXPECT_EQ(image.getPixelAt(1, 100), palette::well);
    EXPECT_GT(image.getPixelAt(20, 199).getBrightness(), palette::panel.getBrightness()) << "the light lip under it";
}

// A pill's edge line stays inside its round ends.
TEST(SurfaceEdges, ARoundWellHasNoEdgeOutsideIt)
{
    juce::Image image(juce::Image::ARGB, 80, 30, true);
    {
        juce::Graphics g(image);
        g.fillAll(palette::panel);
        surface::paintWell(g, image.getBounds().toFloat(), 14.5f);
    }
    EXPECT_EQ(image.getPixelAt(7, 0), palette::panel) << image.getPixelAt(7, 0).toString();
    EXPECT_EQ(image.getPixelAt(72, 0), palette::panel);
    EXPECT_LE(image.getPixelAt(40, 0).getBrightness(), palette::well.getBrightness());
}

// ---- The palette is the only place for a colour --------------------------------------------------------------------

// The files that still hold colours of their own; this list may only get shorter. DeskMeter: the zones, the slot and the
// cap (the step that redraws them takes them); HotCues and TrackEdit parse a colour written in a file.
TEST(PaintRules, NoControlHoldsAColourOfItsOwn)
{
    const juce::StringArray allowed{"Palette.h", "DeskMeter.cpp", "HotCues.cpp", "TrackEdit.cpp"};
    const auto folder = juce::File(A3TUNES_FIXTURES_DIR).getParentDirectory().getSiblingFile("src/ui");
    const auto files = folder.findChildFiles(juce::File::findFiles, false, "*.cpp;*.h");
    ASSERT_GT(files.size(), 100) << folder.getFullPathName();
    for (const auto& file : files)
    {
        const auto text = file.loadFileAsString();
        if (!allowed.contains(file.getFileName()))
            EXPECT_FALSE(text.contains("0xff")) << file.getFileName() << " holds a colour: name it in Palette.h";
        EXPECT_FALSE(text.contains(".brighter(")) << file.getFileName() << " shades a colour itself: take a face (KeyFace.h)";
    }
}

// Not a check: with A3TUNES_TEST_PICTURES naming a folder, the mockup's table for these keys (idle, hover, held, lit,
// disabled) as self-painted-keys.png and four times enlarged.
TEST(SelfPaintedKeys, PicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    constexpr int columns = 5, cell = 170, zoom = 4;
    const auto wear = [](juce::Button& key, int column) {
        key.setState(column == 1 ? juce::Button::buttonOver : column == 2 ? juce::Button::buttonDown : juce::Button::buttonNormal);
        key.setEnabled(column != 4);
    };
    using Row = std::pair<int, std::function<juce::Image(int column)>>; // its height, its picture
    const auto chipRow = [&](TagChip::Kind kind, const char* text) {
        return Row{48, [&wear, kind, text](int column) {
            TagChip chip(text, kind);
            if (kind == TagChip::Kind::tag)
                chip.setCount(column == 4 ? 0 : 12);
            chip.setSize(chip.idealWidth(36), 36);
            wear(chip, column);
            chip.setEnabled(true);
            chip.setDimmed(column == 4);
            chip.setOn(column == 3 && kind == TagChip::Kind::tag);
            return paint(chip);
        }};
    };
    const std::vector<Row> rows{
        {200, [](int column) {
            Pads p(column != 4);
            if (column == 1)
                p.pads.mouseMove(p.at(2));
            if (column == 2)
                p.pads.mouseDown(p.at(2));
            if (column == 3)
                p.pads.mouseDown(p.at(3));
            return paint(p.pads);
        }},
        {48, [&](int column) {
            GearKey gear;
            gear.setSize(34, 34);
            wear(gear, column);
            return paint(gear);
        }},
        {48, [&](int column) {
            ModeSwitch mode(palette::deckA);
            mode.setSize(92, 36);
            mode.setToggleState(column == 3, juce::dontSendNotification);
            wear(mode, column);
            return paint(mode);
        }},
        chipRow(TagChip::Kind::tag, "Techno"), chipRow(TagChip::Kind::add, "+ tag"), chipRow(TagChip::Kind::suggestion, "Garage"),
        {48, [&](int column) {
            HoldKey key("HOLD TO DELETE");
            double now = 0.0;
            key.clock = [&] { return now; };
            key.setSize(150, 34);
            wear(key, column == 3 ? 2 : column);
            now = column == 3 ? 900.0 : 450.0;
            return paint(key);
        }}};
    int height = 0;
    for (const auto& row : rows)
        height += row.first;
    juce::Image sheet(juce::Image::ARGB, columns * cell, height, true);
    {
        juce::Graphics g(sheet);
        g.fillAll(palette::panel);
        int y = 0;
        for (const auto& [rowHeight, picture] : rows)
        {
            for (int c = 0; c < columns; ++c)
                g.drawImageAt(picture(c), c * cell + 8, y + 6);
            y += rowHeight;
        }
    }
    const auto write = [&](const juce::Image& image, const juce::String& name) {
        const auto file = juce::File(folder).getChildFile(name);
        file.deleteFile();
        juce::FileOutputStream stream(file);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(image, stream));
    };
    write(sheet, "self-painted-keys.png");
    write(sheet.rescaled(sheet.getWidth() * zoom, sheet.getHeight() * zoom, juce::Graphics::lowResamplingQuality), "self-painted-keys@4x.png");
}
