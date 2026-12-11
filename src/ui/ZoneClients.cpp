// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ZoneClients.h"

namespace
{
constexpr OutputZone allZones[] = {OutputZone::main, OutputZone::booth, OutputZone::phones};
}

ZoneClients::ZoneClients(juce::AudioSource& engine, juce::String clientName) : render(engine), name(std::move(clientName)) {}

// The application is going: the client closes before the engine it plays.
ZoneClients::~ZoneClients()
{
    stopTimer();
    client.close();
}

ZonePorts ZoneClients::hooks()
{
    return {[this](OutputZone zone, const juce::StringArray& ports) { return open(zone, ports); },
            [this](OutputZone zone) { close(zone); }};
}

juce::String ZoneClients::open(OutputZone zone, const juce::StringArray& ports)
{
    wanted[(size_t)zone] = ports;
    return openWanted();
}

void ZoneClients::close(OutputZone zone)
{
    wanted[(size_t)zone].clear();
    openWanted();
}

juce::String ZoneClients::openWanted()
{
    client.close();
    juce::StringArray names;
    std::vector<int> channels;
    for (auto zone : allZones)
    {
        names.addArray(wanted[(size_t)zone]);
        for (const auto channel : ZoneRender::channelsOf(zone, wanted[(size_t)zone].size()))
            channels.push_back(channel);
    }
    if (names.isEmpty())
    {
        stopTimer();
        return {};
    }
    render.setPorts(std::move(channels));
    startTimer(reopenEveryMs);
    if (const auto error = client.open(name, names, render); error.isNotEmpty())
        return error;
    if (const auto rate = client.getSampleRate(); rate != sampleRate)
    {
        client.close();
        return "JACK runs at " + juce::String(rate, 0) + " Hz, not " + juce::String(sampleRate, 0)
               + "; tracks would play at the wrong speed";
    }
    return {};
}

juce::String ZoneClients::reopenAll()
{
    return openWanted();
}

int ZoneClients::blockSize() const
{
    return client.isRunning() ? client.getBufferSize() : 0;
}

// A client whose server went is closed first, then opened again: nothing opens in between.
void ZoneClients::timerCallback()
{
    if (client.isRunning())
        return;
    client.close();
    for (auto zone : allZones)
        if (!wanted[(size_t)zone].isEmpty())
            return (void)openWanted();
}
