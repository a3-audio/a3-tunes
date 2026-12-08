// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SpeakerOutput.h"

#include "SpeakerSink.h"
#include "SpeakerDecoder.h"

namespace
{
// Port i's peer. The speakers' ports: the saved routing when it is theirs (one peer per port, or one per
// port of the speakers and the Booth); otherwise 1:1 onto the graph's first playback ports. The Booth's
// ports: the saved routing when it was saved for both; otherwise onto the playback ports from its first
// channel on. Outputs past the graph's ports stay unlinked.
juce::StringArray routingFor(int outputs, int boothOutputs, int boothFirst, const juce::StringArray& saved,
                             const juce::StringArray& playback)
{
    const bool savedForBoth = boothOutputs > 0 && saved.size() == outputs + boothOutputs;
    const bool savedForSpeakers = saved.size() == outputs || savedForBoth;
    juce::StringArray peers;
    for (int i = 0; i < outputs; ++i)
        peers.add(savedForSpeakers ? saved[i] : playback[i]); // empty past the last one
    for (int i = 0; i < boothOutputs; ++i)
        peers.add(savedForBoth ? saved[outputs + i] : playback[boothFirst - 1 + i]);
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

juce::String channelRange(int first, int last)
{
    return first == last ? juce::String(first) : juce::String(first) + "-" + juce::String(last);
}

juce::String portRange(const juce::StringArray& names)
{
    return names[0] + (names.size() > 1 ? " to " + names[names.size() - 1] : juce::String());
}
} // namespace

SpeakerOutput::SpeakerOutput(SpeakerSink* preview, LayoutPlaces places) : preview(preview), places(std::move(places))
{
}

SpeakerOutput::~SpeakerOutput()
{
    if (preview == nullptr)
        return;
    if (decoder != nullptr)
        preview->setSpeakers(nullptr);
    if (booth.decoder != nullptr)
        preview->setBooth(nullptr, -1);
}

void SpeakerOutput::attachDevice(OutputDevice hooks)
{
    device = std::move(hooks);
}

bool SpeakerOutput::hasDevice() const
{
    return device.channels != nullptr && device.useFirst != nullptr && device.channels() > 0;
}

int SpeakerOutput::deviceChannels() const
{
    return hasDevice() ? device.channels() : 0;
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

std::vector<SpeakerLayout> SpeakerOutput::boothLayouts() const
{
    return findBoothLayouts(places);
}

bool SpeakerOutput::apply(const OutputSettings& wanted)
{
    if (wanted.kind == OutputKind::phones)
        return usePhones(wanted);
    return useSpeakers(wanted);
}

bool SpeakerOutput::reload(const juce::File& layout, const OutputSettings& wanted)
{
    const bool speakersAreIt = speakersOn() && playing.directory == layout;
    const bool boothIsIt = boothDecoded() && booth.layout.directory == layout;
    if (!speakersAreIt && !boothIsIt)
        return true;
    auto again = wanted;
    if (!speakersOn())
    {
        again.kind = OutputKind::phones;
        return usePhones(again, boothIsIt);
    }
    again.kind = OutputKind::speakers;
    again.layout = playing.directory;
    return useSpeakers(again, speakersAreIt, boothIsIt);
}

juce::String SpeakerOutput::mainName() const
{
    return speakersOn() ? playing.name : juce::String("the phones");
}

bool SpeakerOutput::refuse(const juce::String& why)
{
    lastProblem = "Speakers not used: " + why + ". Still playing on " + mainName() + ".";
    return false;
}

bool SpeakerOutput::refuseBooth(const juce::String& why)
{
    lastProblem = "Booth not used: " + why + ". Still playing on " + mainName()
                  + (booth.on ? " and the Booth as it was" : "") + ".";
    return false;
}

SpeakerOutput::BoothPlan SpeakerOutput::planBooth(const OutputSettings& wanted, int mainWidth, const juce::File& mainLayout,
                                                  bool rebuild) const
{
    BoothPlan plan;
    if (!wanted.booth)
        return plan;
    auto& next = plan.booth;
    next.on = true;
    next.first = wanted.boothChannel > 0 ? wanted.boothChannel : mainWidth + 1;
    const auto layout = wanted.boothLayout != juce::File() ? wanted.boothLayout : mainLayout;
    if (layout == juce::File())
    {
        next.width = sumWidth;
    }
    else if (!rebuild && booth.decoder != nullptr && booth.layout.directory == layout)
    {
        next.decoder = booth.decoder;
        next.layout = booth.layout;
        next.width = booth.width;
    }
    else
    {
        const auto found = boothLayouts();
        const auto chosen = std::find_if(found.begin(), found.end(),
                                         [&](const SpeakerLayout& candidate) { return candidate.directory == layout; });
        if (chosen == found.end())
        {
            plan.refusal = layout.getFullPathName() + " is not a speaker layout (no main.decoder.json there)";
            return plan;
        }
        juce::String error;
        std::shared_ptr<SpeakerDecoder> loaded = SpeakerDecoder::loadBooth(layout, error);
        if (loaded == nullptr)
        {
            plan.refusal = "the booth layout " + chosen->name + " cannot be read (" + error + ")";
            return plan;
        }
        next.decoder = std::move(loaded);
        next.layout = *chosen;
        next.width = next.decoder->outputs();
    }
    if (next.first <= mainWidth)
        plan.refusal = "its channels " + channelRange(next.first, next.last()) + " overlap the "
                       + (mainLayout == juce::File() ? "phones'" : "speakers'") + " channels " + channelRange(1, mainWidth);
    return plan;
}

// The phones on the device's first pair; the Booth beside them as `wanted` asks, or, refused, as it was
// (off after the speakers: it went with them). The device opens what both need.
bool SpeakerOutput::usePhones(const OutputSettings& wanted, bool rebuildBooth)
{
    lastProblem.clear();
    const bool wasSpeakers = speakersOn();
    const auto before = booth;
    if (wasSpeakers)
        stopSpeakers();
    const auto plan = planBooth(wanted, phonesChannels, {}, rebuildBooth);
    auto why = plan.refusal;
    if (why.isEmpty() && plan.booth.on && !hasDevice())
        why = "no audio device is open";
    if (why.isEmpty() && plan.booth.on && device.channels() < plan.booth.last())
        why = "the audio device has " + juce::String(device.channels()) + " output channels, the Booth needs "
              + juce::String(plan.booth.last());
    const auto target = why.isEmpty() ? plan.booth : booth;
    const auto width = target.on ? std::max(phonesChannels, target.last()) : phonesChannels;
    if (hasDevice() && width != deviceWidth)
    {
        if (const auto refusal = device.useFirst(width); refusal.isNotEmpty())
        {
            const auto back = wasSpeakers ? phonesChannels : deviceWidth;
            device.useFirst(back);
            deviceWidth = back;
            if (wasSpeakers && onChange)
                onChange();
            return refuseBooth(why.isNotEmpty() ? why
                                                : "the audio device could not open " + juce::String(width) + " channels ("
                                                      + refusal + ")");
        }
        deviceWidth = width;
    }
    setBooth(target, target.first - 1);
    if ((wasSpeakers || booth != before) && onChange)
        onChange();
    return why.isEmpty() || refuseBooth(why);
}

void SpeakerOutput::setBooth(const Booth& next, int boothChannelInOutput)
{
    const auto channel = next.on ? boothChannelInOutput : -1;
    const bool routeChanges = next.on != booth.on || next.decoder != booth.decoder
                              || (next.on && (next.first != booth.first || channel != boothChannel));
    booth = next;
    boothChannel = channel;
    if (routeChanges && preview != nullptr)
        preview->setBooth(next.on ? next.decoder : nullptr, channel);
}

// The ports' client closes first, so the speakers never get the phones' pair. The Booth goes with them;
// the device is left as it is (usePhones opens what the phones need).
void SpeakerOutput::stopSpeakers()
{
    if (onOwnPorts)
        ports.close();
    onOwnPorts = false;
    preview->setSpeakers(nullptr);
    decoder.reset();
    playing = {};
    peers.clear();
    portsProblem.clear();
    setBooth({}, -1);
}

// Every check before anything changes: the layout and its decoder (built and prepared here), the
// Booth's. Then the speakers' own ports; when they cannot open, the device's first channels.
bool SpeakerOutput::useSpeakers(const OutputSettings& wanted, bool rebuild, bool rebuildBooth)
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

    const bool sameSpeakers = speakersOn() && chosen->directory == playing.directory && !rebuild;
    std::shared_ptr<SpeakerDecoder> next = decoder;
    if (!sameSpeakers)
    {
        juce::String error;
        next = SpeakerDecoder::load(chosen->directory, error);
        if (next == nullptr)
            return refuse("the layout " + chosen->name + " cannot be read (" + error + ")");
    }
    const auto plan = planBooth(wanted, next->outputs(), chosen->directory, rebuildBooth);
    auto boothWhy = plan.refusal;
    const auto target = boothWhy.isEmpty() ? plan.booth : (sameSpeakers ? booth : Booth{});
    if (sameSpeakers && target == booth)
    {
        lastProblem.clear();
        if (onOwnPorts)
            if (const auto routed = routingFor(next->outputs(), booth.decoder != nullptr ? booth.width : 0, booth.first,
                                               wanted.ports, ports.playbackPorts());
                routed != peers)
                routePorts(routed);
        return boothWhy.isEmpty() || refuseBooth(boothWhy);
    }

    const bool wasOn = speakersOn();
    if (hasPorts() && playOnOwnPorts(next, *chosen, target, wanted.ports))
        return boothWhy.isEmpty() || refuseBooth(boothWhy);
    if (playOnDevice(next, *chosen, target, boothWhy))
        return boothWhy.isEmpty() || refuseBooth(boothWhy);
    if (speakersOn() != wasOn && onChange)
        onChange(); // the old layout's ports went with the failed open: the phones play now
    return false;
}

juce::StringArray SpeakerOutput::allPortNames(const SpeakerDecoder& speakers, const Booth& with) const
{
    auto names = speakers.portNames();
    if (with.decoder != nullptr)
        names.addArray(with.decoder->portNames());
    return names;
}

bool SpeakerOutput::playOnOwnPorts(std::shared_ptr<SpeakerDecoder> next, const SpeakerLayout& chosen, const Booth& target,
                                   const juce::StringArray& saved)
{
    const bool deviceHadThem = speakersOn() && !onOwnPorts;
    if (const auto why = ports.open(allPortNames(*next, target)); why.isNotEmpty())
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
            setBooth({}, -1);
        }
        return false;
    }
    if (deviceHadThem && hasDevice())
    {
        device.useFirst(phonesChannels);
        deviceWidth = phonesChannels;
    }
    onOwnPorts = true;
    portsProblem.clear();
    const auto boothPorts = target.decoder != nullptr ? target.width : 0;
    peers = routingFor(next->outputs(), boothPorts, target.first, saved, ports.playbackPorts());
    ports.link(peers);
    install(std::move(next), chosen, target, peers.size() - boothPorts);
    return true;
}

// Main's channels and the Booth's together; a device too small for the Booth plays the speakers alone.
bool SpeakerOutput::playOnDevice(std::shared_ptr<SpeakerDecoder> next, const SpeakerLayout& chosen, Booth target,
                                 juce::String& boothWhy)
{
    const auto noPorts = portsProblem.isEmpty() ? juce::String() : " (no JACK ports of their own: " + portsProblem + ")";
    if (!hasDevice())
        return refuse("no audio device is open" + noPorts);
    const auto needed = next->outputs();
    const auto available = device.channels();
    if (available < needed)
        return refuse("the audio device has " + juce::String(available) + " output channels, the layout " + chosen.name
                      + " needs " + juce::String(needed) + noPorts);
    if (target.on && available < target.last())
    {
        if (boothWhy.isEmpty())
            boothWhy = "the audio device has " + juce::String(available) + " output channels, the speakers and the Booth need "
                       + juce::String(target.last());
        // The same speakers on the device: their Booth fits as it plays, and plays on; otherwise none.
        const bool sameOnDevice = speakersOn() && !onOwnPorts && next == decoder;
        target = sameOnDevice ? booth : Booth{};
    }
    const auto width = std::max(needed, target.on ? target.last() : 0);
    const bool deviceHasThem = speakersOn() && !onOwnPorts;
    if (!deviceHasThem || width != deviceWidth)
    {
        if (const auto refusal = device.useFirst(width); refusal.isNotEmpty())
        {
            device.useFirst(deviceWidth);
            return refuse("the audio device could not open " + juce::String(width) + " channels (" + refusal + ")" + noPorts);
        }
        deviceWidth = width;
    }
    onOwnPorts = false;
    install(std::move(next), chosen, target, target.first - 1);
    return true;
}

// The speakers' decoder is handed over only when it is another one: the one playing is never prepared again.
void SpeakerOutput::install(std::shared_ptr<SpeakerDecoder> next, const SpeakerLayout& chosen, const Booth& target,
                            int boothChannelInOutput)
{
    if (next != decoder)
        preview->setSpeakers(next);
    decoder = std::move(next);
    playing = chosen;
    setBooth(target, boothChannelInOutput);
    lastProblem.clear();
    if (onChange)
        onChange();
}

juce::StringArray SpeakerOutput::portNames() const
{
    return ownPorts() ? allPortNames(*decoder, booth) : juce::StringArray();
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
    const auto total = decoder->outputs() + (booth.decoder != nullptr ? booth.width : 0);
    if (next.size() != total)
    {
        lastProblem = "Ports not chosen: the layout " + playing.name
                      + (booth.decoder != nullptr ? juce::String(" and the Booth have ") : juce::String(" has "))
                      + juce::String(total) + " outputs, " + juce::String(next.size()) + " ports were given.";
        return false;
    }
    peers = next;
    ports.link(peers);
    lastProblem.clear();
    return true;
}

juce::String SpeakerOutput::boothSummary() const
{
    if (!booth.on)
        return {};
    if (booth.decoder == nullptr)
        return ", Booth on channels " + channelRange(booth.first, booth.last());
    const auto where = ownPorts() ? "JACK ports " + portRange(booth.decoder->portNames())
                                  : "channels " + channelRange(booth.first, booth.last());
    return "; Booth: " + booth.layout.name + ", " + juce::String(booth.width) + " outputs on " + where;
}

juce::String SpeakerOutput::summary() const
{
    if (!speakersOn())
        return "Phones (binaural)" + boothSummary();
    const auto outputs = decoder->outputs();
    if (onOwnPorts)
        return "Speakers: " + playing.name + ", " + juce::String(outputs) + " outputs on JACK ports "
               + portRange(decoder->portNames()) + ", " + juce::String(linkedCount(peers)) + " linked" + boothSummary();
    auto text = "Speakers: " + playing.name + ", " + juce::String(outputs) + " outputs on channels 1-"
                + juce::String(outputs) + " of the audio device";
    if (portsProblem.isNotEmpty())
        text << " (no JACK ports of their own: " << portsProblem << ")";
    return text + boothSummary();
}

juce::String SpeakerOutput::indicator() const
{
    return speakersOn() ? "SPEAKERS" : "PHONES";
}
