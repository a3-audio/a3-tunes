// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The shot's tiles after the decision of 2026-12-18: 4 AZIMUTH (CIRCLE right, CIRCLE left, CROSS, SCATTER, STEADY, the
// SPEED pot, NEW SEED) and 6 ELEVATION (LIFT, SWELL, HIGH, DIVE, STEADY, the RATE pot; no curve). Every key writes
// existing fields of a shot, only the ones it names.
#include "ui/EditPage.h"
#include "ui/ShotFields.h"
#include "ui/ShotSettings.h"

#include <gtest/gtest.h>

#include <limits>

namespace
{
using Azimuth = ShotSettings::Azimuth;
using Elevation = ShotSettings::Elevation;
constexpr Azimuth allAzimuths[] = {Azimuth::circleRight, Azimuth::circleLeft, Azimuth::cross, Azimuth::scatter, Azimuth::steady};
constexpr Elevation allElevations[] = {Elevation::lift, Elevation::swell, Elevation::high, Elevation::dive, Elevation::steady};
constexpr int line = 26;
const auto degree = juce::String::fromUTF8("\xc2\xb0");

std::vector<juce::TextButton*> keysOf(juce::Component& box)
{
    std::vector<juce::TextButton*> out;
    for (auto* child : box.getChildren())
        if (auto* key = dynamic_cast<juce::TextButton*>(child))
            out.push_back(key);
    return out;
}

ShotSettings::Shown shownWith(a3t::Shape shape, bool reversed = false)
{
    ShotSettings::Shown shown;
    shown.shape = shape;
    shown.reversed = reversed;
    shown.enabled = true;
    shown.accent = juce::Colours::orange;
    return shown;
}

// What a press hands the window.
ShotFields pressed(ShotSettings& box, juce::TextButton& key)
{
    ShotFields got;
    int calls = 0;
    box.onFields = [&](const ShotFields& fields) {
        got = fields;
        ++calls;
    };
    key.onClick();
    EXPECT_EQ(calls, 1) << key.getButtonText() << ": one press, one set of fields";
    return got;
}

using OptionalDegrees = std::optional<std::optional<double>>;
const OptionalDegrees untouched = std::nullopt;
OptionalDegrees setTo(double degrees) { return std::optional<double>(degrees); }
const OptionalDegrees setUnset = std::optional<double>();
} // namespace

TEST(ShotSettings, TheTilesAreAzimuthAndElevation)
{
    ShotSettings box;
    box.show(shownWith(a3t::Shape::orbit));
    EXPECT_EQ(box.captions(), juce::StringArray({"AZIMUTH", "ELEVATION"}));
    auto shown = shownWith(a3t::Shape::orbit);
    shown.isNew = true;
    box.show(shown);
    EXPECT_EQ(box.captions(), juce::StringArray({"AZIMUTH (NEW)", "ELEVATION (NEW)"}));
}

// "4 buttons für bewegungsmuster und ein pot für speed": REVERSE is gone (the two CIRCLE keys carry the direction),
// RISE has no key of its own (STEADY writes it); the curve, BASE, DEPTH and INVERT are gone (the presets cover them).
TEST(ShotSettings, NoReverseRiseInvertOrHeightPotsLeft)
{
    ShotSettings box;
    for (auto* key : keysOf(box))
        for (const auto* word : {"REVERSE", "RISE", "ORBIT", "INVERT", "SCAT"})
            EXPECT_FALSE(key->getButtonText().contains(word) && key->getButtonText() != "SCATTER") << key->getButtonText();
    int pots = 0;
    for (auto* child : box.getChildren())
        if (dynamic_cast<juce::Slider*>(child) != nullptr)
            ++pots;
    EXPECT_EQ(pots, 2) << "SPEED and RATE only";
    EXPECT_EQ(keysOf(box).size(), 11u) << "five AZIMUTH keys, NEW SEED, five ELEVATION keys";
}

// Each AZIMUTH key writes exactly its fields: the shape, the direction where it has one, and nothing of the height
// unless STEADY has to keep the height as it was (an unset depth would let RISE climb to its 60 degrees).
TEST(ShotSettings, EachAzimuthKeyWritesExactlyItsFields)
{
    ShotSettings box;
    auto shown = shownWith(a3t::Shape::scat);
    shown.elevDepth = 30.0;
    box.show(shown);

    const auto right = pressed(box, box.azimuthKey(Azimuth::circleRight));
    EXPECT_EQ(right.shape, std::optional<a3t::Shape>(a3t::Shape::orbit));
    EXPECT_EQ(right.reversed, std::optional<bool>(false)) << "CIRCLE right: not reversed (azimuth falls: clockwise)";
    EXPECT_FALSE(right.speed.has_value());
    EXPECT_EQ(right.elevDepth, untouched);
    EXPECT_EQ(right.elevBase, untouched);

    const auto left = pressed(box, box.azimuthKey(Azimuth::circleLeft));
    EXPECT_EQ(left.shape, std::optional<a3t::Shape>(a3t::Shape::orbit));
    EXPECT_EQ(left.reversed, std::optional<bool>(true)) << "CIRCLE left: reversed";

    const auto cross = pressed(box, box.azimuthKey(Azimuth::cross));
    EXPECT_EQ(cross.shape, std::optional<a3t::Shape>(a3t::Shape::ping)) << "CROSS is the file's ping";
    EXPECT_EQ(cross.reversed, std::optional<bool>(false)) << "front, back, left, right as it always hopped";

    const auto scatter = pressed(box, box.azimuthKey(Azimuth::scatter));
    EXPECT_EQ(scatter.shape, std::optional<a3t::Shape>(a3t::Shape::scat));
    EXPECT_EQ(scatter.reversed, std::optional<bool>(false));
    EXPECT_FALSE(scatter.speed.has_value()) << "the speed is the pot's";

    const auto steady = pressed(box, box.azimuthKey(Azimuth::steady));
    EXPECT_EQ(steady.shape, std::optional<a3t::Shape>(a3t::Shape::rise)) << "the one shape that never moves the azimuth";
    EXPECT_EQ(steady.reversed, std::optional<bool>(false));
    EXPECT_EQ(steady.speed, std::optional<a3t::NoteValue>(a3t::defaultRate(a3t::Shape::rise))) << "RISE ignores the speed: its default";
    EXPECT_EQ(steady.elevDepth, untouched) << "a depth set stays: the height does what it did";
    for (const auto& fields : {right, left, cross, scatter, steady})
    {
        EXPECT_FALSE(fields.elevRate.has_value());
        EXPECT_FALSE(fields.elevInvert.has_value());
    }

    shown.elevDepth.reset();
    box.show(shown);
    EXPECT_EQ(pressed(box, box.azimuthKey(Azimuth::steady)).elevDepth, setTo(0.0))
        << "unset: depth 0 holds the height where it was, RISE's own climb would lift it";
}

TEST(ShotSettings, TheLitAzimuthKeyFollowsTheShot)
{
    ShotSettings box;
    const auto lit = [&box] {
        std::vector<Azimuth> out;
        for (auto key : allAzimuths)
            if (box.azimuthKey(key).getToggleState())
                out.push_back(key);
        return out;
    };
    box.show(shownWith(a3t::Shape::orbit));
    EXPECT_EQ(lit(), std::vector<Azimuth>{Azimuth::circleRight});
    box.show(shownWith(a3t::Shape::orbit, true));
    EXPECT_EQ(lit(), std::vector<Azimuth>{Azimuth::circleLeft});
    box.show(shownWith(a3t::Shape::ping, true));
    EXPECT_EQ(lit(), std::vector<Azimuth>{Azimuth::cross}) << "an old reversed CROSS is still CROSS";
    EXPECT_TRUE(box.azimuthFoot().contains("reversed")) << box.azimuthFoot();
    box.show(shownWith(a3t::Shape::scat));
    EXPECT_EQ(lit(), std::vector<Azimuth>{Azimuth::scatter});
    auto rise = shownWith(a3t::Shape::rise);
    rise.elevDepth = 40.0;
    box.show(rise);
    EXPECT_EQ(lit(), std::vector<Azimuth>{Azimuth::steady}) << "RISE never turns: the azimuth is steady";
    EXPECT_FALSE(box.speedPot().isEnabled()) << "RISE ignores the speed";
    box.show(shownWith(a3t::Shape::ping));
    EXPECT_TRUE(box.speedPot().isEnabled());
}

// The four presets and STEADY are values of the fields the engine already plays (elevBase, elevDepth, elevInvert;
// STEADY also unsets elevRate). The RATE pot keeps elevRate.
TEST(ShotSettings, EachElevationKeyWritesExactlyItsFields)
{
    ShotSettings box;
    box.show(shownWith(a3t::Shape::orbit));
    struct Want
    {
        Elevation key;
        OptionalDegrees base, depth;
        bool invert;
    };
    for (const auto& want : {Want{Elevation::lift, setUnset, setTo(30.0), false}, Want{Elevation::swell, setUnset, setTo(60.0), false},
                             Want{Elevation::high, setTo(60.0), setTo(0.0), false}, Want{Elevation::dive, setTo(60.0), setTo(60.0), true},
                             Want{Elevation::steady, setUnset, setTo(0.0), false}})
    {
        const auto& key = box.elevationKey(want.key);
        const auto fields = pressed(box, box.elevationKey(want.key));
        EXPECT_EQ(fields.elevBase, want.base) << key.getButtonText();
        EXPECT_EQ(fields.elevDepth, want.depth) << key.getButtonText();
        EXPECT_EQ(fields.elevInvert, std::optional<bool>(want.invert)) << key.getButtonText();
        EXPECT_FALSE(fields.shape.has_value()) << key.getButtonText() << ": the azimuth is the other tile's";
        EXPECT_FALSE(fields.reversed.has_value());
        EXPECT_FALSE(fields.speed.has_value());
        using Rate = std::optional<std::optional<a3t::NoteValue>>;
        EXPECT_EQ(fields.elevRate, want.key == Elevation::steady ? Rate(std::optional<a3t::NoteValue>()) : Rate()) << key.getButtonText();
    }
}

TEST(ShotSettings, TheLitElevationKeyFollowsTheShot)
{
    for (auto key : allElevations)
    {
        ShotFields fields = ShotSettings::elevationFields(key);
        auto shown = shownWith(a3t::Shape::orbit);
        applyFields(fields, shown);
        shown.elevRate = a3t::NoteValue::twoBars;
        EXPECT_EQ(ShotSettings::elevationLit(shown.shape, shown.elevBase, shown.elevDepth, shown.elevInvert), std::optional<Elevation>(key));
        ShotSettings box;
        box.show(shown);
        for (auto other : allElevations)
            EXPECT_EQ(box.elevationKey(other).getToggleState(), other == key) << box.elevationKey(other).getButtonText();
    }
    EXPECT_EQ(ShotSettings::elevationLit(a3t::Shape::orbit, std::nullopt, std::nullopt, false), std::optional<Elevation>(Elevation::steady))
        << "nothing set on CIRCLE: the height holds";
    EXPECT_EQ(ShotSettings::elevationLit(a3t::Shape::rise, std::nullopt, std::nullopt, false), std::nullopt)
        << "an old RISE climbs to its own top: no preset";
}

// SCATTER keeps its own random height 0-45 degrees (MotionLite: a base does not hold it): STEADY and HIGH would do
// nothing there, so they are greyed out.
TEST(ShotSettings, ScatterGreysOutElevationSteadyAndHigh)
{
    ShotSettings box;
    box.show(shownWith(a3t::Shape::scat));
    EXPECT_FALSE(box.elevationKey(Elevation::steady).isEnabled());
    EXPECT_FALSE(box.elevationKey(Elevation::high).isEnabled());
    EXPECT_TRUE(box.elevationKey(Elevation::lift).isEnabled());
    EXPECT_TRUE(box.elevationKey(Elevation::swell).isEnabled());
    EXPECT_TRUE(box.elevationKey(Elevation::dive).isEnabled());
    EXPECT_TRUE(box.azimuthKey(Azimuth::steady).isEnabled()) << "AZIMUTH STEADY is never greyed";
    for (auto shape : {a3t::Shape::orbit, a3t::Shape::ping, a3t::Shape::rise})
    {
        box.show(shownWith(shape));
        EXPECT_TRUE(box.elevationKey(Elevation::steady).isEnabled()) << (int)shape;
        EXPECT_TRUE(box.elevationKey(Elevation::high).isEnabled()) << (int)shape;
    }
}

// A shot from before the presets (BASE 35, DEPTH 25, INVERT, RATE 2 bars) shows its real values in the foot, lights no
// preset, and the keys still take it over.
TEST(ShotSettings, OldHeightValuesShowInTheFootAndStayEditable)
{
    ShotSettings box;
    auto shown = shownWith(a3t::Shape::ping, true);
    shown.elevBase = 35.0;
    shown.elevDepth = 25.0;
    shown.elevInvert = true;
    shown.elevRate = a3t::NoteValue::twoBars;
    box.show(shown);
    for (auto key : allElevations)
        EXPECT_FALSE(box.elevationKey(key).getToggleState()) << box.elevationKey(key).getButtonText();
    const auto foot = box.elevationFoot();
    EXPECT_TRUE(foot.contains("35" + degree)) << foot;
    EXPECT_TRUE(foot.contains("25" + degree)) << foot;
    EXPECT_TRUE(foot.contains("down")) << foot;
    EXPECT_TRUE(foot.contains("2 bars")) << foot;
    EXPECT_EQ(box.rateText(), "2 bars");
    EXPECT_TRUE(box.elevationKey(Elevation::lift).isEnabled());
    EXPECT_EQ(pressed(box, box.elevationKey(Elevation::lift)).elevBase, setUnset) << "a preset takes the base back";

    auto rise = shownWith(a3t::Shape::rise);
    box.show(rise);
    EXPECT_TRUE(box.elevationFoot().contains("60" + degree)) << "an old RISE: up to its own 60, " << box.elevationFoot();
}

// Speeds are note values (2026-12-20): the SPEED pot steps through all of them, shortest first, and shows the value
// as a DJ says it; a double-tap gives the shape's default back (a lap a bar, a hop a beat).
TEST(ShotSettings, TheSpeedPotStepsTheNoteValuesAndShowsThem)
{
    const auto steps = ShotSettings::speedSteps();
    ASSERT_EQ(steps.size(), a3t::allNoteValues().size());
    EXPECT_EQ(steps.front(), a3t::NoteValue::thirtySecondTriplet);
    EXPECT_EQ(steps.back(), a3t::NoteValue::eightBars);

    ShotSettings box;
    auto shown = shownWith(a3t::Shape::orbit);
    shown.speed = a3t::NoteValue::eighthTriplet;
    box.show(shown);
    EXPECT_EQ(box.speedText(), "1/8T");
    EXPECT_EQ(box.speedPot().getValue(), (double)a3t::indexOf(a3t::NoteValue::eighthTriplet));
    shown.speed = a3t::NoteValue::halfDotted;
    box.show(shown);
    EXPECT_EQ(box.speedText(), "1/2.");
    shown.speed = a3t::NoteValue::twoBars;
    box.show(shown);
    EXPECT_EQ(box.speedText(), "2 bars");

    std::vector<a3t::NoteValue> speeds;
    box.onSpeedChoice = [&speeds](a3t::NoteValue speed) { speeds.push_back(speed); };
    box.speedPot().setValue((double)a3t::indexOf(a3t::NoteValue::quarter), juce::sendNotificationSync);
    box.speedPot().onDoubleTap();
    box.show(shownWith(a3t::Shape::ping));
    box.speedPot().onDoubleTap();
    EXPECT_EQ(speeds, (std::vector<a3t::NoteValue>{a3t::NoteValue::quarter, a3t::NoteValue::oneBar, a3t::NoteValue::quarter}))
        << "a CIRCLE laps once a bar, a CROSS hops every beat";
}

// The RATE pot: its first step is SHOT (unset: one wave across the shot, as RISE rises once), then every note value.
TEST(ShotSettings, TheRatePotStepsFromOnceAShotThroughTheNoteValuesAndResetsToShot)
{
    const auto steps = ShotSettings::rateSteps();
    ASSERT_EQ(steps.size(), a3t::allNoteValues().size() + 1);
    EXPECT_FALSE(steps.front().has_value());
    EXPECT_EQ(steps[1], std::optional<a3t::NoteValue>(a3t::NoteValue::thirtySecondTriplet));

    ShotSettings box;
    box.show(shownWith(a3t::Shape::orbit));
    EXPECT_EQ(box.rateText(), "SHOT");
    EXPECT_EQ(box.ratePot().getValue(), 0.0);
    std::vector<std::optional<a3t::NoteValue>> rates;
    box.onRate = [&rates](std::optional<a3t::NoteValue> rate) { rates.push_back(rate); };
    box.ratePot().setValue(1.0 + a3t::indexOf(a3t::NoteValue::oneBar), juce::sendNotificationSync);
    box.ratePot().onDoubleTap();
    EXPECT_EQ(rates, (std::vector<std::optional<a3t::NoteValue>>{a3t::NoteValue::oneBar, std::nullopt}));
    auto shown = shownWith(a3t::Shape::orbit);
    shown.elevRate = a3t::NoteValue::sixteenthDotted;
    box.show(shown);
    EXPECT_EQ(box.rateText(), "1/16.");
    EXPECT_EQ(box.ratePot().getValue(), 1.0 + a3t::indexOf(a3t::NoteValue::sixteenthDotted));
}

// Every word fits its key at the keys' own letter size at the smallest and the largest screen, and the two STEADY
// keys sit at the same place in their tiles.
TEST(ShotSettings, EveryWordFitsItsKeyAtTheKeysOwnLetterSize)
{
    for (const auto size : {juce::Point<int>{1366, 768}, juce::Point<int>{1920, 1080}})
    {
        const auto l = editpage::layoutFor(juce::Rectangle<int>(0, 0, size.x, size.y), line);
        ShotSettings box;
        box.setKeys(l.keys);
        box.setTiles({l.tile(editpage::Tile::motion), l.tile(editpage::Tile::height)});
        box.show(shownWith(a3t::Shape::orbit));
        const auto own = editpage::keyFont(l.keys, {}, std::numeric_limits<int>::max()).getHeight();
        for (auto* key : keysOf(box))
        {
            const auto text = key->getButtonText();
            ASSERT_FALSE(key->getBounds().isEmpty()) << text;
            EXPECT_FLOAT_EQ(editpage::keyFont(l.keys, text, key->getWidth()).getHeight(), own)
                << text << " fits its key unshrunk at " << size.x << "x" << size.y << " (" << key->getWidth() << " wide)";
            EXPECT_FLOAT_EQ(key->getLookAndFeel().getTextButtonFont(*key, key->getHeight()).getHeight(), own) << text;
        }
        for (auto key : allAzimuths)
            EXPECT_TRUE(box.tileArea(0).contains(box.azimuthKey(key).getBounds()));
        for (auto key : allElevations)
            EXPECT_TRUE(box.tileArea(1).contains(box.elevationKey(key).getBounds()));
        EXPECT_TRUE(box.tileArea(0).contains(box.speedPot().getBounds()));
        EXPECT_TRUE(box.tileArea(1).contains(box.ratePot().getBounds()));
        const auto azimuthSteady = box.azimuthKey(Azimuth::steady).getBounds() - box.tileArea(0).getPosition();
        const auto elevationSteady = box.elevationKey(Elevation::steady).getBounds() - box.tileArea(1).getPosition();
        EXPECT_EQ(azimuthSteady.getY(), elevationSteady.getY()) << "STEADY on the same row in both tiles";
        EXPECT_EQ(azimuthSteady.getX(), elevationSteady.getX()) << "and at the tiles' left";
    }
}
