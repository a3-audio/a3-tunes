// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>

class SpeakerDecoder;

// What the speaker output (SpeakerOutput) hands its decoder to: the player whose audio it decodes.
// setSpeakers prepares the decoder there and hands it to the audio thread (null: back to the
// phones); speakerOutputs is how many outputs it plays on now, 0 on the phones. Message thread,
// speakerOutputs any thread.
class SpeakerSink
{
public:
    virtual ~SpeakerSink() = default;
    virtual void setSpeakers(std::shared_ptr<SpeakerDecoder>) = 0;
    virtual int speakerOutputs() const = 0;
};
