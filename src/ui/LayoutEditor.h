// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <AllRadDesign.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>

// What the layout editor starts from and where it saves.
struct LayoutEditTarget
{
    juce::File source;       // the layout to start from; empty: a new one (IEM's own example table)
    juce::String sourceName; // as the layout list names it
    bool sourceIsOwn = false; // one of Tunes' own: saving under its name replaces it
    juce::File root;          // Tunes' own layouts, ~/.config/a3-tunes/layouts
};

// A speaker layout designed in IEM's own AllRADecoder editor (a3::AllRadDesigner, as a3-core's SPEAKERS
// page hosts it), with a bar above it: the layout's name, the sub and the crossover (SimpleDecoder's),
// Save, and a line that says what happened in plain words. Only the main zone. Save designs the decoder
// with IEM and writes the layout as A3 Core stores one (main.decoder.json, main.parameters.json,
// variant.json) under `root` (a3::saveZoneVariant: staged, read back, then renamed into place; a layout
// that does not load is never left behind). It never writes anywhere else: a layout of A3 Core's is a
// start, saved as a new layout of Tunes' own. Saving one of Tunes' own under its own name replaces it
// whole (a3::replaceZoneVariant). After a save the editor edits what it saved.
class LayoutEditor : public juce::Component
{
public:
    explicit LayoutEditor(LayoutEditTarget);
    ~LayoutEditor() override;

    // After a save: the layout's folder, and whether it replaced one of the same name.
    std::function<void(const juce::File& saved, bool replaced)> onSaved;

    // What the controls do, callable from a test.
    void setLoudspeakers(const std::vector<a3::Loudspeaker>&); // as if typed into IEM's table
    void enterName(const juce::String&);
    void chooseSub(int channel); // 0: no sub
    void setCrossover(float hz);
    bool pressSave(); // true when saved

    juce::String name() const;
    int subChannel() const { return sub; }
    float crossover() const { return crossoverHz; }
    juce::String message() const;
    bool messageIsProblem() const { return problem; }
    const LayoutEditTarget& target() const { return editing; }
    juce::AudioProcessorEditor* iemEditor() { return editor.get(); }

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void load();
    void say(const juce::String&, bool isProblem);
    juce::String introduction() const;

    LayoutEditTarget editing;
    a3::AllRadDesigner designer;
    juce::var baseParameters; // the start's main.parameters.json (or a3-core's shipped ones)
    int sub = 0;
    float crossoverHz = 150.0f;
    bool problem = false;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    juce::Label nameCaption{{}, "Name"}, subCaption{{}, "Sub"}, crossoverCaption{{}, "Crossover"}, messageLabel;
    juce::TextEditor nameField;
    juce::ComboBox subBox;
    juce::Slider crossoverSlider{juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight};
    juce::TextButton saveButton{"Save"};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LayoutEditor)
};

// The window around it; closing it asks the owner (onClose) to delete it.
class LayoutEditorWindow : public juce::DocumentWindow
{
public:
    explicit LayoutEditorWindow(LayoutEditTarget);
    LayoutEditor& editor() { return *content; }
    void closeButtonPressed() override;

    std::function<void()> onClose;

private:
    LayoutEditor* content = nullptr; // owned by the window

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LayoutEditorWindow)
};
