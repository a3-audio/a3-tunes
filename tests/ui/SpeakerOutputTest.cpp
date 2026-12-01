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
