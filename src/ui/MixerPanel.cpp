// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "MixerPanel.h"

#include "DeskLook.h"
#include "DeskMeter.h"
#include "ModeSwitch.h"
#include "Palette.h"

#include <a3t/Events.h>

#include <cmath>
#include <iterator>

namespace
{
// Shares of what they hang on (no pixel sizes).
constexpr float gapShare = 0.02f;         // of the panel's width
constexpr float labelShare = 0.05f;       // of the panel's height: the deck letter, the captions
constexpr float knobRowsShare = 0.5f;     // of a channel's height: GAIN, HI, MID, LOW, FILTER and its keys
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

void styleKey(juce::TextButton& key, const juce::String& name, juce::Colour on)
{
    key.setName(name);
    key.setClickingTogglesState(true);
    key.setColour(juce::TextButton::buttonColourId, palette::panel);
    key.setColour(juce::TextButton::buttonOnColourId, on);
    key.setColour(juce::TextButton::textColourOffId, palette::textDim);
    key.setColour(juce::TextButton::textColourOnId, palette::background);
}

void styleCaption(juce::Label& label, const juce::String& text)
{
    label.setName(text);
    label.setText(text, juce::dontSendNotification);
    label.setJustificationType(juce::Justification::centred);
    label.setColour(juce::Label::textColourId, palette::textDim);
    label.setMinimumHorizontalScale(0.5f);
}
} // namespace

struct MixerPanel::Strip
{
    std::array<juce::Slider, 6> controls; // by Control
    std::array<juce::Label, 5> captions;  // the knobs' (all but VOLUME), by Control
    juce::TextButton filterOn{"FX"}, filterMode{"HP"}, load{"LOAD"};
    juce::Label letter;
    juce::Rectangle<int> meter;
    juce::Rectangle<int> faderSlot; // the tiled volume's travel: its ticks and slot
    juce::Slider width;
    juce::Label widthCaption;
    std::unique_ptr<ModeSwitch> mode;
    bool widthDragging = false;

    juce::Slider& control(Control c) { return controls[(size_t)c]; }
};

// The tiled VOLUME's cap: the a3-desk's (deskdraw::paintFaderCap) at the slider's position, inside its travel;
// the meter, the slot and the ticks under it are the panel's.
class MixerPanel::FaderLook : public desk::KnobLook
{
public:
    std::array<juce::Colour, Mixer::channels> channelColours{palette::deckA, palette::deckB};

    static float capHeight(int width) { return (float)width * capShare; }

    void drawLinearSlider(juce::Graphics& g, int x, int, int width, int, float position, float, float,
                          juce::Slider::SliderStyle, juce::Slider& slider) override
    {
        const auto deck = (int)slider.getProperties().getWithDefault("deck", 0);
        const auto height = capHeight(width);
        const juce::Rectangle<float> cap((float)x + (float)width * capInset, position - height * 0.5f,
                                         (float)width * (1.0f - 2.0f * capInset), height);
        deskdraw::paintFaderCap(g, cap, channelColours[(size_t)juce::jlimit(0, Mixer::channels - 1, deck)]);
    }

    int getSliderThumbRadius(juce::Slider& slider) override
    {
        return juce::roundToInt(capHeight(slider.getWidth()) * 0.5f);
    }

private:
    static constexpr float capShare = 34.0f / 92.0f, capInset = 8.0f / 92.0f; // the mockup's, of the tile's width
};

MixerPanel::MixerPanel(Mixer& desk)
    : mixer(desk), knobLook(std::make_unique<desk::KnobLook>()), faderLook(std::make_unique<FaderLook>())
{
    setLookAndFeel(knobLook.get());
    for (int d = 0; d < Mixer::channels; ++d)
    {
        auto strip = std::make_unique<Strip>();
        const auto deckName = juce::String::charToString((juce::juce_wchar)('A' + d));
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
            auto& label = strip->captions[c];
            styleCaption(label, controlName(control));
            label.setName(deckName + " " + controlName(control) + " caption");
            label.setJustificationType(juce::Justification::centredRight);
            addAndMakeVisible(label);
        }
        styleKey(strip->filterOn, deckName + " filter on", palette::selected);
        strip->filterOn.setToggleState(channel.filterOn.load() >= 0.5f, juce::dontSendNotification);
        strip->filterOn.setTooltip("The DJ filter of deck " + deckName + " on or off");
        strip->filterOn.onClick = [s = strip.get(), &channel] { channel.filterOn.store(s->filterOn.getToggleState() ? 1.0f : 0.0f); };
        addAndMakeVisible(strip->filterOn);

        styleKey(strip->load, deckName + " load", palette::panel);
        strip->load.setClickingTogglesState(false); // a press, not a switch: grey only while the finger is down
        strip->load.onStateChange = [s = strip.get()] {
            s->load.setColour(juce::TextButton::buttonColourId, s->load.isDown() ? palette::outline : palette::panel);
        };
        strip->load.setTooltip("Load the library's highlighted track into deck " + deckName);
        strip->load.onClick = [this, deck = d] {
            if (onLoad)
                onLoad(deck);
        };
        addChildComponent(strip->load);

        styleKey(strip->filterMode, deckName + " filter mode", palette::panel);
        strip->filterMode.setColour(juce::TextButton::textColourOnId, palette::text);
        strip->filterMode.setTooltip("High-pass (HP) or low-pass (LP)");
        auto& filter = mixer.filter(d);
        const auto showMode = [s = strip.get(), &filter] {
            s->filterMode.setButtonText(filter.mode.load() == 1 ? "HP" : "LP");
        };
        strip->filterMode.setClickingTogglesState(false);
        strip->filterMode.onClick = [showMode, &filter] {
            filter.mode.store(filter.mode.load() == 1 ? 0 : 1);
            showMode();
        };
        showMode();
        addAndMakeVisible(strip->filterMode);

        styleCaption(strip->letter, deckName);
        strip->letter.setColour(juce::Label::textColourId, palette::text);
        addAndMakeVisible(strip->letter);

        const auto colour = d == 0 ? palette::deckA : palette::deckB;
        strip->control(Control::volume).getProperties().set("deck", d);
        auto& width = strip->width;
        width.setName(deckName + " WIDTH");
        width.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        width.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        width.setRange(a3t::minWidthDegrees, a3t::maxWidthDegrees, 1.0);
        width.setValue(a3t::defaultWidthDegrees, juce::dontSendNotification);
        width.setColour(juce::Slider::rotarySliderFillColourId, colour);
        width.setTooltip("WIDTH of deck " + deckName + "'s selected stem (as EDIT's WIDTH; recorded while REC is armed)");
        width.onDragStart = [this, d] {
            strips[(size_t)d]->widthDragging = true;
            if (onWidth)
                onWidth(d, Drag::begin, strips[(size_t)d]->width.getValue());
        };
        width.onValueChange = [this, d] { widthMoved(d); };
        width.onDragEnd = [this, d] {
            strips[(size_t)d]->widthDragging = false;
            if (onWidth)
                onWidth(d, Drag::end, strips[(size_t)d]->width.getValue());
        };
        addChildComponent(width);
        styleCaption(strip->widthCaption, "WIDTH");
        strip->widthCaption.setJustificationType(juce::Justification::centred);
        addChildComponent(strip->widthCaption);

        strip->mode = std::make_unique<ModeSwitch>(colour);
        strip->mode->setName(deckName + " S|O");
        strip->mode->onClick = [this, d] {
            if (onMode)
                onMode(d, strips[(size_t)d]->mode->getToggleState() ? StripMode::stems : StripMode::original);
        };
        addChildComponent(*strip->mode);
        strips.push_back(std::move(strip));
    }
    startTimerHz(meterHz);
}

MixerPanel::~MixerPanel()
{
    for (auto& strip : strips)
        strip->control(Control::volume).setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

juce::Slider& MixerPanel::widthPot(int deck) { return strips[(size_t)deck]->width; }
juce::Button& MixerPanel::modeSwitch(int deck) { return *strips[(size_t)deck]->mode; }
juce::TextButton& MixerPanel::loadKey(int deck) { return strips[(size_t)deck]->load; }

void MixerPanel::showWidth(int deck, double width)
{
    auto& strip = *strips[(size_t)deck];
    if (!strip.widthDragging)
        strip.width.setValue(width, juce::dontSendNotification);
}

void MixerPanel::widthMoved(int deck)
{
    auto& strip = *strips[(size_t)deck];
    if (onWidth == nullptr)
        return;
    const auto value = strip.width.getValue();
    if (strip.widthDragging)
        return onWidth(deck, Drag::move, value);
    onWidth(deck, Drag::begin, value); // a value set without a drag (a click, a test): one whole gesture
    onWidth(deck, Drag::move, value);
    onWidth(deck, Drag::end, value);
}

void MixerPanel::showMode(int deck, bool loaded, bool stemsAvailable, StripMode mode)
{
    auto& key = *strips[(size_t)deck]->mode;
    key.setToggleState(mode == StripMode::original, juce::dontSendNotification);
    key.setEnabled(loaded && stemsAvailable);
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
juce::Button& MixerPanel::filterKey(int deck) { return strips[(size_t)deck]->filterOn; }
juce::Button& MixerPanel::filterModeKey(int deck) { return strips[(size_t)deck]->filterMode; }
const juce::Label* MixerPanel::caption(Control control, int deck) const
{
    return control == Control::volume ? nullptr : &strips[(size_t)deck]->captions[(size_t)control];
}

juce::Rectangle<int> MixerPanel::meterArea(int deck) const { return strips[(size_t)deck]->meter; }

void MixerPanel::showLevels(const Levels& levels)
{
    shown = levels;
    repaint();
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
        strip.width.setVisible(tiled);
        strip.widthCaption.setVisible(tiled);
        strip.mode->setVisible(tiled);
        strip.load.setVisible(tiled); // EDIT's columns have no LOAD: the library is not on that page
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
        // GAIN, HI, MID, LOW, FILTER one under the other, each with its caption at the left; then the
        // filter's two keys.
        auto knobArea = column.removeFromTop(juce::roundToInt((float)column.getHeight() * knobRowsShare));
        const auto row = knobArea.getHeight() / ((int)std::size(knobs) + 1);
        const auto captionWidth = juce::roundToInt((float)knobArea.getWidth() * captionWidthShare);
        const auto knobSide = std::min(row, knobArea.getWidth() - captionWidth);
        for (auto control : knobs)
        {
            auto line = knobArea.removeFromTop(row);
            strip->captions[(size_t)control].setBounds(line.removeFromLeft(captionWidth).reduced(gap / 2, 0));
            strip->control(control).setBounds(line.withSizeKeepingCentre(knobSide, knobSide));
        }
        auto keys = knobArea.removeFromTop(row).reduced(0, gap / 2);
        strip->filterOn.setBounds(keys.removeFromLeft(keys.getWidth() / 2).reduced(gap / 2, 0));
        strip->filterMode.setBounds(keys.reduced(gap / 2, 0));

        // VOLUME with its meter at the channel's right (the stem faders are in the lanes now).
        auto volume = column;
        strip->meter = volume.removeFromRight(std::max(2, juce::roundToInt((float)volume.getWidth() * meterWidthShare)));
        volume.removeFromRight(gap);
        strip->control(Control::volume).setBounds(volume);
    }
}

namespace
{
// The tiles' insides, after the mockup (a 92 wide volume tile): the gap round a tile's contents, of a
// tile's width; the caption's line and a pot's side, of the EQ tile's width; the volume's caption and its
// foot, of the tile's height; the meter's well, of the volume tile's width; a key's height, of its tile's width.
constexpr float tileInset = 8.0f / 92.0f, captionOfWidth = 0.22f, potOfWidth = 0.6f, volumeCaption = 34.0f / 600.0f,
                volumeFoot = 36.0f / 600.0f, wellOfWidth = 44.0f / 92.0f, keyOfWidth = 30.0f / 92.0f;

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
    // VOLUME: the caption at the top, the fader across the tile, the meter's well in the middle under the cap.
    const auto volumeHeight = (float)t.volume.getHeight();
    auto volume = t.volume;
    strip.letter.setBounds(volume.removeFromTop(juce::roundToInt(volumeHeight * volumeCaption)).reduced(0, 1));
    const auto foot = volume.removeFromBottom(juce::roundToInt(volumeHeight * volumeFoot));
    const auto loadHeight = std::min(foot.getHeight(), std::max(8, juce::roundToInt((float)t.volume.getWidth() * keyOfWidth)));
    strip.load.setBounds(foot.withSizeKeepingCentre(t.volume.getWidth() - 2 * juce::roundToInt((float)t.volume.getWidth() * tileInset),
                                                    loadHeight));
    strip.faderSlot = volume;
    strip.control(Control::volume).setBounds(volume);
    const auto wellWidth = juce::roundToInt((float)t.volume.getWidth() * wellOfWidth);
    const auto capHalf = juce::roundToInt(FaderLook::capHeight(t.volume.getWidth()) * 0.5f);
    strip.meter = volume.reduced(0, capHalf).withSizeKeepingCentre(wellWidth, volume.getHeight() - 2 * capHalf);

    // GAIN, HI, MID, LOW: a row each, the caption under the pot.
    const auto inset = std::max(1, juce::roundToInt((float)t.eq.getWidth() * tileInset));
    auto eq = t.eq.reduced(0, inset);
    const auto captionHeight = std::max(8, juce::roundToInt((float)t.eq.getWidth() * captionOfWidth));
    const Control column[] = {Control::gain, Control::eqHigh, Control::eqMid, Control::eqLow};
    const auto rowHeight = eq.getHeight() / (int)std::size(column);
    const auto side = std::max(4, std::min(rowHeight - captionHeight, juce::roundToInt((float)t.eq.getWidth() * potOfWidth)));
    for (const auto control : column)
        layPot(strip.control(control), strip.captions[(size_t)control], eq.removeFromTop(rowHeight), side, captionHeight);

    // WIDTH, the S|O switch, FILTER with FX and HP at the bottom.
    const auto outerInset = std::max(1, juce::roundToInt((float)t.width.getWidth() * tileInset));
    const auto outerSide = std::max(4, std::min(t.width.getHeight() - captionHeight - 2 * outerInset,
                                                juce::roundToInt((float)t.width.getWidth() * potOfWidth)));
    layPot(strip.width, strip.widthCaption, t.width.reduced(0, outerInset), outerSide, captionHeight);
    strip.mode->setBounds(t.modes.reduced(outerInset, 0));
    auto filter = t.filter.reduced(outerInset);
    const auto keyHeight = std::max(8, juce::roundToInt((float)t.filter.getWidth() * keyOfWidth));
    strip.filterMode.setBounds(filter.removeFromBottom(keyHeight));
    filter.removeFromBottom(outerInset);
    strip.filterOn.setBounds(filter.removeFromBottom(keyHeight));
    filter.removeFromBottom(outerInset);
    const auto filterSide = std::max(4, std::min(filter.getHeight() - captionHeight, outerSide));
    layPot(strip.control(Control::filter), strip.captions[(size_t)Control::filter],
           filter.withHeight(std::min(filter.getHeight(), filterSide + captionHeight)), filterSide, captionHeight);
}

// The tiles in the panel's colour (the frame shows between them); in the volume tile the meter, then the
// slot and its ticks; the cap is the slider's.
void MixerPanel::paintTiles(juce::Graphics& g) const
{
    for (size_t d = 0; d < strips.size(); ++d)
    {
        if (!tiles[d])
            continue;
        const auto& t = *tiles[d];
        g.setColour(palette::panel);
        for (const auto& tile : {t.volume, t.eq, t.width, t.modes, t.filter})
            g.fillRect(tile);
        const auto& strip = *strips[d];
        const auto level = shown.channels[d].post;
        deskdraw::paintBar(g, strip.meter.toFloat(), meterSegments, deskdraw::segmentsLit(level, meterSegments), 0);
        deskdraw::paintFaderSlot(g, strip.faderSlot.toFloat());
    }
}

