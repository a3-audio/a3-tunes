// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SpeakerOutput.h"

#include "SpeakerSink.h"
#include "SpeakerDecoder.h"

namespace
{
// The saved routing when it is this layout's (one peer per port); otherwise 1:1 onto the graph's
// first playback ports, the outputs past them unlinked.
juce::StringArray routingFor(int outputs, const juce::StringArray& saved, const juce::StringArray& playback)
{
    if (saved.size() == outputs)
        return saved;
    juce::StringArray peers;
    for (int i = 0; i < outputs; ++i)
        peers.add(playback[i]); // empty past the last one
    return peers;
}

int linkedCount(const juce::StringArray& peers)
{
    int linked = 0;
    for (const auto& peer : peers)
        if (peer.isNotEmpty())
            ++linked;
    return linked;
}
} // namespace

SpeakerOutput::SpeakerOutput(SpeakerSink* preview, LayoutPlaces places) : preview(preview), places(std::move(places))
{
}

SpeakerOutput::~SpeakerOutput()
{
    if (preview != nullptr && decoder != nullptr)
        preview->setSpeakers(nullptr);
}

void SpeakerOutput::attachDevice(OutputDevice hooks)
{
    device = std::move(hooks);
}

bool SpeakerOutput::hasDevice() const
{
    return device.channels != nullptr && device.useFirst != nullptr && device.channels() > 0;
}

void SpeakerOutput::attachPorts(SpeakerPorts hooks)
{
    ports = std::move(hooks);
}

bool SpeakerOutput::hasPorts() const
{
    return ports.open != nullptr && ports.close != nullptr && ports.playbackPorts != nullptr && ports.link != nullptr;
}

std::vector<SpeakerLayout> SpeakerOutput::layouts() const
{
    return findSpeakerLayouts(places);
}

bool SpeakerOutput::apply(const OutputSettings& wanted)
{
    if (wanted.kind == OutputKind::phones)
        return usePhones(wanted.booth);
    return useSpeakers(wanted);
}

bool SpeakerOutput::reload(const juce::File& layout, const OutputSettings& wanted)
{
    if (!speakersOn() || playing.directory != layout)
        return true;
    auto again = wanted;
    again.kind = OutputKind::speakers;
    again.layout = layout;
    return useSpeakers(again, true);
}

bool SpeakerOutput::refuse(const juce::String& why)
{
    lastProblem = "Speakers not used: " + why + ". Still playing on "
                  + (speakersOn() ? playing.name : juce::String("the phones")) + ".";
    return false;
}

bool SpeakerOutput::usePhones(bool booth)
{
    lastProblem.clear();
    const bool wasSpeakers = speakersOn();
    if (wasSpeakers)
        stopSpeakers();
    const bool played = setBooth(booth);
    if (wasSpeakers && onChange)
        onChange();
    return played;
}

// The phones' pair, or the phones and the Booth (channels 1-4); a device that cannot is said, and the
// phones play on as they were.
bool SpeakerOutput::setBooth(bool on)
{
    const int wanted = on ? boothChannels : phonesChannels;
    if (wanted == phonesWidth)
        return true;
    if (!hasDevice())
    {
        if (on)
            return refuseBooth("no audio device is open");
        phonesWidth = wanted;
        return true;
    }
    if (const auto available = device.channels(); available < wanted)
        return refuseBooth("the audio device has " + juce::String(available) + " output channels, the Booth needs "
                           + juce::String(wanted));
    if (const auto refusal = device.useFirst(wanted); refusal.isNotEmpty())
    {
        device.useFirst(phonesWidth);
        return refuseBooth("the audio device could not open " + juce::String(wanted) + " channels (" + refusal + ")");
    }
    phonesWidth = wanted;
    if (onChange)
        onChange();
    return true;
}

bool SpeakerOutput::refuseBooth(const juce::String& why)
{
    lastProblem = "Booth not used: " + why + ". Still playing on the phones.";
    return false;
}

// The ports' client closes first, so the speakers never get the phones' pair; a device that played
// the speakers goes back to the phones' two channels.
void SpeakerOutput::stopSpeakers()
{
    if (onOwnPorts)
        ports.close();
    else if (hasDevice())
        device.useFirst(phonesWidth);
    onOwnPorts = false;
    preview->setSpeakers(nullptr);
    decoder.reset();
    playing = {};
    peers.clear();
    portsProblem.clear();
}

// Every check before anything changes: the layout and its decoder (built and prepared here). Then
// the speakers' own ports; when they cannot open, the device's first channels.
bool SpeakerOutput::useSpeakers(const OutputSettings& wanted, bool rebuild)
{
    if (preview == nullptr)
        return refuse("the 3D engine is not available (IEM refused it)");
    const auto found = layouts();
    if (found.empty())
        return refuse("there is no speaker layout on this machine");
    const auto chosen = wanted.layout == juce::File()
                            ? found.begin()
                            : std::find_if(found.begin(), found.end(),
                                           [&](const SpeakerLayout& layout) { return layout.directory == wanted.layout; });
    if (chosen == found.end())
        return refuse(wanted.layout.getFullPathName() + " is not a speaker layout (no main.decoder.json there)");
    if (speakersOn() && chosen->directory == playing.directory && !rebuild)
    {
        lastProblem.clear();
        if (onOwnPorts)
            if (const auto next = routingFor(decoder->outputs(), wanted.ports, ports.playbackPorts()); next != peers)
                routePorts(next);
        return true;
    }

    juce::String error;
    std::shared_ptr<SpeakerDecoder> next = SpeakerDecoder::load(chosen->directory, error);
    if (next == nullptr)
        return refuse("the layout " + chosen->name + " cannot be read (" + error + ")");
    const bool wasOn = speakersOn();
    if (hasPorts() && playOnOwnPorts(next, *chosen, wanted.ports))
        return true;
    if (playOnDevice(std::move(next), *chosen))
        return true;
    if (speakersOn() != wasOn && onChange)
        onChange(); // the old layout's ports went with the failed open: the phones play now
    return false;
}

bool SpeakerOutput::playOnOwnPorts(std::shared_ptr<SpeakerDecoder> next, const SpeakerLayout& chosen,
                                   const juce::StringArray& saved)
{
    const bool deviceHadThem = speakersOn() && !onOwnPorts;
    if (const auto why = ports.open(next->portNames()); why.isNotEmpty())
    {
        portsProblem = why;
        if (onOwnPorts)
        {
            // The open closed the old client: its layout has nowhere to play.
            onOwnPorts = false;
            preview->setSpeakers(nullptr);
            decoder.reset();
            playing = {};
            peers.clear();
        }
        return false;
    }
    if (deviceHadThem && hasDevice())
        device.useFirst(phonesWidth);
    onOwnPorts = true;
    portsProblem.clear();
    peers = routingFor(next->outputs(), saved, ports.playbackPorts());
    ports.link(peers);
    install(std::move(next), chosen);
    return true;
}

bool SpeakerOutput::playOnDevice(std::shared_ptr<SpeakerDecoder> next, const SpeakerLayout& chosen)
{
    const auto noPorts = portsProblem.isEmpty() ? juce::String() : " (no JACK ports of their own: " + portsProblem + ")";
    if (!hasDevice())
        return refuse("no audio device is open" + noPorts);
    const auto needed = next->outputs();
    const auto available = device.channels();
    if (available < needed)
        return refuse("the audio device has " + juce::String(available) + " output channels, the layout " + chosen.name
                      + " needs " + juce::String(needed) + noPorts);
    if (const auto refusal = device.useFirst(needed); refusal.isNotEmpty())
    {
        device.useFirst(speakersOn() ? decoder->outputs() : phonesWidth);
        return refuse("the audio device could not open " + juce::String(needed) + " channels (" + refusal + ")" + noPorts);
    }
    install(std::move(next), chosen);
    return true;
}

void SpeakerOutput::install(std::shared_ptr<SpeakerDecoder> next, const SpeakerLayout& chosen)
{
    preview->setSpeakers(next);
    decoder = std::move(next);
    playing = chosen;
    lastProblem.clear();
    if (onChange)
        onChange();
}

juce::StringArray SpeakerOutput::portNames() const
{
    return ownPorts() ? decoder->portNames() : juce::StringArray();
}

juce::StringArray SpeakerOutput::playbackPorts() const
{
    return ownPorts() ? ports.playbackPorts() : juce::StringArray();
}

bool SpeakerOutput::routePorts(const juce::StringArray& next)
{
    if (!ownPorts())
    {
        lastProblem = "Ports not chosen: "
                      + (!speakersOn()          ? juce::String("the speakers are not playing")
                         : portsProblem.isEmpty() ? juce::String("the speakers play on the audio device's channels, "
                                                                 "there are no JACK ports of their own here")
                                                  : "the speakers play on the audio device's channels (no JACK ports of "
                                                    "their own: " + portsProblem + ")")
                      + ".";
        return false;
    }
    if (next.size() != decoder->outputs())
    {
        lastProblem = "Ports not chosen: the layout " + playing.name + " has " + juce::String(decoder->outputs())
                      + " outputs, " + juce::String(next.size()) + " ports were given.";
        return false;
    }
    peers = next;
    ports.link(peers);
    lastProblem.clear();
    return true;
}

juce::String SpeakerOutput::summary() const
{
    if (!speakersOn())
        return boothOn() ? "Phones (binaural), Booth on channels 3-4" : "Phones (binaural)";
    const auto outputs = decoder->outputs();
    if (onOwnPorts)
    {
        const auto names = decoder->portNames();
        return "Speakers: " + playing.name + ", " + juce::String(outputs) + " outputs on JACK ports " + names[0]
               + (outputs > 1 ? " to " + names[outputs - 1] : juce::String()) + ", "
               + juce::String(linkedCount(peers)) + " linked";
    }
    auto text = "Speakers: " + playing.name + ", " + juce::String(outputs) + " outputs on channels 1-"
                + juce::String(outputs) + " of the audio device";
    if (portsProblem.isNotEmpty())
        text << " (no JACK ports of their own: " << portsProblem << ")";
    return text;
}

juce::String SpeakerOutput::indicator() const
{
    return speakersOn() ? "SPEAKERS" : "PHONES";
}
