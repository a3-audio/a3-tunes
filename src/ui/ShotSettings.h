// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeskLook.h"
#include "DoubleTap.h"
#include "EditPage.h"
#include "HeightCurve.h"

#include <a3t/Model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

// The shot's two full-high tiles of the EDIT page's workflow row (mockup tunes-edit-workflow, 2026-12-17; feedback
// 2026-12-18: 3 LENGTH is its own half-high tile, LengthTile, and 5 SPEED's pot went into MOTION), left to right:
// 4 MOTION (ORBIT CROSS RISE SCAT with the SPEED pot over the speed set beside them; under a line REVERSE and NEW SEED,
// the foot naming the motion) and 6 HEIGHT (the curve the stem's elevation follows, the BASE, DEPTH and RATE pots and INVERT). A pot shows the value
// in force: dimmed while it is the shape's own, bright once the user set it; a double-tap on a pot gives its default
// back (SPEED x1, BASE and DEPTH the shape's own, RATE x1). Its fields never change: it shows the selected shot's values, or (`isNew`) the defaults the next new shot gets,
// the tiles' names then saying (NEW). It shows what it is told; the window decides what a press changes.
class ShotSettings : public juce::Component
{
public:
    enum class Pot
    {
        base,
        depth,
        rate
    };

    struct Shown
    {
        a3t::Shape shape = a3t::Shape::orbit;
        double bars = 4.0;
        double speed = 1.0;
        bool reversed = false;
        std::optional<double> elevBase, elevDepth; // none: the shape's own
        double elevRate = 1.0;                     // a speed step: cycles of the wave across the shot
        bool elevInvert = false;
        std::optional<std::uint64_t> seed; // none: a random one for each new shot
        heightcurve::InForce height;       // the pots' values in force
        std::vector<float> curve;          // the stem's elevation across the shot, degrees
        juce::String lengthFoot;           // "ends bar 42.1"
        juce::Colour accent;               // the editor's stem: lit keys, the pots' arcs, the curve
        bool isNew = false;   // the defaults for the next new shot, not an event's values
        bool enabled = false; // the keys take presses
    };

    ShotSettings();
    ~ShotSettings() override;

    void setKeys(const editpage::Keys&);
    // MOTION and HEIGHT in the parent's coordinates: the component takes the area they span.
    void setTiles(const std::array<juce::Rectangle<int>, 2>&);
    void show(const Shown&);
    const Shown& shown() const { return last; }
    // A tile's area in the component, left to right.
    juce::Rectangle<int> tileArea(size_t tile) const { return tiles[tile]; }

    // The lengths 3 LENGTH's pot steps through, shortest first (1/4 to 8 bars): LengthTile's.
    static std::vector<double> lengthPresets();
    // The speed set the SPEED and RATE pots step through (1/4 to 4).
    static std::vector<double> speedSteps();

    juce::TextButton& shapeKey(a3t::Shape shape) { return shapeButtons[(size_t)shape]; }
    juce::TextButton& reverseKey() { return reverseButton; }
    juce::TextButton& newSeedKey() { return newSeedButton; }
    juce::TextButton& invertKey() { return invertButton; }
    ResetPot& speedPot() { return speedSlider; }
    ResetPot& pot(Pot p) { return *pots()[(size_t)p]; }
    juce::String potText(Pot p) const { return potValues[(size_t)p].getText(); }
    // The pot shows the shape's own value (dimmed).
    bool potDimmed(Pot) const;
    juce::String speedText() const { return speedLabel.getText(); }
    juce::String motionText() const; // MOTION's foot: "ORBIT · forward · seed 4821"
    // The two tiles' names, left to right ("MOTION (NEW)" for the defaults).
    juce::StringArray captions() const;

    std::function<void(a3t::Shape)> onShape;
    std::function<void(double speed)> onSpeedChoice;
    std::function<void()> onNewSeed;
    std::function<void(bool reversed)> onDirection;
    std::function<void(std::optional<double> degrees)> onBase, onDepth; // none: back to the shape's own
    std::function<void(double speedStep)> onRate;
    std::function<void(bool invert)> onInvert;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    std::vector<juce::TextButton*> allKeys();
    std::array<ResetPot*, 3> pots() { return {&baseSlider, &depthSlider, &rateSlider}; }
    void setUpPot(juce::Slider&, const juce::String& tip, double maximum);
    void paintCurve(juce::Graphics&) const;
    void layMotion(juce::Rectangle<int> body);
    void laySpeed(juce::Rectangle<int> column);
    void layHeight(juce::Rectangle<int> body);

    editpage::Keys keys;
    editpage::KeyLook keyLook; // before the keys that use it: it goes last
    Shown last;
    desk::KnobLook knobLook; // before the pots that use it: it goes last
    std::array<juce::Rectangle<int>, 2> tiles; // local: MOTION, HEIGHT
    ResetPot speedSlider, baseSlider, depthSlider, rateSlider;
    std::array<juce::Label, 3> potNames;
    std::array<juce::Label, 3> potValues;
    juce::TextButton invertButton{"INVERT"};
    std::array<juce::TextButton, 4> shapeButtons;
    juce::TextButton reverseButton, newSeedButton{"NEW SEED"};
    juce::Label speedName, speedLabel;
    juce::Rectangle<int> curveArea, motionLine;

    JUCE_DECLARE_NON_COPYABLE(ShotSettings)
};
