// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Phones or speakers: what the output choice does with the preview and the device, and what it says
// when a choice cannot be played. The device is a fake with a given channel count.
#include "ui/SpatialPreview.h"
#include "ui/SpeakerOutput.h"
#include "SpeakerFixtures.h"
#include "TinyA3mkv.h"

#include <gtest/gtest.h>

namespace
{
struct FakeDevice
{
    int channels = 8;
    juce::String refusal;
    std::vector<int> opened; // every useFirst, in order

    OutputDevice hooks()
    {
        return {[this] { return channels; },
                [this](int count) {
                    opened.push_back(count);
                    return refusal;
                }};
    }
};

struct Output : ::testing::Test
{
    tiny::TempDir temp;
    LayoutPlaces places = speakerfix::emptyPlaces(temp.dir);
    std::unique_ptr<SpatialPreview> preview;
    FakeDevice device;

    void SetUp() override
    {
        juce::String error;
        preview = SpatialPreview::create(error);
        ASSERT_NE(preview, nullptr) << error;
        preview->prepare(44100.0, 256);
        speakerfix::copyLayout("default-4.1", places.coreInstalled);
        speakerfix::copyLayout("booth-6.1", places.tunes.getChildFile("booth"));
    }

    OutputSettings speakers(const juce::File& layout) const { return {OutputKind::speakers, layout}; }
};
} // namespace

TEST_F(Output, PhonesUntilSpeakersAreChosen)
{
    SpeakerOutput output(preview.get(), places);
    EXPECT_FALSE(output.speakersOn());
    EXPECT_EQ(output.summary(), "Phones (binaural)");
    EXPECT_EQ(output.indicator(), "PHONES");
    EXPECT_EQ(preview->speakerOutputs(), 0);
}

TEST_F(Output, SpeakersPlayOnTheDevicesFirstChannels)
{
    SpeakerOutput output(preview.get(), places);
    output.attachDevice(device.hooks());
    int changes = 0;
    output.onChange = [&] { ++changes; };
    ASSERT_TRUE(output.apply(speakers(places.coreInstalled))) << output.problem();
    EXPECT_TRUE(output.speakersOn());
    EXPECT_EQ(device.opened, std::vector<int>{5});
    EXPECT_EQ(preview->speakerOutputs(), 5);
    EXPECT_EQ(output.playingLayout().name, "Default 4.1");
    EXPECT_EQ(output.summary(), "Speakers: Default 4.1, 5 outputs on channels 1-5 of the audio device");
    EXPECT_EQ(output.indicator(), "SPEAKERS");
    EXPECT_TRUE(output.problem().isEmpty());
    EXPECT_EQ(changes, 1);

    ASSERT_TRUE(output.apply(speakers(places.tunes.getChildFile("booth")))) << output.problem();
    EXPECT_EQ(device.opened, (std::vector<int>{5, 7}));
    EXPECT_EQ(preview->speakerOutputs(), 7);

    ASSERT_TRUE(output.apply({OutputKind::phones, places.coreInstalled}));
    EXPECT_FALSE(output.speakersOn());
    EXPECT_EQ(preview->speakerOutputs(), 0);
    EXPECT_EQ(device.opened, (std::vector<int>{5, 7, 2})) << "back to the two channels the phones use";
    EXPECT_EQ(changes, 3);
}

// Speakers chosen without naming a layout: the first one found.
TEST_F(Output, NoLayoutNamedIsTheFirstFound)
{
    SpeakerOutput output(preview.get(), places);
    output.attachDevice(device.hooks());
    ASSERT_TRUE(output.apply({OutputKind::speakers, {}})) << output.problem();
    EXPECT_EQ(output.playingLayout().directory, places.coreInstalled);
}

TEST_F(Output, ADeviceWithTooFewChannelsIsSaidPlainlyAndThePhonesPlayOn)
{
    SpeakerOutput output(preview.get(), places);
    device.channels = 2;
    output.attachDevice(device.hooks());
    EXPECT_FALSE(output.apply(speakers(places.coreInstalled)));
    EXPECT_EQ(output.problem(), "Speakers not used: the audio device has 2 output channels, the layout Default 4.1 "
                                "needs 5. Still playing on the phones.");
    EXPECT_FALSE(output.speakersOn());
    EXPECT_TRUE(device.opened.empty()) << "nothing was asked of the device";
    EXPECT_EQ(preview->speakerOutputs(), 0);
    EXPECT_EQ(output.summary(), "Phones (binaural)");
}

// A refusal while speakers play keeps them as they were.
TEST_F(Output, ARefusedChoiceKeepsWhatPlays)
{
    SpeakerOutput output(preview.get(), places);
    output.attachDevice(device.hooks());
    ASSERT_TRUE(output.apply(speakers(places.coreInstalled)));
    device.channels = 6;
    EXPECT_FALSE(output.apply(speakers(places.tunes.getChildFile("booth"))));
    EXPECT_TRUE(output.problem().contains("needs 7")) << output.problem();
    EXPECT_TRUE(output.problem().contains("Still playing on Default 4.1")) << output.problem();
    EXPECT_EQ(preview->speakerOutputs(), 5);
    EXPECT_EQ(output.playingLayout().name, "Default 4.1");

    const auto broken = places.tunes.getChildFile("broken");
    speakerfix::copyLayout("default-4.1", broken);
    ASSERT_TRUE(broken.getChildFile("main.decoder.json").replaceWithText("{}"));
    ASSERT_TRUE(broken.getChildFile("variant.json").deleteFile()); // named by its folder
    EXPECT_FALSE(output.apply(speakers(broken)));
    EXPECT_TRUE(output.problem().startsWith("Speakers not used: the layout broken cannot be read (main.decoder.json: "))
        << output.problem();
    EXPECT_EQ(preview->speakerOutputs(), 5);

    EXPECT_FALSE(output.apply(speakers(temp.dir.getChildFile("gone"))));
    EXPECT_TRUE(output.problem().contains("is not a speaker layout")) << output.problem();

    device.channels = 8;
    device.refusal = "JACK said no";
    EXPECT_FALSE(output.apply(speakers(places.tunes.getChildFile("booth"))));
    EXPECT_EQ(output.problem(), "Speakers not used: the audio device could not open 7 channels (JACK said no). "
                                "Still playing on Default 4.1.");
    EXPECT_EQ(preview->speakerOutputs(), 5);
    EXPECT_EQ(device.opened, (std::vector<int>{5, 7, 5})) << "after a refusal the old channels are asked for again";
}

// Slice 4: the Booth is Main again on the device's next pair, beside the phones (not beside speakers).
TEST_F(Output, TheBoothOpensTheNextPairBesideThePhones)
{
    SpeakerOutput output(preview.get(), places);
    output.attachDevice(device.hooks());
    OutputSettings phones;
    phones.booth = true;
    ASSERT_TRUE(output.apply(phones)) << output.problem();
    EXPECT_EQ(device.opened, std::vector<int>{4});
    EXPECT_TRUE(output.boothOn());
    EXPECT_EQ(output.summary(), "Phones (binaural), Booth on channels 3-4");

    auto speakers = this->speakers(places.coreInstalled);
    speakers.booth = true;
    ASSERT_TRUE(output.apply(speakers)) << output.problem();
    EXPECT_FALSE(output.boothOn()) << "phones or speakers: the Booth goes with the phones";
    ASSERT_TRUE(output.apply(phones)) << output.problem();
    EXPECT_EQ(device.opened, (std::vector<int>{4, 5, 4})) << "back to the phones and the Booth";
    EXPECT_TRUE(output.boothOn());

    phones.booth = false;
    ASSERT_TRUE(output.apply(phones)) << output.problem();
    EXPECT_EQ(device.opened, (std::vector<int>{4, 5, 4, 2}));
    EXPECT_FALSE(output.boothOn());
    EXPECT_EQ(output.summary(), "Phones (binaural)");
}

TEST_F(Output, ABoothTheDeviceCannotOpenIsSaidAndThePhonesPlayOn)
{
    SpeakerOutput output(preview.get(), places);
    device.channels = 2;
    output.attachDevice(device.hooks());
    OutputSettings phones;
    phones.booth = true;
    EXPECT_FALSE(output.apply(phones));
    EXPECT_EQ(output.problem(), "Booth not used: the audio device has 2 output channels, the Booth needs 4. "
                                "Still playing on the phones.");
    EXPECT_TRUE(device.opened.empty());
    EXPECT_FALSE(output.boothOn());

    device.channels = 8;
    device.refusal = "JACK said no";
    EXPECT_FALSE(output.apply(phones));
    EXPECT_EQ(output.problem(), "Booth not used: the audio device could not open 4 channels (JACK said no). "
                                "Still playing on the phones.");
    EXPECT_EQ(device.opened, (std::vector<int>{4, 2})) << "after a refusal the phones' two again";
    EXPECT_FALSE(output.boothOn());
}

TEST_F(Output, WithoutADeviceOrAPreviewSpeakersAreRefused)
{
    SpeakerOutput output(preview.get(), places);
    EXPECT_FALSE(output.apply(speakers(places.coreInstalled)));
    EXPECT_EQ(output.problem(), "Speakers not used: no audio device is open. Still playing on the phones.");

    SpeakerOutput withoutPreview(nullptr, places);
    withoutPreview.attachDevice(device.hooks());
    EXPECT_FALSE(withoutPreview.apply(speakers(places.coreInstalled)));
    EXPECT_TRUE(withoutPreview.problem().contains("the 3D engine is not available")) << withoutPreview.problem();
    EXPECT_TRUE(withoutPreview.apply({}));
}

TEST_F(Output, AMachineWithoutLayoutsHasOnlyThePhones)
{
    tiny::TempDir bare;
    SpeakerOutput output(preview.get(), speakerfix::emptyPlaces(bare.dir));
    output.attachDevice(device.hooks());
    EXPECT_TRUE(output.layouts().empty());
    EXPECT_FALSE(output.apply({OutputKind::speakers, {}}));
    EXPECT_EQ(output.problem(), "Speakers not used: there is no speaker layout on this machine. Still playing on "
                                "the phones.");
    EXPECT_TRUE(output.apply({}));
    EXPECT_TRUE(output.problem().isEmpty());
}

// ---- Tunes' own JACK ports (Plan 15.4c) -------------------------------------------------------

namespace
{
const juce::StringArray defaultPorts{"main_sub", "main_top_1", "main_top_2", "main_top_3", "main_top_4"};
const juce::StringArray boothPorts{"main_sub",   "main_top_1", "main_top_2", "main_top_3",
                                   "main_top_4", "main_top_5", "main_top_6"};

struct OwnPorts : Output
{
    speakerfix::FakePorts ports;

    SpeakerOutput attached()
    {
        SpeakerOutput output(preview.get(), places);
        output.attachDevice(device.hooks());
        output.attachPorts(ports.hooks());
        return output;
    }
};
} // namespace

// The speakers get ports of their own, named as the Core names a zone's, and by default each is
// linked to the graph's playback port of the same number: outputs 1:1 onto the card. The device
// is not asked for anything.
TEST_F(OwnPorts, AreNamedAsTheCoresAndLinkTheFirstPlaybackPortsByDefault)
{
    auto output = attached();
    int changes = 0;
    output.onChange = [&] { ++changes; };
    ASSERT_TRUE(output.apply(speakers(places.coreInstalled))) << output.problem();
    EXPECT_TRUE(output.speakersOn());
    EXPECT_TRUE(output.ownPorts());
    ASSERT_EQ(ports.opened.size(), 1u);
    EXPECT_EQ(ports.opened[0], defaultPorts);
    EXPECT_EQ(output.portNames(), defaultPorts);
    ASSERT_EQ(ports.links.size(), 1u);
    EXPECT_EQ(ports.links[0], speakerfix::playbackPorts(1, 5));
    EXPECT_EQ(output.linkedPorts(), speakerfix::playbackPorts(1, 5));
    EXPECT_TRUE(device.opened.empty()) << "the device keeps its two channels for the phones";
    EXPECT_EQ(preview->speakerOutputs(), 5);
    EXPECT_EQ(output.summary(), "Speakers: Default 4.1, 5 outputs on JACK ports main_sub to main_top_4, 5 linked");
    EXPECT_EQ(changes, 1);
}

TEST_F(OwnPorts, ASavedRoutingIsLinkedAsSaved)
{
    auto output = attached();
    const juce::StringArray saved{"system:playback_8", "", "system:playback_2", "Other card:playback_FL", "system:playback_1"};
    ASSERT_TRUE(output.apply({OutputKind::speakers, places.coreInstalled, saved})) << output.problem();
    ASSERT_EQ(ports.links.size(), 1u);
    EXPECT_EQ(ports.links[0], saved) << "a port not in the graph now is linked when it appears";
    EXPECT_EQ(output.summary(), "Speakers: Default 4.1, 5 outputs on JACK ports main_sub to main_top_4, 4 linked");
}

// A routing saved for another layout (another count) is not this one's: the default, 1:1.
TEST_F(OwnPorts, ARoutingOfAnotherCountIsTheDefault)
{
    auto output = attached();
    ASSERT_TRUE(output.apply({OutputKind::speakers, places.coreInstalled, {"system:playback_8", "system:playback_7"}}));
    EXPECT_EQ(ports.links.back(), speakerfix::playbackPorts(1, 5));
}

TEST_F(OwnPorts, OutputsBeyondThePlaybackPortsStayUnlinked)
{
    ports.playback = speakerfix::playbackPorts(1, 2);
    auto output = attached();
    ASSERT_TRUE(output.apply(speakers(places.coreInstalled)));
    EXPECT_EQ(ports.links.back(), juce::StringArray({"system:playback_1", "system:playback_2", "", "", ""}));
    EXPECT_EQ(output.summary(), "Speakers: Default 4.1, 5 outputs on JACK ports main_sub to main_top_4, 2 linked");
}

TEST_F(OwnPorts, ANewRoutingRelinksWithoutReopening)
{
    auto output = attached();
    ASSERT_TRUE(output.apply(speakers(places.coreInstalled)));
    const juce::StringArray chosen{"", "system:playback_3", "system:playback_4", "system:playback_5", "system:playback_6"};
    EXPECT_TRUE(output.routePorts(chosen)) << output.problem();
    EXPECT_EQ(ports.opened.size(), 1u);
    EXPECT_EQ(ports.links.back(), chosen);
    EXPECT_EQ(output.linkedPorts(), chosen);

    EXPECT_FALSE(output.routePorts({"system:playback_1"}));
    EXPECT_TRUE(output.problem().contains("5 outputs")) << output.problem();
    EXPECT_EQ(output.linkedPorts(), chosen) << "a refused routing changes nothing";

    // The same layout again with its routing: links, no reopen.
    ASSERT_TRUE(output.apply({OutputKind::speakers, places.coreInstalled, speakerfix::playbackPorts(4, 5)}));
    EXPECT_EQ(ports.opened.size(), 1u);
    EXPECT_EQ(ports.links.back(), speakerfix::playbackPorts(4, 5));
}

TEST_F(OwnPorts, AnotherLayoutOpensItsOwnPorts)
{
    auto output = attached();
    ASSERT_TRUE(output.apply(speakers(places.coreInstalled)));
    ASSERT_TRUE(output.apply(speakers(places.tunes.getChildFile("booth")))) << output.problem();
    ASSERT_EQ(ports.opened.size(), 2u);
    EXPECT_EQ(ports.opened[1], boothPorts);
    EXPECT_EQ(ports.links.back(), speakerfix::playbackPorts(1, 7));
    EXPECT_EQ(preview->speakerOutputs(), 7);
    EXPECT_EQ(ports.closed, 0) << "opened again with other ports, not closed in between";
}

TEST_F(OwnPorts, BackToThePhonesClosesThemAndLeavesTheDevice)
{
    auto output = attached();
    ASSERT_TRUE(output.apply(speakers(places.coreInstalled)));
    ASSERT_TRUE(output.apply({}));
    EXPECT_FALSE(output.speakersOn());
    EXPECT_FALSE(output.ownPorts());
    EXPECT_EQ(ports.closed, 1);
    EXPECT_TRUE(device.opened.empty()) << "the device never left the phones' two channels";
    EXPECT_EQ(preview->speakerOutputs(), 0);
    EXPECT_FALSE(output.routePorts(speakerfix::playbackPorts(1, 5)));
}

// No JACK client of its own (no server for it, a refused port): the speakers play on the device's
// first channels as before, 1:1, and say why; the ports cannot be chosen then.
TEST_F(OwnPorts, WithoutThemTheDevicesFirstChannelsPlay)
{
    ports.refusal = "No JACK server reachable";
    auto output = attached();
    ASSERT_TRUE(output.apply(speakers(places.coreInstalled))) << output.problem();
    EXPECT_TRUE(output.speakersOn());
    EXPECT_FALSE(output.ownPorts());
    EXPECT_EQ(device.opened, std::vector<int>{5});
    EXPECT_EQ(output.summary(), "Speakers: Default 4.1, 5 outputs on channels 1-5 of the audio device (no JACK ports "
                                "of their own: No JACK server reachable)");
    EXPECT_TRUE(output.portNames().isEmpty());
    EXPECT_FALSE(output.routePorts(speakerfix::playbackPorts(1, 5)));
    EXPECT_TRUE(output.problem().contains("no JACK ports of their own")) << output.problem();
}

// Speakers on their own ports, another layout whose ports cannot open, and a device too small for
// it: the old client is gone, so the old layout cannot play on; the phones do, and it is said.
TEST_F(OwnPorts, WhenNeitherPathTakesANewLayoutThePhonesPlay)
{
    auto output = attached();
    ASSERT_TRUE(output.apply(speakers(places.coreInstalled)));
    ports.refusal = "Cannot register the JACK port: main_top_6";
    device.channels = 2;
    EXPECT_FALSE(output.apply(speakers(places.tunes.getChildFile("booth"))));
    EXPECT_FALSE(output.speakersOn());
    EXPECT_EQ(preview->speakerOutputs(), 0);
    EXPECT_TRUE(output.problem().endsWith("Still playing on the phones.")) << output.problem();
    EXPECT_TRUE(output.problem().contains("main_top_6")) << output.problem();
}
