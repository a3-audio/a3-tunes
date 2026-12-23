// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// The look of the whole app, set as JUCE's default (TunesLookAsDefault): every TextButton is a raised key, so are a combo
// box, a scrollbar's thumb and a table's header; a text field is a well; a menu's rows wear the lists' selector (ListRow.h).
// An owner says what its key means, never how it looks: `buttonOnColourId` is the colour it lights up in, or a dark
// grey for "you are here"; a `buttonColourId` with a colour in it is a key that is always lit (LISTEN, DONE).
// Looks for one kind of control (the knobs', the keys' letter sizes) derive from it, so they keep its keys.
class TunesLook : public juce::LookAndFeel_V4
{
public:
    // Set on a key and true: the dark half of its blink. The owner keeps the beat and repaints the key.
    static const juce::Identifier blinkDark;
    // Set on a key and true: it looks disabled and wears a small lock, but takes a press, which says why.
    static const juce::Identifier locked;
    // Set on a key and true: its text is one sign (+), which may take the key's whole width.
    static const juce::Identifier sign;
    // Set on a text field and true: it stands in a list, whose ground is as dark as a field, so it has a line at rest.
    static const juce::Identifier inList;

    TunesLook();

    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour& ground, bool over, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool over, bool down) override;

    // ---- TunesLookControls.cpp ----
    void fillTextEditorBackground(juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline(juce::Graphics&, int width, int height, juce::TextEditor&) override;
    // What goes over a field: a line while it is typed into, a quiet one in a list, a veil while it is disabled.
    static void paintFieldState(juce::Graphics&, juce::Rectangle<float> field, bool typing, bool enabled, bool inAList);

    void drawComboBox(juce::Graphics&, int width, int height, bool down, int, int, int, int, juce::ComboBox&) override;
    juce::Label* createComboBoxTextBox(juce::ComboBox&) override;

    void drawPopupMenuBackgroundWithOptions(juce::Graphics&, int width, int height, const juce::PopupMenu::Options&) override;
    void drawPopupMenuItemWithOptions(juce::Graphics&, const juce::Rectangle<int>& area, bool highlighted,
                                      const juce::PopupMenu::Item&, const juce::PopupMenu::Options&) override;
    int getPopupMenuBorderSizeWithOptions(const juce::PopupMenu::Options&) override { return 0; } // rows reach the edges
    void preparePopupMenuWindow(juce::Component&) override;

    void drawScrollbar(juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool vertical, int thumbStart,
                       int thumbSize, bool over, bool down) override;
    void drawTableHeaderBackground(juce::Graphics&, juce::TableHeaderComponent&) override;
    void drawTableHeaderColumn(juce::Graphics&, juce::TableHeaderComponent&, const juce::String& name, int id, int width,
                               int height, bool over, bool down, int flags) override;
    void drawTooltip(juce::Graphics&, const juce::String& text, int width, int height) override;

private:
    void setControlColours();
};

// TunesLook as the default look while it lives. It outlives every component: a window goes before it.
class TunesLookAsDefault
{
public:
    TunesLookAsDefault() { juce::LookAndFeel::setDefaultLookAndFeel(&look); }
    ~TunesLookAsDefault() { juce::LookAndFeel::setDefaultLookAndFeel(nullptr); }

private:
    TunesLook look;

    JUCE_DECLARE_NON_COPYABLE(TunesLookAsDefault)
};
