// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Settings.h"
#include "SpeakerLayouts.h"

#include <functional>
#include <memory>

class SpatialPreview;
class SpeakerDecoder;

// The audio device as the output choice sees it.
struct OutputDevice
{
    std::function<int()> channels;                  // the output channels it can open; 0: none is open
    std::function<juce::String(int count)> useFirst; // plays on channels 1..count; empty when done, else why not
};

// Where the preview is heard: the phones (binaural, today's two channels) or the speakers of one
// layout (its main zone through SpeakerDecoder, onto the device's first channels 1:1). Either, not
// both. A choice that cannot be played (no layout, a layout that cannot be read, a device with
// fewer channels than the layout has outputs, no device open, the device refusing) changes
// nothing: what played before plays on, and problem() says why in plain words. No channel is ever
// dropped: a layout plays on all its outputs or not at all. Message thread only: the decoder is
// built and prepared here and handed to the preview (SpatialPreview::setSpeakers).
class SpeakerOutput
{
public:
    // `preview` null (IEM refused it): only the phones' plain sum exists, speakers are unavailable.
    SpeakerOutput(SpatialPreview*, LayoutPlaces);
    ~SpeakerOutput();

    // The application's device, once it is open; until then a speaker choice is refused.
    void attachDevice(OutputDevice);
    bool hasDevice() const;

    // Walks the places now (a layout saved meanwhile shows up).
    std::vector<SpeakerLayout> layouts() const;

    // True when it plays so now (also when it already did); false, and problem(), when not.
    bool apply(const OutputSettings&);
    bool speakersOn() const { return decoder != nullptr; }
    // The layout playing; empty on phones.
    const SpeakerLayout& playingLayout() const { return playing; }
    // Why the last apply was refused; empty after one that worked.
    const juce::String& problem() const { return lastProblem; }
    // What plays now, one line: "Phones (binaural)" or "Speakers: Default 4.1, 5 outputs on
    // channels 1-5 of the audio device".
    juce::String summary() const;
    // For the transport: "PHONES" or "SPEAKERS".
    juce::String indicator() const;

    // After every change of what plays.
    std::function<void()> onChange;

private:
    bool refuse(const juce::String& why);
    bool usePhones();
    bool useSpeakers(const juce::File& layout);

    SpatialPreview* preview;
    LayoutPlaces places;
    OutputDevice device;
    std::shared_ptr<SpeakerDecoder> decoder;
    SpeakerLayout playing;
    juce::String lastProblem;
};
