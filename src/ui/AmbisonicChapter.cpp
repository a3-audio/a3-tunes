// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "AmbisonicChapter.h"

#include "AmbisonicOrder.h"
#include "Palette.h"

#include <array>

namespace
{
constexpr float fieldInsetPerRow = 0.0625f;
constexpr float columnGapPerRow = 0.25f;
constexpr int panGroup = 1; // the three buttons are one choice

struct WeightChoice
{
    DecoderWeight weight;
    const char* name;
    const char* line;
};
constexpr std::array<WeightChoice, 3> weights{{
    {DecoderWeight::basic, "basic", "basic: the sharpest image, the strongest side lobes; for a listener in the sweet spot."},
    {DecoderWeight::maxRe, "max-rE", "max-rE: the energy tighter toward the source; smoother across a room."},
    {DecoderWeight::inPhase, "in-phase",
     "in-phase: no speaker plays against the source; the widest image, the safest for a crowd (A3 Core's layouts)."},
}};

const char* const orderLine = "A higher order places a sound more sharply; a lower one spreads it wider and needs less CPU.";

struct PanChoice
{
    StaticPan pan;
    const char* name;
    const char* line;
};
constexpr std::array<PanChoice, 3> pans{{
    {StaticPan::sides, "SIDES", "What no 3D event moves: left on the speakers to the left, right on those to the right."},
    {StaticPan::mono, "MONO", "What no 3D event moves: left and right together, on all speakers alike."},
    {StaticPan::front, "FRONT", "What no 3D event moves: a stereo pair at the front, 60 degrees wide."},
}};

int weightId(DecoderWeight weight)
{
    for (size_t i = 0; i < weights.size(); ++i)
        if (weights[i].weight == weight)
            return (int)i + 1;
    return 0;
}

const WeightChoice& choiceOf(DecoderWeight weight)
{
    return weights[(size_t)(weightId(weight) - 1)];
}
} // namespace

AmbisonicChapter::AmbisonicChapter(float share) : captionShare(share)
{
    heading.setFont(juce::FontOptions().withStyle("Bold"));
    for (auto* label : {&heading, &busValue, &normalisationValue, &channelOrderValue})
        label->setColour(juce::Label::textColourId, palette::text);
    for (auto* label : {&orderHeading, &weightHeading, &mainCaption, &boothCaption, &phonesCaption, &phonesWeight, &textLabel, &panCaption, &panText,
                        &busCaption, &normalisationCaption, &channelOrderCaption})
        label->setColour(juce::Label::textColourId, palette::textDim);
    for (auto* wrapped : {&textLabel, &panText})
    {
        wrapped->setJustificationType(juce::Justification::topLeft);
        wrapped->setMinimumHorizontalScale(1.0f); // wrapped, never squeezed
    }
    for (auto* label : {&heading, &orderHeading, &weightHeading, &mainCaption, &boothCaption, &phonesCaption, &phonesWeight,
                        &textLabel, &panCaption, &panText, &busCaption, &busValue, &normalisationCaption, &normalisationValue, &channelOrderCaption,
                        &channelOrderValue})
        addAndMakeVisible(label);

    for (const auto zone : {OutputZone::main, OutputZone::booth, OutputZone::phones})
    {
        auto& box = orderBox(zone);
        for (int order = ambisonic::lowestOrder; order <= ambisonic::highestOrder; ++order)
            box.addItem(ambisonic::describe(order), order);
        box.setTooltip("The order this output is decoded at; the decks are encoded at the highest in use");
        box.onChange = [this, zone] { chooseOrder(zone, orderBox(zone).getSelectedId()); };
        addAndMakeVisible(box);
    }
    for (const auto zone : {OutputZone::main, OutputZone::booth})
    {
        auto& box = weightBox(zone);
        for (const auto& choice : weights)
            box.addItem(choice.name, weightId(choice.weight));
        box.setTooltip("IEM's decoder weight for this output; the layout's own weight is replaced by it");
        box.onChange = [this, zone] { chooseWeight(zone, shownWeight(zone)); };
        addAndMakeVisible(box);
    }
    for (const auto& choice : pans)
    {
        auto& button = panButtons[(size_t)choice.pan];
        button.setButtonText(choice.name);
        button.setRadioGroupId(panGroup);
        button.setColour(juce::TextButton::buttonOnColourId, palette::selected);
        button.setColour(juce::TextButton::textColourOnId, palette::background);
        button.setTooltip(choice.line);
        button.onClick = [this, pan = choice.pan] { chooseStaticPan(pan); };
        addAndMakeVisible(button);
    }
    phonesWeight.setTooltip("IEM's binaural decoder has filters of its own for each order, and no weights");
}

juce::ComboBox& AmbisonicChapter::orderBox(OutputZone zone)
{
    return zone == OutputZone::phones ? phonesOrder : zone == OutputZone::booth ? boothOrder : mainOrder;
}

const juce::ComboBox& AmbisonicChapter::orderBox(OutputZone zone) const
{
    return zone == OutputZone::phones ? phonesOrder : zone == OutputZone::booth ? boothOrder : mainOrder;
}

void AmbisonicChapter::show(const OutputSettings& settings, int busOrder, bool available)
{
    mainOrder.setSelectedId(settings.main.order, juce::dontSendNotification);
    boothOrder.setSelectedId(settings.booth.order, juce::dontSendNotification);
    phonesOrder.setSelectedId(settings.phonesOrder, juce::dontSendNotification);
    mainWeight.setSelectedId(weightId(settings.main.weight), juce::dontSendNotification);
    boothWeight.setSelectedId(weightId(settings.booth.weight), juce::dontSendNotification);
    for (auto* box : {&mainOrder, &boothOrder, &phonesOrder, &mainWeight, &boothWeight})
        box->setEnabled(available);

    panButtons[(size_t)settings.staticPan].setToggleState(true, juce::dontSendNotification);
    for (auto& button : panButtons)
        button.setEnabled(available);
    panText.setText(pans[(size_t)settings.staticPan].line, juce::dontSendNotification);

    juce::StringArray lines{orderLine, choiceOf(settings.main.weight).line};
    lines.addIfNotAlreadyThere(choiceOf(settings.booth.weight).line);
    textLabel.setText(lines.joinIntoString("\n"), juce::dontSendNotification);
    busValue.setText(ambisonic::describe(busOrder) + ", the highest in use", juce::dontSendNotification);
}

void AmbisonicChapter::chooseOrder(OutputZone zone, int order)
{
    if (ambisonic::offered(order) && onOrder != nullptr)
        onOrder(zone, order);
}

void AmbisonicChapter::chooseWeight(OutputZone zone, DecoderWeight weight)
{
    if (zone != OutputZone::phones && onWeight != nullptr)
        onWeight(zone, weight);
}

void AmbisonicChapter::chooseStaticPan(StaticPan pan)
{
    if (onStaticPan != nullptr)
        onStaticPan(pan);
}

StaticPan AmbisonicChapter::shownStaticPan() const
{
    for (const auto& choice : pans)
        if (panButtons[(size_t)choice.pan].getToggleState())
            return choice.pan;
    return OutputSettings{}.staticPan;
}

juce::String AmbisonicChapter::panName(StaticPan pan)
{
    return pans[(size_t)pan].name;
}

namespace
{
juce::StringArray itemsOf(const juce::ComboBox& box)
{
    juce::StringArray items;
    for (int i = 0; i < box.getNumItems(); ++i)
        items.add(box.getItemText(i));
    return items;
}
} // namespace

juce::StringArray AmbisonicChapter::orderChoices(OutputZone zone) const
{
    return itemsOf(orderBox(zone));
}

juce::StringArray AmbisonicChapter::weightChoices(OutputZone zone) const
{
    return zone == OutputZone::phones ? juce::StringArray() : itemsOf(weightBox(zone));
}

int AmbisonicChapter::shownOrder(OutputZone zone) const
{
    return orderBox(zone).getSelectedId();
}

DecoderWeight AmbisonicChapter::shownWeight(OutputZone zone) const
{
    const auto index = weightBox(zone).getSelectedId() - 1;
    return juce::isPositiveAndBelow(index, (int)weights.size()) ? weights[(size_t)index].weight : ZoneSettings{}.weight;
}

bool AmbisonicChapter::selectable() const
{
    return mainOrder.isEnabled() && boothOrder.isEnabled() && phonesOrder.isEnabled() && mainWeight.isEnabled()
           && boothWeight.isEnabled();
}

juce::String AmbisonicChapter::weightName(DecoderWeight weight)
{
    return choiceOf(weight).name;
}

// Rows of equal height: the caption column as every page has it, then Order and Decoder weight side by side.
void AmbisonicChapter::resized()
{
    auto area = getLocalBounds();
    const auto row = area.getHeight() / rows;
    const auto inset = (int)((float)row * fieldInsetPerRow);
    const auto gap = juce::roundToInt((float)row * columnGapPerRow);
    const auto captionWidth = juce::roundToInt((float)area.getWidth() * captionShare);
    const auto twoColumns = [&](juce::Label* caption, juce::Component& left, juce::Component& right, int verticalInset) {
        auto line = area.removeFromTop(row);
        const auto captionArea = line.removeFromLeft(captionWidth);
        if (caption != nullptr)
            caption->setBounds(captionArea);
        left.setBounds(line.removeFromLeft((line.getWidth() - gap) / 2).reduced(0, verticalInset));
        line.removeFromLeft(gap);
        right.setBounds(line.reduced(0, verticalInset));
    };
    const auto fact = [&](juce::Label& caption, juce::Label& value) {
        auto line = area.removeFromTop(row);
        caption.setBounds(line.removeFromLeft(captionWidth));
        value.setBounds(line);
    };
    heading.setBounds(area.removeFromTop(row));
    twoColumns(nullptr, orderHeading, weightHeading, 0);
    twoColumns(&mainCaption, mainOrder, mainWeight, inset);
    twoColumns(&boothCaption, boothOrder, boothWeight, inset);
    twoColumns(&phonesCaption, phonesOrder, phonesWeight, inset);
    textLabel.setBounds(area.removeFromTop(row * textRows));
    {
        auto line = area.removeFromTop(row);
        panCaption.setBounds(line.removeFromLeft(captionWidth));
        const auto width = (line.getWidth() - gap * ((int)panButtons.size() - 1)) / (int)panButtons.size();
        for (auto& button : panButtons)
        {
            button.setBounds(line.removeFromLeft(width).reduced(0, inset));
            line.removeFromLeft(gap);
        }
    }
    panText.setBounds(area.removeFromTop(row * panTextRows).withTrimmedLeft(captionWidth));
    fact(busCaption, busValue);
    fact(normalisationCaption, normalisationValue);
    fact(channelOrderCaption, channelOrderValue);
}
