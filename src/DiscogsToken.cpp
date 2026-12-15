// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DiscogsToken.h"

#include "ModalToken.h"
#include "OwnerOnlyFile.h"

namespace discogs
{
juce::File tokenFile(const juce::File& home) { return home.getChildFile(".config/a3-tunes/discogs.token"); }

std::optional<std::string> readToken(const juce::StringPairArray& environment, const juce::File& home, juce::String& problem)
{
    const auto fromEnvironment = cleanTokenValue(environment["DISCOGS_TOKEN"]);
    if (fromEnvironment.isNotEmpty())
        return fromEnvironment.toStdString();

    const auto file = tokenFile(home);
    if (!file.existsAsFile())
    {
        problem = "no Discogs token: set DISCOGS_TOKEN or put it in " + file.getFullPathName();
        return std::nullopt;
    }
    juce::String why;
    const auto content = readOwnerOnlyFile(file, why);
    if (!content)
    {
        problem = why;
        return std::nullopt;
    }
    const auto token = cleanTokenValue(*content);
    if (token.isEmpty())
    {
        problem = "no Discogs token: " + file.getFullPathName() + " is empty (or set DISCOGS_TOKEN)";
        return std::nullopt;
    }
    return token.toStdString();
}
} // namespace discogs
