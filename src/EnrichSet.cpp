// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EnrichSet.h"

namespace enrichset
{
juce::File defaultVocabularyFile(const juce::File& home)
{
    return home.getChildFile(".local/share/a3-tunes/tags.json");
}

juce::String Enriched::note() const
{
    return {};
}

juce::String Enriched::line() const
{
    return {};
}

juce::StringArray tagsFromStyles(const a3t::TrackInfo&, const std::vector<std::string>&, const tags::Vocabulary&)
{
    return {};
}

Enriched enrichSet(const juce::File&, const Place&, const std::function<bool()>&)
{
    return {};
}
} // namespace enrichset
