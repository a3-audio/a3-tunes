// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SeparationServer.h"

#include "CurlHttpTransport.h"
#include "OwnerOnlyFile.h"
#include "SeparationToken.h"

namespace
{
const juce::String https = "https://";
constexpr int longestEndpoint = 2048;

juce::String setHelp()
{
    return "set one with 'a3tunes server set <url>'";
}

bool usableHome(const juce::File& home)
{
    const auto path = home.getFullPathName();
    return path.startsWithChar('/') && path != "/";
}

// Visible ASCII only: no spaces, no control characters, nothing a header or a log could be bent by.
bool visibleAscii(const juce::String& text)
{
    for (auto p = text.getCharPointer(); !p.isEmpty(); ++p)
        if (*p <= 0x20 || *p >= 0x7f)
            return false;
    return true;
}

// The scheme in lower case and the rest, or nullopt for a text without "://".
std::optional<std::pair<juce::String, juce::String>> splitScheme(const juce::String& text)
{
    const auto at = text.indexOf("://");
    if (at < 0)
        return std::nullopt;
    return std::make_pair(text.substring(0, at).toLowerCase(), text.substring(at + 3));
}

std::optional<juce::String> refuse(juce::String& problem, const juce::String& why)
{
    problem = why;
    return std::nullopt;
}

// A client that owns the transport it talks through, so a factory can hand it out alone.
class OwningHttpClient : public SeparationClient
{
public:
    explicit OwningHttpClient(const ServiceEndpoint& endpoint) : client(transport, endpoint) {}

    std::variant<ServiceInfo, ServiceError> info() override { return client.info(); }
    SeparationResult separate(const SeparationJob& job, const ProgressFn& progress, const StopFn& stop) override
    {
        return client.separate(job, progress, stop);
    }

private:
    CurlHttpTransport transport; // redirects never, certificates always verified
    HttpSeparationClient client;
};
} // namespace

std::optional<juce::String> normaliseSeparationEndpoint(const juce::String& raw, juce::String& problem)
{
    auto text = raw.trim();
    if (text.isEmpty())
        return refuse(problem, "the server address is empty");
    if (text.length() > longestEndpoint || !visibleAscii(text))
        return refuse(problem, "the server address holds spaces or characters a URL cannot carry");

    juce::String rest = text;
    if (const auto split = splitScheme(text))
    {
        if (split->first == "http")
            return refuse(problem, "plain http:// is refused: the token would travel unencrypted; use https://");
        if (split->first != "https")
            return refuse(problem, "the server address must start with https://");
        rest = split->second;
    }

    const auto authority = rest.upToFirstOccurrenceOf("/", false, false);
    auto path = rest.substring(authority.length());
    if (authority.containsChar('@'))
        return refuse(problem, "the server address must not carry a user name or password");
    if (rest.containsAnyOf("?#"))
        return refuse(problem, "the server address must not carry a query (?) or a fragment (#)");
    if (authority.isEmpty() || authority.startsWithChar(':'))
        return refuse(problem, "the server address names no host");
    while (path.endsWithChar('/'))
        path = path.dropLastCharacters(1);
    return https + authority + path;
}

juce::File separationEndpointFile(const juce::File& home)
{
    return home.getChildFile(".config/a3-tunes/separation.endpoint");
}

std::optional<juce::String> readSeparationEndpoint(const juce::File& home, juce::String& problem)
{
    if (!usableHome(home))
        return refuse(problem, "no separation server: no home folder to read it from; give --endpoint <url>");
    const auto file = separationEndpointFile(home);
    if (!file.existsAsFile())
        return refuse(problem, "no separation server set: " + setHelp() + ", or give --endpoint <url>");
    const auto content = readOwnerOnlyFile(file, problem);
    if (!content)
        return std::nullopt;
    juce::String why;
    auto endpoint = normaliseSeparationEndpoint(*content, why);
    if (!endpoint)
        return refuse(problem, "'" + file.getFullPathName() + "' does not hold a usable server address (" + why + "); "
                                   + setHelp());
    return endpoint;
}

bool saveSeparationEndpoint(const juce::File& home, const juce::String& raw, juce::String& stored,
                            juce::String& problem)
{
    if (!usableHome(home))
    {
        problem = "no home folder to store the server address in";
        return false;
    }
    const auto endpoint = normaliseSeparationEndpoint(raw, problem);
    if (!endpoint)
        return false;
    const auto file = separationEndpointFile(home);
    if (!ensureOwnerOnlyDirectory(file.getParentDirectory(), problem))
        return false;
    if (!writeOwnerOnlyFile(file,(*endpoint + "\n").toStdString(), problem))
        return false;
    stored = *endpoint;
    return true;
}

std::optional<ServiceEndpoint> resolveSeparationEndpoint(const juce::String& override,
                                                         const juce::StringPairArray& environment,
                                                         const juce::File& home, juce::String& problem)
{
    std::optional<juce::String> url;
    if (override.isNotEmpty())
    {
        juce::String why;
        url = normaliseSeparationEndpoint(override, why);
        if (!url)
            problem = "--endpoint: " + why;
    }
    else
    {
        url = readSeparationEndpoint(home, problem);
    }
    if (!url)
        return std::nullopt;

    const auto token = readSeparationToken(environment, home, problem);
    if (!token)
        return std::nullopt;
    return ServiceEndpoint{*url, token->value};
}

std::unique_ptr<SeparationClient> makeHttpSeparationClient(const ServiceEndpoint& endpoint)
{
    return std::make_unique<OwningHttpClient>(endpoint);
}

juce::String describeServiceInfo(const ServiceInfo& info)
{
    juce::String text;
    text << "api " << info.apiMajor << "." << info.apiMinor << ", image " << info.separatorVersion() << ", "
         << info.deviceKind;
    if (info.deviceName.isNotEmpty())
        text << " " << info.deviceName;
    if (info.deviceMemoryGb)
        text << " (" << juce::String(*info.deviceMemoryGb, 0) << " GB)";
    text << "\nmodel sets:";
    for (const auto& set : info.modelSets)
    {
        juce::StringArray notes;
        if (set.isDefault)
            notes.add("default");
        notes.add(set.weightsReady ? "weights ready" : "weights not downloaded yet");
        text << "\n  " << set.name << " (" << notes.joinIntoString(", ") << "): " << set.stems.joinIntoString(", ");
    }
    return text;
}

juce::String describeModelSetLicences(const ModelSetInfo& set)
{
    juce::StringArray parts;
    for (const auto& model : set.models)
        parts.add(model.name + ": " + model.licence);
    return "licences of set " + set.name + ": " + parts.joinIntoString("; ");
}
