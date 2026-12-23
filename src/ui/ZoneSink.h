// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ZoneLayout.h"

#include <juce_core/juce_core.h>

#include <memory>

class SpeakerDecoder;

// What ZoneOutputs hands the zones' decoders and the phones' curve to: the engine whose audio they decode
// (DeckEngine). setZone prepares a decoder there and hands it to the audio thread (null: that zone is
// silent). Message thread.
class ZoneSink
{
public:
    virtual ~ZoneSink() = default;
    virtual void setZone(OutputZone, std::shared_ptr<SpeakerDecoder>) = 0;
    // IEM's name of the headphone curve; empty: none. False for a curve IEM has no data for.
    virtual bool setPhonesEq(const juce::String& iemName) = 0;
    // The ambisonic orders (1 to 3): what the decks are encoded at, for every decoder here, and what the phones'
    // binaural decoder reads of it (at most the first). A zone's own is its decoder's (SpeakerDecoder::order).
    virtual void setOrders(int bus, int phones) = 0;
};
