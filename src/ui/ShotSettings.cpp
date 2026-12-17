// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ShotSettings.h"

#include "Palette.h"
#include "ShotKeys.h"

#include <algorithm>
#include <cmath>

namespace
{
const std::array<const char*, 4> shapeWords{"ORBIT", "CROSS", "RISE", "SCAT"}; // CROSS is the file's ping
const std::array<const char*, 4> tileWords{"LENGTH", "MOTION", "SPEED", "HEIGHT"};
const std::array<const char*, 3> potWords{"BASE", "DEPTH", "RATE"};
const std::vector<double> presets{0.25, 0.5, 1.0, 2.0, 4.0, 8.0};
const std::vector<double> steps{0.25, 0.5, 1.0, 2.0, 4.0}; // the speed set: the SPEED and RATE pots are its index
constexpr double maxHeightDegrees = 90.0;
constexpr float dimAlpha = 0.45f;      // a pot at the shape's own value
constexpr float stepperKeys = 1.6f;    // LENGTH's < > and its number, in keys
constexpr float stepperKeyShare = 0.27f; // < and >, of the row's width
constexpr float barsWordShare = 0.25f; // BARS under the number, of the stepper's height
constexpr float shapeKeys = 1.4f;      // MOTION's shape keys, in keys
constexpr float speedPotKeys = 2.2f;   // SPEED's pot, in keys at most
constexpr float speedPotOfWidth = 0.62f;
constexpr float curveKeys = 1.4f;      // HEIGHT's curve, in keys
constexpr float heightPotKeys = 1.3f;  // HEIGHT's pots, in keys at most
constexpr float invertShare = 0.24f;   // INVERT, of HEIGHT's body
constexpr float nameShare = 0.32f, valueShare = 0.42f; // a pot's name and value lines, of a key's height
constexpr float letterOfLine = 0.9f;
constexpr int curveSamples = 96;

size_t indexIn(const std::vector<double>& set, double value)
{
    const auto at = std::find(set.begin(), set.end(), value);
    return at == set.end() ? (size_t)std::distance(set.begin(), std::find(set.begin(), set.end(), 1.0)) : (size_t)(at - set.begin());
}

juce::String degreesText(double degrees)
{
    return juce::String(juce::roundToInt(degrees)) + juce::String::fromUTF8("\xc2\xb0");
}

juce::String timesText(double speed)
{
    return juce::String::fromUTF8("\xc3\x97") + ShotKeys::bareSpeed(speed);
}
} // namespace

void ShotSettings::TapLabel::mouseUp(const juce::MouseEvent&)
{
    if (onTap && isEnabled())
        onTap();
}

std::vector<double> ShotSettings::lengthPresets()
{
    return presets;
}

std::vector<double> ShotSettings::speedSteps()
{
    return steps;
}

ShotSettings::ShotSettings()
{
    const std::array<const char*, 4> shapeTips{"ORBIT: the stem circles; the speed sets the laps",
                                               "CROSS: the stem hops from side to side, a hop per beat at x1",
                                               "RISE: the stem climbs and narrows", "SCAT: the stem hops to places the seed picks"};
    for (size_t i = 0; i < shapeButtons.size(); ++i)
    {
        shapeButtons[i].setButtonText(shapeWords[i]);
        shapeButtons[i].setTooltip(shapeTips[i]);
        shapeButtons[i].onClick = [this, i] {
            if (onShape)
                onShape((a3t::Shape)i);
        };
    }
    for (size_t i = 0; i < presetButtons.size(); ++i)
    {
        presetButtons[i].setButtonText(ShotKeys::bareLength(presets[i]));
        presetButtons[i].setTooltip("The shot lasts " + ShotKeys::lengthName(presets[i]));
        presetButtons[i].onClick = [this, i] {
            if (onBars)
                onBars(presets[i]);
        };
    }
    slowerButton.setButtonText(juce::String::fromUTF8("\xc2\xbd\xc3\x97"));
    fasterButton.setButtonText(juce::String::fromUTF8("2\xc3\x97"));
    slowerButton.setTooltip("Half the speed");
    fasterButton.setTooltip("Twice the speed");
    slowerButton.onClick = [this] {
        if (onSpeed)
            onSpeed(true);
    };
    fasterButton.onClick = [this] {
        if (onSpeed)
            onSpeed(false);
    };
    shorterButton.setButtonText(juce::String::fromUTF8("\xe2\x97\x80"));
    longerButton.setButtonText(juce::String::fromUTF8("\xe2\x96\xb6"));
    shorterButton.setTooltip("Shorter");
    longerButton.setTooltip("Longer");
    shorterButton.onClick = [this] {
        if (onShorter)
            onShorter();
    };
    longerButton.onClick = [this] {
        if (onLonger)
            onLonger();
    };
    reverseButton.setButtonText(juce::String::fromUTF8("\xe2\x86\xbb REVERSE"));
    reverseButton.setTooltip("The shot runs backwards: ORBIT turns the other way, CROSS hops in reverse");
    newSeedButton.setTooltip("A new random seed: another pattern of the same shape");
    reverseButton.onClick = [this] {
        if (onDirection)
            onDirection(!last.reversed);
    };
    newSeedButton.onClick = [this] {
        if (onNewSeed)
            onNewSeed();
    };
    invertButton.setTooltip("Upside down: the wave runs down from the base (two stems inverted against each other move in counter-phase)");
    invertButton.onClick = [this] {
        if (onInvert)
            onInvert(!last.elevInvert);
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
    setUpPot(speedSlider, "SPEED: how fast the shape runs against the beat", (double)steps.size() - 1);
    setUpPot(baseSlider, "BASE: the elevation the wave starts from, 0 to 90 degrees", maxHeightDegrees);
    setUpPot(depthSlider, "DEPTH: how far the wave lifts the stem above its base; 0 is none", maxHeightDegrees);
    setUpPot(rateSlider, "RATE: cycles of the wave across the shot (a speed step)", (double)steps.size() - 1);
    const auto stepOf = [](const juce::Slider& pot) {
        return steps[(size_t)juce::jlimit(0, (int)steps.size() - 1, juce::roundToInt(pot.getValue()))];
    };
    speedSlider.onValueChange = [this, stepOf] {
        if (onSpeedChoice)
            onSpeedChoice(stepOf(speedSlider));
    };
    baseSlider.onValueChange = [this] {
        if (onBase)
            onBase(baseSlider.getValue());
    };
    depthSlider.onValueChange = [this] {
        if (onDepth)
            onDepth(depthSlider.getValue());
    };
    rateSlider.onValueChange = [this, stepOf] {
        if (onRate)
            onRate(stepOf(rateSlider));
    };
    // A tap on a pot's name gives the shape's own value back.
    potNames[(size_t)Pot::base].onTap = [this] {
        if (onBase)
            onBase(std::nullopt);
    };
    potNames[(size_t)Pot::depth].onTap = [this] {
        if (onDepth)
            onDepth(std::nullopt);
    };
    potNames[(size_t)Pot::rate].onTap = [this] {
        if (onRate)
            onRate(1.0);
    };
    for (size_t i = 0; i < potNames.size(); ++i)
    {
        potNames[i].setText(potWords[i], juce::dontSendNotification);
        potNames[i].setTooltip(juce::String("Tap: ") + potWords[i] + " back to the shape's own");
        potNames[i].setColour(juce::Label::textColourId, palette::textDim);
        potValues[i].setInterceptsMouseClicks(false, false);
    }
    speedName.setText("SPEED", juce::dontSendNotification);
    speedName.setColour(juce::Label::textColourId, palette::textDim);
    barsLabel.setText("BARS", juce::dontSendNotification);
    barsLabel.setColour(juce::Label::textColourId, palette::textDim);
    for (auto* label : std::initializer_list<juce::Label*>{&speedName, &speedLabel, &lengthLabel, &barsLabel, &potNames[0], &potNames[1],
                                                           &potNames[2], &potValues[0], &potValues[1], &potValues[2]})
    {
        label->setJustificationType(juce::Justification::centred);
        if (label != &potNames[0] && label != &potNames[1] && label != &potNames[2])
            label->setInterceptsMouseClicks(false, false);
        addAndMakeVisible(label);
    }
    speedLabel.setColour(juce::Label::textColourId, palette::text);
    show({});
}

ShotSettings::~ShotSettings()
{
    for (auto* key : allKeys())
        key->setLookAndFeel(nullptr);
    for (auto* p : {&speedSlider, &baseSlider, &depthSlider, &rateSlider})
        p->setLookAndFeel(nullptr);
}

std::vector<juce::TextButton*> ShotSettings::allKeys()
{
    std::vector<juce::TextButton*> out;
    for (auto& key : shapeButtons)
        out.push_back(&key);
    for (auto& key : presetButtons)
        out.push_back(&key);
    out.insert(out.end(), {&slowerButton, &fasterButton, &shorterButton, &longerButton, &reverseButton, &newSeedButton, &invertButton});
    return out;
}

juce::StringArray ShotSettings::captions() const
{
    juce::StringArray out;
    for (const auto* word : tileWords)
        out.add(juce::String(word) + (last.isNew ? " (NEW)" : ""));
    return out;
}

bool ShotSettings::potDimmed(Pot p) const
{
    switch (p)
    {
    case Pot::base: return last.height.baseOwn;
    case Pot::depth: return last.height.depthOwn;
    case Pot::rate: return last.height.rateOwn;
    }
    return false;
}

juce::String ShotSettings::motionText() const
{
    const auto dot = juce::String::fromUTF8(" \xc2\xb7 ");
    return juce::String(shapeWords[(size_t)last.shape]) + dot + (last.reversed ? "reversed" : "forward") + dot + "seed "
           + (last.seed ? juce::String(*last.seed) : juce::String("new"));
}

void ShotSettings::setKeys(const editpage::Keys& newKeys)
{
    keys = newKeys;
    resized();
    repaint();
}

void ShotSettings::setTiles(const std::array<juce::Rectangle<int>, 4>& inParent)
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

void ShotSettings::setUpPot(juce::Slider& p, const juce::String& tip, double maximum)
{
    p.setLookAndFeel(&knobLook);
    p.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    p.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    p.setRange(0.0, maximum, 1.0);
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
    for (size_t i = 0; i < shapeButtons.size(); ++i)
        shapeButtons[i].setToggleState(shown.enabled && (size_t)shown.shape == i, juce::dontSendNotification);
    for (size_t i = 0; i < presetButtons.size(); ++i)
        presetButtons[i].setToggleState(shown.enabled && presets[i] == shown.bars, juce::dontSendNotification);
    reverseButton.setToggleState(shown.enabled && shown.reversed, juce::dontSendNotification);
    invertButton.setToggleState(shown.enabled && shown.elevInvert, juce::dontSendNotification);
    // A new shot's seed is drawn when it is added: nothing to renew before.
    newSeedButton.setEnabled(shown.enabled && !shown.isNew);
    lengthLabel.setText(ShotKeys::bareLength(shown.bars), juce::dontSendNotification);
    lengthLabel.setColour(juce::Label::textColourId, shown.enabled ? shown.accent : palette::textDim);
    speedLabel.setText(timesText(shown.speed), juce::dontSendNotification);
    speedSlider.setValue((double)indexIn(steps, shown.speed), juce::dontSendNotification);
    baseSlider.setValue(juce::jlimit(0.0, maxHeightDegrees, shown.height.base), juce::dontSendNotification);
    depthSlider.setValue(juce::jlimit(0.0, maxHeightDegrees, std::abs(shown.height.depth)), juce::dontSendNotification);
    rateSlider.setValue((double)indexIn(steps, shown.height.rate), juce::dontSendNotification);
    potValues[(size_t)Pot::base].setText(degreesText(shown.height.base), juce::dontSendNotification);
    potValues[(size_t)Pot::depth].setText(degreesText(shown.height.depth), juce::dontSendNotification);
    potValues[(size_t)Pot::rate].setText(timesText(shown.height.rate), juce::dontSendNotification);
    for (auto* p : {&speedSlider, &baseSlider, &depthSlider, &rateSlider})
    {
        p->setEnabled(shown.enabled);
        p->setColour(juce::Slider::rotarySliderFillColourId, shown.accent);
    }
    for (size_t i = 0; i < potValues.size(); ++i)
    {
        const auto dim = potDimmed((Pot)i);
        pots()[i]->setAlpha(dim ? dimAlpha : 1.0f);
        potValues[i].setColour(juce::Label::textColourId, dim || !shown.enabled ? palette::textDim : palette::text);
        potNames[i].setEnabled(shown.enabled);
    }
    repaint();
}

void ShotSettings::paintCurve(juce::Graphics& g) const
{
    g.setColour(palette::background);
    g.fillRoundedRectangle(curveArea.toFloat(), (float)keys.gap * 0.6f);
    const auto area = curveArea.toFloat().reduced((float)keys.gap * 0.5f);
    g.setColour(palette::outline);
    g.drawHorizontalLine(juce::roundToInt(area.getCentreY()), area.getX(), area.getRight());
    if (last.curve.size() < 2)
        return;
    juce::Path path;
    for (size_t i = 0; i < last.curve.size(); ++i)
    {
        const auto x = area.getX() + area.getWidth() * (float)i / (float)(last.curve.size() - 1);
        const auto y = area.getBottom() - area.getHeight() * juce::jlimit(0.0f, 1.0f, last.curve[i] / (float)maxHeightDegrees);
        i == 0 ? path.startNewSubPath(x, y) : path.lineTo(x, y);
    }
    g.setColour(last.enabled ? last.accent : palette::textDim);
    g.strokePath(path, juce::PathStrokeType(std::max(1.5f, (float)keys.gap * 0.5f), juce::PathStrokeType::curved));
}

void ShotSettings::paint(juce::Graphics& g)
{
    const auto words = captions();
    const std::array<const char*, 4> numbers{"3", "4", "5", "6"};
    for (size_t i = 0; i < tiles.size(); ++i)
        editpage::paintTile(g, tiles[i], keys, numbers[i], words[(int)i]);
    editpage::paintFoot(g, tiles[0], keys, last.lengthFoot);
    editpage::paintFoot(g, tiles[1], keys, motionText());
    editpage::paintFoot(g, tiles[3], keys, juce::String::fromUTF8("dim: the shape's own \xc2\xb7 tap a name to reset"));
    g.setColour(palette::outline);
    g.fillRect(motionLine);
    paintCurve(g);
}

// LENGTH: < the number > over the six lengths.
void ShotSettings::layLength(juce::Rectangle<int> body)
{
    auto stepper = body.removeFromTop(juce::roundToInt(stepperKeys * (float)keys.height));
    const auto keyWidth = juce::roundToInt((float)stepper.getWidth() * stepperKeyShare);
    shorterButton.setBounds(stepper.removeFromLeft(keyWidth));
    longerButton.setBounds(stepper.removeFromRight(keyWidth));
    barsLabel.setBounds(stepper.removeFromBottom(juce::roundToInt((float)stepper.getHeight() * barsWordShare)));
    lengthLabel.setBounds(stepper);
    lengthLabel.setFont(juce::FontOptions((float)stepper.getHeight() * letterOfLine, juce::Font::bold));
    barsLabel.setFont(juce::FontOptions((float)barsLabel.getHeight() * letterOfLine));
    body.removeFromTop(keys.height / 2);
    auto row = body.removeFromTop(keys.height);
    const auto width = (row.getWidth() - (int)(presetButtons.size() - 1) * keys.gap / 2) / (int)presetButtons.size();
    for (auto& key : presetButtons)
    {
        key.setBounds(row.removeFromLeft(width));
        row.removeFromLeft(keys.gap / 2);
    }
}

// MOTION: the shapes two by two; under a line REVERSE and NEW SEED.
void ShotSettings::layMotion(juce::Rectangle<int> body)
{
    const auto halves = [this](juce::Rectangle<int> row) {
        auto left = row.removeFromLeft((row.getWidth() - keys.gap) / 2);
        row.removeFromLeft(keys.gap);
        return std::pair{left, row};
    };
    const auto shapeHeight = juce::roundToInt(shapeKeys * (float)keys.height);
    const auto [orbit, cross] = halves(body.removeFromTop(shapeHeight));
    body.removeFromTop(keys.gap);
    const auto [rise, scat] = halves(body.removeFromTop(shapeHeight));
    shapeKey(a3t::Shape::orbit).setBounds(orbit);
    shapeKey(a3t::Shape::ping).setBounds(cross);
    shapeKey(a3t::Shape::rise).setBounds(rise);
    shapeKey(a3t::Shape::scat).setBounds(scat);
    const auto [reverse, renew] = halves(body.removeFromBottom(keys.height));
    reverseButton.setBounds(reverse);
    newSeedButton.setBounds(renew);
    body.removeFromBottom(keys.gap);
    motionLine = body.removeFromBottom(1);
}

// SPEED: the pot, its name and value, over 1/2x and 2x.
void ShotSettings::laySpeed(juce::Rectangle<int> body)
{
    auto keysRow = body.removeFromBottom(keys.height);
    slowerButton.setBounds(keysRow.removeFromLeft((keysRow.getWidth() - keys.gap) / 2));
    keysRow.removeFromLeft(keys.gap);
    fasterButton.setBounds(keysRow);
    body.removeFromBottom(keys.gap);
    const auto nameHeight = juce::roundToInt((float)keys.height * nameShare);
    const auto valueHeight = juce::roundToInt((float)keys.height * valueShare);
    const auto side = std::min({juce::roundToInt((float)body.getWidth() * speedPotOfWidth),
                                juce::roundToInt(speedPotKeys * (float)keys.height), body.getHeight() - nameHeight - valueHeight});
    auto column = body.withSizeKeepingCentre(body.getWidth(), side + nameHeight + valueHeight);
    speedSlider.setBounds(column.removeFromTop(side).withSizeKeepingCentre(side, side));
    speedName.setBounds(column.removeFromTop(nameHeight));
    speedLabel.setBounds(column);
    speedName.setFont(juce::FontOptions((float)nameHeight * letterOfLine));
    speedLabel.setFont(juce::FontOptions((float)valueHeight * letterOfLine, juce::Font::bold));
}

// HEIGHT: the curve over the three pots (name and value under each) and INVERT at their right.
void ShotSettings::layHeight(juce::Rectangle<int> body)
{
    curveArea = body.removeFromTop(juce::roundToInt(curveKeys * (float)keys.height));
    body.removeFromTop(keys.gap);
    auto invertColumn = body.removeFromRight(juce::roundToInt((float)body.getWidth() * invertShare));
    invertButton.setBounds(invertColumn.removeFromTop(keys.height));
    body.removeFromRight(keys.gap);
    const auto nameHeight = juce::roundToInt((float)keys.height * nameShare);
    const auto valueHeight = juce::roundToInt((float)keys.height * valueShare);
    const auto columnWidth = body.getWidth() / 3;
    const auto side = std::min({columnWidth, juce::roundToInt(heightPotKeys * (float)keys.height), body.getHeight() - nameHeight - valueHeight});
    for (size_t i = 0; i < potNames.size(); ++i)
    {
        auto column = body.removeFromLeft(columnWidth).withHeight(side + nameHeight + valueHeight);
        pots()[i]->setBounds(column.removeFromTop(side).withSizeKeepingCentre(side, side));
        potNames[i].setBounds(column.removeFromTop(nameHeight));
        potValues[i].setBounds(column);
        potNames[i].setFont(juce::FontOptions((float)nameHeight * letterOfLine));
        potValues[i].setFont(juce::FontOptions((float)valueHeight * letterOfLine, juce::Font::bold));
    }
}

void ShotSettings::resized()
{
    if (keys.height <= 0 || tiles[0].isEmpty())
        return;
    const auto body = [this](size_t i) { return editpage::tileBody(tiles[i], keys).withTrimmedBottom(keys.foot + keys.gap); };
    layLength(body(0));
    layMotion(body(1));
    laySpeed(editpage::tileBody(tiles[2], keys));
    layHeight(body(3));
    keyLook.letterHeight = editpage::keyFont(keys, "NEW SEED", newSeedButton.getWidth()).getHeight();
    for (auto* key : allKeys())
        key->repaint();
}
