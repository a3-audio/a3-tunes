// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>

class SpeakerDecoder;

// The legacy single-deck preview's speaker hooks (SpatialPreview; DeckEngine has ZoneSink instead): the
// player whose audio a decoder decodes.
// setSpeakers prepares the decoder there and hands it to the audio thread (null: back to the
// phones); speakerOutputs is how many outputs it plays on now, 0 on the phones. setBooth does the
// same for the Booth: its own decoder (a booth layout) from `firstChannel` (0-based) of the output on,
// or, with no decoder, Main's sum as a pair there (on the phones); firstChannel < 0: no Booth.
// boothOutputs is how many outputs the Booth's decoder plays on, 0 without one. Message thread,
// speakerOutputs and boothOutputs any thread.
class SpeakerSink
{
public:
    virtual ~SpeakerSink() = default;
    virtual void setSpeakers(std::shared_ptr<SpeakerDecoder>) = 0;
    virtual int speakerOutputs() const = 0;
    virtual void setBooth(std::shared_ptr<SpeakerDecoder>, int firstChannel) = 0;
    virtual int boothOutputs() const = 0;
};
