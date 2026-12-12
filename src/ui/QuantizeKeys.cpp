// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "QuantizeKeys.h"

#include "Palette.h"

#include <algorithm>

namespace
{
// Of the row's height: the key (its word is the header's longest), the resolution, the gap between them.
constexpr float keyWidthShare = 2.4f, boxWidthShare = 1.85f, gapShare = 0.16f;
constexpr int firstItemId = 1;
} // namespace

QuantizeKeys::QuantizeKeys(Quantize& model) : quantize(model)
{
    quantizeKey.setClickingTogglesState(false); // the model is the state; its changes light the key
    quantizeKey.setWantsKeyboardFocus(false);
    quantizeKey.setTooltip("QUANTIZE: on, shots, added events and hot cues land on the beat and recorded paths on "
                           "the step beside it; off, everything lands where the playhead is");
    quantizeKey.setColour(juce::TextButton::buttonColourId, palette::key);
    quantizeKey.setColour(juce::TextButton::buttonOnColourId, palette::selected);
    quantizeKey.setColour(juce::TextButton::textColourOffId, palette::textDim);
    quantizeKey.setColour(juce::TextButton::textColourOnId, palette::background);
    quantizeKey.onClick = [this] { quantize.toggle(); };
    addAndMakeVisible(quantizeKey);

    const auto steps = Quantize::steps();
    for (size_t i = 0; i < steps.size(); ++i)
        stepBox.addItem(Quantize::stepName(steps[i]), firstItemId + (int)i);
    stepBox.setTooltip("The QUANTIZE step recorded paths snap to");
    stepBox.setWantsKeyboardFocus(false);
    stepBox.setColour(juce::ComboBox::backgroundColourId, palette::key);
    stepBox.setColour(juce::ComboBox::outlineColourId, palette::outline);
    stepBox.setColour(juce::ComboBox::textColourId, palette::text);
    stepBox.onChange = [this] {
        const auto index = stepBox.getSelectedItemIndex();
        const auto offered = Quantize::steps();
        if (index >= 0 && index < (int)offered.size())
            quantize.setStep(offered[(size_t)index]);
    };
    addAndMakeVisible(stepBox);
    quantize.addListener(this);
    show();
}

QuantizeKeys::~QuantizeKeys()
{
    quantize.removeListener(this);
}

int QuantizeKeys::widthFor(int rowHeight)
{
    return juce::roundToInt((float)rowHeight * (keyWidthShare + gapShare + boxWidthShare));
}

void QuantizeKeys::show()
{
    quantizeKey.setToggleState(quantize.on(), juce::dontSendNotification);
    const auto offered = Quantize::steps();
    const auto at = std::find(offered.begin(), offered.end(), quantize.step());
    if (at != offered.end())
        stepBox.setSelectedItemIndex((int)(at - offered.begin()), juce::dontSendNotification);
}

void QuantizeKeys::resized()
{
    auto area = getLocalBounds();
    const auto total = keyWidthShare + gapShare + boxWidthShare;
    const auto unit = (float)area.getWidth() / total; // the shares fill the width given
    quantizeKey.setBounds(area.removeFromLeft(juce::roundToInt(unit * keyWidthShare)));
    area.removeFromLeft(juce::roundToInt(unit * gapShare));
    stepBox.setBounds(area);
}
