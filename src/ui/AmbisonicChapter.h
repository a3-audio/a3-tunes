// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Settings.h"
#include "ZoneLayout.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

// OUTPUT's Ambisonic page: what the encoders and the decoders have to agree on, in one place. MAIN, BOOTH and
// PHONES have an order each (AmbisonicOrder.h), MAIN and BOOTH a decoder weight each (IEM's binaural decoder has
// none); under them what the weights in use do. Static Pan: SIDES, MONO or FRONT, one for MAIN and BOOTH, with what
// the chosen one does. Read-only: the bus, as wide as the highest order an output that is on or Static Pan asks
// for, and its fixed SN3D normalisation and ACN channel order.
// It says what was chosen (onOrder, onWeight, onStaticPan); the panel saves and applies it, then shows the result (show).
// Message thread only.
class AmbisonicChapter : public juce::Component
{
public:
    static constexpr int textRows = 5;
    static constexpr int panTextRows = 2;
    static constexpr int rows = 9 + textRows + panTextRows; // and heading, column names, three outputs, pan, three bus lines

    explicit AmbisonicChapter(float captionShare = 0.28f);

    // busOrder: what the engine encodes now (ZoneOutputs::busOrder). available false: no outputs here.
    void show(const OutputSettings&, int busOrder, bool available);

    std::function<void(OutputZone, int order)> onOrder;
    std::function<void(OutputZone, DecoderWeight)> onWeight; // MAIN or BOOTH
    std::function<void(StaticPan)> onStaticPan;

    // What the boxes do, callable from a test; an order not offered, or a weight for PHONES, is nothing.
    void chooseOrder(OutputZone, int order);
    void chooseWeight(OutputZone, DecoderWeight);
    void chooseStaticPan(StaticPan);

    juce::StringArray orderChoices(OutputZone) const;
    juce::StringArray weightChoices(OutputZone) const;
    int shownOrder(OutputZone) const;
    DecoderWeight shownWeight(OutputZone) const;
    StaticPan shownStaticPan() const;
    juce::String staticPanText() const { return panText.getText(); } // what the shown one does
    bool selectable() const;
    juce::String text() const { return textLabel.getText(); }    // what the orders and the weights in use do
    juce::String busText() const { return busValue.getText(); }

    static juce::String weightName(DecoderWeight); // basic, max-rE, in-phase
    static juce::String panName(StaticPan);        // SIDES, MONO, FRONT

    void resized() override;

private:
    juce::ComboBox& orderBox(OutputZone);
    const juce::ComboBox& orderBox(OutputZone) const;
    juce::ComboBox& weightBox(OutputZone zone) { return zone == OutputZone::booth ? boothWeight : mainWeight; }
    const juce::ComboBox& weightBox(OutputZone zone) const { return zone == OutputZone::booth ? boothWeight : mainWeight; }

    float captionShare;
    juce::Label heading{{}, "AMBISONIC"}, orderHeading{{}, "Order"}, weightHeading{{}, "Decoder weight"},
        mainCaption{{}, "MAIN"}, boothCaption{{}, "BOOTH"}, phonesCaption{{}, "PHONES"},
        phonesWeight{{}, "none: binaural"}, textLabel;
    juce::Label busCaption{{}, "Bus"}, busValue, normalisationCaption{{}, "Normalisation"}, normalisationValue{{}, "SN3D"},
        channelOrderCaption{{}, "Channel order"}, channelOrderValue{{}, "ACN"};
    juce::Label panCaption{{}, "Static Pan"}, panText;
    std::array<juce::TextButton, 3> panButtons; // by StaticPan
    juce::ComboBox mainOrder, boothOrder, phonesOrder, mainWeight, boothWeight;
};
