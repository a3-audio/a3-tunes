// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EditPage.h"

#include <a3t/Model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>

// The EDIT page's settings box (mockup tunes-edit-3d, 2026-12-12): SHAPE (ORBIT CROSS RISE SCAT) | LENGTH /
// SPEED (two steppers alike: < x1 > slower to the left, faster to the right, and the length's < 4 BARS >, the
// keys LIVE's 3D tile has) | DIRECTION (FORWARD REVERSE, NEW SEED and the seed). Its fields never change: it shows the
// selected shot's values, or (`isNew`) the defaults the next new shot gets, the captions then saying (NEW).
// It shows what it is told; the window decides what a press changes.
class ShotSettings : public juce::Component
{
public:
    struct Shown
    {
        a3t::Shape shape = a3t::Shape::orbit;
        double bars = 4.0;
        double speed = 1.0;
        bool reversed = false;
        std::optional<std::uint64_t> seed; // none: a random one for each new shot
        bool isNew = false;   // the defaults for the next new shot, not an event's values
        bool enabled = false; // the keys take presses
    };

    ShotSettings();
    ~ShotSettings() override;

    void setKeys(const editpage::Keys&);
    void show(const Shown&);
    const Shown& shown() const { return last; }

    juce::TextButton& shapeKey(a3t::Shape shape) { return shapeButtons[(size_t)shape]; }
    juce::TextButton& slowerKey() { return slowerButton; }
    juce::TextButton& fasterKey() { return fasterButton; }
    juce::TextButton& shorterKey() { return shorterButton; }
    juce::TextButton& longerKey() { return longerButton; }
    juce::TextButton& forwardKey() { return forwardButton; }
    juce::TextButton& reverseKey() { return reverseButton; }
    juce::TextButton& newSeedKey() { return newSeedButton; }
    juce::String lengthText() const { return lengthLabel.getText(); }
    juce::String speedText() const { return speedLabel.getText(); }
    juce::Rectangle<int> speedReadoutBounds() const { return speedLabel.getBounds(); }
    juce::Rectangle<int> lengthReadoutBounds() const { return lengthLabel.getBounds(); }
    juce::String seedText() const { return seedLabel.getText(); }
    // The three sections' captions, left to right ("SHAPE (NEW)" for the defaults).
    juce::StringArray captions() const;

    std::function<void(a3t::Shape)> onShape;
    std::function<void(bool slower)> onSpeed;
    std::function<void()> onShorter, onLonger, onNewSeed;
    std::function<void(bool reversed)> onDirection;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    std::vector<juce::TextButton*> allKeys();

    editpage::Keys keys;
    editpage::KeyLook keyLook; // before the keys that use it: it goes last
    Shown last;
    std::array<juce::TextButton, 4> shapeButtons;
    juce::TextButton slowerButton, fasterButton, shorterButton, longerButton, forwardButton{"FORWARD"}, reverseButton{"REVERSE"},
        newSeedButton{"NEW SEED"};
    juce::Label speedLabel, lengthLabel, seedLabel;
    std::array<juce::Rectangle<int>, 3> captionAreas;
    std::array<juce::Rectangle<int>, 2> separators;

    JUCE_DECLARE_NON_COPYABLE(ShotSettings)
};
