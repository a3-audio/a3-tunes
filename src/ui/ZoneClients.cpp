// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ZoneClients.h"

namespace
{
constexpr OutputZone allZones[] = {OutputZone::main, OutputZone::booth, OutputZone::phones};
}

ZoneClients::ZoneClients(juce::AudioSource& engine, juce::String clientPrefix)
    : fanout(engine), prefix(std::move(clientPrefix))
{
}

// The application is going: the clients close before the engine they play.
ZoneClients::~ZoneClients()
{
    stopTimer();
    for (auto& c : clients)
        c.close();
}

ZonePorts ZoneClients::hooks()
{
    return {[this](OutputZone zone, const juce::StringArray& ports) { return open(zone, ports); },
            [this](OutputZone zone) { close(zone); }};
}

juce::String ZoneClients::nameOf(OutputZone zone) const
{
    return prefix + (zone == OutputZone::main ? " Main" : zone == OutputZone::booth ? " Booth" : " Phones");
}

juce::String ZoneClients::open(OutputZone zone, const juce::StringArray& ports)
{
    auto& c = client(zone);
    c.close();
    wanted[(size_t)zone].clear();
    if (const auto error = c.open(nameOf(zone), ports, fanout.tap(zone)); error.isNotEmpty())
        return error;
    if (const auto rate = c.getSampleRate(); rate != sampleRate)
    {
        c.close();
        return "JACK runs at " + juce::String(rate, 0) + " Hz, not " + juce::String(sampleRate, 0)
               + "; tracks would play at the wrong speed";
    }
    wanted[(size_t)zone] = ports;
    startTimer(reopenEveryMs);
    return {};
}

void ZoneClients::close(OutputZone zone)
{
    client(zone).close();
    wanted[(size_t)zone].clear();
}

juce::String ZoneClients::reopenAll()
{
    for (auto zone : allZones)
        client(zone).close();
    juce::StringArray why;
    for (auto zone : allZones)
        if (const auto ports = wanted[(size_t)zone]; !ports.isEmpty())
            if (const auto error = open(zone, ports); error.isNotEmpty())
            {
                wanted[(size_t)zone] = ports; // the timer keeps trying
                why.add(nameOf(zone) + ": " + error);
            }
    return why.joinIntoString("; ");
}

int ZoneClients::blockSize() const
{
    for (const auto& c : clients)
        if (c.isRunning())
            return c.getBufferSize();
    return 0;
}

// A client whose server went is closed first, all of them, then opened again: nothing opens in between.
void ZoneClients::timerCallback()
{
    bool lost = false;
    for (auto zone : allZones)
        if (!wanted[(size_t)zone].isEmpty() && !client(zone).isRunning())
        {
            client(zone).close();
            lost = true;
        }
    if (!lost)
        return;
    for (auto zone : allZones)
        if (const auto ports = wanted[(size_t)zone]; !ports.isEmpty() && !client(zone).isRunning())
            if (client(zone).open(nameOf(zone), ports, fanout.tap(zone)).isNotEmpty())
                client(zone).close();
}
