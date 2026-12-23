// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/TunesAutoDj.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <functional>
#include <set>
#include <utility>

// The Auto-DJ's host side without a window: two decks that play by the clock and write down what they are told.
namespace
{
using Calls = std::vector<std::string>;
using Mode = AutoDjList::Mode;
constexpr int A = 0, B = 1;
constexpr double tick = 1.0 / 60.0;
constexpr double songSeconds = 240.0; // 120 BPM, first beat at 0.5 s: the mix takes 20 s

struct FakeWindow : AutoDjHost
{
    struct Deck
    {
        AutoDj::DeckView view;
        std::string track;
        int loads = 0;
        bool dirty = false, original = false;
        std::array<bool, 4> held{}, muted{};
    };
    std::array<Deck, 2> deck;
    std::vector<std::string> rows{"/a", "/b", "/c", "/d"};
    std::set<std::string> broken; // refused by the deck
    Calls calls, said;
    std::optional<std::pair<int, std::string>> running; // the Auto-DJ's load
    std::optional<juce::String> error;
    bool finishesAtOnce = true, djIsLoading = false;

    void put(int d, const std::string& track, bool playing, double position = 0.0)
    {
        auto& on = deck[(size_t)d];
        on.view = {};
        on.view.loaded = true;
        on.view.playing = playing;
        on.view.position = position;
        on.view.length = songSeconds;
        on.view.gridBpm = 120.0;
        on.view.firstBeat = 0.5;
        on.track = track;
        ++on.loads;
    }
    void finish()
    {
        const auto [d, track] = *std::exchange(running, std::nullopt);
        if (broken.count(track) > 0)
            error = "cannot be read";
        else
            put(d, track, false);
    }
    Calls taken() { return std::exchange(calls, {}); }
    static std::string name(int d) { return d == A ? "A" : "B"; }

    AutoDj::DeckView deckView(int d) const override { return deck[(size_t)d].view; }
    std::string trackOn(int d) const override { return deck[(size_t)d].track; }
    bool playsOriginal(int d) const override { return deck[(size_t)d].original; }
    int loadsDone(int d) const override { return deck[(size_t)d].loads; }
    bool hasUnsavedEdits(int d) const override { return deck[(size_t)d].dirty; }
    bool djLoads() const override { return djIsLoading; }
    std::vector<std::string> shownTracks() const override { return rows; }
    void load(int d, const std::string& track) override
    {
        calls.push_back("load " + name(d) + " " + track);
        running = std::pair{d, track};
        if (finishesAtOnce)
            finish();
    }
    void cancelLoad() override
    {
        if (running)
            calls.push_back("cancel");
        running.reset();
    }
    bool loadRuns() const override { return running.has_value(); }
    std::optional<juce::String> takeLoadError() override { return std::exchange(error, std::nullopt); }
    void holdBack(int d, int stem, bool silent) override { deck[(size_t)d].held[(size_t)stem] = silent; }
    void mute(int d, int stem) override { deck[(size_t)d].muted[(size_t)stem] = true; }
    void levelToUnity(int d) override { calls.push_back("unity " + name(d)); }
    void setSynced(int d, bool on) override { calls.push_back((on ? "sync " : "free ") + name(d)); }
    void start(int d, double seconds) override
    {
        char at[16];
        std::snprintf(at, sizeof(at), " %.1f", seconds);
        calls.push_back("start " + name(d) + at);
        deck[(size_t)d].view.playing = true;
        deck[(size_t)d].view.position = seconds;
    }
    void stop(int d) override
    {
        calls.push_back("stop " + name(d));
        deck[(size_t)d].view.playing = false;
    }
    void say(const juce::String& text) override { said.push_back(text.toStdString()); }
};

struct TunesAutoDjTest : ::testing::Test
{
    FakeWindow window;
    TunesAutoDj autoDj{window};

    void run(double seconds)
    {
        for (double t = 0.0; t < seconds; t += tick)
        {
            for (auto& d : window.deck)
                if (d.view.playing)
                {
                    d.view.position += tick;
                    if (d.view.position >= d.view.length)
                        d.view.playing = false;
                }
            autoDj.tick();
        }
    }
    bool runUntil(const std::function<bool()>& done, double seconds = 300.0)
    {
        for (double t = 0.0; t < seconds && !done(); t += tick)
            run(tick / 2.0);
        return done();
    }
    void playing(const std::string& track, double position = 10.0)
    {
        window.put(A, track, true, position);
        autoDj.setEnabled(true);
        run(0.1);
    }
    void untilNextWaits(int d = B)
    {
        ASSERT_TRUE(runUntil([&] { return !window.deck[(size_t)d].track.empty() && !window.running; }));
        run(0.1);
    }
    bool mixing() const { return autoDj.shown().mixPercent.has_value(); }
    juce::String notice() const { return autoDj.shown().notice; }
    bool said(const juce::String& text) const
    {
        return std::any_of(window.said.begin(), window.said.end(), [&](const auto& s) { return juce::String(s).contains(text); });
    }
    std::array<bool, 4> held(int d) const { return window.deck[(size_t)d].held; }
};
constexpr std::array<bool, 4> allHeld{true, true, true, true}, noneHeld{false, false, false, false};
} // namespace

TEST_F(TunesAutoDjTest, OffItDoesNothing)
{
    window.put(A, "/a", true);
    run(1.0);
    EXPECT_EQ(window.taken(), Calls{});
    EXPECT_FALSE(autoDj.shown().on);
    EXPECT_EQ(autoDj.shown().next, "");
}

TEST_F(TunesAutoDjTest, WithNothingPlayingTheSelectedRowPlaysFirst)
{
    autoDj.setEnabled(true, TunesAutoDj::Pick{"/c"});
    EXPECT_EQ(autoDj.shown().next, "/c");
    run(0.1);
    EXPECT_EQ(window.taken(), (Calls{"load A /c", "unity A", "start A 0.5"}));
    EXPECT_EQ(held(A), noneHeld);
    EXPECT_EQ(held(B), allHeld);
    EXPECT_EQ(autoDj.shown().next, "/d") << "the list goes on below it";
}

TEST_F(TunesAutoDjTest, FromThePlayingTrackItGoesDownTheListAndRoundAgain)
{
    playing("/c");
    EXPECT_EQ(window.taken(), Calls{}) << "the playing track goes on as it is";
    EXPECT_EQ(autoDj.shown().next, "/d");
    untilNextWaits();
    EXPECT_EQ(window.taken(), (Calls{"load B /d", "unity B"}));
    ASSERT_TRUE(runUntil([&] { return mixing(); }));
    EXPECT_NEAR(window.deck[A].view.position, songSeconds - 20.0, 2.1);
    EXPECT_EQ(window.taken(), (Calls{"sync B", "start B 0.5"}));
    EXPECT_EQ(autoDj.shown().next, "/a") << "from the top";
    EXPECT_EQ(held(B), (std::array<bool, 4>{false, true, true, true})) << "its drums first";
    EXPECT_EQ(held(A), (std::array<bool, 4>{true, false, false, false}));
    ASSERT_TRUE(runUntil([&] { return !mixing(); }));
    EXPECT_EQ(window.taken(), (Calls{"stop A", "free B"}));
    EXPECT_EQ(held(B), noneHeld);
    EXPECT_EQ(held(A), allHeld);
    for (const auto& d : window.deck)
        EXPECT_EQ(d.muted, noneHeld) << "the DJ's mutes are never written";
}

// ---- the list -------------------------------------------------------------------------------------------------------

TEST_F(TunesAutoDjTest, TheListIsFollowedLive)
{
    playing("/a");
    window.rows = {"/a", "/x", "/b"};
    EXPECT_EQ(autoDj.shown().next, "/b");
    autoDj.listChanged();
    run(tick / 2.0);
    EXPECT_EQ(autoDj.shown().next, "/x");
    untilNextWaits();
    EXPECT_EQ(window.taken(), (Calls{"load B /x", "unity B"}));
}

TEST_F(TunesAutoDjTest, APickedRowReplacesTheWaitingTrackOnceItStands)
{
    playing("/a", 170.0);
    untilNextWaits();
    ASSERT_EQ(window.taken(), (Calls{"load B /b", "unity B"}));
    autoDj.pick({"/c"});
    EXPECT_EQ(autoDj.shown().next, "/c");
    run(0.5);
    autoDj.pick({"/d"}); // still looking
    run(0.7);
    EXPECT_EQ(window.taken(), Calls{});
    run(0.5);
    EXPECT_EQ(window.taken(), (Calls{"load B /d", "unity B"}));
    ASSERT_TRUE(runUntil([&] { return mixing(); }));
    EXPECT_NEAR(window.deck[A].view.position, songSeconds - 20.0, 2.1) << "mixed when it would have been";
    EXPECT_EQ(autoDj.shown().next, "/a") << "below the picked row, from the top";
}

// Edited while it waits, the track on deck B cannot be replaced: it is mixed as planned, no silence instead.
TEST_F(TunesAutoDjTest, AWaitingTrackWithUnsavedEditsIsMixedAndThePickComesAfterIt)
{
    playing("/a", 180.0);
    untilNextWaits();
    window.taken();
    window.deck[B].dirty = true;
    autoDj.pick({"/d"});
    ASSERT_TRUE(runUntil([&] { return mixing(); }));
    EXPECT_EQ(window.deck[B].track, "/b");
    EXPECT_EQ(notice(), juce::String());
    EXPECT_EQ(autoDj.shown().next, "/d");
}

TEST_F(TunesAutoDjTest, ARunningMixGoesThroughWhateverIsPicked)
{
    playing("/a", 200.0);
    ASSERT_TRUE(runUntil([&] { return mixing(); }));
    window.taken();
    autoDj.pick({"/d"});
    run(5.0);
    EXPECT_EQ(window.taken(), Calls{});
    EXPECT_EQ(autoDj.shown().next, "/d");
}

TEST_F(TunesAutoDjTest, RepeatOnePlaysTheSameTrackAgainOnTheOtherDeck)
{
    autoDj.setMode(Mode::repeatOne);
    playing("/b", 200.0);
    EXPECT_EQ(autoDj.shown().next, "/b");
    ASSERT_TRUE(runUntil([&] { return mixing(); }));
    EXPECT_EQ(window.deck[B].track, "/b");
    EXPECT_EQ(autoDj.shown().next, "/b");
}

TEST_F(TunesAutoDjTest, TheModeStaysOverOffAndOn)
{
    autoDj.setMode(Mode::shuffle);
    playing("/a");
    EXPECT_EQ(autoDj.mode(), Mode::shuffle);
    autoDj.setEnabled(false);
    EXPECT_EQ(autoDj.shown().mode, Mode::shuffle);
}

TEST_F(TunesAutoDjTest, AnEmptyListIsWaitedForAndSaidSo)
{
    window.rows.clear();
    playing("/a", 200.0);
    run(20.0);
    EXPECT_TRUE(autoDj.isEnabled());
    EXPECT_TRUE(notice().contains("no track with stems")) << notice();
    window.rows = {"/b"};
    autoDj.listChanged();
    run(1.2);
    EXPECT_EQ(window.deck[B].track, "/b");
    EXPECT_EQ(notice(), juce::String());
}

// ---- loads -----------------------------------------------------------------------------------------------------------

TEST_F(TunesAutoDjTest, UntilTheLoadIsDoneTheOldTrackOfThatDeckIsNotMixedIn)
{
    window.put(B, "/old", false);
    window.finishesAtOnce = false;
    playing("/a", 200.0);
    ASSERT_TRUE(runUntil([&] { return window.running.has_value(); }));
    window.taken();
    run(25.0); // past the mix point
    EXPECT_EQ(window.taken(), Calls{});
    window.finish();
    run(3.0);
    EXPECT_EQ(window.deck[B].track, "/b");
    EXPECT_TRUE(said("has b ready on deck B"));
    EXPECT_TRUE(window.deck[B].view.playing);
}

TEST_F(TunesAutoDjTest, ATrackStillBeingDecodedCountsAsLoading)
{
    playing("/a", 200.0);
    window.finishesAtOnce = false;
    ASSERT_TRUE(runUntil([&] { return window.running.has_value(); }));
    window.finish();
    window.deck[B].view.loaded = false;
    window.taken();
    run(25.0);
    EXPECT_EQ(window.taken(), Calls{}) << "neither mixed nor asked for again";
    window.deck[B].view.loaded = true;
    run(3.0);
    EXPECT_TRUE(window.deck[B].view.playing);
}

TEST_F(TunesAutoDjTest, ACancelledLoadIsAskedForAgain)
{
    window.finishesAtOnce = false;
    playing("/a", 200.0);
    ASSERT_TRUE(runUntil([&] { return window.running.has_value(); }));
    window.taken();
    window.running.reset(); // the DJ's own load took the loader
    run(0.5);
    EXPECT_EQ(window.taken(), Calls{});
    run(0.7);
    EXPECT_EQ(window.taken(), (Calls{"load B /b", "unity B"})) << "the same track";
}

TEST_F(TunesAutoDjTest, ARefusedTrackIsSkippedAndSaidSo)
{
    window.put(B, "/old", false);
    window.broken = {"/b"};
    playing("/a", 200.0);
    ASSERT_TRUE(runUntil([&] { return window.deck[B].track != "/old"; }));
    EXPECT_EQ(window.deck[B].track, "/c");
    EXPECT_EQ(window.taken(), (Calls{"load B /b", "unity B", "load B /c", "unity B"}));
    EXPECT_TRUE(said("skipped b: cannot be read"));
    ASSERT_TRUE(runUntil([&] { return mixing(); }));
    EXPECT_EQ(autoDj.shown().next, "/d");
}

TEST_F(TunesAutoDjTest, NothingButRefusalsSwitchItOff)
{
    window.broken = {"/a", "/b", "/c", "/d"};
    playing("/a", 200.0);
    ASSERT_TRUE(runUntil([&] { return !autoDj.isEnabled(); }, 40.0));
    EXPECT_TRUE(said("off: no track"));
    EXPECT_TRUE(window.deck[A].view.playing) << "what plays goes on";
    EXPECT_EQ(held(B), noneHeld);
}

TEST_F(TunesAutoDjTest, ADeckWithUnsavedEditsIsWaitedFor)
{
    window.put(B, "/edited", false);
    window.deck[B].dirty = true;
    playing("/a", 200.0);
    run(30.0);
    EXPECT_EQ(window.taken(), Calls{});
    EXPECT_EQ(notice(), "Auto-DJ waits for deck B: unsaved edits");
    EXPECT_TRUE(said("Auto-DJ waits for deck B: unsaved edits"));
    window.deck[B].dirty = false;
    run(3.0);
    EXPECT_EQ(window.deck[B].track, "/b");
    EXPECT_EQ(notice(), juce::String());
}

TEST_F(TunesAutoDjTest, WhatTheDjLoadsOntoTheWaitingDeckIsNext)
{
    playing("/a", 180.0);
    untilNextWaits();
    window.djIsLoading = true;
    run(0.5);
    window.put(B, "/mine", false);
    window.djIsLoading = false;
    window.taken();
    run(3.0);
    EXPECT_EQ(window.taken(), Calls{}) << "not loaded over";
    EXPECT_EQ(autoDj.shown().next, "/mine");
    ASSERT_TRUE(runUntil([&] { return mixing(); }));
    EXPECT_EQ(window.deck[B].track, "/mine");
}

TEST_F(TunesAutoDjTest, TheDjsLoadInsteadOfARunningOneIsNextToo)
{
    window.finishesAtOnce = false;
    playing("/a", 180.0);
    ASSERT_TRUE(runUntil([&] { return window.running.has_value(); }));
    window.taken();
    window.running.reset();
    window.djIsLoading = true;
    run(3.0);
    EXPECT_EQ(window.taken(), Calls{}) << "the DJ's load is not cancelled";
    window.put(B, "/mine", false);
    window.djIsLoading = false;
    ASSERT_TRUE(runUntil([&] { return mixing(); }));
    EXPECT_EQ(window.deck[B].track, "/mine");
}

// ---- PAUSE ----------------------------------------------------------------------------------------------------------

TEST_F(TunesAutoDjTest, PauseOnThePlayingDeckHoldsIt)
{
    playing("/a", 200.0);
    window.taken();
    window.deck[A].view.playing = false;
    run(5.0);
    EXPECT_EQ(window.taken(), Calls{}) << "a paused deck is not one that ended";
    EXPECT_EQ(notice(), "Auto-DJ holds: deck A is paused");
    EXPECT_TRUE(said("Auto-DJ holds: deck A is paused"));
    window.deck[A].view.playing = true;
    run(0.1);
    EXPECT_EQ(notice(), juce::String());
    ASSERT_TRUE(runUntil([&] { return mixing(); }));
}

TEST_F(TunesAutoDjTest, PauseWhileTheNextTrackWaitsDoesNotStartIt)
{
    playing("/a", 180.0);
    untilNextWaits();
    window.taken();
    window.deck[A].view.playing = false;
    run(60.0);
    EXPECT_EQ(window.taken(), Calls{});
}

TEST_F(TunesAutoDjTest, PauseOnTheIncomingDeckHoldsTheMix)
{
    playing("/a", 200.0);
    ASSERT_TRUE(runUntil([&] { return mixing(); }));
    run(1.0);
    window.taken();
    const auto before = held(A);
    window.deck[B].view.playing = false;
    run(12.0);
    EXPECT_EQ(notice(), "Auto-DJ holds: deck B is paused");
    EXPECT_EQ(held(A), before) << "no stem changes over";
    window.deck[B].view.playing = true;
    ASSERT_TRUE(runUntil([&] { return !mixing(); }, 60.0));
    EXPECT_EQ(notice(), juce::String());
    EXPECT_EQ(window.taken(), (Calls{"stop A", "free B"}));
}

TEST_F(TunesAutoDjTest, ATrackThatPlayedToItsEndIsNotPaused)
{
    window.finishesAtOnce = false;
    playing("/a", 230.0);
    run(12.0);
    EXPECT_EQ(notice(), juce::String());
    window.finish();
    run(0.2);
    EXPECT_TRUE(window.deck[B].view.playing) << "straight on";
}

// ---- MIX NOW, and < > on the playing deck ----------------------------------------------------------------------------

TEST_F(TunesAutoDjTest, MixNowTakesTheWaitingTrackWithoutASecondLoad)
{
    playing("/a", 180.0);
    untilNextWaits();
    window.taken();
    ASSERT_TRUE(autoDj.shown().canMixNow);
    EXPECT_FALSE(autoDj.shown().mixNowArmed);
    EXPECT_TRUE(autoDj.mixNow());
    EXPECT_TRUE(autoDj.shown().mixNowArmed);
    EXPECT_TRUE(said("mixes b at the next downbeat"));
    ASSERT_TRUE(runUntil([&] { return mixing(); }, 2.1));
    EXPECT_EQ(window.taken(), (Calls{"sync B", "start B 0.5"}));
    EXPECT_FALSE(autoDj.shown().mixNowArmed);
    EXPECT_FALSE(autoDj.shown().canMixNow) << "not during a mix";
    EXPECT_FALSE(autoDj.mixNow());
}

TEST_F(TunesAutoDjTest, MixNowWhileNothingWaitsLoadsTheNextTrackAndMixesWhenItIsThere)
{
    window.finishesAtOnce = false;
    playing("/a");
    EXPECT_TRUE(autoDj.mixNow());
    EXPECT_TRUE(said("mixes b as soon as it is loaded"));
    run(5.0);
    EXPECT_EQ(window.taken(), (Calls{"load B /b", "unity B"}));
    EXPECT_TRUE(autoDj.shown().mixNowArmed);
    EXPECT_TRUE(autoDj.mixNow()) << "pressed again it changes nothing";
    ASSERT_TRUE(window.running.has_value());
    window.finish();
    ASSERT_TRUE(runUntil([&] { return mixing(); }, 2.2));
    EXPECT_EQ(window.taken(), (Calls{"sync B", "start B 0.5"}));
}

TEST_F(TunesAutoDjTest, MixNowWithRepeatOneKeepsTheTrack)
{
    autoDj.setMode(Mode::repeatOne);
    playing("/b", 180.0);
    untilNextWaits();
    window.taken();
    EXPECT_TRUE(autoDj.mixNow());
    ASSERT_TRUE(runUntil([&] { return mixing(); }, 2.1));
    EXPECT_EQ(window.deck[B].track, "/b");
    EXPECT_EQ(window.taken(), (Calls{"sync B", "start B 0.5"}));
}

// A row, and MIX NOW straight after it: that row, though another track waits and the choice has not stood a second.
TEST_F(TunesAutoDjTest, MixNowRightAfterAPickMixesThePick)
{
    playing("/a", 180.0);
    untilNextWaits();
    window.taken();
    autoDj.pick({"/d"});
    EXPECT_TRUE(autoDj.mixNow());
    ASSERT_TRUE(runUntil([&] { return mixing(); }, 2.3));
    EXPECT_EQ(window.taken(), (Calls{"load B /d", "unity B", "sync B", "start B 0.5"}));
}

TEST_F(TunesAutoDjTest, MixNowIsOffWhileHeld)
{
    EXPECT_FALSE(autoDj.shown().canMixNow) << "Auto-DJ off";
    EXPECT_FALSE(autoDj.mixNow());

    playing("/a", 100.0);
    EXPECT_TRUE(autoDj.shown().canMixNow);
    window.deck[A].view.playing = false;
    run(0.1);
    EXPECT_FALSE(autoDj.shown().canMixNow) << "paused";
    window.deck[A].view.playing = true;
    window.deck[B].dirty = true;
    run(0.1);
    EXPECT_FALSE(autoDj.shown().canMixNow) << "the deck it would load onto has unsaved edits";
    window.deck[B].dirty = false;
    window.rows.clear();
    autoDj.listChanged();
    run(0.1);
    EXPECT_FALSE(autoDj.shown().canMixNow) << "an empty list";
    EXPECT_FALSE(autoDj.mixNow());
    window.rows = {"/a", "/b"};
    autoDj.listChanged();
    run(0.1);
    EXPECT_TRUE(autoDj.shown().canMixNow);
}

TEST_F(TunesAutoDjTest, AWaitingTrackWithUnsavedEditsCanStillBeMixedNow)
{
    playing("/a", 180.0);
    untilNextWaits();
    window.deck[B].dirty = true;
    window.taken();
    autoDj.pick({"/d"});
    EXPECT_TRUE(autoDj.mixNow());
    EXPECT_TRUE(said("mixes b at the next downbeat"));
    ASSERT_TRUE(runUntil([&] { return mixing(); }, 2.1));
    EXPECT_EQ(window.deck[B].track, "/b");
}

TEST_F(TunesAutoDjTest, MixNowIsKeptUntilTheLoopEndsAndSaysSo)
{
    playing("/a", 180.0);
    untilNextWaits();
    window.deck[A].view.looping = true;
    EXPECT_TRUE(autoDj.mixNow());
    run(5.0);
    EXPECT_FALSE(mixing());
    EXPECT_TRUE(autoDj.shown().mixNowArmed);
    EXPECT_EQ(notice(), "Auto-DJ mixes after the loop on deck A");
    window.deck[A].view.looping = false;
    ASSERT_TRUE(runUntil([&] { return mixing(); }, 2.2));
    EXPECT_EQ(notice(), juce::String());
}

TEST_F(TunesAutoDjTest, NextOnThePlayingDeckMixesTheWaitingTrackNow)
{
    playing("/a", 180.0);
    untilNextWaits();
    window.taken();
    ASSERT_TRUE(autoDj.canMixTo(TunesAutoDj::Beside::next));
    EXPECT_TRUE(autoDj.mixTo(TunesAutoDj::Beside::next));
    ASSERT_TRUE(runUntil([&] { return mixing(); }, 2.1));
    EXPECT_EQ(window.taken(), (Calls{"sync B", "start B 0.5"})) << "no second load";
    EXPECT_EQ(autoDj.shown().next, "/c");
}

TEST_F(TunesAutoDjTest, NextWithRepeatOneMovesOnInTheListAndRepeatsThatTrack)
{
    autoDj.setMode(Mode::repeatOne);
    playing("/b", 180.0);
    untilNextWaits();
    window.taken();
    EXPECT_TRUE(autoDj.mixTo(TunesAutoDj::Beside::next));
    EXPECT_EQ(autoDj.shown().next, "/c");
    ASSERT_TRUE(runUntil([&] { return mixing(); }, 2.3));
    EXPECT_EQ(window.taken(), (Calls{"load B /c", "unity B", "sync B", "start B 0.5"}));
    EXPECT_EQ(autoDj.shown().next, "/c");
}

// Longer than the second after which another next track replaces a waiting one: the previous track is the next now.
TEST_F(TunesAutoDjTest, PreviousOnThePlayingDeckMixesTheTrackAboveNow)
{
    playing("/c", 180.0);
    untilNextWaits();
    window.taken();
    window.deck[A].view.looping = true;
    EXPECT_TRUE(autoDj.mixTo(TunesAutoDj::Beside::previous));
    EXPECT_EQ(autoDj.shown().next, "/b") << "its row has the badge";
    run(4.0);
    EXPECT_EQ(window.taken(), (Calls{"load B /b", "unity B"}));
    window.deck[A].view.looping = false;
    ASSERT_TRUE(runUntil([&] { return mixing(); }, 2.2));
    EXPECT_EQ(window.taken(), (Calls{"sync B", "start B 0.5"}));
    EXPECT_EQ(autoDj.shown().next, "/c") << "the list goes on below it";
}

TEST_F(TunesAutoDjTest, NextTakesTheTrackTheDjLoadedAndPreviousReplacesIt)
{
    playing("/c", 100.0);
    EXPECT_TRUE(autoDj.mixTo(TunesAutoDj::Beside::next)); // so that a track waits
    window.deck[A].view.looping = true;
    run(0.5);
    window.put(B, "/mine", false);
    run(0.1);
    window.taken();
    EXPECT_TRUE(autoDj.mixTo(TunesAutoDj::Beside::next));
    run(2.0);
    EXPECT_EQ(window.taken(), Calls{});
    EXPECT_EQ(autoDj.shown().next, "/mine");
    EXPECT_TRUE(autoDj.mixTo(TunesAutoDj::Beside::previous));
    run(0.1);
    EXPECT_EQ(window.taken(), (Calls{"load B /b", "unity B"}));
}

TEST_F(TunesAutoDjTest, NothingIsMixedToOverUnsavedEdits)
{
    playing("/c", 180.0);
    untilNextWaits();
    window.deck[B].dirty = true;
    EXPECT_FALSE(autoDj.canMixTo(TunesAutoDj::Beside::previous)) << "it would be loaded over them";
    EXPECT_FALSE(autoDj.mixTo(TunesAutoDj::Beside::previous));
    EXPECT_EQ(autoDj.shown().next, "/d");
    EXPECT_TRUE(autoDj.canMixTo(TunesAutoDj::Beside::next)) << "that one waits already";
}

// The DJ's track went over the Auto-DJ's /b; a click on /b's row wants it back.
TEST_F(TunesAutoDjTest, APickOfTheTrackTheDjLoadedOverIsLoadedAgain)
{
    playing("/a", 170.0);
    untilNextWaits();
    window.put(B, "/mine", false);
    run(0.1);
    window.taken();
    autoDj.pick({"/b"});
    run(1.2);
    EXPECT_EQ(window.taken(), (Calls{"load B /b", "unity B"}));
}

// ---- off, and an original -------------------------------------------------------------------------------------------

TEST_F(TunesAutoDjTest, SwitchedOffInAMixTheHeldStemsBecomeMutesTheDjSees)
{
    playing("/a", 200.0);
    ASSERT_TRUE(runUntil([&] { return mixing(); }));
    autoDj.setEnabled(false);
    EXPECT_EQ(window.deck[B].muted, (std::array<bool, 4>{false, true, true, true}));
    EXPECT_EQ(window.deck[A].muted, (std::array<bool, 4>{true, false, false, false}));
    EXPECT_EQ(held(A), noneHeld);
    EXPECT_EQ(held(B), noneHeld);
    EXPECT_FALSE(autoDj.shown().on);
}

TEST_F(TunesAutoDjTest, SwitchedOffWhileATrackPlaysNothingIsMutedAndTheLoadIsCancelled)
{
    window.finishesAtOnce = false;
    playing("/a", 200.0);
    ASSERT_TRUE(runUntil([&] { return window.running.has_value(); }));
    window.taken();
    autoDj.setEnabled(false);
    EXPECT_EQ(window.taken(), Calls{"cancel"});
    for (const auto& d : window.deck)
    {
        EXPECT_EQ(d.muted, noneHeld);
        EXPECT_EQ(d.held, noneHeld);
    }
}

// An original is one track: it stays until the old track's last stem would change over.
TEST_F(TunesAutoDjTest, APlayingOriginalIsHeldBackAtTheEndOfTheMixOnly)
{
    playing("/a", 200.0);
    window.deck[A].original = true;
    ASSERT_TRUE(runUntil([&] { return mixing(); }));
    run(1.0);
    EXPECT_FALSE(held(A)[0]) << "not with the drums";
    ASSERT_TRUE(runUntil([&] { return !mixing(); }));
    EXPECT_TRUE(held(A)[0]);
}
