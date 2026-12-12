// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "StemLanes.h"

#include "DeskLook.h"
#include "Palette.h"

#include <a3t/Events.h>

#include <algorithm>

namespace
{
// Shares of a lane's row (no pixel sizes).
constexpr float stackedAspect = 0.9f; // a row at least this tall for its width stacks the pot over the keys
constexpr float insetShare = 0.06f;   // around the parts, of the row's smaller side
constexpr float keyHeightShare = 0.8f; // a side-by-side key's height, of the row's
} // namespace

namespace stemlanes
{
RowParts partsOf(juce::Rectangle<int> row)
{
    RowParts parts;
    const auto inset = std::max(1, juce::roundToInt((float)std::min(row.getWidth(), row.getHeight()) * insetShare));
    auto area = row.reduced(inset);
    parts.stacked = (float)row.getHeight() >= (float)row.getWidth() * stackedAspect;
    if (parts.stacked)
    {
        auto top = area.removeFromTop(area.getHeight() / 2);
        const auto half = top.getWidth() / 2;
        const auto side = std::min(half, top.getHeight());
        parts.pot = top.removeFromLeft(half).withSizeKeepingCentre(side, side);
        parts.width = top.withSizeKeepingCentre(side, side);
        area.removeFromTop(inset);
        const auto keyHeight = std::min(area.getHeight(), area.getWidth() / 2);
        auto keys = area.withSizeKeepingCentre(area.getWidth(), keyHeight);
        parts.mute = keys.removeFromLeft(keys.getWidth() / 2).withTrimmedRight(inset / 2 + 1);
        parts.solo = keys.withTrimmedLeft(inset / 2 + 1);
        return parts;
    }
    const auto quarter = area.getWidth() / 4;
    auto potArea = area.removeFromLeft(quarter);
    const auto side = std::min(quarter, area.getHeight());
    parts.pot = potArea.withSizeKeepingCentre(side, side);
    parts.width = area.removeFromLeft(quarter).withSizeKeepingCentre(side, side);
    const auto keyHeight = std::max(1, juce::roundToInt((float)area.getHeight() * keyHeightShare));
    parts.mute = area.removeFromLeft(quarter).withSizeKeepingCentre(quarter - inset, keyHeight);
    parts.solo = area.withSizeKeepingCentre(area.getWidth() - inset, keyHeight);
    return parts;
}

std::vector<juce::Rectangle<int>> rowsFor(juce::Rectangle<int> area, const std::vector<juce::Rectangle<int>>& lanes,
                                          int stems)
{
    if (!lanes.empty() && (int)lanes.size() <= stems)
        return lanes;
    std::vector<juce::Rectangle<int>> rows;
    for (int s = 0; s < stems; ++s)
    {
        const auto top = area.getY() + area.getHeight() * s / stems;
        const auto bottom = area.getY() + area.getHeight() * (s + 1) / stems;
        rows.push_back({area.getX(), top, area.getWidth(), bottom - top});
    }
    return rows;
}
} // namespace stemlanes

struct StemLanes::Row
{
    juce::Slider pot, width;
    bool widthDragging = false;
    juce::TextButton mute{"M"}, solo{"S"};
};

namespace
{
void styleKey(juce::TextButton& key, const juce::String& name, const juce::String& tip, juce::Colour on)
{
    key.setName(name);
    key.setTooltip(tip);
    key.setClickingTogglesState(true);
    key.setWantsKeyboardFocus(false);
    // Connected edges leave the narrow key's letter the room the rounded ends would take.
    key.setConnectedEdges(juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    key.setColour(juce::TextButton::buttonColourId, palette::panel);
    key.setColour(juce::TextButton::buttonOnColourId, on);
    key.setColour(juce::TextButton::textColourOffId, palette::textDim);
    key.setColour(juce::TextButton::textColourOnId, palette::background);
}
} // namespace

StemLanes::StemLanes(Mixer& desk, int deckIndex)
    : mixer(desk), deck(deckIndex), knobLook(std::make_unique<desk::KnobLook>())
{
    const auto deckName = juce::String::charToString((juce::juce_wchar)('A' + deck));
    for (int s = 0; s < Mixer::stems; ++s)
    {
        auto& row = rows[(size_t)s];
        row = std::make_unique<Row>();
        const auto stemName = deckName + " stem " + juce::String(s + 1);
        row->pot.setLookAndFeel(knobLook.get());
        row->pot.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        desk::bindToDesk(row->pot, mixer.stemFader(deck, s), stemName);
        row->pot.setDoubleClickReturnValue(true, 1.0); // unity, as the desk's stem faders returned
        row->pot.setColour(juce::Slider::rotarySliderFillColourId, palette::stem(s));
        row->pot.setTooltip("Gain of stem " + juce::String(s + 1) + " of deck " + deckName + " (double click: unity)");
        row->pot.getProperties().set(desk::centreText, "G");
        addAndMakeVisible(row->pot);

        auto& width = row->width;
        width.setLookAndFeel(knobLook.get());
        width.setName(stemName + " width");
        width.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        width.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        width.setRange(a3t::minWidthDegrees, a3t::maxWidthDegrees, 1.0);
        width.setValue(a3t::defaultWidthDegrees, juce::dontSendNotification);
        width.setDoubleClickReturnValue(true, a3t::defaultWidthDegrees);
        width.setColour(juce::Slider::rotarySliderFillColourId, palette::stem(s));
        width.setColour(juce::Slider::rotarySliderOutlineColourId, palette::outline);
        width.setColour(juce::Slider::thumbColourId, palette::text);
        width.setTooltip("Width of stem " + juce::String(s + 1) + " of deck " + deckName
                         + " (as EDIT's WIDTH; recorded while REC is armed; double click: default)");
        width.getProperties().set(desk::centreText, "W");
        width.onDragStart = [this, s] {
            rows[(size_t)s]->widthDragging = true;
            if (onWidth)
                onWidth(s, Drag::begin, rows[(size_t)s]->width.getValue());
        };
        width.onValueChange = [this, s] { widthMoved(s); };
        width.onDragEnd = [this, s] {
            rows[(size_t)s]->widthDragging = false;
            if (onWidth)
                onWidth(s, Drag::end, rows[(size_t)s]->width.getValue());
        };
        addAndMakeVisible(width);

        styleKey(row->mute, stemName + " mute", "Mute stem " + juce::String(s + 1) + " of deck " + deckName, palette::rec);
        auto* muted = &mixer.stemMute(deck, s);
        row->mute.onClick = [key = &row->mute, muted] { muted->store(key->getToggleState()); };
        addAndMakeVisible(row->mute);

        styleKey(row->solo, stemName + " solo",
                 "Solo stem " + juce::String(s + 1) + " of deck " + deckName
                     + ": while a stem of a deck is soloed, its other stems are silent (a muted stem stays muted)",
                 palette::section);
        auto* soloed = &mixer.stemSolo(deck, s);
        row->solo.onClick = [key = &row->solo, soloed] { soloed->store(key->getToggleState()); };
        addAndMakeVisible(row->solo);
    }
    refresh();
}

StemLanes::~StemLanes()
{
    for (auto& row : rows)
    {
        row->pot.setLookAndFeel(nullptr);
        row->width.setLookAndFeel(nullptr);
    }
}

juce::Slider& StemLanes::pot(int stem) { return rows[(size_t)stem]->pot; }
juce::Slider& StemLanes::widthPot(int stem) { return rows[(size_t)stem]->width; }
juce::Button& StemLanes::muteKey(int stem) { return rows[(size_t)stem]->mute; }
juce::Button& StemLanes::soloKey(int stem) { return rows[(size_t)stem]->solo; }

void StemLanes::setLaneRows(std::vector<juce::Rectangle<int>> lanes)
{
    if (lanes == laneRows)
        return;
    laneRows = std::move(lanes);
    resized();
}

void StemLanes::showWidth(int stem, double degrees)
{
    auto& row = *rows[(size_t)stem];
    if (!row.widthDragging)
        row.width.setValue(degrees, juce::dontSendNotification);
}

void StemLanes::widthMoved(int stem)
{
    auto& row = *rows[(size_t)stem];
    if (onWidth == nullptr)
        return;
    const auto value = row.width.getValue();
    if (row.widthDragging)
        return onWidth(stem, Drag::move, value);
    onWidth(stem, Drag::begin, value); // a value set without a drag (a click, a test): one whole gesture
    onWidth(stem, Drag::move, value);
    onWidth(stem, Drag::end, value);
}

void StemLanes::refresh()
{
    for (int s = 0; s < Mixer::stems; ++s)
    {
        auto& row = *rows[(size_t)s];
        row.mute.setToggleState(mixer.stemMute(deck, s).load(), juce::dontSendNotification);
        row.solo.setToggleState(mixer.stemSolo(deck, s).load(), juce::dontSendNotification);
        const auto value = (double)mixer.stemFader(deck, s).load();
        if (row.pot.getValue() != value && !row.pot.isMouseButtonDown())
            row.pot.setValue(value, juce::dontSendNotification);
    }
}

void StemLanes::paint(juce::Graphics& g)
{
    g.fillAll(palette::panel);
    g.setColour(palette::outline);
    for (const auto& row : stemlanes::rowsFor(getLocalBounds(), laneRows, Mixer::stems))
        g.drawHorizontalLine(row.getBottom() - 1, 0.0f, (float)getWidth());
}

void StemLanes::resized()
{
    const auto all = stemlanes::rowsFor(getLocalBounds(), laneRows, Mixer::stems);
    for (int s = 0; s < Mixer::stems; ++s)
    {
        auto& row = *rows[(size_t)s];
        const bool shown = s < (int)all.size();
        for (auto* part : std::initializer_list<juce::Component*>{&row.pot, &row.width, &row.mute, &row.solo})
            part->setVisible(shown);
        if (!shown)
            continue;
        const auto parts = stemlanes::partsOf(all[(size_t)s]);
        row.pot.setBounds(parts.pot);
        row.width.setBounds(parts.width);
        row.mute.setBounds(parts.mute);
        row.solo.setBounds(parts.solo);
    }
}
