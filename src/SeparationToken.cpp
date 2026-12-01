// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SeparationToken.h"

#include "ModalToken.h" // cleanTokenValue
#include "OwnerOnlyFile.h"

#include <sys/stat.h>

const char* const separationTokenEnvironmentKey = "A3SEP_TOKEN";

namespace
{
constexpr int longestToken = 256;

juce::String quoted(const juce::File& f) { return "'" + f.getFullPathName() + "'"; }

juce::String notFoundHelp()
{
    return juce::String("no separation token: run 'a3tunes token set', or set ") + separationTokenEnvironmentKey;
}

bool usableHome(const juce::File& home)
{
    const auto path = home.getFullPathName();
    return path.startsWithChar('/') && path != "/";
}

std::optional<SeparationToken> checked(const juce::String& value, const juce::String& where, juce::String& problem)
{
    if (isValidSeparationToken(value))
        return SeparationToken{value};
    problem = where + " does not hold a usable token (1 to " + juce::String(longestToken)
              + " visible ASCII characters, no spaces)";
    return std::nullopt;
}

std::optional<SeparationToken> readFrom(const juce::StringPairArray& environment, const juce::File& home,
                                        juce::String& problem, SeparationTokenSource& source)
{
    problem.clear();
    source = SeparationTokenSource::missing;

    const auto fromEnvironment = cleanTokenValue(environment[separationTokenEnvironmentKey]);
    if (fromEnvironment.isNotEmpty())
    {
        auto token = checked(fromEnvironment, separationTokenEnvironmentKey, problem);
        if (token)
            source = SeparationTokenSource::environment;
        return token;
    }
    if (!usableHome(home))
    {
        problem = notFoundHelp();
        return std::nullopt;
    }

    const auto file = separationTokenFile(home);
    struct stat st {};
    if (::lstat(file.getFullPathName().toRawUTF8(), &st) != 0)
    {
        problem = notFoundHelp();
        return std::nullopt;
    }
    if (S_ISLNK(st.st_mode))
    {
        problem = "refusing " + quoted(file) + ": it is a symbolic link (run 'a3tunes token set')";
        return std::nullopt;
    }
    const auto content = readOwnerOnlyFile(file, problem);
    if (!content)
        return std::nullopt;
    auto token = checked(cleanTokenValue(*content), quoted(file), problem);
    if (token)
        source = SeparationTokenSource::tokenFile;
    return token;
}
} // namespace

juce::String SeparationToken::toString() const
{
    return "separation token (" + juce::String(value.isEmpty() ? "empty" : "set") + ", value hidden)";
}

bool isValidSeparationToken(const juce::String& value)
{
    if (value.isEmpty() || value.length() > longestToken)
        return false;
    for (const auto c : value)
        if (c < 0x21 || c > 0x7e)
            return false;
    return true;
}

juce::File separationTokenFile(const juce::File& home)
{
    return home.getChildFile(".config/a3-tunes/separation.token");
}

std::optional<SeparationToken> readSeparationToken(const juce::StringPairArray& environment, const juce::File& home,
                                                   juce::String& problem)
{
    SeparationTokenSource source;
    return readFrom(environment, home, problem, source);
}

bool saveSeparationToken(const juce::File& home, const SeparationToken& token, juce::String& problem)
{
    if (!isValidSeparationToken(token.value))
    {
        problem = "the token must be 1 to " + juce::String(longestToken)
                  + " visible ASCII characters without spaces; nothing saved";
        return false;
    }
    if (!usableHome(home))
    {
        problem = "no usable home folder to keep the token in; nothing saved";
        return false;
    }
    const auto file = separationTokenFile(home);
    if (!ensureOwnerOnlyDirectory(file.getParentDirectory(), problem))
        return false;
    return writeOwnerOnlyFile(file, (token.value + "\n").toStdString(), problem);
}

SeparationTokenSource separationTokenSource(const juce::StringPairArray& environment, const juce::File& home,
                                            juce::String& problem)
{
    SeparationTokenSource source;
    readFrom(environment, home, problem, source); // the value goes out of scope here, unread
    return source;
}

juce::String describeSeparationTokenSource(SeparationTokenSource source, const juce::String& problem)
{
    switch (source)
    {
        case SeparationTokenSource::environment:
            return juce::String("found via env (") + separationTokenEnvironmentKey + ")";
        case SeparationTokenSource::tokenFile:
            return "found via token file (~/.config/a3-tunes/separation.token)";
        case SeparationTokenSource::missing:
            break;
    }
    return "missing: " + problem;
}
