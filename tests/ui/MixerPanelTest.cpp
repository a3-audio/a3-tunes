// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/DeskLook.h"
#include "ui/DeskMeter.h"
#include "ui/DualView.h"
#include "ui/MixerPanel.h"
#include "ui/Palette.h"
#include "MessagePump.h"
#include "UiTestImages.h"

#include <gtest/gtest.h>

using Control = MixerPanel::Control;

namespace
{
constexpr Control channelControls[] = {Control::gain,   Control::eqHigh,   Control::eqMid,    Control::eqLow,
                                       Control::filter, Control::volume};
} // namespace

// What the panel shows at start is the desk's own values: no knob claims a level the audio does not have.
TEST(MixerPanel, ShowsTheDesksValues)
{
    Mixer mixer;
    mixer.channel(1).eqLow.store(0.25f);
    MixerPanel panel(mixer);
    EXPECT_DOUBLE_EQ(panel.slider(Control::gain, 0).getValue(), 1.0);
    EXPECT_DOUBLE_EQ(panel.slider(Control::volume, 0).getValue(), 1.0);
    EXPECT_DOUBLE_EQ(panel.slider(Control::eqMid, 0).getValue(), 0.5);
    EXPECT_FLOAT_EQ((float)panel.slider(Control::eqLow, 1).getValue(), 0.25f);
    EXPECT_FALSE(panel.filterKey(0).getToggleState());
}

// Every control writes its value, 0..1 as on the wire, into the desk.
TEST(MixerPanel, ControlsWriteTheDesk)
{
    Mixer mixer;
    MixerPanel panel(mixer);
    panel.slider(Control::gain, 1).setValue(0.6, juce::sendNotificationSync);
    panel.slider(Control::eqHigh, 0).setValue(0.1, juce::sendNotificationSync);
    panel.slider(Control::eqMid, 1).setValue(0.9, juce::sendNotificationSync);
    panel.slider(Control::eqLow, 0).setValue(0.0, juce::sendNotificationSync);
    panel.slider(Control::filter, 1).setValue(0.8, juce::sendNotificationSync);
    panel.slider(Control::volume, 0).setValue(0.3, juce::sendNotificationSync);
    EXPECT_FLOAT_EQ(mixer.channel(1).gain.load(), 0.6f);
    EXPECT_FLOAT_EQ(mixer.channel(0).eqHigh.load(), 0.1f);
    EXPECT_FLOAT_EQ(mixer.channel(1).eqMid.load(), 0.9f);
    EXPECT_FLOAT_EQ(mixer.channel(0).eqLow.load(), 0.0f);
    EXPECT_FLOAT_EQ(mixer.filter(1).frequency.load(), 0.8f);
    EXPECT_FLOAT_EQ(mixer.channel(0).volume.load(), 0.3f);

    panel.filterKey(1).triggerClick(); // a click is posted: the message loop delivers it
    uitest::pumpFor(20);
    EXPECT_EQ(mixer.channel(1).filterOn.load(), 1.0f);
    EXPECT_EQ(mixer.channel(0).filterOn.load(), 0.0f) << "the other channel's filter stays off";
    panel.filterModeKey(1).triggerClick();
    uitest::pumpFor(20);
    EXPECT_EQ(mixer.filter(1).mode.load(), 0) << "high-pass by default, a press: low-pass";
}

// A double click returns a control to its start value (EQ flat, the rest at unity).
TEST(MixerPanel, ADoubleClickReturnsToTheStart)
{
    Mixer mixer;
    MixerPanel panel(mixer);
    for (auto control : channelControls)
    {
        auto& slider = panel.slider(control, 0);
        const auto start = slider.getValue();
        slider.setValue(start > 0.5 ? 0.1 : 0.9);
        EXPECT_TRUE(slider.isDoubleClickReturnEnabled());
        EXPECT_DOUBLE_EQ(slider.getDoubleClickReturnValue(), start);
    }
}

TEST(MixerPanel, MeterShareIsDecibels)
{
    EXPECT_EQ(desk::meterShare(0.0f), 0.0f);
    EXPECT_EQ(desk::meterShare(1.0f), 1.0f) << "0 dBFS fills the bar";
    EXPECT_EQ(desk::meterShare(2.0f), 1.0f);
    EXPECT_EQ(desk::meterShare(juce::Decibels::decibelsToGain(-60.0f)), 0.0f);
    EXPECT_NEAR(desk::meterShare(juce::Decibels::decibelsToGain(-30.0f)), 0.5f, 1e-5f);
    EXPECT_LT(desk::meterShare(0.1f), desk::meterShare(0.2f));
}

// The long MAIN fader, its meter and the BOOTH knob left the panel for the header row (OutputLevels):
// the panel holds the two channels only, and they share its width.
TEST(MixerPanel, HoldsTheChannelsOnlyNoMasterColumn)
{
    Mixer mixer;
    MixerPanel panel(mixer);
    panel.setSize(400, 520);
    for (auto* child : panel.getChildren())
    {
        EXPECT_FALSE(child->getName().startsWith("MAIN")) << child->getName();
        EXPECT_FALSE(child->getName().startsWith("BOOTH")) << child->getName();
    }
    EXPECT_EQ(panel.getNumChildComponents(), 2 * (6 + 5 + 2 + 1 + 3 + 1)) << "and per channel the WIDTH pot, its caption, the S|O switch, the LOAD key";
    const auto a = panel.slider(Control::volume, 0).getBounds(), b = panel.slider(Control::volume, 1).getBounds();
    EXPECT_GT(panel.meterArea(1).getRight(), panel.getWidth() * 9 / 10) << "deck B reaches the panel's right edge";
    EXPECT_NEAR(a.getWidth(), b.getWidth(), 1);
}

// The stem faders and their mute keys left the desk for the decks' lanes (StemLanes): a channel is GAIN,
// HI / MID / LOW, FILTER with ON and HP/LP, VOLUME and its meter.
TEST(MixerPanel, TheStemFadersAndMutesLeftForTheLanes)
{
    Mixer mixer;
    MixerPanel panel(mixer);
    for (auto* child : panel.getChildren())
    {
        EXPECT_FALSE(child->getName().contains("stem")) << child->getName();
        EXPECT_FALSE(child->getName().contains("mute")) << child->getName();
    }
}

// Laid out at the sizes it gets on the PLAY page: every part inside, none on top of another.
TEST(MixerPanel, LayoutHasNoOverlap)
{
    Mixer mixer;
    MixerPanel panel(mixer);
    for (auto size : {juce::Point<int>{300, 420}, juce::Point<int>{420, 640}})
    {
        panel.setSize(size.x, size.y);
        const auto children = panel.getChildren();
        EXPECT_GE(children.size(), 2 * (6 + 5 + 2 + 1)) << "both channels";
        for (auto* a : children)
        {
            if (!a->isVisible())
                continue;
            EXPECT_FALSE(a->getBounds().isEmpty()) << a->getName();
            EXPECT_TRUE(panel.getLocalBounds().contains(a->getBounds())) << a->getName();
            for (auto* b : children)
                if (a != b && b->isVisible())
                    EXPECT_FALSE(a->getBounds().intersects(b->getBounds())) << a->getName() << " / " << b->getName();
        }
    }
}

TEST(MixerPanel, MetersPaintWhatPlays)
{
    Mixer mixer;
    MixerPanel panel(mixer);
    panel.setSize(360, 520);
    MixerPanel::Levels levels;
    levels.channels[0] = {1.0f, 1.0f};
    panel.showLevels(levels);
    const auto image = panel.createComponentSnapshot(panel.getLocalBounds());
    EXPECT_GT(uitest::pixelsUnlike(image, panel.meterArea(0), palette::background), panel.meterArea(0).getWidth())
        << "deck A's meter is lit";
    EXPECT_EQ(uitest::pixelsUnlike(image, panel.meterArea(1).reduced(1), palette::background), 0)
        << "deck B's meter is dark";
}

// A channel reads top to bottom as on a DJ mixer: GAIN, HI, MID, LOW, FILTER, one knob each, all of
// one size and big enough to grab, each with its caption.
TEST(MixerPanel, TheKnobsStandInOneColumnOfOneSize)
{
    Mixer mixer;
    MixerPanel panel(mixer);
    panel.setSize(330, 640);
    for (int d = 0; d < Mixer::channels; ++d)
    {
        const auto first = panel.slider(Control::gain, d).getBounds();
        EXPECT_GE(std::min(first.getWidth(), first.getHeight()), panel.getHeight() / 16) << "deck " << d;
        int lastY = first.getY() - 1;
        for (auto control : {Control::gain, Control::eqHigh, Control::eqMid, Control::eqLow, Control::filter})
        {
            const auto knob = panel.slider(control, d).getBounds();
            EXPECT_EQ(knob.getWidth(), first.getWidth());
            EXPECT_EQ(knob.getHeight(), first.getHeight());
            EXPECT_GT(knob.getY(), lastY) << "below the one before";
            lastY = knob.getY();
        }
        EXPECT_NE(panel.caption(Control::eqMid, d), nullptr);
        EXPECT_EQ(panel.caption(Control::eqMid, d)->getText(), "MID");
    }
}

// The dual view hands the desk a quarter of the page: a knob then has 25 to 40 pixels, and JUCE's
// own knob insets ten pixels all round, which left a 5 pixel dot at 1366x768. The knob fills its
// bounds by a share instead.
TEST(MixerPanel, AKnobFillsMostOfItsBoundsAtTheSizesTheDualViewGivesIt)
{
    for (const auto size : {juce::Point<int>{410, 340}, juce::Point<int>{432, 416}, juce::Point<int>{330, 500}})
    {
        Mixer mixer;
        MixerPanel panel(mixer);
        panel.setSize(size.x, size.y);
        panel.slider(Control::eqHigh, 0).setValue(0.8, juce::dontSendNotification);
        const auto image = panel.createComponentSnapshot(panel.getLocalBounds(), false, 1.0f);
        const auto bounds = panel.slider(Control::eqHigh, 0).getBounds();
        ASSERT_GT(bounds.getWidth(), 0);
        const juce::Image::BitmapData pixels(image, juce::Image::BitmapData::readOnly);
        int left = bounds.getRight(), right = bounds.getX();
        for (int y = bounds.getY(); y < bounds.getBottom(); ++y)
            for (int x = bounds.getX(); x < bounds.getRight(); ++x)
            {
                const auto c = pixels.getPixelColour(x, y);
                const auto d = std::abs(c.getRed() - palette::panel.getRed()) + std::abs(c.getGreen() - palette::panel.getGreen())
                               + std::abs(c.getBlue() - palette::panel.getBlue());
                if (d > 12)
                {
                    left = std::min(left, x);
                    right = std::max(right, x);
                }
            }
        EXPECT_GE((right - left + 1) * 10, bounds.getWidth() * 7)
            << "the knob spans " << (right - left + 1) << " of " << bounds.getWidth() << " px at " << size.x << "x" << size.y;
    }
}

namespace
{
// The PLAY page's mixer tiles at 1920x1080 (dualview::layoutFor), in the panel's own coordinates.
struct Tiled
{
    Mixer mixer;
    MixerPanel panel{mixer};
    dualview::Layout layout = dualview::layoutFor({0, 0, 1920, 1054}, 26);
    juce::Rectangle<int> desk;

    Tiled()
    {
        for (const auto& d : layout.deck)
            for (const auto& tile : {d.volume, d.eq, d.width, d.modes, d.filter})
                desk = desk.isEmpty() ? tile : desk.getUnion(tile);
        panel.setBounds(desk);
        for (int d = 0; d < dualview::decks; ++d)
        {
            const auto& deck = layout.deck[(size_t)d];
            const auto local = [this](juce::Rectangle<int> r) { return r - desk.getPosition(); };
            panel.setTiles(d, {local(deck.volume), local(deck.eq), local(deck.width), local(deck.modes), local(deck.filter)});
        }
    }

    juce::Rectangle<int> tile(int d, juce::Rectangle<int> dualview::Deck::*part) const
    {
        return layout.deck[(size_t)d].*part - desk.getPosition();
    }
};
} // namespace

// Each deck's channel in its three tiles (mockup play-mirrored): volume and the meter; GAIN, HI, MID, LOW
// one under the other; WIDTH, the S|O switch and FILTER with FX and HP at its bottom.
TEST(MixerPanel, TiledEachControlStandsInItsTile)
{
    Tiled t;
    for (int d = 0; d < dualview::decks; ++d)
    {
        const auto volume = t.tile(d, &dualview::Deck::volume);
        EXPECT_TRUE(volume.contains(t.panel.slider(Control::volume, d).getBounds())) << d;
        EXPECT_TRUE(volume.contains(t.panel.meterArea(d))) << d;
        EXPECT_NEAR(t.panel.meterArea(d).getCentreX(), volume.getCentreX(), 1) << "the meter under the cap, " << d;
        EXPECT_GT(t.panel.meterArea(d).getWidth(), volume.getWidth() / 3) << "one wide meter, " << d;
        const auto eq = t.tile(d, &dualview::Deck::eq);
        int lastBottom = eq.getY();
        for (auto c : {Control::gain, Control::eqHigh, Control::eqMid, Control::eqLow})
        {
            const auto knob = t.panel.slider(c, d).getBounds();
            EXPECT_TRUE(eq.contains(knob)) << (int)c << ", " << d;
            EXPECT_GE(knob.getY(), lastBottom) << "top to bottom, " << (int)c;
            const auto caption = t.panel.caption(c, d)->getBounds();
            EXPECT_TRUE(eq.contains(caption));
            EXPECT_GE(caption.getY(), knob.getBottom() - 1) << "the caption under its pot";
            lastBottom = caption.getBottom();
        }
        EXPECT_TRUE(t.tile(d, &dualview::Deck::width).contains(t.panel.widthPot(d).getBounds())) << d;
        EXPECT_TRUE(t.tile(d, &dualview::Deck::modes).contains(t.panel.modeSwitch(d).getBounds())) << d;
        const auto filter = t.tile(d, &dualview::Deck::filter);
        EXPECT_TRUE(filter.contains(t.panel.slider(Control::filter, d).getBounds())) << d;
        const auto fx = t.panel.filterKey(d).getBounds(), hp = t.panel.filterModeKey(d).getBounds();
        EXPECT_TRUE(filter.contains(fx) && filter.contains(hp)) << d;
        EXPECT_LT(fx.getBottom(), hp.getY() + 1) << "FX over HP, " << d;
        EXPECT_LE(filter.getBottom() - hp.getBottom(), filter.getWidth() / 5) << "at the tile's bottom, " << d;
        EXPECT_GT(fx.getY(), t.panel.slider(Control::filter, d).getBottom()) << d;
    }
}

// The meter is the a3-desk's: segments from green up, lit as far as the level reaches.
TEST(MixerPanel, TiledTheMeterIsTheDesksSegments)
{
    Tiled t;
    MixerPanel::Levels levels;
    levels.channels[0] = {1.0f, 1.0f};
    levels.channels[1] = {0.0f, 0.0f};
    t.panel.showLevels(levels);
    const auto image = t.panel.createComponentSnapshot(t.panel.getLocalBounds(), false, 1.0f);
    const auto bottom = [&](int d) {
        const auto lowest = deskdraw::segmentArea(t.panel.meterArea(d).toFloat(), MixerPanel::meterSegments, 0);
        return image.getPixelAt(juce::roundToInt(lowest.getX() + lowest.getWidth() / 4),
                                juce::roundToInt(lowest.getCentreY())); // beside the slot
    };
    const auto green = deskdraw::colourOf(deskdraw::Zone::green);
    const auto near = [](juce::Colour a, juce::Colour b) {
        return std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen()) + std::abs(a.getBlue() - b.getBlue());
    };
    EXPECT_LT(near(bottom(0), green), 40) << "A plays: lit green at the bottom";
    EXPECT_GT(near(bottom(1), green), 200) << "B silent: a trace";
}

// The S|O switch: STEMS or ORIGINAL for its deck; the window decides, the switch shows.
TEST(MixerPanel, TiledTheSwitchTellsTheWindowStemsOrOriginal)
{
    Tiled t;
    std::vector<std::pair<int, StripMode>> heard;
    t.panel.onMode = [&heard](int deck, StripMode mode) { heard.push_back({deck, mode}); };
    t.panel.showMode(1, true, true, StripMode::stems);
    EXPECT_FALSE(t.panel.modeSwitch(1).getToggleState()) << "S";
    t.panel.modeSwitch(1).triggerClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(20);
    ASSERT_EQ(heard.size(), 1u);
    EXPECT_EQ(heard[0].first, 1);
    EXPECT_EQ(heard[0].second, StripMode::original);
    t.panel.showMode(0, true, false, StripMode::original);
    EXPECT_TRUE(t.panel.modeSwitch(0).getToggleState()) << "O";
    EXPECT_FALSE(t.panel.modeSwitch(0).isEnabled()) << "an original-only track has no stems to switch to";
}

// WIDTH: a press, the moves and the release are a gesture for the window (EDIT's WIDTH path).
TEST(MixerPanel, TiledTheWidthPotIsAGesture)
{
    Tiled t;
    std::vector<int> phases;
    std::vector<double> widths;
    t.panel.onWidth = [&](int deck, MixerPanel::Drag drag, double width) {
        EXPECT_EQ(deck, 0);
        phases.push_back((int)drag);
        widths.push_back(width);
    };
    t.panel.widthPot(0).setValue(90.0, juce::sendNotificationSync);
    EXPECT_EQ(phases, (std::vector<int>{(int)MixerPanel::Drag::begin, (int)MixerPanel::Drag::move, (int)MixerPanel::Drag::end}));
    EXPECT_DOUBLE_EQ(widths.back(), 90.0);
    t.panel.showWidth(0, 45.0);
    EXPECT_DOUBLE_EQ(t.panel.widthPot(0).getValue(), 45.0);
    EXPECT_EQ(phases.size(), 3u) << "shown, not reported";
}

// Each deck's LOAD key sits at the foot of its volume tile, under the volume fader and clear of it; a click
// asks for the highlighted track on that deck.
TEST(MixerPanel, LoadKeyStandsUnderTheVolumeFader)
{
    Tiled t;
    std::vector<int> asked;
    t.panel.onLoad = [&](int deck) { asked.push_back(deck); };
    for (int d = 0; d < dualview::decks; ++d)
    {
        const auto volume = t.tile(d, &dualview::Deck::volume);
        const auto key = t.panel.loadKey(d).getBounds();
        EXPECT_EQ(t.panel.loadKey(d).getButtonText(), "LOAD");
        EXPECT_TRUE(volume.contains(key)) << d;
        EXPECT_GE(key.getY(), t.panel.slider(Control::volume, d).getBottom()) << "under the fader, " << d;
        EXPECT_GT(key.getWidth(), volume.getWidth() / 2) << "a key as wide as the tile allows, " << d;
        EXPECT_GE(key.getHeight(), 8) << d;
    }
    t.panel.loadKey(1).triggerClick();
    uitest::pumpFor(20);
    t.panel.loadKey(0).triggerClick();
    uitest::pumpFor(20);
    EXPECT_EQ(asked, (std::vector<int>{1, 0}));
}

// LOAD is a press, not a switch: its face is the same before and after a click, and grey only while it is
// held down.
TEST(MixerPanel, LoadKeyIsGreyOnlyWhilePressed)
{
    Tiled t;
    auto& key = t.panel.loadKey(0);
    const auto face = [&] { return key.findColour(juce::TextButton::buttonColourId); };
    const auto normal = face();
    EXPECT_FALSE(key.getClickingTogglesState());
    key.setState(juce::Button::buttonDown);
    EXPECT_NE(face(), normal) << "grey while down";
    key.setState(juce::Button::buttonNormal);
    EXPECT_EQ(face(), normal) << "normal again";
    key.triggerClick();
    uitest::pumpFor(20);
    key.setState(juce::Button::buttonNormal); // the mouse's release
    EXPECT_EQ(face(), normal) << "a click leaves it as it was";
    EXPECT_FALSE(key.getToggleState());
}
