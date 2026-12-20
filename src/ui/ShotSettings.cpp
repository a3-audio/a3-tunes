// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ShotSettings.h"

#include "LengthTile.h"
#include "Palette.h"
#include "ShotKeys.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
using Azimuth = ShotSettings::Azimuth;
using Elevation = ShotSettings::Elevation;

const std::array<juce::String, 5> azimuthWords{juce::String::fromUTF8("CIRCLE \xe2\x86\xbb"), juce::String::fromUTF8("CIRCLE \xe2\x86\xba"),
                                               "CROSS", "SCATTER", "STEADY"};
const std::array<const char*, 5> elevationWords{"LIFT", "SWELL", "HIGH", "DIVE", "STEADY"};
const std::array<const char*, 2> tileWords{"AZIMUTH", "ELEVATION"};
const std::array<const char*, 2> tileBadges{"4", "6"}; // the numbers keep their places: 5 SPEED went into 4
constexpr double riseTopDegrees = 60.0; // RISE's own top while its depth is unset (motionlite's riseTop)
constexpr float patternKeys = 1.4f;     // a pattern or preset key's height, in keys
constexpr float potColumnShare = 0.3f;  // a tile's pot column, of its body's width
constexpr float potKeys = 2.2f;         // a pot, in keys at most
constexpr float nameShare = 0.32f, valueShare = 0.42f; // a pot's name and value lines, of a key's height
constexpr float letterOfLine = 0.9f;

// The pots' positions: SPEED is a note value's index; RATE is 0 for SHOT (unset), else 1 + the note value's index.
double ratePosition(std::optional<a3t::NoteValue> rate)
{
    return rate ? 1.0 + a3t::indexOf(*rate) : 0.0;
}

template <typename T> T stepAt(const std::vector<T>& steps, const juce::Slider& pot)
{
    return steps[(size_t)juce::jlimit(0, (int)steps.size() - 1, juce::roundToInt(pot.getValue()))];
}

juce::String rateWord(std::optional<a3t::NoteValue> rate)
{
    return rate ? juce::String(a3t::noteValueText(*rate)) : juce::String("SHOT");
}

juce::String degreesText(double degrees)
{
    return juce::String(juce::roundToInt(degrees)) + juce::String::fromUTF8("\xc2\xb0");
}


} // namespace

std::vector<double> ShotSettings::lengthPresets()
{
    return LengthTile::presets();
}

std::vector<a3t::NoteValue> ShotSettings::speedSteps()
{
    const auto& all = a3t::allNoteValues();
    return {all.begin(), all.end()};
}

std::vector<std::optional<a3t::NoteValue>> ShotSettings::rateSteps()
{
    std::vector<std::optional<a3t::NoteValue>> steps{std::nullopt};
    for (const auto value : a3t::allNoteValues())
        steps.push_back(value);
    return steps;
}

// What each key writes, all of them existing fields of a3t::Event (a3-mkv-format Events.h), played by motionlite:
//   AZIMUTH      shape  reversed  speed  elevDepth          what the room hears
//   CIRCLE right orbit  false     -      -                  turns clockwise (the azimuth falls), a lap per `speed`
//   CIRCLE left  orbit  true      -      -                  the same, counter-clockwise
//   CROSS        ping   false     -      -                  jumps front, back, left, right, a hop per `speed`
//   SCATTER      scat   false     -      -                  random hops, each at its own random height 0-45
//   STEADY       rise   false     dflt   0 if it was unset  RISE never moves the azimuth; ignores speed and reversed
// The ELEVATION presets: a wave from `elevBase` (unset: the start's height) by `elevDepth` (down with `elevInvert`),
// a wave per `elevRate` note value, unset one across the shot (the RATE pot; the presets leave it). On RISE (AZIMUTH
// STEADY) the same values shape its
// climb, which falls back over the last (at most) four beats of each cycle.
//   ELEVATION    elevBase  elevDepth  elevInvert  elevRate  what the room hears
//   LIFT         unset     30         false       -         lifts 30 above its start and back
//   SWELL        unset     60         false       -         swells 60 above its start and back
//   HIGH         60        0          false       -         stays up at 60
//   DIVE         60        60         true        -         from 60 down to the floor and back up
//   STEADY       unset     0          false       unset     holds its start's height
namespace
{
struct Preset
{
    std::optional<double> base;
    double depth;
    bool invert;
};
constexpr double liftDegrees = 30.0, swellDegrees = 60.0, highDegrees = 60.0;
const std::array<Preset, 5> presets{Preset{std::nullopt, liftDegrees, false}, Preset{std::nullopt, swellDegrees, false},
                                    Preset{highDegrees, 0.0, false}, Preset{highDegrees, highDegrees, true},
                                    Preset{std::nullopt, 0.0, false}};

bool same(std::optional<double> a, std::optional<double> b)
{
    return a.has_value() == b.has_value() && (!a || std::abs(*a - *b) < 1e-6);
}
} // namespace

ShotFields ShotSettings::azimuthFields(Azimuth key, std::optional<double> elevDepth)
{
    ShotFields fields;
    fields.reversed = key == Azimuth::circleLeft;
    switch (key)
    {
    case Azimuth::circleRight:
    case Azimuth::circleLeft: fields.shape = a3t::Shape::orbit; break;
    case Azimuth::cross: fields.shape = a3t::Shape::ping; break;
    case Azimuth::scatter: fields.shape = a3t::Shape::scat; break;
    case Azimuth::steady:
        fields.shape = a3t::Shape::rise;
        fields.speed = a3t::defaultRate(a3t::Shape::rise);
        // RISE climbs to its own 60 while the depth is unset: 0 keeps the height doing what it did.
        if (!elevDepth)
            fields.elevDepth = std::optional<double>(0.0);
        break;
    }
    return fields;
}

ShotFields ShotSettings::elevationFields(Elevation key)
{
    const auto& preset = presets[(size_t)key];
    ShotFields fields;
    fields.elevBase = preset.base;
    fields.elevDepth = std::optional<double>(preset.depth);
    fields.elevInvert = preset.invert;
    if (key == Elevation::steady)
        fields.elevRate.emplace(std::nullopt); // set: once a shot
    return fields;
}

std::optional<Azimuth> ShotSettings::azimuthLit(a3t::Shape shape, bool reversed)
{
    switch (shape)
    {
    case a3t::Shape::orbit: return reversed ? Azimuth::circleLeft : Azimuth::circleRight;
    case a3t::Shape::ping: return Azimuth::cross; // an old reversed CROSS too: the foot says so
    case a3t::Shape::scat: return Azimuth::scatter;
    case a3t::Shape::rise: return Azimuth::steady; // RISE never moves the azimuth, whatever its height does
    }
    return std::nullopt;
}

std::optional<Elevation> ShotSettings::elevationLit(a3t::Shape shape, std::optional<double> base, std::optional<double> depth, bool invert)
{
    // Unset on CIRCLE and CROSS: no wave, the height holds; on RISE its own climb, on SCATTER its random height.
    const auto holdsWhenUnset = shape == a3t::Shape::orbit || shape == a3t::Shape::ping;
    if (!base && !depth && holdsWhenUnset)
        return Elevation::steady;
    if (!depth)
        return std::nullopt;
    for (size_t i = 0; i < presets.size(); ++i)
    {
        const auto& preset = presets[i];
        // A depth of 0 moves nothing, whichever way it would.
        const auto invertMatters = std::abs(*depth) > 1e-6;
        if (same(base, preset.base) && same(depth, preset.depth) && (!invertMatters || invert == preset.invert))
            if (elevationUsable((Elevation)i, shape))
                return (Elevation)i;
    }
    return std::nullopt;
}

bool ShotSettings::elevationUsable(Elevation key, a3t::Shape shape)
{
    // SCATTER starts every hop at its own random height and ignores a base: STEADY and HIGH would change nothing.
    return shape != a3t::Shape::scat || (key != Elevation::steady && key != Elevation::high);
}

ShotSettings::ShotSettings()
{
    const std::array<const char*, 5> azimuthTips{"CIRCLE: the stem travels round the room clockwise; the speed sets the laps",
                                                 "CIRCLE: the stem travels round the room counter-clockwise; the speed sets the laps",
                                                 "CROSS: the stem jumps across the room on the beat, front, back, left, right",
                                                 "SCATTER: the stem hops to random places on the beat, each at its own random height",
                                                 "STEADY: the stem stays at its start position's azimuth"};
    const std::array<const char*, 5> elevationTips{"LIFT: the stem lifts 30 degrees above its start and comes back",
                                                   "SWELL: the stem swells 60 degrees above its start and comes back",
                                                   "HIGH: the stem stays up at 60 degrees",
                                                   "DIVE: the stem dives from 60 degrees to the floor and comes back up",
                                                   "STEADY: the stem stays at its start position's elevation"};
    for (size_t i = 0; i < azimuthButtons.size(); ++i)
    {
        azimuthButtons[i].setButtonText(azimuthWords[i]);
        azimuthButtons[i].setTooltip(azimuthTips[i]);
        azimuthButtons[i].onClick = [this, i] { press(azimuthFields((Azimuth)i, last.elevDepth)); };
        elevationButtons[i].setButtonText(elevationWords[i]);
        elevationButtons[i].setTooltip(elevationTips[i]);
        elevationButtons[i].onClick = [this, i] { press(elevationFields((Elevation)i)); };
    }
    newSeedButton.setTooltip("A new random seed: another pattern of the same kind");
    newSeedButton.onClick = [this] {
        if (onNewSeed)
            onNewSeed();
    };
    for (auto* key : allKeys())
    {
        key->setWantsKeyboardFocus(false);
        key->setColour(juce::TextButton::buttonColourId, palette::key);
        key->setColour(juce::TextButton::textColourOffId, palette::text);
        key->setColour(juce::TextButton::textColourOnId, palette::background);
        key->setLookAndFeel(&keyLook);
        addAndMakeVisible(key);
    }
    setUpPot(speedSlider, "SPEED: a lap (CIRCLE) or a hop (CROSS, SCATTER) per note value, 1/32 to 8 bars",
             speedSteps().size());
    setUpPot(rateSlider, "RATE: a wave of the height per note value; SHOT: one across the shot", rateSteps().size());
    speedSlider.onValueChange = [this] {
        if (onSpeedChoice)
            onSpeedChoice(stepAt(speedSteps(), speedSlider));
    };
    rateSlider.onValueChange = [this] {
        if (onRate)
            onRate(stepAt(rateSteps(), rateSlider));
    };
    // A double-tap gives a pot its default back: the shape's speed (a lap a bar, a hop a beat), one wave a shot.
    speedSlider.onDoubleTap = [this] {
        if (onSpeedChoice)
            onSpeedChoice(a3t::defaultRate(last.shape));
    };
    rateSlider.onDoubleTap = [this] {
        if (onRate)
            onRate(std::nullopt);
    };
    speedName.setText("SPEED", juce::dontSendNotification);
    rateName.setText("RATE", juce::dontSendNotification);
    for (auto* label : {&speedName, &speedLabel, &rateName, &rateLabel})
    {
        label->setJustificationType(juce::Justification::centred);
        label->setInterceptsMouseClicks(false, false);
        addAndMakeVisible(label);
    }
    speedName.setColour(juce::Label::textColourId, palette::textDim);
    rateName.setColour(juce::Label::textColourId, palette::textDim);
    speedLabel.setColour(juce::Label::textColourId, palette::text);
    rateLabel.setColour(juce::Label::textColourId, palette::text);
    show({});
}

ShotSettings::~ShotSettings()
{
    for (auto* key : allKeys())
        key->setLookAndFeel(nullptr);
    for (auto* p : {&speedSlider, &rateSlider})
        p->setLookAndFeel(nullptr);
}

std::vector<juce::TextButton*> ShotSettings::allKeys()
{
    std::vector<juce::TextButton*> out;
    for (auto& key : azimuthButtons)
        out.push_back(&key);
    out.push_back(&newSeedButton);
    for (auto& key : elevationButtons)
        out.push_back(&key);
    return out;
}

void ShotSettings::press(const ShotFields& fields)
{
    if (onFields)
        onFields(fields);
}

juce::StringArray ShotSettings::captions() const
{
    juce::StringArray out;
    for (const auto* word : tileWords)
        out.add(juce::String(word) + (last.isNew ? " (NEW)" : ""));
    return out;
}

juce::String ShotSettings::azimuthFoot() const
{
    const auto dot = juce::String::fromUTF8(" \xc2\xb7 ");
    const auto key = azimuthLit(last.shape, last.reversed).value_or(Azimuth::circleRight);
    if (key == Azimuth::steady)
        return "STEADY" + dot + "holds its start";
    auto text = azimuthWords[(size_t)key];
    if (key == Azimuth::cross && last.reversed)
        text += dot + "reversed"; // an old file's: no key writes it any more
    return text + dot + "seed " + (last.seed ? juce::String(*last.seed) : juce::String("new"));
}

// The values in force, as the engine plays them: a file's own BASE and DEPTH included.
juce::String ShotSettings::elevationFoot() const
{
    const auto dot = juce::String::fromUTF8(" \xc2\xb7 ");
    if (last.shape == a3t::Shape::scat && !last.elevDepth)
        return "random height";
    // SCATTER starts every hop at its own random height, a base or not.
    auto text = last.shape == a3t::Shape::scat ? juce::String("from random")
                : last.elevBase                ? "from " + degreesText(*last.elevBase)
                                               : juce::String("from start");
    if (!last.elevDepth && last.shape == a3t::Shape::rise)
        return text + dot + "up to " + degreesText(riseTopDegrees);
    const auto depth = last.elevDepth.value_or(0.0);
    if (std::abs(depth) < 1e-6)
        return text + dot + "held";
    return text + dot + (last.elevInvert ? "down " : "up ") + degreesText(depth) + dot + rateWord(last.elevRate);
}

void ShotSettings::setKeys(const editpage::Keys& newKeys)
{
    keys = newKeys;
    resized();
    repaint();
}

void ShotSettings::setTiles(const std::array<juce::Rectangle<int>, 2>& inParent)
{
    auto area = inParent[0];
    for (const auto& t : inParent)
        area = area.getUnion(t);
    for (size_t i = 0; i < tiles.size(); ++i)
        tiles[i] = inParent[i] - area.getPosition();
    if (getBounds() == area)
        resized();
    setBounds(area);
}

void ShotSettings::setUpPot(ResetPot& p, const juce::String& tip, size_t steps)
{
    p.setLookAndFeel(&knobLook);
    p.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    p.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    p.setRange(0.0, (double)steps - 1.0, 1.0);
    p.setTooltip(tip);
    p.setWantsKeyboardFocus(false);
    addAndMakeVisible(p);
}

void ShotSettings::show(const Shown& shown)
{
    last = shown;
    for (auto* key : allKeys())
    {
        key->setEnabled(shown.enabled);
        key->setColour(juce::TextButton::buttonOnColourId, shown.accent);
    }
    const auto azimuth = azimuthLit(shown.shape, shown.reversed);
    const auto elevation = elevationLit(shown.shape, shown.elevBase, shown.elevDepth, shown.elevInvert);
    for (size_t i = 0; i < azimuthButtons.size(); ++i)
    {
        azimuthButtons[i].setToggleState(shown.enabled && azimuth == (Azimuth)i, juce::dontSendNotification);
        elevationButtons[i].setToggleState(shown.enabled && elevation == (Elevation)i, juce::dontSendNotification);
        elevationButtons[i].setEnabled(shown.enabled && elevationUsable((Elevation)i, shown.shape));
    }
    // A new shot's seed is drawn when it is added: nothing to renew before.
    newSeedButton.setEnabled(shown.enabled && !shown.isNew);
    speedLabel.setText(a3t::noteValueText(shown.speed), juce::dontSendNotification);
    rateLabel.setText(rateWord(shown.elevRate), juce::dontSendNotification);
    speedSlider.setValue((double)a3t::indexOf(shown.speed), juce::dontSendNotification);
    rateSlider.setValue(ratePosition(shown.elevRate), juce::dontSendNotification);
    speedSlider.setEnabled(shown.enabled && shown.shape != a3t::Shape::rise);
    rateSlider.setEnabled(shown.enabled);
    for (auto* p : {&speedSlider, &rateSlider})
        p->setColour(juce::Slider::rotarySliderFillColourId, shown.accent);
    speedLabel.setColour(juce::Label::textColourId, speedSlider.isEnabled() ? palette::text : palette::textDim);
    rateLabel.setColour(juce::Label::textColourId, rateSlider.isEnabled() ? palette::text : palette::textDim);
    repaint();
}

void ShotSettings::paint(juce::Graphics& g)
{
    const auto words = captions();
    for (size_t i = 0; i < tiles.size(); ++i)
        editpage::paintTile(g, tiles[i], keys, tileBadges[i], words[(int)i]);
    editpage::paintFoot(g, tiles[0], keys, azimuthFoot());
    editpage::paintFoot(g, tiles[1], keys, elevationFoot());
    g.setColour(palette::outline);
    for (const auto& line : lines)
        g.fillRect(line);
}

void ShotSettings::layTile(juce::Rectangle<int> body, const std::array<juce::TextButton*, 4>& grid, ResetPot& pot, juce::Label& name,
                           juce::Label& value, juce::TextButton& bottomLeft, juce::TextButton* bottomRight, juce::Rectangle<int>& line)
{
    const auto halves = [this](juce::Rectangle<int> row) {
        auto left = row.removeFromLeft((row.getWidth() - keys.gap) / 2);
        row.removeFromLeft(keys.gap);
        return std::pair{left, row};
    };
    const auto [left, right] = halves(body.removeFromBottom(keys.height));
    bottomLeft.setBounds(left);
    if (bottomRight != nullptr)
        bottomRight->setBounds(right);
    body.removeFromBottom(keys.gap);
    line = body.removeFromBottom(1);
    body.removeFromBottom(keys.gap);

    auto column = body.removeFromRight(juce::roundToInt((float)body.getWidth() * potColumnShare));
    body.removeFromRight(keys.gap);
    const auto nameHeight = juce::roundToInt((float)keys.height * nameShare);
    const auto valueHeight = juce::roundToInt((float)keys.height * valueShare);
    const auto side = std::max(1, std::min({column.getWidth(), juce::roundToInt(potKeys * (float)keys.height),
                                            column.getHeight() - nameHeight - valueHeight}));
    auto stack = column.withSizeKeepingCentre(column.getWidth(), side + nameHeight + valueHeight);
    pot.setBounds(stack.removeFromTop(side).withSizeKeepingCentre(side, side));
    name.setBounds(stack.removeFromTop(nameHeight));
    value.setBounds(stack);
    name.setFont(juce::FontOptions((float)nameHeight * letterOfLine));
    value.setFont(juce::FontOptions((float)valueHeight * letterOfLine, juce::Font::bold));

    const auto keyHeight = std::min(juce::roundToInt(patternKeys * (float)keys.height), (body.getHeight() - keys.gap) / 2);
    const auto [a, b] = halves(body.removeFromTop(keyHeight));
    body.removeFromTop(keys.gap);
    const auto [c, d] = halves(body.removeFromTop(keyHeight));
    grid[0]->setBounds(a);
    grid[1]->setBounds(b);
    grid[2]->setBounds(c);
    grid[3]->setBounds(d);
}

void ShotSettings::resized()
{
    if (keys.height <= 0 || tiles[0].isEmpty())
        return;
    const auto body = [this](size_t i) { return editpage::tileBody(tiles[i], keys).withTrimmedBottom(keys.foot + keys.gap); };
    const auto az = [this](Azimuth k) { return &azimuthKey(k); };
    const auto el = [this](Elevation k) { return &elevationKey(k); };
    layTile(body(0), {az(Azimuth::circleRight), az(Azimuth::circleLeft), az(Azimuth::cross), az(Azimuth::scatter)}, speedSlider,
            speedName, speedLabel, azimuthKey(Azimuth::steady), &newSeedButton, lines[0]);
    layTile(body(1), {el(Elevation::lift), el(Elevation::swell), el(Elevation::high), el(Elevation::dive)}, rateSlider, rateName,
            rateLabel, elevationKey(Elevation::steady), nullptr, lines[1]);
    // One letter size for every key: the largest at which each word fits its key.
    auto letters = editpage::keyFont(keys, {}, std::numeric_limits<int>::max()).getHeight();
    for (auto* key : allKeys())
        letters = std::min(letters, editpage::keyFont(keys, key->getButtonText(), key->getWidth()).getHeight());
    keyLook.letterHeight = letters;
    for (auto* key : allKeys())
        key->repaint();
}
