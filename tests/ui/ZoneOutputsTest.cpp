// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// MAIN, BOOTH and PHONES from the settings: which layout each zone decodes (tuned as Settings says), the
// ports each zone's JACK client has, the phones' curve; against a sink that notes what it is handed and
// clients that note what they open.
#include "ui/HeadphoneEq.h"
#include "ui/ZoneOutputs.h"
#include "ui/SpeakerDecoder.h"
#include "SpeakerFixtures.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

namespace
{
struct FakeSink : ZoneSink
{
    std::map<OutputZone, std::shared_ptr<SpeakerDecoder>> zones;
    std::vector<OutputZone> handed;
    juce::String curve;
    void setZone(OutputZone zone, std::shared_ptr<SpeakerDecoder> decoder) override
    {
        handed.push_back(zone);
        zones[zone] = std::move(decoder);
    }
    bool setPhonesEq(const juce::String& iemName) override
    {
        if (iemName.isNotEmpty() && !headphoneeq::known(iemName))
            return false;
        curve = iemName;
        return true;
    }
    int bus = 0, phones = 0; // the orders as last handed
    void setOrders(int busOrder, int phonesOrder) override
    {
        bus = busOrder;
        phones = phonesOrder;
    }
    SpeakerDecoder* of(OutputZone zone) { return zones[zone].get(); }
};

const juce::StringArray fourOneMain{"main_sub", "main_top_1", "main_top_2", "main_top_3", "main_top_4"};
const juce::StringArray fourOneBooth{"booth_sub", "booth_top_1", "booth_top_2", "booth_top_3", "booth_top_4"};
const juce::StringArray phonesPorts{"phones_L", "phones_R"};

struct ZoneOutputsTest : ::testing::Test
{
    tiny::TempDir temp;
    LayoutPlaces places = speakerfix::emptyPlaces(temp.dir);
    FakeSink sink;
    speakerfix::FakeZonePorts ports;

    // Core's shipped Default 4.1, and Tunes' own 6.1.
    void SetUp() override
    {
        speakerfix::copyLayout("default-4.1", places.coreInstalled);
        speakerfix::copyLayout("booth-6.1", places.tunes.getChildFile("Six"));
    }
    juce::File six() const { return places.tunes.getChildFile("Six"); }
};
} // namespace

TEST_F(ZoneOutputsTest, AllThreePlayAtOnceWithTheDefaultLayout)
{
    ZoneOutputs outputs(&sink, places);
    outputs.attachPorts(ports.hooks());
    EXPECT_TRUE(outputs.apply(OutputSettings{})) << outputs.problem();
    ASSERT_NE(sink.of(OutputZone::main), nullptr);
    ASSERT_NE(sink.of(OutputZone::booth), nullptr);
    EXPECT_EQ(sink.of(OutputZone::main)->directory(), places.coreInstalled) << "the shipped layout, as before";
    EXPECT_EQ(sink.of(OutputZone::booth)->directory(), places.coreInstalled) << "the Booth defaults to MAIN's layout, as Core's";
    EXPECT_EQ(ports.open[OutputZone::main], fourOneMain);
    EXPECT_EQ(ports.open[OutputZone::booth], fourOneBooth);
    EXPECT_EQ(ports.open[OutputZone::phones], phonesPorts);
    EXPECT_TRUE(outputs.clientOpen(OutputZone::main) && outputs.clientOpen(OutputZone::booth)
                && outputs.clientOpen(OutputZone::phones));
    EXPECT_EQ(outputs.playing(OutputZone::main).name, "Default 4.1");
    EXPECT_TRUE(sink.curve.isEmpty());
}

TEST_F(ZoneOutputsTest, MainAndBoothAreChosenApartAndTunedAlike)
{
    ZoneOutputs outputs(&sink, places);
    outputs.attachPorts(ports.hooks());
    OutputSettings settings;
    settings.booth.layout = six();
    settings.booth.sub = false;
    settings.main.crossoverHz = 90.0f;
    ASSERT_TRUE(outputs.apply(settings)) << outputs.problem();
    EXPECT_EQ(sink.of(OutputZone::booth)->directory(), six());
    EXPECT_EQ(ports.open[OutputZone::booth].size(), 6) << "the 6.1 without its sub";
    EXPECT_EQ(ports.open[OutputZone::booth][0], "booth_top_1");
    EXPECT_EQ(ports.open[OutputZone::main], fourOneMain);
}

TEST_F(ZoneOutputsTest, OnlyAZoneWhosePortsChangeIsOpenedAgain)
{
    ZoneOutputs outputs(&sink, places);
    outputs.attachPorts(ports.hooks());
    ASSERT_TRUE(outputs.apply(OutputSettings{}));
    OutputSettings settings;
    settings.main.layout = six();
    settings.booth.layout = places.coreInstalled; // the default (MAIN's) would follow MAIN to the 6.1
    sink.handed.clear();
    ASSERT_TRUE(outputs.apply(settings)) << outputs.problem();
    EXPECT_EQ(ports.opensOf(OutputZone::main), 2);
    EXPECT_EQ(ports.opensOf(OutputZone::booth), 1) << "the Booth's layout is still the shipped one: it keeps its ports";
    EXPECT_EQ(ports.opensOf(OutputZone::phones), 1);
    EXPECT_EQ(sink.handed, std::vector<OutputZone>{OutputZone::main}) << "the Booth's decoder plays on";
}

// The weight, a crossover or the sub are new decoders: the zone gets one (the same ports: no reopen).
TEST_F(ZoneOutputsTest, ATuningIsANewDecoderOnTheSamePorts)
{
    ZoneOutputs outputs(&sink, places);
    outputs.attachPorts(ports.hooks());
    ASSERT_TRUE(outputs.apply(OutputSettings{}));
    const auto* before = sink.of(OutputZone::main);
    OutputSettings settings;
    settings.main.weight = DecoderWeight::basic;
    const auto* booth = sink.of(OutputZone::booth);
    ASSERT_TRUE(outputs.apply(settings));
    EXPECT_NE(sink.of(OutputZone::main), before);
    EXPECT_EQ(sink.of(OutputZone::booth), booth) << "a weight of MAIN's alone";
    before = sink.of(OutputZone::main);
    settings.main.order = 2;
    ASSERT_TRUE(outputs.apply(settings));
    EXPECT_NE(sink.of(OutputZone::main), before);
    EXPECT_EQ(sink.of(OutputZone::main)->order(), 2);
    EXPECT_EQ(sink.of(OutputZone::booth), booth);
    EXPECT_EQ(ports.opensOf(OutputZone::main), 1);
}

// The decks are encoded at the highest order of the outputs that play; the phones have one of their own.
TEST_F(ZoneOutputsTest, TheBusHasTheHighestOrderOfTheOutputsThatPlay)
{
    ZoneOutputs outputs(&sink, places);
    outputs.attachPorts(ports.hooks());
    const auto applied = [&](int main, int booth, int phones, bool mainOn = true, bool phonesOn = true) {
        OutputSettings settings;
        settings.main.order = main;
        settings.main.on = mainOn;
        settings.booth.order = booth;
        settings.phonesOrder = phones;
        settings.phonesOn = phonesOn;
        EXPECT_TRUE(outputs.apply(settings)) << outputs.problem();
        EXPECT_EQ(outputs.busOrder(), sink.bus);
        return std::pair{sink.bus, sink.phones};
    };
    EXPECT_EQ(applied(3, 3, 3), std::pair(3, 3));
    EXPECT_EQ(applied(2, 1, 1), std::pair(2, 1));
    EXPECT_EQ(applied(1, 2, 1), std::pair(2, 1));
    EXPECT_EQ(applied(1, 1, 3), std::pair(3, 3)) << "the phones count as well";
    EXPECT_EQ(applied(3, 1, 2, false), std::pair(2, 2)) << "MAIN is off";
    EXPECT_EQ(applied(1, 1, 3, true, false), std::pair(1, 1)) << "the phones are off: they read what there is";
    EXPECT_EQ(applied(1, 1, 1), std::pair(1, 1));
}

// The static pan is one for both zones' decoders, sides by default; FRONT asks the bus for the third order.
TEST_F(ZoneOutputsTest, TheStaticPanReachesBothDecodersAndTheBus)
{
    ZoneOutputs outputs(&sink, places);
    outputs.attachPorts(ports.hooks());
    OutputSettings settings;
    settings.main.order = settings.booth.order = settings.phonesOrder = 1;
    for (const auto& [pan, order] : {std::pair{StaticPan::sides, 1}, {StaticPan::mono, 1}, {StaticPan::front, 3}})
    {
        settings.staticPan = pan;
        ASSERT_TRUE(outputs.apply(settings)) << outputs.problem();
        EXPECT_EQ(sink.of(OutputZone::main)->staticPan(), pan);
        EXPECT_EQ(sink.of(OutputZone::booth)->staticPan(), pan);
        EXPECT_EQ(sink.bus, order);
    }
    EXPECT_EQ(tuningOf(OutputSettings{}, OutputZone::main).staticPan, StaticPan::sides);
}

// A zone that plays on because its new layout cannot be read plays on at the order it had: the bus keeps it.
TEST_F(ZoneOutputsTest, AZoneThatPlaysOnKeepsItsOrderOnTheBus)
{
    ZoneOutputs outputs(&sink, places);
    outputs.attachPorts(ports.hooks());
    ASSERT_TRUE(outputs.apply(OutputSettings{}));
    OutputSettings settings;
    settings.main.layout = temp.dir.getChildFile("gone");
    settings.main.order = settings.phonesOrder = settings.booth.order = 1;
    settings.booth.layout = places.coreInstalled;
    EXPECT_FALSE(outputs.apply(settings));
    EXPECT_EQ(sink.of(OutputZone::main)->order(), 3);
    EXPECT_EQ(sink.bus, 3);
    EXPECT_EQ(sink.phones, 1);
}

TEST_F(ZoneOutputsTest, ThePhonesCurveGoesToTheSink)
{
    ZoneOutputs outputs(&sink, places);
    OutputSettings settings;
    settings.phonesEq = "Sennheiser-HD650";
    ASSERT_TRUE(outputs.apply(settings));
    EXPECT_EQ(sink.curve, "Sennheiser-HD650");
}

// A layout that cannot be read: what played plays on and the problem says why; with nothing played
// before, the zone is silent and its client closed.
TEST_F(ZoneOutputsTest, ALayoutThatCannotBeReadIsSaidAndTheZonePlaysOn)
{
    ZoneOutputs outputs(&sink, places);
    outputs.attachPorts(ports.hooks());
    ASSERT_TRUE(outputs.apply(OutputSettings{}));
    OutputSettings settings;
    settings.main.layout = temp.dir.getChildFile("gone");
    EXPECT_FALSE(outputs.apply(settings));
    EXPECT_TRUE(outputs.problem().startsWith("MAIN: gone")) << outputs.problem();
    EXPECT_EQ(sink.of(OutputZone::main)->directory(), places.coreInstalled);
    EXPECT_EQ(outputs.playing(OutputZone::main).name, "Default 4.1");
}

TEST_F(ZoneOutputsTest, WithoutAnyLayoutOnlyThePhonesPlay)
{
    places.coreInstalled.deleteRecursively();
    six().deleteRecursively();
    ZoneOutputs outputs(&sink, places);
    outputs.attachPorts(ports.hooks());
    EXPECT_FALSE(outputs.apply(OutputSettings{}));
    EXPECT_EQ(sink.of(OutputZone::main), nullptr);
    EXPECT_EQ(sink.of(OutputZone::booth), nullptr);
    EXPECT_FALSE(ports.open.count(OutputZone::main));
    EXPECT_EQ(ports.open[OutputZone::phones], phonesPorts);
    EXPECT_TRUE(outputs.problem().contains("No speaker layout")) << outputs.problem();
}

TEST_F(ZoneOutputsTest, AClientThatCannotOpenIsSaidAndTheEngineStillGetsItsDecoder)
{
    ports.refusal = "No JACK server reachable";
    ZoneOutputs outputs(&sink, places);
    outputs.attachPorts(ports.hooks());
    EXPECT_FALSE(outputs.apply(OutputSettings{}));
    EXPECT_NE(sink.of(OutputZone::main), nullptr);
    EXPECT_FALSE(outputs.clientOpen(OutputZone::main));
    EXPECT_TRUE(outputs.problem().contains("No JACK server reachable")) << outputs.problem();
    EXPECT_EQ(outputs.indicator(), "NO JACK");
}

// The layout editor saved over a layout a zone plays: that zone's decoder is built again from the files.
TEST_F(ZoneOutputsTest, ReloadingAPlayingLayoutRebuildsItsZones)
{
    ZoneOutputs outputs(&sink, places);
    OutputSettings settings;
    settings.booth.layout = six();
    ASSERT_TRUE(outputs.apply(settings));
    const auto* main = sink.of(OutputZone::main);
    const auto* booth = sink.of(OutputZone::booth);
    EXPECT_TRUE(outputs.reload(six(), settings));
    EXPECT_EQ(sink.of(OutputZone::main), main) << "MAIN does not play that layout";
    EXPECT_NE(sink.of(OutputZone::booth), booth);
}

TEST_F(ZoneOutputsTest, TheSummaryNamesEachZone)
{
    ZoneOutputs outputs(&sink, places);
    outputs.attachPorts(ports.hooks());
    OutputSettings settings;
    settings.phonesEq = "AKG-K702";
    ASSERT_TRUE(outputs.apply(settings));
    EXPECT_EQ(outputs.summary(), "MAIN: Default 4.1, 5 ports; BOOTH: Default 4.1, 5 ports; PHONES: 2 ports, AKG K702");
    EXPECT_EQ(outputs.indicator(), "JACK");
}

// A zone switched off has no decoder and no client; the others play on, and nothing is said about it.
TEST_F(ZoneOutputsTest, AZoneSwitchedOffIsSilentWithoutAClientAndWithoutAProblem)
{
    ZoneOutputs outputs(&sink, places);
    outputs.attachPorts(ports.hooks());
    ASSERT_TRUE(outputs.apply(OutputSettings{})) << outputs.problem();
    OutputSettings off;
    off.booth.on = false;
    EXPECT_TRUE(outputs.apply(off)) << outputs.problem();
    EXPECT_TRUE(outputs.problem().isEmpty());
    EXPECT_EQ(sink.of(OutputZone::booth), nullptr);
    EXPECT_FALSE(outputs.clientOpen(OutputZone::booth));
    EXPECT_EQ(ports.open.count(OutputZone::booth), 0u) << "its client is closed";
    EXPECT_NE(sink.of(OutputZone::main), nullptr);
    EXPECT_EQ(ports.open[OutputZone::main], fourOneMain);
    EXPECT_EQ(outputs.indicator(), "JACK") << "an off zone is not a missing client";
    EXPECT_TRUE(outputs.summary().contains("BOOTH: off"));

    EXPECT_TRUE(outputs.apply(OutputSettings{}));
    EXPECT_NE(sink.of(OutputZone::booth), nullptr) << "on again: it plays";
    EXPECT_EQ(ports.open[OutputZone::booth], fourOneBooth);
}

TEST_F(ZoneOutputsTest, ThePhonesSwitchedOffCloseTheirClient)
{
    ZoneOutputs outputs(&sink, places);
    outputs.attachPorts(ports.hooks());
    ASSERT_TRUE(outputs.apply(OutputSettings{})) << outputs.problem();
    OutputSettings off;
    off.phonesOn = false;
    EXPECT_TRUE(outputs.apply(off)) << outputs.problem();
    EXPECT_EQ(ports.open.count(OutputZone::phones), 0u);
    EXPECT_FALSE(outputs.clientOpen(OutputZone::phones));
    EXPECT_EQ(outputs.indicator(), "JACK");
    EXPECT_EQ(ports.open[OutputZone::main], fourOneMain) << "MAIN plays on";
    EXPECT_TRUE(outputs.apply(OutputSettings{}));
    EXPECT_EQ(ports.open[OutputZone::phones], phonesPorts);
}
