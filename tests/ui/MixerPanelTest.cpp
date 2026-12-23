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

#include <optional>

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
    EXPECT_DOUBLE_EQ(panel.slider(Control::filter, 0).getValue(), 0.5) << "the centre: off";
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
    EXPECT_FLOAT_EQ(mixer.filter(0).frequency.load(), 0.5f) << "the other channel's filter stays off";
}

// One knob is the whole filter: no key for on/off, none for high or low pass.
TEST(MixerPanel, OneFilterPotNoFxNoHp)
{
    Mixer mixer;
    MixerPanel panel(mixer);
    for (auto* child : panel.getChildren())
        if (auto* key = dynamic_cast<juce::TextButton*>(child))
            for (const auto* gone : {"FX", "HP", "LP"})
                EXPECT_NE(key->getButtonText(), gone);
    for (int d = 0; d < Mixer::channels; ++d)
    {
        auto& pot = panel.slider(Control::filter, d);
        EXPECT_TRUE(pot.isDoubleClickReturnEnabled());
        EXPECT_DOUBLE_EQ(pot.getDoubleClickReturnValue(), 0.5) << "a double click is off";
        EXPECT_TRUE(pot.getTooltip().contains("low-pass") && pot.getTooltip().contains("high-pass")) << pot.getTooltip();
    }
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
    EXPECT_EQ(panel.getNumChildComponents(), 2 * (6 + 5 + 1 + 1)) << "no S|O (the deck's title), no WIDTH, no LOAD: a pot per stem, LOAD in the PLAY tile";
    const auto a = panel.slider(Control::volume, 0).getBounds(), b = panel.slider(Control::volume, 1).getBounds();
    EXPECT_GT(panel.meterArea(1).getRight(), panel.getWidth() * 9 / 10) << "deck B reaches the panel's right edge";
    EXPECT_NEAR(a.getWidth(), b.getWidth(), 1);
}

// The stem faders and their mute keys left the desk for the decks' lanes (StemLanes): a channel is GAIN,
// HI / MID / LOW, FILTER, VOLUME and its meter.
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
        EXPECT_GE(children.size(), 2 * (6 + 5 + 1 + 1)) << "both channels";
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
    dualview::Layout layout;
    juce::Rectangle<int> desk;

    explicit Tiled(juce::Point<int> page = {1920, 1054}, std::optional<float> share = {})
        : layout(dualview::layoutFor({0, 0, page.x, page.y}, 24, share))
    {
        for (const auto& d : layout.deck)
            for (const auto& tile : {d.volume, d.eq, d.filter})
                desk = desk.isEmpty() ? tile : desk.getUnion(tile);
        panel.setBounds(desk);
        for (int d = 0; d < dualview::decks; ++d)
        {
            const auto& deck = layout.deck[(size_t)d];
            const auto local = [this](juce::Rectangle<int> r) { return r - desk.getPosition(); };
            panel.setTiles(d, {local(deck.volume), local(deck.eq), local(deck.filter), local(deck.phonesKey)});
        }
    }

    juce::Rectangle<int> tile(int d, juce::Rectangle<int> dualview::Deck::*part) const
    {
        return layout.deck[(size_t)d].*part - desk.getPosition();
    }
};
} // namespace

// Each deck's channel in its three tiles (mockup play-mirrored): volume and the meter; GAIN, HI, MID, LOW
// one under the other; FILTER.
TEST(MixerPanel, TiledEachControlStandsInItsTile)
{
    Tiled t;
    for (int d = 0; d < dualview::decks; ++d)
    {
        const auto volume = t.tile(d, &dualview::Deck::volume);
        EXPECT_TRUE(volume.contains(t.panel.slider(Control::volume, d).getBounds())) << d;
        EXPECT_TRUE(volume.contains(t.panel.meterArea(d))) << d;
        const auto parts = t.panel.volumeParts(d);
        EXPECT_EQ(parts.meter.toNearestInt(), t.panel.meterArea(d)) << d;
        EXPECT_EQ(parts.fader.toNearestInt(), t.panel.slider(Control::volume, d).getBounds()) << "drawn where it is grabbed, " << d;
        const auto outside = d == 0 ? parts.meter.getRight() < parts.cap.getX() : parts.meter.getX() > parts.cap.getRight();
        EXPECT_TRUE(outside) << "the meter outside, the fader inside, " << d;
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
        const auto filter = t.tile(d, &dualview::Deck::filter);
        EXPECT_TRUE(filter.contains(t.panel.slider(Control::filter, d).getBounds())) << d;
        EXPECT_TRUE(filter.contains(t.panel.caption(Control::filter, d)->getBounds())) << d;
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
        return image.getPixelAt((int)lowest.getCentreX(), (int)lowest.getCentreY());
    };
    const auto green = deskdraw::colourOf(deskdraw::Zone::green);
    const auto near = [](juce::Colour a, juce::Colour b) {
        return std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen()) + std::abs(a.getBlue() - b.getBlue());
    };
    EXPECT_LT(near(bottom(0), green), 40) << "A plays: lit green at the bottom";
    EXPECT_GT(near(bottom(1), green), 200) << "B silent: a trace";
}

namespace
{
struct Meters
{
    Tiled t;

    void show(float level, double now)
    {
        MixerPanel::Levels levels;
        levels.channels[0] = {level, level};
        t.panel.showLevels(levels, now);
    }
    juce::Colour at(juce::Point<float> p)
    {
        return t.panel.createComponentSnapshot(t.panel.getLocalBounds(), false, 1.0f).getPixelAt((int)p.x, (int)p.y);
    }
    juce::Colour lamp(int deck) { return at(t.panel.volumeParts(deck).lamp.getCentre()); }
    juce::Colour segment(int index)
    {
        const auto area = deskdraw::segmentArea(t.panel.volumeParts(0).meter, MixerPanel::meterSegments, index);
        return at({area.getCentreX(), area.getY() + 0.5f});
    }
};
} // namespace

TEST(MixerPanel, TiledTheClipLampStaysOnForTwoSeconds)
{
    Meters m;
    m.show(0.5f, 10.0);
    EXPECT_EQ(m.lamp(0), palette::clipDark);
    m.show(1.0f, 11.0);
    EXPECT_EQ(m.lamp(0), palette::clipLit);
    EXPECT_EQ(m.lamp(1), palette::clipDark) << "the other channel's";
    m.show(0.1f, 12.9);
    EXPECT_EQ(m.lamp(0), palette::clipLit);
    m.show(0.1f, 13.1);
    EXPECT_EQ(m.lamp(0), palette::clipDark);
}

TEST(MixerPanel, TiledTheHighestPeakIsHeldAsALine)
{
    Meters m;
    const auto top = deskdraw::segmentsLit(0.7f, MixerPanel::meterSegments) - 1;
    m.show(0.7f, 1.0);
    m.show(0.01f, 1.5);
    EXPECT_GT(m.segment(top).getBrightness(), 0.6f) << "the bar fell, the line stays";
    EXPECT_LT(m.segment(top - 2).getBrightness(), 0.4f) << "and nothing under it";
    m.show(0.01f, 1.0 + 1.6);
    EXPECT_LT(m.segment(top).getBrightness(), 0.4f) << "gone after a while";
}

TEST(MixerPanel, EachChannelsKnobsWearItsDecksColour)
{
    Mixer mixer;
    MixerPanel panel(mixer);
    for (auto control : {Control::gain, Control::eqHigh, Control::eqMid, Control::eqLow, Control::filter})
    {
        EXPECT_EQ(panel.slider(control, 0).findColour(juce::Slider::rotarySliderFillColourId), palette::deckA);
        EXPECT_EQ(panel.slider(control, 1).findColour(juce::Slider::rotarySliderFillColourId), palette::deckB);
        EXPECT_EQ((bool)panel.slider(control, 1).getProperties()[desk::bipolar], control == Control::filter)
            << "off is FILTER's middle";
    }
}

// The tiles' size is the knobs' (they looked small before the grid): most of their tile's width, all four alike, at every
// window size; the captions keep their line and the fader its travel.
TEST(MixerPanel, TiledTheKnobsFillTheirTiles)
{
    for (const auto page : {juce::Point<int>{1366, 742}, juce::Point<int>{1440, 874}, juce::Point<int>{1920, 1054}})
    {
        Tiled t(page);
        const auto eq = t.tile(0, &dualview::Deck::eq), filter = t.tile(0, &dualview::Deck::filter);
        const auto side = t.panel.slider(Control::gain, 0).getWidth();
        EXPECT_GE(side, std::min(eq.getWidth(), eq.getHeight() / 4) * 7 / 10) << page.x << ": or of its row where the strip is low";
        for (auto c : {Control::eqHigh, Control::eqMid, Control::eqLow})
            EXPECT_EQ(t.panel.slider(c, 0).getWidth(), side) << page.x;
        EXPECT_GE(t.panel.slider(Control::filter, 0).getWidth(), filter.getWidth() * 7 / 10) << page.x;
        EXPECT_GT(t.panel.slider(Control::filter, 0).getWidth(), side) << "FILTER is the larger one, " << page.x;
        const auto parts = t.panel.volumeParts(0);
        EXPECT_GE(parts.slot.getHeight() - parts.cap.getHeight(), 170.0f) << "the fader's travel, " << page.x;
    }
}

TEST(MixerPanel, TiledItHasNoGroundOfItsOwn)
{
    Tiled t;
    const auto image = t.panel.createComponentSnapshot(t.panel.getLocalBounds(), false, 1.0f);
    for (const auto tile : {t.tile(0, &dualview::Deck::filter), t.tile(1, &dualview::Deck::eq), t.tile(1, &dualview::Deck::volume)})
        EXPECT_EQ(image.getPixelAt(tile.getX() + 1, tile.getBottom() - 2).getAlpha(), 0) << "the window paints the tiles";
}

namespace
{
juce::Image filterPicture(Tiled& t, int deck, double knob)
{
    auto& pot = t.panel.slider(Control::filter, deck);
    pot.setValue(knob, juce::sendNotificationSync);
    return t.panel.createComponentSnapshot(pot.getBounds(), false, 1.0f);
}

int pixelsApart(const juce::Image& a, const juce::Image& b)
{
    int count = 0;
    for (int y = 0; y < a.getHeight(); ++y)
        for (int x = 0; x < a.getWidth(); ++x)
            count += a.getPixelAt(x, y) != b.getPixelAt(x, y) ? 1 : 0;
    return count;
}
} // namespace

// The knob paints where it stands: low-pass, off and high-pass look different, with FILTER written under it.
TEST(MixerPanel, TheFilterPotPaintsLowPassOffAndHighPass)
{
    Tiled t;
    for (int d = 0; d < dualview::decks; ++d)
    {
        const auto low = filterPicture(t, d, 0.1), off = filterPicture(t, d, 0.5), high = filterPicture(t, d, 0.9);
        const auto moved = low.getWidth(); // at least the pointer's worth
        ASSERT_GT(moved, 0);
        EXPECT_GT(uitest::distinctColours(off), 8) << d;
        EXPECT_GT(pixelsApart(low, off), moved) << d;
        EXPECT_GT(pixelsApart(off, high), moved) << d;
        const auto* caption = t.panel.caption(Control::filter, d);
        EXPECT_EQ(caption->getText(), "FILTER");
        const auto written = t.panel.createComponentSnapshot(caption->getBounds(), false, 1.0f);
        EXPECT_GT(uitest::distinctColours(written), 3) << "the caption, " << d;
    }
}

// The key is the desk's channelCue: a press switches its own channel, and it lights whoever switched it.
TEST(MixerPanel, CueKeyTogglesItsChannelAndPaintsLit)
{
    Tiled t;
    const auto picture = [&t](int d) {
        return t.panel.createComponentSnapshot(t.panel.phonesKey(d).getBounds(), false, 1.0f);
    };
    for (int d = 0; d < dualview::decks; ++d)
    {
        auto& key = t.panel.phonesKey(d);
        EXPECT_TRUE(key.getTooltip().contains(d == 0 ? "F9" : "F10")) << key.getTooltip();
        const auto dark = picture(d), otherBefore = picture(1 - d);
        ASSERT_TRUE(key.onClick != nullptr);
        key.onClick();
        EXPECT_TRUE(t.mixer.channelCue(d).load());
        EXPECT_FALSE(t.mixer.channelCue(1 - d).load()) << "the other channel's stays";
        EXPECT_TRUE(key.getToggleState());
        EXPECT_GT(pixelsApart(picture(d), dark), dark.getWidth() * dark.getHeight() / 2) << "lit all over, " << d;
        EXPECT_EQ(pixelsApart(picture(1 - d), otherBefore), 0) << d;
        key.onClick();
        EXPECT_FALSE(t.mixer.channelCue(d).load());
        EXPECT_EQ(pixelsApart(picture(d), dark), 0) << d;
    }
    t.mixer.channelCue(1).store(true); // from elsewhere
    EXPECT_TRUE(uitest::pumpUntil([&] { return t.panel.phonesKey(1).getToggleState(); }, 2000));
    EXPECT_FALSE(t.panel.phonesKey(0).getToggleState());
}

// In FILTER's tile the pot, its caption and the key keep apart at every size, and with the divider at its ends.
TEST(MixerPanel, TiledTheHeadphoneKeyStandsUnderTheFilterPot)
{
    for (const auto page : {juce::Point<int>{1366, 742}, juce::Point<int>{1440, 874}, juce::Point<int>{1920, 1054}})
        for (const auto share : {std::optional<float>(), std::optional<float>(0.0f), std::optional<float>(1.0f)})
        {
            Tiled t(page, share);
            for (int d = 0; d < dualview::decks; ++d)
            {
                const auto key = t.panel.phonesKey(d).getBounds();
                EXPECT_EQ(key, t.tile(d, &dualview::Deck::phonesKey)) << page.x;
                EXPECT_FALSE(key.isEmpty()) << page.x;
                EXPECT_GE(key.getY(), t.panel.caption(Control::filter, d)->getBottom()) << page.x;
                EXPECT_FALSE(key.intersects(t.panel.slider(Control::filter, d).getBounds())) << page.x;
            }
        }
}

// Not a check: with A3TUNES_TEST_PICTURES naming a folder, both channels' tiles with a level, a held peak and a clip,
// four times enlarged; and the cap in its states.
TEST(MixerPanel, PicturesWhenAsked)
{
    const auto folder = juce::SystemStats::getEnvironmentVariable("A3TUNES_TEST_PICTURES", {});
    if (folder.isEmpty())
        GTEST_SKIP() << "A3TUNES_TEST_PICTURES is not set";
    constexpr int zoom = 4;
    const auto write = [&folder](const juce::Image& image, const juce::String& name) {
        juce::Image big(juce::Image::ARGB, image.getWidth() * zoom, image.getHeight() * zoom, true);
        {
            juce::Graphics g(big);
            g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
            g.drawImage(image, big.getBounds().toFloat());
        }
        const auto out = juce::File(folder).getChildFile(name);
        out.deleteFile();
        juce::FileOutputStream stream(out);
        ASSERT_TRUE(stream.openedOk());
        EXPECT_TRUE(juce::PNGImageFormat().writeImageToStream(big, stream));
    };
    Tiled t;
    MixerPanel::Levels levels;
    levels.channels[0] = {0.6f, 0.6f};
    levels.channels[1] = {1.0f, 1.0f};
    t.panel.showLevels(levels, 1.0);
    levels.channels[0] = levels.channels[1] = {0.25f, 0.25f};
    t.panel.showLevels(levels, 1.5);
    t.panel.slider(Control::volume, 1).setValue(0.5, juce::dontSendNotification);
    t.panel.slider(Control::filter, 1).setValue(0.75, juce::dontSendNotification);
    t.panel.toggleCue(1);
    write(t.panel.createComponentSnapshot(t.panel.getLocalBounds(), false, 1.0f), "mixer-tiles@4x.png");

    using keyface::State;
    juce::Image caps(juce::Image::ARGB, 5 * 40, 52, true);
    {
        juce::Graphics g(caps);
        g.fillAll(palette::panel);
        int x = 6;
        for (const auto& [state, deck] : {std::pair{State::idle, palette::deckA}, {State::idle, palette::deckB},
                                          {State::hover, palette::deckA}, {State::pressed, palette::deckA}, {State::disabled, palette::deckA}})
        {
            deskdraw::paintFaderCap(g, {(float)x, 6.0f, 28.0f, 40.0f}, deck, state);
            x += 40;
        }
    }
    write(caps, "fader-caps@4x.png");
}
