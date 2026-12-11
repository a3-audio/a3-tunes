// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeskLook.h"
#include "Settings.h"
#include "SpeakerDecoder.h"
#include "SpeakerLayouts.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>
#include <vector>

// One of OUTPUT's zone chapters, MAIN or BOOTH, built the same for both (plan 2026-12-09): the heading, the
// layout ("Default (<name>)" first, then every layout found), Subwoofer and Crossover. No channel choice: the
// zone plays on its own JACK client, routed in PipeWire.
// - Subwoofer acts only where the layout has a sub; off, the zone has no sub port and the tops play full range.
// - Crossover (IEM's range, 20-300 Hz) acts only while a sub plays; it shows the layout's own value until
//   another is chosen, and the layout's own value chosen again is reported as 0 (it follows the layout).
// The chapter says what was chosen (onLayout, onSub, onCrossover); the panel saves and applies it, then
// shows the result again (show). Message thread only.
class ZoneChapter : public juce::Component
{
public:
    static constexpr int rows = 4;

    ZoneChapter(const juce::String& heading, float captionShare = 0.28f);
    ~ZoneChapter() override;

    struct Shown
    {
        std::vector<SpeakerLayout> layouts;
        ZoneSettings chosen;
        juce::String defaultName;                     // the layout "Default" plays; empty: none
        std::optional<SpeakerDecoder::Facts> facts;   // of the layout the zone decodes; none: cannot be read
        bool available = true;                        // false: no outputs here, nothing to choose
    };
    void show(const Shown&);

    std::function<void(bool)> onOn;
    std::function<void(const juce::File&)> onLayout; // empty: the default
    std::function<void(bool)> onSub;
    std::function<void(float)> onCrossover; // Hz; 0: the layout's own

    // What the controls do, callable from a test. Index in layoutChoices(); 0 is the default.
    void chooseLayout(int index);
    void chooseSub(bool);
    void chooseOn(bool);
    bool onShown() const { return onToggle.getToggleState(); }
    void chooseCrossover(float hz);

    juce::StringArray layoutChoices() const;
    int shownLayout() const;
    bool layoutSelectable() const;
    bool subShown() const;
    bool subSelectable() const;
    float crossoverShown() const;
    bool crossoverIsTheLayouts() const;
    bool crossoverSelectable() const;

    void resized() override;

private:
    float captionShare;
    juce::Label heading, layoutCaption{{}, "Layout"}, crossoverCaption{{}, "Crossover"}, crossoverNote;
    juce::ComboBox layoutBox;
    juce::ToggleButton onToggle{"On"}, subToggle{"Subwoofer"};
    juce::Slider crossover{juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxRight};
    desk::KnobLook knobLook; // JUCE's own knob is a dot at a row's height
    std::vector<SpeakerLayout> layouts;
    float layoutsOwnHz = 0.0f;
};
