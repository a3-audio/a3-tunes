// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Phones or speakers: what the output choice does with the preview and the device, and what it says
// when a choice cannot be played. The device is a fake with a given channel count.
#include "ui/SpatialPreview.h"
#include "ui/SpeakerOutput.h"
#include "ui/SpeakerDecoder.h"
#include "ui/SpeakerSink.h"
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

    // Beside the speakers the Booth has a decoder of its own (BoothOutput below): with no booth layout
    // chosen, the speaker layout's own booth, 5 more outputs; 8 channels do not hold 10.
    auto speakers = this->speakers(places.coreInstalled);
    speakers.booth = true;
    EXPECT_FALSE(output.apply(speakers));
    EXPECT_EQ(output.problem(), "Booth not used: the audio device has 8 output channels, the speakers and the Booth "
                                "need 10. Still playing on Default 4.1.");
    EXPECT_TRUE(output.speakersOn());
    EXPECT_FALSE(output.boothOn());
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

// ---- The Booth's own decoder (a second AllRAD decoder, as a3-core's booth zone) -----------------

namespace
{
// The sink as SpeakerOutput drives it: what it was handed last, for the speakers and for the Booth.
struct FakeSink : SpeakerSink
{
    std::shared_ptr<SpeakerDecoder> speakers, booth;
    int boothFirst = -1;
    int boothSets = 0;

    void setSpeakers(std::shared_ptr<SpeakerDecoder> decoder) override { speakers = std::move(decoder); }
    int speakerOutputs() const override { return speakers != nullptr ? speakers->outputs() : 0; }
    void setBooth(std::shared_ptr<SpeakerDecoder> decoder, int firstChannel) override
    {
        booth = std::move(decoder);
        boothFirst = firstChannel;
        ++boothSets;
    }
    int boothOutputs() const override { return booth != nullptr ? booth->outputs() : 0; }
};

struct BoothOutput : ::testing::Test
{
    tiny::TempDir temp;
    LayoutPlaces places = speakerfix::emptyPlaces(temp.dir);
    FakeSink sink;
    FakeDevice device{12};
    juce::File six = places.tunes.getChildFile("six");

    void SetUp() override
    {
        speakerfix::copyLayout("default-4.1", places.coreInstalled);
        speakerfix::copyLayout("booth-6.1", six);
    }

    SpeakerOutput attached()
    {
        SpeakerOutput output(&sink, places);
        output.attachDevice(device.hooks());
        return output;
    }

    static OutputSettings with(OutputKind kind, const juce::File& layout, const juce::File& boothLayout, int channel = 0)
    {
        OutputSettings settings{kind, layout};
        settings.booth = true;
        settings.boothLayout = boothLayout;
        settings.boothChannel = channel;
        return settings;
    }
};
} // namespace

// The booth layouts are the speaker layouts, each read for the zone the Booth would decode: a Core
// variant's booth zone where it has one, else its main zone.
TEST_F(BoothOutput, TheBoothLayoutsAreTheLayoutsReadForTheBooth)
{
    const auto club = places.coreUser.getChildFile("club");
    speakerfix::copyLayout("default-4.1", club);
    ASSERT_TRUE(six.getChildFile("main.decoder.json").copyFileTo(club.getChildFile("booth.decoder.json")));
    ASSERT_TRUE(six.getChildFile("main.parameters.json").copyFileTo(club.getChildFile("booth.parameters.json")));
    auto output = attached();
    const auto layouts = output.boothLayouts();
    ASSERT_EQ(layouts.size(), 3u);
    EXPECT_EQ(layouts[0].directory, places.coreInstalled);
    EXPECT_EQ(layouts[0].outputs, 5);
    EXPECT_EQ(layouts[1].directory, club);
    EXPECT_EQ(layouts[1].outputs, 7) << "its booth zone";
    EXPECT_EQ(layouts[1].zone, "booth");
    EXPECT_EQ(output.layouts()[1].outputs, 5) << "as the speakers' layout: its main zone";
    EXPECT_EQ(layouts[2].directory, six);
    EXPECT_EQ(layouts[2].zone, "main");
}

// Beside the phones with a booth layout: its decoder on the channels right after the phones' pair.
TEST_F(BoothOutput, BesideThePhonesABoothLayoutIsDecodedAfterThePair)
{
    auto output = attached();
    ASSERT_TRUE(output.apply(with(OutputKind::phones, {}, places.coreInstalled))) << output.problem();
    EXPECT_TRUE(output.boothOn());
    EXPECT_TRUE(output.boothDecoded());
    EXPECT_EQ(device.opened, std::vector<int>{7});
    ASSERT_NE(sink.booth, nullptr);
    EXPECT_EQ(sink.booth->outputs(), 5);
    EXPECT_EQ(sink.booth->portNames()[0], "booth_sub");
    EXPECT_EQ(sink.boothFirst, 2);
    EXPECT_EQ(sink.speakers, nullptr);
    EXPECT_EQ(output.boothFirstChannel(), 3);
    EXPECT_EQ(output.boothWidth(), 5);
    EXPECT_EQ(output.summary(), "Phones (binaural); Booth: Default 4.1, 5 outputs on channels 3-7");

    // No booth layout: Main's sum as a pair, as the Booth was before it had a decoder.
    ASSERT_TRUE(output.apply(with(OutputKind::phones, {}, {}))) << output.problem();
    EXPECT_FALSE(output.boothDecoded());
    EXPECT_TRUE(output.boothOn());
    EXPECT_EQ(sink.booth, nullptr);
    EXPECT_EQ(sink.boothFirst, 2);
    EXPECT_EQ(device.opened, (std::vector<int>{7, 4}));
    EXPECT_EQ(output.summary(), "Phones (binaural), Booth on channels 3-4");

    auto off = with(OutputKind::phones, {}, places.coreInstalled);
    off.booth = false;
    ASSERT_TRUE(output.apply(off));
    EXPECT_FALSE(output.boothOn());
    EXPECT_EQ(sink.boothFirst, -1);
    EXPECT_EQ(device.opened, (std::vector<int>{7, 4, 2}));
}

// Beside the speakers the Booth has its own layout's decoder on channels after the speakers' (the device
// opens both); Main's decoder plays as before on 1..N.
TEST_F(BoothOutput, BesideTheSpeakersBothDecodeOnChannelsThatDoNotOverlap)
{
    auto output = attached();
    ASSERT_TRUE(output.apply(with(OutputKind::speakers, places.coreInstalled, six))) << output.problem();
    EXPECT_TRUE(output.speakersOn());
    EXPECT_TRUE(output.boothOn());
    EXPECT_EQ(device.opened, std::vector<int>{12});
    ASSERT_NE(sink.speakers, nullptr);
    ASSERT_NE(sink.booth, nullptr);
    EXPECT_EQ(sink.speakers->outputs(), 5);
    EXPECT_EQ(sink.booth->outputs(), 7);
    EXPECT_EQ(sink.boothFirst, 5);
    EXPECT_EQ(output.summary(), "Speakers: Default 4.1, 5 outputs on channels 1-5 of the audio device; "
                                "Booth: Booth 6.1, 7 outputs on channels 6-12");

    // A first channel of its own: 9-15 on a device of 16.
    device.channels = 16;
    ASSERT_TRUE(output.apply(with(OutputKind::speakers, places.coreInstalled, six, 9))) << output.problem();
    EXPECT_EQ(sink.boothFirst, 8);
    EXPECT_EQ(device.opened, (std::vector<int>{12, 15}));
    EXPECT_EQ(output.boothFirstChannel(), 9);

    // The Booth off: the speakers alone again.
    auto off = with(OutputKind::speakers, places.coreInstalled, six, 9);
    off.booth = false;
    ASSERT_TRUE(output.apply(off));
    EXPECT_FALSE(output.boothOn());
    EXPECT_EQ(sink.boothFirst, -1);
    EXPECT_EQ(device.opened, (std::vector<int>{12, 15, 5}));
    EXPECT_EQ(sink.speakers->outputs(), 5) << "the speakers' decoder plays on";
}

// No booth layout chosen beside the speakers: the speaker layout's own booth, as a3-core defaults its
// booth to the main variant (its booth zone where it has one).
TEST_F(BoothOutput, BesideTheSpeakersNoBoothLayoutIsTheSpeakerLayoutsBoothAsInCore)
{
    ASSERT_TRUE(six.getChildFile("main.decoder.json").copyFileTo(places.coreInstalled.getChildFile("booth.decoder.json")));
    ASSERT_TRUE(six.getChildFile("main.parameters.json").copyFileTo(places.coreInstalled.getChildFile("booth.parameters.json")));
    auto output = attached();
    ASSERT_TRUE(output.apply(with(OutputKind::speakers, places.coreInstalled, {}))) << output.problem();
    ASSERT_NE(sink.booth, nullptr);
    EXPECT_EQ(sink.booth->zoneName(), "booth");
    EXPECT_EQ(sink.booth->outputs(), 7);
    EXPECT_EQ(sink.boothFirst, 5);
    EXPECT_EQ(output.boothLayout().directory, places.coreInstalled);
}

// A Booth whose channels would overlap Main's, a device too small for both, or a booth layout that cannot
// be read: said in plain words; what plays (the speakers or the phones) plays on, without the Booth.
TEST_F(BoothOutput, ABoothThatCannotBePlacedIsSaidAndMainPlaysOn)
{
    auto output = attached();
    EXPECT_FALSE(output.apply(with(OutputKind::speakers, places.coreInstalled, six, 3)));
    EXPECT_EQ(output.problem(), "Booth not used: its channels 3-9 overlap the speakers' channels 1-5. "
                                "Still playing on Default 4.1.");
    EXPECT_TRUE(output.speakersOn());
    EXPECT_FALSE(output.boothOn());
    EXPECT_EQ(sink.booth, nullptr);
    EXPECT_EQ(sink.boothFirst, -1);
    EXPECT_EQ(device.opened, std::vector<int>{5});

    EXPECT_FALSE(output.apply(with(OutputKind::phones, {}, six, 2)));
    EXPECT_EQ(output.problem(), "Booth not used: its channels 2-8 overlap the phones' channels 1-2. "
                                "Still playing on the phones.");
    EXPECT_FALSE(output.boothOn());

    device.channels = 6;
    EXPECT_FALSE(output.apply(with(OutputKind::phones, {}, six)));
    EXPECT_EQ(output.problem(), "Booth not used: the audio device has 6 output channels, the Booth needs 9. "
                                "Still playing on the phones.");
    EXPECT_FALSE(output.boothOn());

    const auto broken = places.tunes.getChildFile("broken");
    speakerfix::copyLayout("default-4.1", broken);
    ASSERT_TRUE(broken.getChildFile("main.decoder.json").replaceWithText("{}"));
    ASSERT_TRUE(broken.getChildFile("variant.json").deleteFile());
    EXPECT_FALSE(output.apply(with(OutputKind::phones, {}, broken)));
    EXPECT_TRUE(output.problem().startsWith("Booth not used: the booth layout broken cannot be read (main.decoder.json: "))
        << output.problem();
    EXPECT_FALSE(output.apply(with(OutputKind::phones, {}, temp.dir.getChildFile("gone"))));
    EXPECT_TRUE(output.problem().contains("is not a speaker layout")) << output.problem();
}

// A refused Booth beside phones that play on leaves the Booth as it was.
TEST_F(BoothOutput, ARefusedBoothChoiceKeepsTheBoothThatPlays)
{
    auto output = attached();
    ASSERT_TRUE(output.apply(with(OutputKind::phones, {}, places.coreInstalled))) << output.problem();
    device.channels = 8;
    EXPECT_FALSE(output.apply(with(OutputKind::phones, {}, six)));
    EXPECT_EQ(output.problem(), "Booth not used: the audio device has 8 output channels, the Booth needs 9. "
                                "Still playing on the phones and the Booth as it was.");
    EXPECT_TRUE(output.boothDecoded());
    EXPECT_EQ(output.boothLayout().directory, places.coreInstalled);
    EXPECT_EQ(sink.booth->outputs(), 5);
    EXPECT_EQ(device.opened, std::vector<int>{7});
}

// The speakers' and the Booth's ports together on Tunes' own JACK client: the Booth's named as the Core
// names its booth zone's, linked by default onto the playback ports from its first channel on; a routing
// saved for the speakers alone stays theirs.
TEST_F(BoothOutput, OnTheirOwnPortsTheBoothsPortsJoinTheSpeakers)
{
    speakerfix::FakePorts ports;
    ports.playback = speakerfix::playbackPorts(1, 12);
    auto output = attached();
    output.attachPorts(ports.hooks());
    const juce::StringArray saved{"system:playback_5", "system:playback_4", "system:playback_3", "system:playback_2",
                                  "system:playback_1"};
    auto settings = with(OutputKind::speakers, places.coreInstalled, places.coreInstalled);
    settings.ports = saved;
    ASSERT_TRUE(output.apply(settings)) << output.problem();
    EXPECT_TRUE(output.ownPorts());
    ASSERT_EQ(ports.opened.size(), 1u);
    EXPECT_EQ(ports.opened[0], juce::StringArray({"main_sub", "main_top_1", "main_top_2", "main_top_3", "main_top_4",
                                                  "booth_sub", "booth_top_1", "booth_top_2", "booth_top_3", "booth_top_4"}));
    auto expected = saved;
    expected.addArray(speakerfix::playbackPorts(6, 5));
    EXPECT_EQ(ports.links.back(), expected);
    EXPECT_EQ(sink.boothFirst, 5) << "the Booth's ports follow the speakers' in the client";
    EXPECT_TRUE(device.opened.empty());
    EXPECT_EQ(output.summary(), "Speakers: Default 4.1, 5 outputs on JACK ports main_sub to main_top_4, 10 linked; "
                                "Booth: Default 4.1, 5 outputs on JACK ports booth_sub to booth_top_4");

    // Every port chosen (the speakers' and the Booth's): saved and linked as chosen.
    auto all = expected;
    all.set(9, "system:playback_12");
    EXPECT_TRUE(output.routePorts(all)) << output.problem();
    EXPECT_EQ(ports.links.back(), all);
    settings.ports = all;
    settings.boothChannel = 8;
    ASSERT_TRUE(output.apply(settings)) << output.problem();
    EXPECT_EQ(ports.links.back(), all) << "a saved routing for all of them wins over the first channel";
}

// The layout editor saved over the booth layout: its decoder is built again from the new files.
TEST_F(BoothOutput, ReloadingTheBoothLayoutRebuildsItsDecoder)
{
    auto output = attached();
    const auto settings = with(OutputKind::phones, {}, six);
    ASSERT_TRUE(output.apply(settings)) << output.problem();
    const auto before = sink.booth;
    speakerfix::copyLayout("default-4.1", six); // the editor replaced its files: now a 4.1
    ASSERT_TRUE(output.reload(six, settings)) << output.problem();
    ASSERT_NE(sink.booth, nullptr);
    EXPECT_NE(sink.booth, before);
    EXPECT_EQ(sink.booth->outputs(), 5);
    EXPECT_EQ(device.opened, (std::vector<int>{9, 7}));
}
