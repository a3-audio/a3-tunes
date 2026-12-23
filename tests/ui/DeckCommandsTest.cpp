// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeckCommands.h"
#include "TestAudio.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

#include <utility>
#include <vector>

// PLAY and CUE on real decks, blocks rendered as a device asks for them. The rule itself is a3-deck's CuePlay and has
// its own tests; here is that the player does it, and what the lamps read off it.
namespace
{
using cuelight::CueLight;

struct DeckCommandsFlow : ::testing::Test
{
    static constexpr int blockSize = 256;
    static constexpr double rate = 44100.0;
    static constexpr double nearCue = 0.010; // CuePlay's own tolerance
    tiny::TempDir temp;
    DeckEngine decks;
    DeckCommands commands{decks};
    std::vector<std::pair<int, bool>> changes;

    DeckCommandsFlow()
    {
        for (int d = 0; d < DeckEngine::decks; ++d)
            decks.setThreeD(d, false);
        decks.prepareToPlay(blockSize, rate);
        commands.onChange = [this](int deck, bool moved) { changes.push_back({deck, moved}); };
    }

    StemDeckPlayer& player(int deck) { return decks.deck(deck).player(); }

    void load(int deck, double seconds = 20.0)
    {
        testaudio::Format format;
        format.flac = false; // WAV is mapped: ready at once
        const auto file = temp.dir.getNonexistentChildFile("stem", ".wav");
        ASSERT_TRUE(testaudio::write(file, seconds, format, [](int, juce::int64) { return 0.1f; }));
        StemSet set;
        set.files[0] = file;
        ASSERT_EQ(decks.load(deck, set), juce::String());
        player(deck).setBeatGrid({120.0, 0.0});
        player(deck).setQuantize(false);
    }

    void render(double seconds)
    {
        juce::AudioBuffer<float> buffer(2, blockSize);
        for (int b = 0; b < juce::roundToInt(seconds * rate / blockSize); ++b)
            decks.getNextAudioBlock(juce::AudioSourceChannelInfo(buffer));
    }

    void standAtTheCue(int deck, double seconds)
    {
        player(deck).setPosition(seconds);
        commands.cue(deck, true);
        commands.cue(deck, false);
        ASSERT_NEAR(player(deck).getCuePoint(), seconds, 1e-3);
        changes.clear();
    }
};
} // namespace

TEST_F(DeckCommandsFlow, CueHeldPlaysAndReturnsOnRelease)
{
    load(0);
    standAtTheCue(0, 3.0);
    commands.cue(0, true);
    commands.cue(0, true); // every touch arrives twice
    EXPECT_TRUE(player(0).isPlaying());
    EXPECT_FALSE(commands.playing(0)) << "a preview is no PLAY";
    render(1.0);
    EXPECT_NEAR(player(0).getPosition(), 4.0, 0.05) << "it plays while held";
    commands.cue(0, false);
    commands.cue(0, false);
    EXPECT_FALSE(player(0).isPlaying());
    EXPECT_NEAR(player(0).getPosition(), 3.0, nearCue);
    render(0.5);
    EXPECT_NEAR(player(0).getPosition(), 3.0, nearCue) << "and waits there";
    ASSERT_GE(changes.size(), 2u);
    EXPECT_EQ(changes.front(), (std::pair<int, bool>{0, true})) << "the views follow the preview";
}

TEST_F(DeckCommandsFlow, PlayDuringTheHoldPlaysOn)
{
    load(0);
    standAtTheCue(0, 3.0);
    commands.cue(0, true);
    render(0.5);
    const auto seeks = player(0).seeks();
    commands.play(0);
    EXPECT_TRUE(commands.playing(0));
    commands.cue(0, false);
    render(0.5);
    EXPECT_TRUE(player(0).isPlaying());
    EXPECT_EQ(player(0).seeks(), seeks) << "without a gap";
    EXPECT_NEAR(player(0).getPosition(), 4.0, 0.05);
}

TEST_F(DeckCommandsFlow, PlayingCueGoesBackAndWaits)
{
    load(0);
    standAtTheCue(0, 3.0);
    commands.play(0);
    render(1.0);
    commands.cue(0, true);
    EXPECT_FALSE(player(0).isPlaying()) << "held too: the preview is the next press";
    EXPECT_NEAR(player(0).getPosition(), 3.0, nearCue);
    commands.cue(0, false);
    EXPECT_NEAR(player(0).getPosition(), 3.0, nearCue);
    EXPECT_FALSE(player(0).isPlaying());
}

TEST_F(DeckCommandsFlow, ALoadDuringTheHoldEndsThePreview)
{
    load(0);
    standAtTheCue(0, 3.0);
    commands.cue(0, true);
    ASSERT_TRUE(player(0).isPlaying());
    player(0).pause(); // as EditorSession loads a deck
    load(0);
    player(0).setPosition(1.0);
    commands.play(0);
    EXPECT_TRUE(commands.playing(0)) << "PLAY starts the new track, it does not take a preview over";
    commands.cue(0, false);
    EXPECT_TRUE(player(0).isPlaying()) << "the release is the old track's";
    EXPECT_NEAR(player(0).getPosition(), 1.0, nearCue);
}

TEST_F(DeckCommandsFlow, AStartOfAnotherKindTakesThePreviewOver)
{
    load(0);
    standAtTheCue(0, 3.0);
    commands.cue(0, true);
    player(0).setPosition(8.0);
    commands.start(0);
    EXPECT_TRUE(commands.playing(0));
    commands.cue(0, false);
    EXPECT_TRUE(player(0).isPlaying());
    EXPECT_NEAR(player(0).getPosition(), 8.0, nearCue);
}

TEST_F(DeckCommandsFlow, TheKeyboardLostReleasesEveryCue)
{
    load(0);
    load(1);
    standAtTheCue(0, 3.0);
    standAtTheCue(1, 5.0);
    commands.cue(0, true);
    commands.cue(1, true);
    commands.releaseCues();
    for (int d = 0; d < DeckEngine::decks; ++d)
        EXPECT_FALSE(player(d).isPlaying()) << d;
    EXPECT_NEAR(player(1).getPosition(), 5.0, nearCue);
    changes.clear();
    commands.releaseCues();
    EXPECT_TRUE(changes.empty()) << "nothing held, nothing done";
}

TEST_F(DeckCommandsFlow, TheLampsFollowTheTransport)
{
    const auto lampsNow = [&] { return commands.lamps(0, 0.0); };
    EXPECT_EQ(lampsNow().play, CueLight::off) << "no track";
    EXPECT_EQ(lampsNow().cue, CueLight::off);
    load(0);
    standAtTheCue(0, 3.0);
    EXPECT_EQ(lampsNow().play, CueLight::blink) << "paused";
    EXPECT_EQ(lampsNow().cue, CueLight::steady) << "at the cue";
    player(0).setPosition(7.0);
    EXPECT_EQ(lampsNow().cue, CueLight::blink) << "away from it";
    commands.play(0);
    EXPECT_EQ(lampsNow().play, CueLight::steady);
    EXPECT_EQ(lampsNow().cue, CueLight::off);
    commands.cue(0, true); // back
    commands.cue(0, false);
    commands.cue(0, true); // the preview
    render(1.0);
    EXPECT_EQ(lampsNow().cue, CueLight::steady) << "held";
    EXPECT_EQ(lampsNow().play, CueLight::blink) << "PLAY is not on yet";
}

TEST_F(DeckCommandsFlow, TheBlinkIsTheOtherDecksBeatElseTheTracksOwn)
{
    load(0);
    load(1);
    player(1).setBeatGrid({100.0, 0.0}); // 0.6 s a beat
    // B stands: A's own 120 BPM off the clock, half a second on and half off.
    EXPECT_TRUE(commands.lamps(0, 10.2).beatOn);
    EXPECT_FALSE(commands.lamps(0, 10.7).beatOn);
    player(0).setSpeed(0.5);
    EXPECT_TRUE(commands.lamps(0, 0.7).beatOn) << "at A's tempo";
    // B plays: where it stands in its track, whatever the clock says.
    player(1).setPosition(0.3);
    player(1).play();
    for (const auto clock : {10.2, 10.7})
        EXPECT_TRUE(commands.lamps(0, clock).beatOn) << clock;
    player(1).setPosition(0.9);
    for (const auto clock : {10.2, 10.7})
        EXPECT_FALSE(commands.lamps(0, clock).beatOn) << clock;
}
