// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "JackSpeakers.h"

void PreparedOnMessageThread::prepareToPlay(int blockSize, double sampleRate)
{
    if (juce::MessageManager::existsAndIsCurrentThread())
        engine.prepareToPlay(blockSize, sampleRate);
}

void PreparedOnMessageThread::releaseResources()
{
    if (juce::MessageManager::existsAndIsCurrentThread())
        engine.releaseResources();
}

JackSpeakers::JackSpeakers(juce::AudioSource& engine, std::function<void(bool)> onDevice, juce::String clientName)
    : source(engine), engineOnDevice(std::move(onDevice)), name(std::move(clientName))
{
}

// The application is going: the client closes, the device is not asked for anything any more.
JackSpeakers::~JackSpeakers()
{
    stopTimer();
    client.close();
}

SpeakerPorts JackSpeakers::hooks()
{
    return {[this](const juce::StringArray& ports) { return open(ports); }, [this] { close(); },
            [this] { return client.playbackPorts(); }, [this](const juce::StringArray& peers) { link(peers); }};
}

// The device lets go of the engine first: the client prepares it, and only one of them may pull it.
juce::String JackSpeakers::open(const juce::StringArray& ports)
{
    if (deviceHasEngine)
    {
        engineOnDevice(false);
        deviceHasEngine = false;
    }
    links = {};
    if (const auto error = client.open(name, ports, source); error.isNotEmpty())
    {
        close();
        return error;
    }
    wanted = ports;
    startTimer(reopenEveryMs);
    return {};
}

void JackSpeakers::close()
{
    stopTimer();
    client.close();
    wanted.clear();
    links = {};
    if (!deviceHasEngine)
    {
        engineOnDevice(true);
        deviceHasEngine = true;
    }
}

// Every port is in the map, an unlinked one with no peer: the map owns the ports' routing, so a
// link that is no longer wanted goes (also one made by hand).
void JackSpeakers::link(const juce::StringArray& peers)
{
    links = {};
    for (int i = 0; i < wanted.size(); ++i)
    {
        auto& peerList = links.jack[wanted[i].toStdString()];
        if (peers[i].isNotEmpty())
            peerList.push_back(peers[i].toStdString());
    }
    if (client.isRunning())
        client.keepLinks(links);
}

void JackSpeakers::timerCallback()
{
    if (wanted.isEmpty() || client.isRunning())
        return;
    client.close(); // the server went: what is left of the client
    if (client.open(name, wanted, source).isEmpty() && !links.jack.empty())
        client.keepLinks(links);
}
