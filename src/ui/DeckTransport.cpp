// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DeckTransport.h"

#include "LoadedTrack.h"

#include <cmath>

DeckTransport::DeckTransport(DeckEngine& engine) : decks(engine) {}

void DeckTransport::select(int index)
{
    chosen = juce::jlimit(0, DeckEngine::decks - 1, index);
}

void DeckTransport::play()
{
    deck().player().play();
}

void DeckTransport::pause()
{
    deck().player().pause();
}

bool DeckTransport::playing() const
{
    return deck().player().isPlaying();
}

// The player truncates seconds to its frame: half a frame on lands exactly on `frame`.
void DeckTransport::seekFrames(juce::int64 frame)
{
    deck().player().setPosition(((double)frame + 0.5) / editorSampleRate);
}

void DeckTransport::seekPlayerToSeconds(StemDeckPlayer& player, double seconds)
{
    const auto frame = (juce::int64)std::llround(seconds * editorSampleRate);
    player.setPosition(((double)frame + 0.5) / editorSampleRate);
}

juce::int64 DeckTransport::positionFrames() const
{
    return (juce::int64)std::llround(deck().player().getPosition() * editorSampleRate);
}

juce::int64 DeckTransport::lengthFrames() const
{
    return (juce::int64)std::llround(deck().player().getLength() * editorSampleRate);
}

std::uint32_t DeckTransport::seekCount() const
{
    return deck().player().seeks();
}

int DeckTransport::sourceCount() const
{
    const auto& set = deck().loadedSet();
    return set ? set->numLoaded() : 0;
}

void DeckTransport::setPreviewOn(bool on)
{
    for (int d = 0; d < DeckEngine::decks; ++d)
        decks.setThreeD(d, on);
}

bool DeckTransport::previewOn() const
{
    return decks.threeD(chosen);
}

bool DeckTransport::previewApplies() const
{
    return decks.threeDApplies(chosen);
}

bool DeckTransport::previewHeard() const
{
    return previewApplies() && previewOn() && decks.prepared();
}
