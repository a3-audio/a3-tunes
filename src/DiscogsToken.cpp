// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DiscogsToken.h"

#include "ModalToken.h"
#include "OwnerOnlyFile.h"
#include "SeparationToken.h"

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

bool saveToken(const juce::File& home, const juce::String& value, juce::String& problem)
{
    const auto token = cleanTokenValue(value);
    // The separation contract's alphabet (visible ASCII, no spaces) holds every Discogs token too.
    if (!isValidSeparationToken(token))
    {
        problem = "a Discogs token is one word of visible characters, no spaces; nothing saved";
        return false;
    }
    if (!home.getFullPathName().startsWithChar('/') || home.getFullPathName() == "/")
    {
        problem = "no usable home folder to keep the token in; nothing saved";
        return false;
    }
    const auto file = tokenFile(home);
    if (!ensureOwnerOnlyDirectory(file.getParentDirectory(), problem))
        return false;
    return writeOwnerOnlyFile(file, (token + "\n").toStdString(), problem);
}

bool removeToken(const juce::File& home, juce::String& problem)
{
    const auto file = tokenFile(home);
    if (!file.exists() || file.deleteFile())
        return true;
    problem = "could not remove " + file.getFullPathName();
    return false;
}

CurlTransportSettings transportSettings()
{
    CurlTransportSettings settings;
    settings.connectTimeoutMs = 10000;
    settings.requestTimeoutMs = 20000;
    return settings;
}
} // namespace discogs
