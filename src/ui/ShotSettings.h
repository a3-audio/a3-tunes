// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeskLook.h"
#include "EditPage.h"
#include "HeightCurve.h"

#include <a3t/Model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

// The shot's four tiles of the EDIT page's workflow row (mockup tunes-edit-workflow, 2026-12-17), left to right:
// 3 LENGTH (< bars > and the lengths 1/4 to 8, the foot saying where the shot ends), 4 MOTION (ORBIT CROSS RISE SCAT;
// under a line REVERSE and NEW SEED, the foot naming the motion), 5 SPEED (a pot over the speed set, 1/2x and 2x keys)
// and 6 HEIGHT (the curve the stem's elevation follows, the BASE, DEPTH and RATE pots and INVERT). A pot shows the value
// in force: dimmed while it is the shape's own, bright once the user set it; a tap on its name gives the shape's own
// back. Its fields never change: it shows the selected shot's values, or (`isNew`) the defaults the next new shot gets,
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

    // A label a tap acts on: a pot's name (reset).
    class TapLabel : public juce::Label
    {
    public:
        std::function<void()> onTap;
        void mouseUp(const juce::MouseEvent&) override;
    };

    ShotSettings();
    ~ShotSettings() override;

    void setKeys(const editpage::Keys&);
    // The four tiles in the parent's coordinates: the component takes the area they span.
    void setTiles(const std::array<juce::Rectangle<int>, 4>&);
    void show(const Shown&);
    const Shown& shown() const { return last; }

    // The lengths the preset keys give, shortest first (1/4 to 8 bars).
    static std::vector<double> lengthPresets();
    // The speed set the SPEED and RATE pots step through (1/4 to 4).
    static std::vector<double> speedSteps();

    juce::TextButton& shapeKey(a3t::Shape shape) { return shapeButtons[(size_t)shape]; }
    juce::TextButton& slowerKey() { return slowerButton; } // 1/2x
    juce::TextButton& fasterKey() { return fasterButton; } // 2x
    juce::TextButton& shorterKey() { return shorterButton; }
    juce::TextButton& longerKey() { return longerButton; }
    juce::TextButton& lengthKey(size_t preset) { return presetButtons[preset]; }
    juce::TextButton& reverseKey() { return reverseButton; }
    juce::TextButton& newSeedKey() { return newSeedButton; }
    juce::TextButton& invertKey() { return invertButton; }
    juce::Slider& speedPot() { return speedSlider; }
    juce::Slider& pot(Pot p) { return *pots()[(size_t)p]; }
    TapLabel& potName(Pot p) { return potNames[(size_t)p]; }
    juce::String potText(Pot p) const { return potValues[(size_t)p].getText(); }
    // The pot shows the shape's own value (dimmed).
    bool potDimmed(Pot) const;
    juce::String lengthText() const { return lengthLabel.getText(); }
    juce::String speedText() const { return speedLabel.getText(); }
    juce::String motionText() const; // MOTION's foot: "ORBIT · forward · seed 4821"
    // The four tiles' names, left to right ("LENGTH (NEW)" for the defaults).
    juce::StringArray captions() const;

    std::function<void(a3t::Shape)> onShape;
    std::function<void(bool slower)> onSpeed;
    std::function<void(double speed)> onSpeedChoice;
    std::function<void(double bars)> onBars;
    std::function<void()> onShorter, onLonger, onNewSeed;
    std::function<void(bool reversed)> onDirection;
    std::function<void(std::optional<double> degrees)> onBase, onDepth; // none: back to the shape's own
    std::function<void(double speedStep)> onRate;
    std::function<void(bool invert)> onInvert;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    std::vector<juce::TextButton*> allKeys();
    std::array<juce::Slider*, 3> pots() { return {&baseSlider, &depthSlider, &rateSlider}; }
    void setUpPot(juce::Slider&, const juce::String& tip, double maximum);
    void paintCurve(juce::Graphics&) const;
    void layLength(juce::Rectangle<int> body);
    void layMotion(juce::Rectangle<int> body);
    void laySpeed(juce::Rectangle<int> body);
    void layHeight(juce::Rectangle<int> body);

    editpage::Keys keys;
    editpage::KeyLook keyLook; // before the keys that use it: it goes last
    Shown last;
    desk::KnobLook knobLook; // before the pots that use it: it goes last
    std::array<juce::Rectangle<int>, 4> tiles; // local
    juce::Slider speedSlider, baseSlider, depthSlider, rateSlider;
    std::array<TapLabel, 3> potNames;
    std::array<juce::Label, 3> potValues;
    juce::TextButton invertButton{"INVERT"};
    std::array<juce::TextButton, 4> shapeButtons;
    std::array<juce::TextButton, 6> presetButtons;
    juce::TextButton slowerButton, fasterButton, shorterButton, longerButton, reverseButton, newSeedButton{"NEW SEED"};
    juce::Label speedName, speedLabel, lengthLabel, barsLabel;
    juce::Rectangle<int> curveArea, motionLine;

    JUCE_DECLARE_NON_COPYABLE(ShotSettings)
};
