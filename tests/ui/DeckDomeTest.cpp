// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckDome.h"
#include "ui/EditorStyleFromPalette.h"
#include "ui/Mixer.h"

#include <gtest/gtest.h>

namespace
{
constexpr double frame = 1.0 / 30.0;

struct DeckDomes : ::testing::Test
{
    const EditorStyle style = domeStyleFromPalette();
    SphereView sphere{style};
    Mixer mixer;
    DeckDome dome{sphere, mixer, 1};
    int trackA = 0, trackB = 0;

    // Plays `frames` looks from `position` on: stem 0 turns, stem 1 stands.
    void play(const void* track, double position, int frames)
    {
        for (int i = 0; i < frames; ++i)
        {
            clock += frame;
            position += frame;
            dome.show(track, {{(float)(60.0 * position), 10.0f, 60.0f}, {90.0f, 0.0f, 60.0f}}, 1, position, clock);
        }
    }
    size_t tailOf(size_t stem) const { return sphere.tailsShown().size() > stem ? sphere.tailsShown()[stem].size() : 0; }
    double clock = 100.0;
};
} // namespace

TEST_F(DeckDomes, TheSphereGetsTheSelectionAndTheTails)
{
    play(&trackA, 1.0, 20);
    EXPECT_EQ(sphere.selectedStemShown(), 1);
    EXPECT_GT(tailOf(0), 10u);
    EXPECT_EQ(tailOf(1), 0u) << "it stands still";
}

TEST_F(DeckDomes, AJumpAndANewTrackClearTheTails)
{
    play(&trackA, 1.0, 20);
    play(&trackA, 41.0, 1);
    EXPECT_EQ(tailOf(0), 0u) << "a hot cue";
    play(&trackA, 41.0 + frame, 20);
    EXPECT_GT(tailOf(0), 10u) << "it grows again";
    play(&trackB, 41.0 + 21.0 * frame, 1);
    EXPECT_EQ(tailOf(0), 0u) << "another track at the same place";
}

TEST_F(DeckDomes, WhatTheDeskSilencesIsMuted)
{
    play(&trackA, 1.0, 1);
    EXPECT_EQ(sphere.mutedShown(), (std::vector<bool>{false, false}));
    mixer.stemMute(1, 0).store(true);
    play(&trackA, 1.0, 1);
    EXPECT_EQ(sphere.mutedShown(), (std::vector<bool>{true, false}));
    mixer.stemMute(1, 0).store(false);
    mixer.stemMute(0, 0).store(true);
    mixer.stemSolo(1, 0).store(true);
    play(&trackA, 1.0, 1);
    EXPECT_EQ(sphere.mutedShown(), (std::vector<bool>{false, true})) << "deck B's own solo, not deck A's mute";
}

TEST_F(DeckDomes, AnEmptyDeckShowsNothing)
{
    play(&trackA, 1.0, 20);
    dome.show(nullptr, {}, 1, 0.0, clock + frame);
    EXPECT_TRUE(sphere.tailsShown().empty());
    EXPECT_TRUE(sphere.mutedShown().empty());
}
