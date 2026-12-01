// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LayoutEditor.h"

#include "Palette.h"

#include <ZoneFiles.h>

namespace
{
const juce::String playedZone = "main";
constexpr int noSubId = 1;
constexpr int highestSubChannel = 31;                              // the decoder's output limit (Layout.h)
constexpr double lowestCrossover = 20.0, highestCrossover = 300.0; // SimpleDecoder's range
// Shares of a row, the row a share of the default font, as in the Settings window.
constexpr float rowHeightPerFont = 1.9f;
constexpr float marginPerRow = 0.5f;
constexpr float fieldInsetPerRow = 0.0625f;
constexpr int messageRows = 2;
constexpr int openingWidth = 1100, openingHeight = 860; // shrunk to the screen

int rowHeight()
{
    return juce::roundToInt(juce::FontOptions().getHeight() * rowHeightPerFont);
}

const juce::String noiseText = "Test noise is played from A3 Core's SPEAKERS page; A3 Tunes does not play it.";
} // namespace

LayoutEditor::LayoutEditor(LayoutEditTarget target) : editing(std::move(target))
{
    for (auto* caption : {&nameCaption, &subCaption, &crossoverCaption})
    {
        caption->setColour(juce::Label::textColourId, palette::textDim);
        addAndMakeVisible(caption);
    }
    messageLabel.setJustificationType(juce::Justification::topLeft);
    messageLabel.setMinimumHorizontalScale(1.0f);
    addAndMakeVisible(messageLabel);

    nameField.setColour(juce::TextEditor::backgroundColourId, palette::background);
    nameField.setColour(juce::TextEditor::textColourId, palette::text);
    nameField.setColour(juce::TextEditor::outlineColourId, palette::outline);
    nameField.setTextToShowWhenEmpty("the layout's name, e.g. Club 5-1", palette::textDim);
    nameField.onReturnKey = [this] { pressSave(); };
    addAndMakeVisible(nameField);

    subBox.addItem("no sub", noSubId);
    for (int channel = 1; channel <= highestSubChannel; ++channel)
        subBox.addItem("channel " + juce::String(channel), noSubId + channel);
    subBox.onChange = [this] { chooseSub(subBox.getSelectedId() - noSubId); };
    addAndMakeVisible(subBox);

    crossoverSlider.setRange(lowestCrossover, highestCrossover, 1.0);
    crossoverSlider.setTextValueSuffix(" Hz");
    crossoverSlider.onValueChange = [this] { setCrossover((float)crossoverSlider.getValue()); };
    addAndMakeVisible(crossoverSlider);

    saveButton.onClick = [this] { pressSave(); };
    addAndMakeVisible(saveButton);

    designer.setNoiseHooks([this](int) { say(noiseText, false); }, [this](float, float) { say(noiseText, false); });
    load();
}

LayoutEditor::~LayoutEditor()
{
    editor.reset(); // before the designer it edits
}

// The start's table into IEM's processor and its parameters into the bar; a start that cannot be read
// leaves IEM's own example and says why.
void LayoutEditor::load()
{
    baseParameters = a3::defaultZoneParameters();
    juce::String loadProblem;
    if (editing.source != juce::File())
    {
        const auto decoderFile = editing.source.getChildFile(playedZone + ".decoder.json");
        const auto loaded = decoderFile.existsAsFile() ? designer.load(decoderFile.loadFileAsString())
                                                       : juce::Result::fail("there is no such file");
        if (loaded.failed())
            loadProblem = decoderFile.getFullPathName() + ": " + loaded.getErrorMessage();
        const auto parameters =
            juce::JSON::parse(editing.source.getChildFile(playedZone + ".parameters.json").loadFileAsString());
        if (parameters.getDynamicObject() != nullptr)
            baseParameters = parameters;
    }
    const auto crossover = a3::zoneCrossoverOf(baseParameters);
    // IEM's example dome has a loudspeaker on channel 1, where a3-core's parameters put the sub.
    chooseSub(editing.source == juce::File() ? 0 : crossover.subChannel);
    setCrossover(crossover.crossoverHz);
    nameField.setText(editing.sourceIsOwn ? editing.source.getFileName() : juce::String(), juce::dontSendNotification);

    editor = designer.createEditor(palette::panel);
    addAndMakeVisible(*editor);
    if (loadProblem.isNotEmpty())
        say("Cannot start from " + editing.sourceName + " (" + loadProblem + "). IEM's example is shown instead.", true);
    else
        say(introduction(), false);
    resized();
}

juce::String LayoutEditor::introduction() const
{
    if (editing.source == juce::File())
        return "A new layout, starting from IEM's example. Edit the table, name it and press Save; it is kept in "
               + editing.root.getFullPathName() + ".";
    if (editing.sourceIsOwn)
        return "Saving under the name " + editing.source.getFileName()
               + " replaces it; another name keeps it and saves a new layout.";
    return "Starting from " + editing.sourceName + ", a layout of A3 Core's: it is never changed. Name the copy and press "
           "Save to keep it as a new layout of A3 Tunes' own.";
}

void LayoutEditor::setLoudspeakers(const std::vector<a3::Loudspeaker>& speakers)
{
    designer.setLoudspeakers(speakers);
}

void LayoutEditor::enterName(const juce::String& text)
{
    nameField.setText(text, juce::dontSendNotification);
}

juce::String LayoutEditor::name() const
{
    return nameField.getText().trim();
}

void LayoutEditor::chooseSub(int channel)
{
    sub = juce::jlimit(0, highestSubChannel, channel);
    subBox.setSelectedId(noSubId + sub, juce::dontSendNotification);
}

void LayoutEditor::setCrossover(float hz)
{
    crossoverHz = (float)juce::jlimit(lowestCrossover, highestCrossover, (double)hz);
    crossoverSlider.setValue(crossoverHz, juce::dontSendNotification);
}

bool LayoutEditor::pressSave()
{
    juce::String error;
    const auto designed = designer.design(error);
    if (!designed)
    {
        say("Not saved: IEM cannot make a decoder of this table (" + error + ").", true);
        return false;
    }
    const auto parameters = a3::designedZoneParameters(baseParameters, sub, crossoverHz, *designed);
    const bool replacing = editing.sourceIsOwn && name() == editing.source.getFileName();
    const auto saved = replacing
                           ? a3::replaceZoneVariant(editing.source, editing.root, playedZone, *designed, parameters, error)
                           : a3::saveZoneVariant(editing.root, name(), playedZone, *designed, parameters, error);
    if (!saved)
    {
        say("Not saved: " + error + ".", true);
        return false;
    }
    editing = {*saved, name(), true, editing.root};
    baseParameters = parameters;
    say((replacing ? "Saved, replacing " : "Saved as ") + name() + " in " + saved->getFullPathName()
            + ". Choose it under Speaker layout in Settings to hear it.",
        false);
    if (onSaved)
        onSaved(*saved, replacing);
    return true;
}

void LayoutEditor::say(const juce::String& text, bool isProblem)
{
    problem = isProblem;
    messageLabel.setText(text, juce::dontSendNotification);
    messageLabel.setColour(juce::Label::textColourId, isProblem ? palette::selected : palette::text);
}

juce::String LayoutEditor::message() const
{
    return messageLabel.getText();
}

void LayoutEditor::paint(juce::Graphics& g)
{
    g.fillAll(palette::panel);
}

// The bar on top (name and Save; sub and crossover; the message), IEM's editor scaled into the rest.
void LayoutEditor::resized()
{
    const auto row = rowHeight();
    const auto margin = juce::roundToInt((float)row * marginPerRow);
    const auto inset = (int)((float)row * fieldInsetPerRow);
    auto area = getLocalBounds().reduced(margin);
    const auto captionWidth = row * 3;

    auto top = area.removeFromTop(row);
    nameCaption.setBounds(top.removeFromLeft(captionWidth));
    saveButton.setBounds(top.removeFromRight(juce::jmax(row * 4, top.getWidth() / 5)));
    top.removeFromRight(margin);
    nameField.setBounds(top.reduced(0, inset));

    auto second = area.removeFromTop(row);
    auto left = second.removeFromLeft(second.getWidth() / 2);
    subCaption.setBounds(left.removeFromLeft(captionWidth));
    subBox.setBounds(left.withTrimmedRight(margin).reduced(0, inset));
    crossoverCaption.setBounds(second.removeFromLeft(captionWidth));
    crossoverSlider.setBounds(second);
    crossoverSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, row * 3, row - 2 * inset);

    messageLabel.setBounds(area.removeFromTop(row * messageRows));
    area.removeFromTop(margin / 2);
    if (editor != nullptr)
        a3::placeAllRadEditor(*editor, area);
}

LayoutEditorWindow::LayoutEditorWindow(LayoutEditTarget target)
    : juce::DocumentWindow(target.source == juce::File() ? juce::String("New speaker layout")
                                                         : "Speaker layout: " + target.sourceName,
                           palette::panel, juce::DocumentWindow::closeButton, true)
{
    setUsingNativeTitleBar(true);
    content = new LayoutEditor(std::move(target));
    auto screen = juce::Rectangle<int>(openingWidth, openingHeight);
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        screen = display->userArea;
    content->setSize(juce::jmin(openingWidth, screen.getWidth() * 9 / 10),
                     juce::jmin(openingHeight, screen.getHeight() * 9 / 10));
    setContentOwned(content, true);
    setResizable(true, false);
    centreWithSize(getWidth(), getHeight());
}

void LayoutEditorWindow::closeButtonPressed()
{
    if (onClose)
        onClose();
}
