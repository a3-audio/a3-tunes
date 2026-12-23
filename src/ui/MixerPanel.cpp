// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "MixerPanel.h"

#include "DeskLook.h"
#include "DeskMeter.h"
#include "MeterHold.h"
#include "Palette.h"

#include <a3t/Events.h>

#include <cmath>
#include <iterator>

namespace
{
// Shares of what they hang on (no pixel sizes).
constexpr float gapShare = 0.02f;         // of the panel's width
constexpr float labelShare = 0.05f;       // of the panel's height: the deck letter, the captions
constexpr float knobRowsShare = 0.5f;     // of a channel's height: GAIN, HI, MID, LOW, FILTER
constexpr float captionWidthShare = 0.4f; // of a knob's row: its caption, left of the knob
constexpr float meterWidthShare = 0.15f;  // of a channel's width
constexpr float fallPerTick = 0.85f;      // the meters' fall, per timer tick
constexpr int meterHz = 30;

const char* controlName(MixerPanel::Control control)
{
    switch (control)
    {
    case MixerPanel::Control::gain: return "GAIN";
    case MixerPanel::Control::eqHigh: return "HI";
    case MixerPanel::Control::eqMid: return "MID";
    case MixerPanel::Control::eqLow: return "LOW";
    case MixerPanel::Control::filter: return "FILTER";
    case MixerPanel::Control::volume: return "VOLUME";
    }
    return "";
}

// Top to bottom, as on a DJ mixer's channel.
constexpr MixerPanel::Control knobs[] = {MixerPanel::Control::gain, MixerPanel::Control::eqHigh, MixerPanel::Control::eqMid,
                                         MixerPanel::Control::eqLow, MixerPanel::Control::filter};

void styleCaption(juce::Label& label, const juce::String& text)
{
    label.setName(text);
    label.setText(text, juce::dontSendNotification);
    label.setJustificationType(juce::Justification::centred);
    label.setColour(juce::Label::textColourId, palette::textDim);
    label.setMinimumHorizontalScale(0.5f);
}

juce::Colour deckColour(int deck) { return deck == 0 ? palette::deckA : palette::deckB; }
// Deck A's meter is at its tile's left, deck B's at its right: outside, both faders in the middle of the window.
bool meterIsLeft(int deck) { return deck == 0; }
} // namespace

struct MixerPanel::Strip
{
    std::array<juce::Slider, 6> controls; // by Control
    std::array<juce::Label, 5> captions;  // the knobs' (all but VOLUME), by Control
    juce::Label letter;
    PhonesKey phones;
    juce::Rectangle<int> meter;
    VolumeTile volume; // tiled: where the panel paints the slot, the meter, its numbers and the lamp
    PeakHold held;
    ClipLamp clip;

    explicit Strip(const juce::String& deckName) : phones(deckName + " headphones") {}

    juce::Slider& control(Control c) { return controls[(size_t)c]; }
};

// The tiled VOLUME's cap (deskdraw::paintFaderCap) at the slider's position, in its place across the tile (VolumeTile);
// all that lies under it is the panel's.
class MixerPanel::FaderLook : public desk::KnobLook
{
public:
    void drawLinearSlider(juce::Graphics& g, int, int, int, int, float position, float, float, juce::Slider::SliderStyle,
                          juce::Slider& slider) override
    {
        const auto deck = (int)slider.getProperties().getWithDefault("deck", 0);
        const auto cap = volumeTile(slider.getLocalBounds().toFloat(), meterIsLeft(deck)).cap;
        const auto top = std::round(position - cap.getHeight() * 0.5f); // on whole pixels: its bands stay sharp
        deskdraw::paintFaderCap(g, cap.withY(top), deckColour(deck), desk::stateOf(slider));
    }

    int getSliderThumbRadius(juce::Slider& slider) override { return faderCapHeight((float)slider.getWidth()) / 2; }
};

MixerPanel::MixerPanel(Mixer& desk)
    : mixer(desk), knobLook(std::make_unique<desk::KnobLook>()), faderLook(std::make_unique<FaderLook>())
{
    setLookAndFeel(knobLook.get());
    for (int d = 0; d < Mixer::channels; ++d)
    {
        const auto deckName = juce::String::charToString((juce::juce_wchar)('A' + d));
        auto strip = std::make_unique<Strip>(deckName);
        auto& channel = mixer.channel(d);
        std::atomic<float>* values[] = {&channel.gain, &channel.eqHigh, &channel.eqMid, &channel.eqLow,
                                        &mixer.filter(d).frequency, &channel.volume};
        for (size_t c = 0; c < strip->controls.size(); ++c)
        {
            auto& slider = strip->controls[c];
            const auto control = (Control)c;
            slider.setSliderStyle(control == Control::volume ? juce::Slider::LinearVertical
                                                             : juce::Slider::RotaryHorizontalVerticalDrag);
            desk::bindToDesk(slider, *values[c], deckName + " " + controlName(control));
            addAndMakeVisible(slider);
            if (control == Control::volume)
                continue;
            slider.setColour(juce::Slider::rotarySliderFillColourId, deckColour(d));
            auto& label = strip->captions[c];
            styleCaption(label, controlName(control));
            label.setName(deckName + " " + controlName(control) + " caption");
            label.setJustificationType(juce::Justification::centredRight);
            addAndMakeVisible(label);
        }
        strip->control(Control::filter).getProperties().set(desk::bipolar, true);
        strip->control(Control::filter).setTooltip(deckName + " FILTER: left low-pass, middle off, right high-pass. Double click: off");

        styleCaption(strip->letter, deckName);
        strip->letter.setColour(juce::Label::textColourId, palette::text);
        addAndMakeVisible(strip->letter);

        strip->phones.setTooltip(deckName + " HEADPHONES: this channel in the phones, before its fader. MIX sets how much of it, against the mix ("
                                 + (d == 0 ? "F9" : "F10") + ")");
        strip->phones.onClick = [this, d] { toggleCue(d); };
        addAndMakeVisible(strip->phones);

        strip->control(Control::volume).getProperties().set("deck", d);
        strips.push_back(std::move(strip));
    }
    showCues();
    startTimerHz(meterHz);
}

MixerPanel::~MixerPanel()
{
    for (auto& strip : strips)
        strip->control(Control::volume).setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

void MixerPanel::setTiles(int deck, const Tiles& tiled)
{
    tiles[(size_t)deck] = tiled;
    setOpaque(false);
    resized();
    repaint();
}

void MixerPanel::clearTiles()
{
    for (auto& t : tiles)
        t.reset();
    resized();
    repaint();
}

juce::Slider& MixerPanel::slider(Control control, int deck) { return strips[(size_t)deck]->control(control); }
const juce::Label* MixerPanel::caption(Control control, int deck) const
{
    return control == Control::volume ? nullptr : &strips[(size_t)deck]->captions[(size_t)control];
}

PhonesKey& MixerPanel::phonesKey(int deck) { return strips[(size_t)deck]->phones; }

void MixerPanel::toggleCue(int deck)
{
    auto& cued = mixer.channelCue(deck);
    cued.store(!cued.load());
    showCues();
}

void MixerPanel::showCues()
{
    for (int d = 0; d < Mixer::channels; ++d)
        phonesKey(d).setToggleState(mixer.channelCue(d).load(), juce::dontSendNotification);
}

juce::Rectangle<int> MixerPanel::meterArea(int deck) const { return strips[(size_t)deck]->meter; }

VolumeTile MixerPanel::volumeParts(int deck) const { return strips[(size_t)deck]->volume; }

void MixerPanel::showLevels(const Levels& levels)
{
    showLevels(levels, juce::Time::getMillisecondCounterHiRes() / 1000.0);
}

// Repaints the meters alone: the knobs and the cap do not change with the level.
void MixerPanel::showLevels(const Levels& levels, double now)
{
    shown = levels;
    shownAt = now;
    for (size_t d = 0; d < strips.size(); ++d)
    {
        auto& strip = *strips[d];
        const auto peak = levels.channels[d].post;
        strip.held.take(peak, now);
        strip.clip.take(peak, now);
        repaint(tiles[d] ? strip.volume.lamp.getUnion(strip.volume.meter).getSmallestIntegerContainer() : strip.meter);
    }
}

// The peaks since the last tick, or the shown ones falling, whichever is higher.
void MixerPanel::timerCallback()
{
    Levels next;
    for (int d = 0; d < Mixer::channels; ++d)
    {
        const auto taken = mixer.takeChannelLevel(d);
        next.channels[(size_t)d] = {std::max(taken.pre, shown.channels[(size_t)d].pre * fallPerTick),
                                    std::max(taken.post, shown.channels[(size_t)d].post * fallPerTick)};
    }
    showLevels(next);
    showCues();
}

void MixerPanel::paintMeter(juce::Graphics& g, juce::Rectangle<int> area, Mixer::Level level) const
{
    g.setColour(palette::background);
    g.fillRect(area);
    // Two bars: pre (after TRIM and EQ) dimmed, post (after VOLUME) full.
    auto bars = area.toFloat();
    const auto pre = bars.removeFromLeft(bars.getWidth() / 2.0f), post = bars;
    const auto fill = [&g](juce::Rectangle<float> bar, float peak, juce::Colour colour) {
        g.setColour(colour);
        g.fillRect(bar.withTop(bar.getBottom() - bar.getHeight() * desk::meterShare(peak)));
    };
    fill(pre, level.pre, palette::textDim);
    fill(post, level.post, level.post >= 1.0f ? palette::rec : palette::selected);
}

void MixerPanel::paint(juce::Graphics& g)
{
    if (tiles[0].has_value())
        return paintTiles(g);
    g.fillAll(palette::panel);
    for (int d = 0; d < Mixer::channels; ++d)
        paintMeter(g, strips[(size_t)d]->meter, shown.channels[(size_t)d]);
}

void MixerPanel::resized()
{
    const auto tiled = tiles[0].has_value();
    for (size_t d = 0; d < strips.size(); ++d)
    {
        auto& strip = *strips[d];
        strip.control(Control::volume).setLookAndFeel(tiled ? faderLook.get() : nullptr);
        strip.letter.setText(tiled ? "CH " + juce::String::charToString((juce::juce_wchar)('A' + (int)d))
                                   : juce::String::charToString((juce::juce_wchar)('A' + (int)d)),
                             juce::dontSendNotification);
        for (auto& caption : strip.captions)
            caption.setJustificationType(tiled ? juce::Justification::centred : juce::Justification::centredRight);
        if (tiled && tiles[d])
            layTiles(strip, *tiles[d]);
    }
    if (tiled)
        return;
    auto area = getLocalBounds();
    const auto gap = std::max(1, juce::roundToInt((float)getWidth() * gapShare));
    const auto labelHeight = juce::roundToInt((float)getHeight() * labelShare);
    // The two channels share the width alike, the gap between them taken first.
    const auto channelWidth = (getWidth() - gap * (Mixer::channels - 1)) / Mixer::channels;
    for (auto& strip : strips)
    {
        auto column = area.removeFromLeft(channelWidth).reduced(gap);
        area.removeFromLeft(gap);
        strip->letter.setBounds(column.removeFromTop(labelHeight));
        // GAIN, HI, MID, LOW, FILTER one under the other, each with its caption at the left.
        auto knobArea = column.removeFromTop(juce::roundToInt((float)column.getHeight() * knobRowsShare));
        const auto row = knobArea.getHeight() / (int)std::size(knobs);
        const auto captionWidth = juce::roundToInt((float)knobArea.getWidth() * captionWidthShare);
        const auto knobSide = std::min(row, knobArea.getWidth() - captionWidth);
        for (auto control : knobs)
        {
            auto line = knobArea.removeFromTop(row);
            strip->captions[(size_t)control].setBounds(line.removeFromLeft(captionWidth).reduced(gap / 2, 0));
            strip->control(control).setBounds(line.withSizeKeepingCentre(knobSide, knobSide));
        }

        // VOLUME with its meter at the channel's right (the stem faders are in the lanes now).
        auto volume = column;
        strip->meter = volume.removeFromRight(std::max(2, juce::roundToInt((float)volume.getWidth() * meterWidthShare)));
        volume.removeFromRight(gap);
        strip->phones.setBounds(volume.removeFromBottom(2 * labelHeight));
        volume.removeFromBottom(gap);
        strip->control(Control::volume).setBounds(volume);
    }
}

namespace
{
// The tiles' insides, after the mockup (an 80 wide volume tile, a 50 wide one of four pots): the gap round a tile's
// contents and the volume's caption, of the volume tile's width; the caption's line under a pot, of the EQ tile's
// and no more than its share of a row, so the pots grow with the window; a pot, of its own tile's. The volume tile's own parts: VolumeTile.
constexpr float tileInset = 7.0f / 80.0f, volumeCaption = 16.0f / 80.0f, captionOfWidth = 13.0f / 50.0f, captionOfRow = 13.0f / 59.0f,
                potOfWidth = 38.0f / 50.0f;

// A pot with its caption under it, centred in `area`.
void layPot(juce::Slider& pot, juce::Label& caption, juce::Rectangle<int> area, int side, int captionHeight)
{
    auto column = area.withSizeKeepingCentre(area.getWidth(), std::min(area.getHeight(), side + captionHeight));
    pot.setBounds(column.removeFromTop(side).withSizeKeepingCentre(side, side));
    caption.setBounds(column);
}
} // namespace

void MixerPanel::layTiles(Strip& strip, const Tiles& t)
{
    const auto inset = std::max(1, juce::roundToInt((float)t.volume.getWidth() * tileInset));
    auto volume = t.volume.withTrimmedTop(inset);
    strip.letter.setBounds(volume.removeFromTop(juce::roundToInt((float)t.volume.getWidth() * volumeCaption)));
    volume.removeFromTop(inset / 2);
    strip.volume = volumeTile(volume.toFloat(), meterIsLeft(strip.control(Control::volume).getProperties()["deck"]));
    strip.control(Control::volume).setBounds(strip.volume.fader.toNearestInt());
    strip.meter = strip.volume.meter.toNearestInt();

    // GAIN, HI, MID, LOW: a row each, the caption under the pot.
    auto eq = t.eq.reduced(0, inset);
    const Control column[] = {Control::gain, Control::eqHigh, Control::eqMid, Control::eqLow};
    const auto rowHeight = eq.getHeight() / (int)std::size(column);
    const auto captionHeight = std::max(8, juce::roundToInt(std::min((float)t.eq.getWidth() * captionOfWidth, (float)rowHeight * captionOfRow)));
    const auto side = std::max(4, std::min(rowHeight - captionHeight, juce::roundToInt((float)t.eq.getWidth() * potOfWidth)));
    for (const auto control : column)
        layPot(strip.control(control), strip.captions[(size_t)control], eq.removeFromTop(rowHeight), side, captionHeight);

    // FILTER at its tile's top, the headphone key at its bottom.
    strip.phones.setBounds(t.phonesKey);
    auto filter = t.filter.reduced(0, inset);
    filter = filter.withBottom(std::min(filter.getBottom(), t.phonesKey.getY()));
    const auto filterSide = std::max(4, std::min(filter.getHeight() - captionHeight, juce::roundToInt((float)t.filter.getWidth() * potOfWidth)));
    layPot(strip.control(Control::filter), strip.captions[(size_t)Control::filter],
           filter.removeFromTop(filterSide + captionHeight), filterSide, captionHeight);
}

// In the volume tile the meter with its lamp and numbers, the slot and its ticks; the cap is the slider's, the tiles'
// ground the window's.
void MixerPanel::paintTiles(juce::Graphics& g) const
{
    for (size_t d = 0; d < strips.size(); ++d)
    {
        if (!tiles[d])
            continue;
        const auto& strip = *strips[d];
        const auto segments = [](float level) { return deskdraw::segmentsLit(level, meterSegments); };
        deskdraw::paintBar(g, strip.volume.meter, meterSegments, segments(shown.channels[d].post), segments(strip.held.at(shownAt)));
        deskdraw::paintClipLamp(g, strip.volume.lamp, strip.clip.isOn(shownAt));
        deskdraw::paintNumbers(g, strip.volume);
        deskdraw::paintFaderSlot(g, strip.volume);
    }
}
