// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "OutputLevels.h"

#include "DeskLook.h"
#include "Palette.h"

#include <algorithm>
#include <vector>

namespace
{
// Shares of the row's height (no pixel sizes).
constexpr float paddingShare = 0.06f;     // above and below the groups
constexpr float potShare = 0.6f;          // the pot's side
constexpr float captionShare = 0.28f;     // the caption's line under the pot and its meter
constexpr float captionFontShare = 0.25f; // the caption's letters
constexpr float captionWidthShare = 0.85f; // a group's width at least: "PHONES" fits (the label squeezes a little)
constexpr float meterGapShare = 0.06f;    // between a pot and its meter
constexpr float meterWidthShare = 0.2f;
constexpr float groupGapShare = 0.2f;  // between the groups, and before the first
// MIX: a smaller pot (it is set once in a while), close to PHONES (it is the phones'). With it the row
// is no wider than the three groups were: the tabs at 1366x768 keep their words.
constexpr float mixPotShare = 0.5f;
constexpr float mixGapShare = 0.08f;
constexpr float mixCaptionWidthShare = 0.5f; // "MIX" fits
constexpr float endGapShare = 0.15f;   // after the last: PHONES does not touch the window's edge
constexpr float peakLineShare = 0.04f; // the peak's line, of the meter's height
constexpr float fallPerTick = 0.85f;   // the bars' fall, per timer tick
constexpr int meterHz = 30;

constexpr Mixer::Output order[] = {Mixer::Output::main, Mixer::Output::booth, Mixer::Output::phones};

const char* nameOf(Mixer::Output output)
{
    switch (output)
    {
    case Mixer::Output::main: return "MAIN";
    case Mixer::Output::booth: return "BOOTH";
    case Mixer::Output::phones: return "PHONES";
    }
    return "";
}

const char* tipOf(Mixer::Output output)
{
    switch (output)
    {
    case Mixer::Output::main: return "MAIN: the level of the mix (phones and speakers)";
    case Mixer::Output::booth: return "BOOTH: the Booth's level, the mix before MAIN on outputs of its own (Settings, OUTPUT)";
    case Mixer::Output::phones: return "PHONES: the headphones' level, after MAIN";
    }
    return "";
}

std::atomic<float>& valueOf(Mixer& mixer, Mixer::Output output)
{
    switch (output)
    {
    case Mixer::Output::booth: return mixer.booth;
    case Mixer::Output::phones: return mixer.phones;
    case Mixer::Output::main: break;
    }
    return mixer.main;
}

int scaled(int rowHeight, float share)
{
    return std::max(1, juce::roundToInt((float)rowHeight * share));
}

// The pot, the gap and the meter side by side.
int potAndMeterWidth(int rowHeight)
{
    return scaled(rowHeight, potShare) + scaled(rowHeight, meterGapShare) + scaled(rowHeight, meterWidthShare);
}

// One group's width: its caption's, or the pot and its meter where they are wider.
int groupWidth(int rowHeight)
{
    return std::max(scaled(rowHeight, captionWidthShare), potAndMeterWidth(rowHeight));
}

// MIX beside PHONES: its pot and caption, no meter, a smaller gap before it (it belongs to PHONES).
int mixColumnWidth(int rowHeight)
{
    return std::max(scaled(rowHeight, mixPotShare), scaled(rowHeight, mixCaptionWidthShare));
}

int mixWidth(int rowHeight)
{
    return scaled(rowHeight, mixGapShare) + mixColumnWidth(rowHeight);
}
} // namespace

struct OutputLevels::Group
{
    juce::Slider pot;
    juce::Label caption;
    juce::Rectangle<int> meter;
};

OutputLevels::OutputLevels(Mixer& desk) : mixer(desk), knobLook(std::make_unique<desk::KnobLook>())
{
    const auto makeGroup = [this](std::atomic<float>& value, const char* name, const char* tip) {
        auto group = std::make_unique<Group>();
        group->pot.setLookAndFeel(knobLook.get());
        group->pot.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        desk::bindToDesk(group->pot, value, name);
        group->pot.setTooltip(tip);
        addAndMakeVisible(group->pot);
        group->caption.setName(juce::String(name) + " caption");
        group->caption.setText(name, juce::dontSendNotification);
        group->caption.setJustificationType(juce::Justification::centred);
        group->caption.setColour(juce::Label::textColourId, palette::textDim);
        group->caption.setMinimumHorizontalScale(0.7f);
        group->caption.setBorderSize({});
        addAndMakeVisible(group->caption);
        return group;
    };
    for (auto output : order)
        groups[(size_t)output] = makeGroup(valueOf(mixer, output), nameOf(output), tipOf(output));
    mixGroup = makeGroup(mixer.phonesMix, "MIX", "CUE <-> MASTER");
    auto& mix = mixGroup->pot;
    mix.setDoubleClickReturnValue(true, 1.0); // MASTER: the phones as they were, whatever was saved
    const auto write = mix.onValueChange;
    const auto chosen = [this] {
        if (onMixChosen)
            onMixChosen((float)mixGroup->pot.getValue());
    };
    mix.onValueChange = [this, write, chosen] {
        write();
        if (!mixGroup->pot.isMouseButtonDown())
            chosen(); // a click, a double click, a key: it stands at once
    };
    mix.onDragEnd = chosen;
    startTimerHz(meterHz);
}

OutputLevels::~OutputLevels()
{
    for (auto& group : groups)
        group->pot.setLookAndFeel(nullptr);
    mixGroup->pot.setLookAndFeel(nullptr);
}

int OutputLevels::widthFor(int rowHeight)
{
    return outputCount * (groupWidth(rowHeight) + scaled(rowHeight, groupGapShare)) + mixWidth(rowHeight)
           + scaled(rowHeight, endGapShare);
}

juce::Slider& OutputLevels::pot(Output output) { return groups[(size_t)output]->pot; }
const juce::Label& OutputLevels::caption(Output output) const { return groups[(size_t)output]->caption; }
juce::Rectangle<int> OutputLevels::meterArea(Output output) const { return groups[(size_t)output]->meter; }

void OutputLevels::setAvailable(Output output, bool plays)
{
    std::vector<Group*> touched{groups[(size_t)output].get()};
    if (output == Output::phones)
        touched.push_back(mixGroup.get()); // MIX is the phones'
    for (auto* group : touched)
    {
        group->pot.setEnabled(plays);
        group->caption.setEnabled(plays);
        group->caption.setColour(juce::Label::textColourId, plays ? palette::textDim : palette::textDim.withMultipliedAlpha(0.5f));
    }
    repaint();
}

juce::Slider& OutputLevels::mixPot() { return mixGroup->pot; }
const juce::Label& OutputLevels::mixCaption() const { return mixGroup->caption; }

void OutputLevels::setMix(float value)
{
    mixer.phonesMix.store(value);
    mixGroup->pot.setValue(value, juce::dontSendNotification);
}

void OutputLevels::showLevels(const Levels& next)
{
    levels = next;
    repaint();
}

// The peaks since the last tick and the RMS now, or the shown ones falling, whichever is higher.
void OutputLevels::refreshLevels()
{
    Levels next;
    for (auto output : order)
    {
        const auto taken = mixer.takeOutputLevel(output);
        const auto& was = levels[(size_t)output];
        next[(size_t)output] = {std::max(taken.peak, was.peak * fallPerTick), std::max(taken.rms, was.rms * fallPerTick)};
    }
    showLevels(next);
}

void OutputLevels::timerCallback()
{
    refreshLevels();
}

void OutputLevels::paint(juce::Graphics& g)
{
    g.fillAll(palette::background);
    for (auto output : order)
    {
        const auto& group = *groups[(size_t)output];
        const auto area = group.meter.toFloat();
        g.setColour(palette::panel);
        g.fillRect(area);
        if (!group.pot.isEnabled())
            continue; // greyed: an empty well
        const auto level = levels[(size_t)output];
        const auto rmsTop = area.getBottom() - area.getHeight() * desk::meterShare(level.rms);
        g.setColour(palette::selected);
        g.fillRect(area.withTop(rmsTop));
        if (level.peak > 0.0f)
        {
            const auto line = std::max(1.0f, area.getHeight() * peakLineShare);
            const auto peakY = area.getBottom() - area.getHeight() * desk::meterShare(level.peak);
            g.setColour(level.peak >= 1.0f ? palette::rec : palette::text);
            g.fillRect(area.withTop(std::min(peakY, area.getBottom() - line)).withHeight(line));
        }
    }
}

void OutputLevels::resized()
{
    const auto height = getHeight();
    auto area = getLocalBounds().reduced(0, scaled(height, paddingShare)).withTrimmedRight(scaled(height, endGapShare));
    const auto potSide = scaled(height, potShare);
    // The groups at the right end of what they get, a gap before each.
    area.removeFromLeft(std::max(0, area.getWidth() - (widthFor(height) - scaled(height, endGapShare))));
    for (auto output : order)
    {
        auto& group = *groups[(size_t)output];
        area.removeFromLeft(scaled(height, groupGapShare));
        auto column = area.removeFromLeft(groupWidth(height));
        auto row = column.removeFromTop(potSide).withSizeKeepingCentre(potAndMeterWidth(height), potSide);
        group.pot.setBounds(row.removeFromLeft(potSide));
        row.removeFromLeft(scaled(height, meterGapShare));
        group.meter = row;
        group.caption.setFont(juce::FontOptions((float)height * captionFontShare));
        group.caption.setBounds(column.removeFromTop(scaled(height, captionShare)));
    }
    area.removeFromLeft(scaled(height, mixGapShare));
    auto column = area.removeFromLeft(mixColumnWidth(height));
    const auto mixSide = scaled(height, mixPotShare);
    mixGroup->pot.setBounds(column.removeFromTop(potSide).withSizeKeepingCentre(mixSide, mixSide));
    mixGroup->caption.setFont(juce::FontOptions((float)height * captionFontShare));
    mixGroup->caption.setBounds(column.removeFromTop(scaled(height, captionShare)));
}
