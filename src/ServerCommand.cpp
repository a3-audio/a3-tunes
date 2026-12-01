// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ServerCommand.h"

namespace
{
constexpr int exitOk = 0;
constexpr int exitFailure = 2;
} // namespace

int runServerSet(const juce::StringArray& args, const juce::File& home, std::ostream& out, std::ostream& err)
{
    if (args.size() != 1)
    {
        err << "usage: a3tunes server set <url>   (e.g. https://sep.example.org)\n";
        return exitFailure;
    }
    juce::String stored, problem;
    if (!saveSeparationEndpoint(home, args[0], stored, problem))
    {
        err << "a3tunes server set: " << problem << "\n";
        return exitFailure;
    }
    out << "separation server: " << stored << "\n";
    if (isPlainHttpEndpoint(stored))
        out << "warning: " << plainHttpWarning << "\n";
    out << "saved to " << separationEndpointFile(home).getFullPathName() << "; try it with 'a3tunes server check'\n";
    return exitOk;
}

int runServerCheck(const juce::StringPairArray& environment, const juce::File& home,
                   const SeparationClientFactory& makeClient, std::ostream& out, std::ostream& err)
{
    juce::String problem;
    const auto endpoint = resolveSeparationEndpoint({}, environment, home, problem);
    if (!endpoint)
    {
        err << "a3tunes server check: " << problem << "\n";
        return exitFailure;
    }
    out << "separation server: " << endpoint->toString() << "\n" << std::flush;
    const auto client = makeClient(*endpoint);
    const auto answer = client->info();
    if (const auto* error = std::get_if<ServiceError>(&answer))
    {
        err << "a3tunes server check: " << error->message << " (" << error->code << ")\n";
        return exitFailure;
    }
    out << describeServiceInfo(std::get<ServiceInfo>(answer)) << "\n";
    return exitOk;
}
