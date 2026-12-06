// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "MessagePump.h"
#include "TestAudio.h"
#include "TinyA3mkv.h"

#include <DeckHost.h>

#include <gtest/gtest.h>

// A3 Tunes links the deck engine (a3-deck, S2): one deck plays a set of four plain stems here.
TEST(DeckLink, ADeckRendersASyntheticSetInsideTunes)
{
    tiny::TempDir temp;
    StemSet set;
    set.name = "link";
    testaudio::Format wav;
    wav.flac = false;
    for (int s = 0; s < StemSet::numStems; ++s)
    {
        set.files[(size_t)s] = temp.dir.getChildFile("link-0" + juce::String(s + 1) + ".wav");
        ASSERT_TRUE(testaudio::write(set.files[(size_t)s], 1.0, wav,
                                     [s](int c, juce::int64 i) { return tiny::sample(s + 1, c, i); }));
    }

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    juce::ThreadPool pool;
    AnalysisCache cache(temp.dir.getChildFile("analysis.xml"));
    cache.store(set, {120.0, 0.0});
    {
        DeckHost host(formats, pool, cache);
        ASSERT_TRUE(host.prepare(44100.0, 128));
        ASSERT_EQ(host.load(set), juce::String());
        ASSERT_TRUE(uitest::pumpUntil([&] { return host.player().isReady(); }));
        host.player().play();

        juce::AudioBuffer<float> spatial(outputs::channelCount(), 128);
        float peak = 0.0f;
        for (int i = 0; i < 4410 / 128; ++i) // 100 ms
            peak = std::max(peak, host.render(spatial, outputs::spatialFirstChannel(0), 128).getMagnitude(0, 128));
        EXPECT_GT(peak, 0.1f) << "the stems play";
        EXPECT_GT(host.player().getPosition(), 0.09);
        pool.removeAllJobs(true, 5000);
    }
}
