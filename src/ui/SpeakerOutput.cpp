// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SpeakerOutput.h"

#include "SpatialPreview.h"
#include "SpeakerDecoder.h"

namespace
{
constexpr int phonesChannels = 2;
} // namespace

SpeakerOutput::SpeakerOutput(SpatialPreview* preview, LayoutPlaces places) : preview(preview), places(std::move(places))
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

std::vector<SpeakerLayout> SpeakerOutput::layouts() const
{
    return findSpeakerLayouts(places);
}

bool SpeakerOutput::apply(const OutputSettings& wanted)
{
    if (wanted.kind == OutputKind::phones)
        return usePhones();
    return useSpeakers(wanted.layout);
}

bool SpeakerOutput::refuse(const juce::String& why)
{
    lastProblem = "Speakers not used: " + why + ". Still playing on "
                  + (speakersOn() ? playing.name : juce::String("the phones")) + ".";
    return false;
}

bool SpeakerOutput::usePhones()
{
    lastProblem.clear();
    if (!speakersOn())
        return true;
    preview->setSpeakers(nullptr);
    decoder.reset();
    playing = {};
    if (hasDevice())
        device.useFirst(phonesChannels); // two channels always open on a device that played more
    if (onChange)
        onChange();
    return true;
}

// Every check before anything changes: the layout, its decoder (built and prepared here), the
// device's channels; only then the device is asked, and only when it agreed the preview switches.
bool SpeakerOutput::useSpeakers(const juce::File& wantedLayout)
{
    if (preview == nullptr)
        return refuse("the 3D engine is not available (IEM refused it)");
    const auto found = layouts();
    if (found.empty())
        return refuse("there is no speaker layout on this machine");
    const auto chosen = wantedLayout == juce::File()
                            ? found.begin()
                            : std::find_if(found.begin(), found.end(),
                                           [&](const SpeakerLayout& layout) { return layout.directory == wantedLayout; });
    if (chosen == found.end())
        return refuse(wantedLayout.getFullPathName() + " is not a speaker layout (no main.decoder.json there)");
    if (speakersOn() && chosen->directory == playing.directory)
    {
        lastProblem.clear();
        return true;
    }

    juce::String error;
    std::shared_ptr<SpeakerDecoder> next = SpeakerDecoder::load(chosen->directory, error);
    if (next == nullptr)
        return refuse("the layout " + chosen->name + " cannot be read (" + error + ")");
    if (!hasDevice())
        return refuse("no audio device is open");
    const auto needed = next->outputs();
    const auto available = device.channels();
    if (available < needed)
        return refuse("the audio device has " + juce::String(available) + " output channels, the layout "
                      + chosen->name + " needs " + juce::String(needed));
    if (const auto refusal = device.useFirst(needed); refusal.isNotEmpty())
    {
        device.useFirst(speakersOn() ? decoder->outputs() : phonesChannels);
        return refuse("the audio device could not open " + juce::String(needed) + " channels (" + refusal + ")");
    }

    preview->setSpeakers(next);
    decoder = std::move(next);
    playing = *chosen;
    lastProblem.clear();
    if (onChange)
        onChange();
    return true;
}

juce::String SpeakerOutput::summary() const
{
    if (!speakersOn())
        return "Phones (binaural)";
    return "Speakers: " + playing.name + ", " + juce::String(decoder->outputs()) + " outputs on channels 1-"
           + juce::String(decoder->outputs()) + " of the audio device";
}

juce::String SpeakerOutput::indicator() const
{
    return speakersOn() ? "SPEAKERS" : "PHONES";
}
