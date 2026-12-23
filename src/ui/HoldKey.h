// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// A key that acts only after it has been held (the tag editor's HOLD TO DELETE, mockup tunes-tag-editor 3): pressed,
// its face fills from the left over `holdMs`; let go before, nothing happens; held through, onFire runs once, still
// under the finger. With holdMs 0 it is a plain key (a tap fires), for what costs nothing to redo. A key
// like every other with red letters, the held part red: it is the destructive key of its panel. Every size is a share of its height.
class HoldKey : public juce::Button, private juce::Timer
{
public:
    explicit HoldKey(const juce::String& text);
    ~HoldKey() override;

    void setHoldMs(int);
    int holdMs() const { return hold; }
    // 0..1 while held; 0 at rest.
    float progress() const;
    // The timer's step: fires once the hold is complete. Public for the tests, which drive the clock.
    void tick();

    std::function<void()> onFire;
    // Milliseconds; the tests replace it.
    std::function<double()> clock = [] { return juce::Time::getMillisecondCounterHiRes(); };

    void paintButton(juce::Graphics&, bool highlighted, bool down) override;

private:
    static void paintHeldPart(juce::Graphics&, juce::Rectangle<float> bounds, float share);
    void buttonStateChanged() override;
    void clicked() override;
    void timerCallback() override { tick(); }

    int hold = 1000;
    double pressedAt = -1.0;
    bool fired = false;
};
