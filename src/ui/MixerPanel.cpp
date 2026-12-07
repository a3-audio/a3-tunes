// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "MixerPanel.h"

#include "Palette.h"

#include <cmath>
#include <iterator>

namespace
{
// Shares of what they hang on (no pixel sizes).
constexpr float channelWidthShare = 0.4f; // of the panel's width, each channel; MAIN gets the rest
constexpr float gapShare = 0.02f;         // of the panel's width
constexpr float labelShare = 0.05f;       // of the panel's height: the deck letter, the captions
constexpr float knobRowsShare = 0.5f;     // of a channel's height: GAIN, HI, MID, LOW, FILTER and its keys
constexpr float keyShare = 0.06f;         // of a channel's height: the mutes
constexpr float captionWidthShare = 0.4f; // of a knob's row: its caption, left of the knob
constexpr float meterWidthShare = 0.18f;  // of a fader's column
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

// A slider bound to a desk value: it shows the value at start, writes every change, and a double
// click brings back the value it started with.
void bindToDesk(juce::Slider& slider, std::atomic<float>& value, const juce::String& name)
{
    slider.setName(name);
    slider.setRange(0.0, 1.0);
    slider.setValue(value.load(), juce::dontSendNotification);
    slider.setDoubleClickReturnValue(true, value.load());
    slider.setTextBoxStyle(juce::Slider::NoTextBox, true, 0, 0);
    slider.setColour(juce::Slider::rotarySliderFillColourId, palette::selected);
    slider.setColour(juce::Slider::rotarySliderOutlineColourId, palette::outline);
    slider.setColour(juce::Slider::trackColourId, palette::outline);
    slider.setColour(juce::Slider::thumbColourId, palette::text);
    slider.setColour(juce::Slider::backgroundColourId, palette::background);
    slider.setTooltip(name);
    slider.onValueChange = [&slider, &value] { value.store((float)slider.getValue()); };
}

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

// JUCE's own knob insets ten pixels all round and its arc is at most eight pixels thick: in the dual
// view a knob has 25 to 40 pixels and that left a dot. The same drawing with its inset and its arc a
// share of the knob's side.
class MixerPanel::KnobLook : public juce::LookAndFeel_V4
{
public:
    void drawRotarySlider(juce::Graphics& g, int x, int y, int width, int height, float position, float startAngle,
                          float endAngle, juce::Slider& slider) override
    {
        const auto bounds = juce::Rectangle<int>(x, y, width, height).toFloat();
        const auto side = std::min(bounds.getWidth(), bounds.getHeight());
        const auto radius = side * (0.5f - insetShare);
        const auto thickness = side * arcShare;
        const auto arcRadius = radius - thickness * 0.5f;
        const auto centre = bounds.getCentre();
        const auto angle = startAngle + position * (endAngle - startAngle);

        juce::Path track;
        track.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, endAngle, true);
        g.setColour(slider.findColour(juce::Slider::rotarySliderOutlineColourId));
        g.strokePath(track, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        if (slider.isEnabled())
        {
            juce::Path value;
            value.addCentredArc(centre.x, centre.y, arcRadius, arcRadius, 0.0f, startAngle, angle, true);
            g.setColour(slider.findColour(juce::Slider::rotarySliderFillColourId));
            g.strokePath(value, juce::PathStrokeType(thickness, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        }
        const auto thumb = thickness * 2.0f;
        const juce::Point<float> thumbAt(centre.x + arcRadius * std::cos(angle - juce::MathConstants<float>::halfPi),
                                         centre.y + arcRadius * std::sin(angle - juce::MathConstants<float>::halfPi));
        g.setColour(slider.findColour(juce::Slider::thumbColourId));
        g.fillEllipse(juce::Rectangle<float>(thumb, thumb).withCentre(thumbAt));
    }

private:
    static constexpr float insetShare = 0.06f, arcShare = 0.13f; // of the knob's side
};

struct MixerPanel::Strip
{
    std::array<juce::Slider, 6> controls; // by Control
    std::array<juce::Label, 5> captions;  // the knobs' (all but VOLUME), by Control
    std::array<juce::Slider, Mixer::stems> stems;
    std::array<juce::TextButton, Mixer::stems> mutes;
    juce::TextButton filterOn{"FX"}, filterMode{"HP"};
    juce::Label letter;
    juce::Rectangle<int> meter;

    juce::Slider& control(Control c) { return controls[(size_t)c]; }
};

MixerPanel::MixerPanel(Mixer& desk) : mixer(desk), knobLook(std::make_unique<KnobLook>())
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
            bindToDesk(slider, *values[c], deckName + " " + controlName(control));
            addAndMakeVisible(slider);
            if (control == Control::volume)
                continue;
            auto& label = strip->captions[c];
            styleCaption(label, controlName(control));
            label.setName(deckName + " " + controlName(control) + " caption");
            label.setJustificationType(juce::Justification::centredRight);
            addAndMakeVisible(label);
        }
        for (int s = 0; s < Mixer::stems; ++s)
        {
            auto& fader = strip->stems[(size_t)s];
            fader.setSliderStyle(juce::Slider::LinearVertical);
            bindToDesk(fader, mixer.stemFader(d, s), deckName + " stem " + juce::String(s + 1));
            fader.setColour(juce::Slider::thumbColourId, palette::stem(s));
            addAndMakeVisible(fader);

            auto& mute = strip->mutes[(size_t)s];
            styleKey(mute, deckName + " mute " + juce::String(s + 1), palette::rec);
            mute.setButtonText("M");
            // Connected edges leave the narrow key's text the room the rounded ends would take.
            mute.setConnectedEdges(juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
            mute.setToggleState(mixer.stemMute(d, s).load(), juce::dontSendNotification);
            mute.setTooltip("Mute stem " + juce::String(s + 1) + " of deck " + deckName);
            auto* flag = &mixer.stemMute(d, s);
            mute.onClick = [&mute, flag] { flag->store(mute.getToggleState()); };
            addAndMakeVisible(mute);
        }
        styleKey(strip->filterOn, deckName + " filter on", palette::selected);
        strip->filterOn.setToggleState(channel.filterOn.load() >= 0.5f, juce::dontSendNotification);
        strip->filterOn.setTooltip("The DJ filter of deck " + deckName + " on or off");
        strip->filterOn.onClick = [s = strip.get(), &channel] { channel.filterOn.store(s->filterOn.getToggleState() ? 1.0f : 0.0f); };
        addAndMakeVisible(strip->filterOn);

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
        strips.push_back(std::move(strip));
    }
    mainFader.setSliderStyle(juce::Slider::LinearVertical);
    bindToDesk(mainFader, mixer.main, "MAIN");
    boothKnob.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    bindToDesk(boothKnob, mixer.booth, "BOOTH");
    styleCaption(mainLabel, "MAIN");
    styleCaption(boothLabel, "BOOTH");
    for (auto* c : std::initializer_list<juce::Component*>{&mainFader, &boothKnob, &mainLabel, &boothLabel})
        addAndMakeVisible(c);
    startTimerHz(meterHz);
}

MixerPanel::~MixerPanel()
{
    setLookAndFeel(nullptr);
}

juce::Slider& MixerPanel::slider(Control control, int deck) { return strips[(size_t)deck]->control(control); }
juce::Slider& MixerPanel::stemSlider(int deck, int stem) { return strips[(size_t)deck]->stems[(size_t)stem]; }
juce::Slider& MixerPanel::masterSlider(bool booth) { return booth ? boothKnob : mainFader; }
juce::Button& MixerPanel::muteKey(int deck, int stem) { return strips[(size_t)deck]->mutes[(size_t)stem]; }
juce::Button& MixerPanel::filterKey(int deck) { return strips[(size_t)deck]->filterOn; }
juce::Button& MixerPanel::filterModeKey(int deck) { return strips[(size_t)deck]->filterMode; }
const juce::Label* MixerPanel::caption(Control control, int deck) const
{
    return control == Control::volume ? nullptr : &strips[(size_t)deck]->captions[(size_t)control];
}

float MixerPanel::meterShare(float peak)
{
    if (!(peak > 0.0f))
        return 0.0f;
    const auto db = juce::Decibels::gainToDecibels(peak, meterFloorDb);
    return juce::jlimit(0.0f, 1.0f, 1.0f - db / meterFloorDb);
}

juce::Rectangle<int> MixerPanel::meterArea(int deck) const { return strips[(size_t)deck]->meter; }
juce::Rectangle<int> MixerPanel::mainMeterArea() const { return mainMeter; }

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
    next.main = std::max(mixer.takeMainLevel(), shown.main * fallPerTick);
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
        g.fillRect(bar.withTop(bar.getBottom() - bar.getHeight() * meterShare(peak)));
    };
    fill(pre, level.pre, palette::textDim);
    fill(post, level.post, level.post >= 1.0f ? palette::rec : palette::selected);
}

void MixerPanel::paint(juce::Graphics& g)
{
    g.fillAll(palette::panel);
    for (int d = 0; d < Mixer::channels; ++d)
        paintMeter(g, strips[(size_t)d]->meter, shown.channels[(size_t)d]);
    paintMeter(g, mainMeter, {shown.main, shown.main});
}

void MixerPanel::resized()
{
    auto area = getLocalBounds();
    const auto gap = std::max(1, juce::roundToInt((float)getWidth() * gapShare));
    const auto labelHeight = juce::roundToInt((float)getHeight() * labelShare);
    const auto channelWidth = juce::roundToInt((float)getWidth() * channelWidthShare);
    int knobSide = 0;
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
        knobSide = std::min(row, knobArea.getWidth() - captionWidth);
        for (auto control : knobs)
        {
            auto line = knobArea.removeFromTop(row);
            strip->captions[(size_t)control].setBounds(line.removeFromLeft(captionWidth).reduced(gap / 2, 0));
            strip->control(control).setBounds(line.withSizeKeepingCentre(knobSide, knobSide));
        }
        auto keys = knobArea.removeFromTop(row).reduced(0, gap / 2);
        strip->filterOn.setBounds(keys.removeFromLeft(keys.getWidth() / 2).reduced(gap / 2, 0));
        strip->filterMode.setBounds(keys.reduced(gap / 2, 0));

        // The mutes under the faders; the four stem faders, then VOLUME with its meter.
        auto mutes = column.removeFromBottom(juce::roundToInt((float)getHeight() * keyShare));
        column.removeFromBottom(gap);
        const auto faderWidth = column.getWidth() / (Mixer::stems + 2);
        for (int s = 0; s < Mixer::stems; ++s)
        {
            strip->stems[(size_t)s].setBounds(column.removeFromLeft(faderWidth));
            strip->mutes[(size_t)s].setBounds(mutes.removeFromLeft(faderWidth));
        }
        column.removeFromLeft(gap);
        auto volume = column;
        strip->meter = volume.removeFromRight(std::max(2, juce::roundToInt((float)volume.getWidth() * meterWidthShare * 2.0f)));
        volume.removeFromRight(gap);
        strip->control(Control::volume).setBounds(volume);
    }
    // MAIN: its fader and meter; BOOTH under it, a knob of the channels' size.
    auto master = area.reduced(gap);
    mainLabel.setBounds(master.removeFromTop(labelHeight));
    const auto boothSide = std::min(master.getWidth(), knobSide);
    auto boothArea = master.removeFromBottom(boothSide + labelHeight);
    master.removeFromBottom(gap);
    boothLabel.setBounds(boothArea.removeFromBottom(labelHeight));
    boothKnob.setBounds(boothArea.withSizeKeepingCentre(boothSide, boothSide));
    mainMeter = master.removeFromRight(std::max(2, juce::roundToInt((float)master.getWidth() * meterWidthShare * 2.0f)));
    master.removeFromRight(gap);
    mainFader.setBounds(master);
}
