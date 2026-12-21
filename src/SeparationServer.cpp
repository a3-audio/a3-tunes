// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SeparationServer.h"

#include "CurlHttpTransport.h"
#include "OwnerOnlyFile.h"
#include "SeparationToken.h"

#include <arpa/inet.h>

#include <array>

const char* const plainHttpWarning = "plain http: the token travels unencrypted on this network";

namespace
{
const juce::String https = "https://";
const juce::String http = "http://";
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

// Four plain decimal parts 0..255, nothing else: "127.1", "0x7f.0.0.1" and "010.0.0.1" are
// addresses to some resolvers and names to others, so they are no address here.
std::optional<std::array<int, 4>> dottedQuad(const juce::String& host)
{
    juce::StringArray parts;
    parts.addTokens(host, ".", {});
    if (parts.size() != 4)
        return std::nullopt;
    std::array<int, 4> octets{};
    for (int i = 0; i < 4; ++i)
    {
        const auto& part = parts[i];
        if (part.isEmpty() || part.length() > 3 || !part.containsOnly("0123456789")
            || (part.length() > 1 && part.startsWithChar('0')))
            return std::nullopt;
        octets[(size_t)i] = part.getIntValue();
        if (octets[(size_t)i] > 255)
            return std::nullopt;
    }
    return octets;
}

bool privateIpv4(const std::array<int, 4>& a)
{
    return a[0] == 127 || a[0] == 10 || (a[0] == 172 && a[1] >= 16 && a[1] <= 31) || (a[0] == 192 && a[1] == 168)
           || (a[0] == 169 && a[1] == 254);
}

// "[...]" with ::1, fe80::/10 (a zone allowed) or fc00::/7 inside.
bool privateIpv6(const juce::String& bracketed)
{
    if (!bracketed.startsWithChar('[') || !bracketed.endsWithChar(']'))
        return false;
    auto inner = bracketed.substring(1, bracketed.length() - 1);
    juce::String zone;
    if (const auto at = inner.indexOf("%25"); at >= 0)
    {
        zone = inner.substring(at + 3);
        inner = inner.substring(0, at);
        if (zone.isEmpty() || !zone.containsOnly("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_."))
            return false;
    }
    std::array<unsigned char, 16> bytes{};
    if (::inet_pton(AF_INET6, inner.toRawUTF8(), bytes.data()) != 1)
        return false;
    const bool linkLocal = bytes[0] == 0xfe && (bytes[1] & 0xc0) == 0x80;
    if (zone.isNotEmpty())
        return linkLocal;
    std::array<unsigned char, 16> loopback{};
    loopback[15] = 1;
    return bytes == loopback || linkLocal || (bytes[0] & 0xfe) == 0xfc;
}

// The host and whether the port after it (if any) is a number 1..65535; nullopt for an authority
// that does not split cleanly.
std::optional<juce::String> hostOfAuthority(const juce::String& authority)
{
    juce::String host, rest;
    if (authority.startsWithChar('['))
    {
        const auto close = authority.indexOfChar(']');
        if (close < 0)
            return std::nullopt;
        host = authority.substring(0, close + 1);
        rest = authority.substring(close + 1);
    }
    else
    {
        host = authority.upToFirstOccurrenceOf(":", false, false);
        rest = authority.substring(host.length());
    }
    if (rest.isEmpty())
        return host;
    const auto port = rest.substring(1);
    if (!rest.startsWithChar(':') || port.isEmpty() || port.length() > 5 || !port.containsOnly("0123456789")
        || port.getIntValue() < 1 || port.getIntValue() > 65535)
        return std::nullopt;
    return host;
}

// A client that owns the transport it talks through, so a factory can hand it out alone.
class OwningHttpClient : public SeparationClient
{
public:
    explicit OwningHttpClient(const ServiceEndpoint& endpoint) : client(transport, endpoint) {}

    std::variant<ServiceInfo, ServiceError> info() override { return client.info(); }
    PrepareOutcome prepareTrack(const PrepareJob& job, const GridFn& onGrid, const ProgressFn& progress,
                                const StopFn& stop) override
    {
        return client.prepareTrack(job, onGrid, progress, stop);
    }
    AnalyzeOutcome analyze(const juce::File& input, const juce::StringArray& stems, const ProgressFn& progress,
                           const StopFn& stop) override
    {
        return client.analyze(input, stems, progress, stop);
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
    juce::String scheme = https;
    if (const auto split = splitScheme(text))
    {
        if (split->first != "https" && split->first != "http")
            return refuse(problem, "the server address must start with https://");
        scheme = split->first == "http" ? http : https;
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
    if (scheme == http)
    {
        const auto host = hostOfAuthority(authority);
        if (!host || !plainHttpAllowedTo(*host))
            return refuse(problem, "plain http:// is refused for this host: the token would travel unencrypted beyond "
                                   "this machine or your private network; use https://, or http:// only to localhost, "
                                   "a private (10.x, 172.16-31.x, 192.168.x) or link-local address");
    }
    while (path.endsWithChar('/'))
        path = path.dropLastCharacters(1);
    return scheme + authority + path;
}

bool plainHttpAllowedTo(const juce::String& host)
{
    if (host.equalsIgnoreCase("localhost"))
        return true;
    if (host.startsWithChar('['))
        return privateIpv6(host);
    const auto quad = dottedQuad(host);
    return quad && privateIpv4(*quad);
}

bool isPlainHttpEndpoint(const juce::String& normalisedEndpoint)
{
    return normalisedEndpoint.startsWithIgnoreCase(http);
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
