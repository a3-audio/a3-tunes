// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeskMeter.h"
#include "ui/OutputLevels.h"
#include "ui/Palette.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

#include <vector>

using Output = Mixer::Output;

namespace
{
constexpr Output outputs[] = {Output::main, Output::booth, Output::phones};

// The tab row's heights: a line is the default font's height x 1.7, the row 2.1 lines; 15 px fonts give
// 54 px. A little less and a little more, as fonts differ between machines.
constexpr int rowHeights[] = {44, 54, 64};
} // namespace

// The pots show the desk's own values and write them, 0..1 as the removed faders did (the Mixer turns
// them into Core's stage law); a double click returns a pot to unity, where it started.
TEST(OutputLevels, PotsShowAndWriteTheDesk)
{
    Mixer mixer;
    mixer.booth.store(0.7f);
    mixer.phones.store(0.4f);
    OutputLevels levels(mixer);
    EXPECT_FLOAT_EQ((float)levels.pot(Output::main).getValue(), 1.0f);
    EXPECT_FLOAT_EQ((float)levels.pot(Output::booth).getValue(), 0.7f);
    EXPECT_FLOAT_EQ((float)levels.pot(Output::phones).getValue(), 0.4f);

    levels.pot(Output::main).setValue(0.5, juce::sendNotificationSync);
    levels.pot(Output::booth).setValue(0.0, juce::sendNotificationSync);
    levels.pot(Output::phones).setValue(0.9, juce::sendNotificationSync);
    EXPECT_FLOAT_EQ(mixer.main.load(), 0.5f);
    EXPECT_FLOAT_EQ(mixer.booth.load(), 0.0f);
    EXPECT_FLOAT_EQ(mixer.phones.load(), 0.9f);

    Mixer fresh;
    OutputLevels atStart(fresh);
    for (auto output : outputs)
    {
        EXPECT_EQ(atStart.pot(output).getSliderStyle(), juce::Slider::RotaryHorizontalVerticalDrag) << "a pot, not a fader";
        EXPECT_TRUE(atStart.pot(output).isDoubleClickReturnEnabled());
        EXPECT_DOUBLE_EQ(atStart.pot(output).getDoubleClickReturnValue(), 1.0) << "unity";
    }
    EXPECT_EQ(atStart.caption(Output::main).getText(), "MAIN");
    EXPECT_EQ(atStart.caption(Output::booth).getText(), "BOOTH");
    EXPECT_EQ(atStart.caption(Output::phones).getText(), "PHONES");
}

// The Booth plays only beside the phones on a device with four channels; without it its pot is there,
// greyed, its caption and meter too: the header does not move when the Booth comes and goes.
TEST(OutputLevels, AnOutputThatDoesNotPlayIsGreyedNotHidden)
{
    Mixer mixer;
    OutputLevels levels(mixer);
    levels.setSize(260, 54);
    EXPECT_TRUE(levels.pot(Output::main).isEnabled());
    const auto before = levels.pot(Output::booth).getBounds();
    levels.setAvailable(Output::booth, false);
    EXPECT_FALSE(levels.pot(Output::booth).isEnabled());
    EXPECT_TRUE(levels.pot(Output::booth).isVisible());
    EXPECT_TRUE(levels.caption(Output::booth).isVisible());
    EXPECT_FALSE(levels.caption(Output::booth).isEnabled());
    EXPECT_EQ(levels.pot(Output::booth).getBounds(), before);
    EXPECT_FALSE(levels.meterArea(Output::booth).isEmpty());
    levels.setAvailable(Output::booth, true);
    EXPECT_TRUE(levels.pot(Output::booth).isEnabled());
    EXPECT_TRUE(levels.caption(Output::booth).isEnabled());
}

// In the tab row: three groups, each a pot with its caption under it and its meter right beside it,
// all inside, none on another, the pots big enough to grab and the captions big enough to read.
TEST(OutputLevels, ThreeGroupsFitTheTabRow)
{
    Mixer mixer;
    OutputLevels levels(mixer);
    for (auto height : rowHeights)
    {
        levels.setSize(OutputLevels::widthFor(height), height);
        std::vector<juce::Rectangle<int>> parts;
        int lastX = -1;
        for (auto output : outputs)
        {
            const auto pot = levels.pot(output).getBounds(), caption = levels.caption(output).getBounds(),
                       meter = levels.meterArea(output);
            EXPECT_GE(std::min(pot.getWidth(), pot.getHeight()), height / 2) << "pot at row " << height;
            EXPECT_GE(caption.getHeight(), height / 4) << "caption at row " << height;
            EXPECT_GE(meter.getHeight(), height / 2) << "meter at row " << height;
            EXPECT_GE(meter.getX(), pot.getRight()) << "the meter right beside its pot";
            EXPECT_LE(meter.getX() - pot.getRight(), height / 4) << "and close to it";
            EXPECT_GE(caption.getY(), pot.getBottom()) << "the caption under its pot";
            EXPECT_GT(pot.getX(), lastX) << "MAIN, BOOTH, PHONES from left to right";
            lastX = pot.getX();
            for (auto part : {pot, caption, meter})
            {
                EXPECT_TRUE(levels.getLocalBounds().contains(part)) << "row " << height;
                for (auto other : parts)
                    EXPECT_FALSE(part.intersects(other)) << "row " << height;
                parts.push_back(part);
            }
        }
    }
    // Relative to the row: a 1366 px wide window keeps most of the row for the tabs.
    EXPECT_LT(OutputLevels::widthFor(54), 1366 / 4);
    EXPECT_GT(OutputLevels::widthFor(64), OutputLevels::widthFor(44));
}

// MIX right of PHONES: the phones between the cue and the Main mix (Mixer::phonesMix), MASTER at its top
// where it starts; greyed with PHONES; a chosen value is reported once it stands (the window saves it).
TEST(OutputLevels, MixStandsRightOfPhonesAndBlendsCueAndMaster)
{
    Mixer mixer;
    OutputLevels levels(mixer);
    levels.setSize(OutputLevels::widthFor(54), 54);
    auto& mix = levels.mixPot();
    EXPECT_EQ(levels.mixCaption().getText(), "MIX");
    EXPECT_EQ(mix.getTooltip(), "CUE <-> MASTER");
    EXPECT_FLOAT_EQ((float)mix.getValue(), 1.0f);
    EXPECT_DOUBLE_EQ(mix.getDoubleClickReturnValue(), 1.0) << "MASTER: the phones as they were";
    EXPECT_GT(mix.getX(), levels.meterArea(Output::phones).getRight()) << "right of PHONES";
    EXPECT_TRUE(levels.getLocalBounds().contains(mix.getBounds()));
    EXPECT_TRUE(levels.getLocalBounds().contains(levels.mixCaption().getBounds()));

    std::vector<float> chosen;
    levels.onMixChosen = [&](float value) { chosen.push_back(value); };
    mix.setValue(0.25, juce::sendNotificationSync);
    EXPECT_FLOAT_EQ(mixer.phonesMix.load(), 0.25f);
    ASSERT_EQ(chosen.size(), 1u);
    EXPECT_FLOAT_EQ(chosen[0], 0.25f);

    levels.setMix(0.6f);
    EXPECT_FLOAT_EQ(mixer.phonesMix.load(), 0.6f) << "a saved value at start";
    EXPECT_FLOAT_EQ((float)mix.getValue(), 0.6f);
    EXPECT_EQ(chosen.size(), 1u) << "and not reported back";
    EXPECT_DOUBLE_EQ(mix.getDoubleClickReturnValue(), 1.0);

    levels.setAvailable(Output::phones, false);
    EXPECT_FALSE(mix.isEnabled()) << "MIX with PHONES";
    EXPECT_FALSE(levels.mixCaption().isEnabled());
    levels.setAvailable(Output::booth, false);
    levels.setAvailable(Output::phones, true);
    EXPECT_TRUE(mix.isEnabled());
}

// The meters are the channels', shorter: the same zones, the RMS as the lit segments, the peak as a line over them.
TEST(OutputLevels, MetersPaintWhatPlays)
{
    Mixer mixer;
    OutputLevels levels(mixer);
    levels.setSize(OutputLevels::widthFor(54), 54);
    levels.setAvailable(Output::phones, false);
    OutputLevels::Levels shown{};
    shown[(size_t)Output::main] = {1.0f, 0.1f}; // -20 dB RMS under a peak at full scale
    shown[(size_t)Output::phones] = {1.0f, 0.5f};
    levels.showLevels(shown);
    const auto image = levels.createComponentSnapshot(levels.getLocalBounds(), false, 1.0f);
    const auto segment = [&](Output output, int index) {
        const auto area = deskdraw::segmentArea(levels.meterArea(output).toFloat(), OutputLevels::meterSegments, index);
        return image.getPixelAt((int)area.getCentreX(), (int)(area.getY() + 0.5f));
    };
    const auto far = [](juce::Colour a, juce::Colour b) {
        return std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen()) + std::abs(a.getBlue() - b.getBlue());
    };
    EXPECT_LT(far(segment(Output::main, 1), palette::meterLow), 60) << "green at the bottom";
    EXPECT_LT(segment(Output::main, 8).getBrightness(), 0.4f) << "above the RMS: a trace";
    EXPECT_LT(far(segment(Output::main, 9), palette::meterHot), 120) << "the peak at full scale: red";
    EXPECT_LT(segment(Output::booth, 1).getBrightness(), 0.4f) << "BOOTH silent";
    EXPECT_GT(segment(Output::booth, 1).getBrightness(), palette::well.getBrightness() + 0.05f) << "but there";
    for (int i = 0; i < OutputLevels::meterSegments; ++i)
        EXPECT_EQ(segment(Output::phones, i), palette::well) << "PHONES does not play: an empty well, " << i;
}

// Orange is deck A and CUE; the outputs belong to no deck.
TEST(OutputLevels, ThePotsAreNeutral)
{
    Mixer mixer;
    OutputLevels levels(mixer);
    for (auto output : outputs)
        EXPECT_EQ(levels.pot(output).findColour(juce::Slider::rotarySliderFillColourId), palette::lit);
    EXPECT_EQ(levels.mixPot().findColour(juce::Slider::rotarySliderFillColourId), palette::lit);
}

// The timer's take reads the Mixer's output meters (peak since the last take, RMS now).
TEST(OutputLevels, ARefreshTakesTheMixersMeters)
{
    Mixer mixer;
    mixer.prepare(44100.0, 128);
    OutputLevels levels(mixer);
    std::vector<float> left(128), right(128), silent(128, 0.0f), mainL(128), mainR(128), plainL(128), plainR(128);
    std::vector<std::vector<float>> bus((size_t)Mixer::bformatChannels, std::vector<float>(128)),
        silent16((size_t)Mixer::bformatChannels, std::vector<float>(128, 0.0f));
    std::vector<float*> busPointers;
    std::vector<const float*> silentPointers;
    for (size_t c = 0; c < bus.size(); ++c)
    {
        busPointers.push_back(bus[c].data());
        silentPointers.push_back(silent16[c].data());
    }
    juce::Random random(3);
    for (int block = 0; block < 100; ++block)
    {
        for (int i = 0; i < 128; ++i)
        {
            left[(size_t)i] = 0.5f * (2.0f * random.nextFloat() - 1.0f);
            right[(size_t)i] = left[(size_t)i];
        }
        const float* pa[] = {left.data(), right.data()};
        const float* pb[] = {silent.data(), silent.data()};
        float* out[] = {mainL.data(), mainR.data()};
        float* plain[] = {plainL.data(), plainR.data()};
        mixer.mixOutputs({pa, pb}, out, {silentPointers.data(), silentPointers.data()}, {pb, pb},
                         {busPointers.data(), plain}, 128);
        float* const ports[] = {left.data(), right.data()};
        mixer.zoneStage(Output::main, ports, 2, 128); // MAIN's meter reads its decoder's outputs
    }
    levels.refreshLevels();
    EXPECT_GT(levels.shown()[(size_t)Output::main].peak, 0.1f);
    EXPECT_GT(levels.shown()[(size_t)Output::main].rms, 0.05f);
    EXPECT_GT(levels.shown()[(size_t)Output::phones].peak, 0.1f);
    EXPECT_EQ(levels.shown()[(size_t)Output::booth].peak, 0.0f);
}
