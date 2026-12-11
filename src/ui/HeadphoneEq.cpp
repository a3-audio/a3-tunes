// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "HeadphoneEq.h"

#include <algorithm>

namespace headphoneeq
{
const std::vector<Model>& models()
{
    static const std::vector<Model> all{
        {"AKG-K141MK2", "AKG K141 MK2"},
        {"AKG-K240DF", "AKG K240 DF"},
        {"AKG-K240MK2", "AKG K240 MK2"},
        {"AKG-K271MK2", "AKG K271 MK2"},
        {"AKG-K271STUDIO", "AKG K271 Studio"},
        {"AKG-K601", "AKG K601"},
        {"AKG-K701", "AKG K701"},
        {"AKG-K702", "AKG K702"},
        {"AKG-K1000-Closed", "AKG K1000 closed"},
        {"AKG-K1000-Open", "AKG K1000 open"},
        {"AudioTechnica-ATH-M50", "Audio-Technica ATH-M50"},
        {"Beyerdynamic-DT250", "Beyerdynamic DT250"},
        {"Beyerdynamic-DT770PRO-250Ohms", juce::String(juce::CharPointer_UTF8("Beyerdynamic DT770 PRO 250 \xce\xa9"))},
        {"Beyerdynamic-DT880", "Beyerdynamic DT880"},
        {"Beyerdynamic-DT990PRO", "Beyerdynamic DT990 PRO"},
        {"Presonus-HD7", "Presonus HD7"},
        {"Sennheiser-HD430", "Sennheiser HD430"},
        {"Sennheiser-HD480", "Sennheiser HD480"},
        {"Sennheiser-HD560ovationII", "Sennheiser HD560 ovation II"},
        {"Sennheiser-HD565ovation", "Sennheiser HD565 ovation"},
        {"Sennheiser-HD600", "Sennheiser HD600"},
        {"Sennheiser-HD650", "Sennheiser HD650"},
        {"SHURE-SRH940", "Shure SRH940"},
    };
    return all;
}

namespace
{
const Model* find(const juce::String& iemName)
{
    const auto& all = models();
    const auto found = std::find_if(all.begin(), all.end(), [&](const Model& m) { return m.iemName == iemName; });
    return found != all.end() ? &*found : nullptr;
}
} // namespace

bool known(const juce::String& iemName)
{
    return find(iemName) != nullptr;
}

juce::String shownName(const juce::String& iemName)
{
    const auto* model = find(iemName);
    return model != nullptr ? model->shown : juce::String("None");
}

juce::String resourceName(const juce::String& iemName)
{
    return iemName.removeCharacters("-") + "_wav";
}
} // namespace headphoneeq
