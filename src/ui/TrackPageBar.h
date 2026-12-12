// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

// The STEM and GRID pages' toolbar (mockup tunes-pages-stem-grid-cue, the bar of every editor page): one box in
// the panel colour, the page's title at its left, then the page's keys in labelled sections, the section's name
// written upwards at its left and a thin line between sections. Every size is a share of the bar's height (the
// mockup's 50 units: 10 padding, 6 gap, keys 70 wide); a key's width is given in keys. Keys that do not fit
// narrow together, the gaps stay.
class TrackPageBar : public juce::Component
{
public:
    TrackPageBar() = default;

    // The bar's height for the window's line.
    static int heightFor(int lineHeight);

    void setTitle(const juce::String&);
    juce::String title() const { return titleText; }
    // The keys added after it belong to a section of this name; an empty name: a section without a label.
    void addSection(const juce::String& name);
    juce::TextButton& addKey(const juce::String& text, const juce::String& tip, float widthInKeys = 1.0f);
    // Any other control in a key's place (the BPM field), owned by the caller.
    void addControl(juce::Component&, float widthInKeys);

    // A lit key (SAVE while there is something to save), in the selection's colour.
    static void setLit(juce::TextButton&, bool);

    // Where section `index`'s label is drawn, for a test.
    juce::Rectangle<int> sectionLabelArea(int index) const;
    int sectionCount() const { return (int)sections.size(); }

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct Item
    {
        juce::Component* component = nullptr;
        float widthInKeys = 1.0f;
    };
    struct Section
    {
        juce::String name;
        std::vector<Item> items;
        juce::Rectangle<int> label;
        int separatorX = -1; // the line before it; -1: none
    };

    juce::String titleText;
    juce::Rectangle<int> titleArea;
    std::vector<Section> sections;
    std::vector<std::unique_ptr<juce::TextButton>> keys;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TrackPageBar)
};
