// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "MessagePump.h"
#include "ui/EditorSession.h"

#include <gtest/gtest.h>

// What a device does for the window's decks in a test: prepares them once (44.1 kHz, blocks of
// `blockSize`) and renders blocks. The selected deck decodes its set in the background; until it
// is ready it stands silent, so the blocks wait for it.
namespace deckplay
{
inline void prepare(EditorSession& session, int blockSize = 512)
{
    if (!session.decks().prepared())
        session.decks().prepareToPlay(blockSize, 44100.0);
}

inline bool ready(EditorSession& session)
{
    const auto& player = session.transport().deck().player();
    return uitest::pumpUntil([&] { return !player.isLoaded() || player.isReady(); });
}

inline void render(EditorSession& session, int blocks, int blockSize = 512)
{
    prepare(session, blockSize);
    EXPECT_TRUE(ready(session)) << "the deck decodes its set";
    juce::AudioBuffer<float> buffer(2, blockSize);
    for (int i = 0; i < blocks; ++i)
        session.decks().getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
}
} // namespace deckplay
