// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <vector>

// The phones' headphone curves: IEM BinauralDecoder's headphone equalisations (its headphoneEQs, 23
// models), stored by IEM's name as A3 Core's config stores its phones' curve ("phonesHeadphoneEq"). No
// curve is the empty name (Core's "off").
namespace headphoneeq
{
struct Model
{
    juce::String iemName; // "AKG-K141MK2", as IEM names it
    juce::String shown;   // "AKG K141 MK2"
};

// IEM's order.
const std::vector<Model>& models();
bool known(const juce::String& iemName);
// "None" for no curve (or one IEM does not have), else the model's shown name.
juce::String shownName(const juce::String& iemName);
// The IEM binary resource holding the curve's stereo impulse response (EQData::getNamedResource).
juce::String resourceName(const juce::String& iemName);
} // namespace headphoneeq
