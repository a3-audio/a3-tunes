// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DecksChapter.h"

#include "Palette.h"

#include <algorithm>

namespace
{
constexpr float fieldInsetPerRow = 0.0625f; // as the other pages' fields
constexpr float fieldRows = 2.5f;           // a number field's width, in rows
constexpr float keyRows = 4.0f;             // REMAIN's and ELAPSED's
constexpr int timeGroup = 1;
} // namespace

DecksChapter::DecksChapter(float share) : captionShare(share)
{
    heading.setColour(juce::Label::textColourId, palette::text);
    heading.setFont(juce::FontOptions().withStyle("Bold"));
    for (auto* dim : {&lockCaption, &timeCaption, &warningCaption, &blinkCaption, &warningNote, &blinkNote})
        dim->setColour(juce::Label::textColourId, palette::textDim);
    loadLock.setColour(juce::ToggleButton::textColourId, palette::text);
    loadLock.setTooltip("Off: a load replaces the track of a playing deck too. The Auto-DJ is not held back by it");
    loadLock.onClick = [this] {
        if (onLoadLock)
            onLoadLock(loadLock.getToggleState());
    };
    for (auto* key : {&remain, &elapsed})
    {
        key->setRadioGroupId(timeGroup);
        key->setTooltip("The time a deck shows large; a tap on it swaps the two");
    }
    remain.onClick = [this] {
        if (onTimeMode)
            onTimeMode(decktime::Mode::remain);
    };
    elapsed.onClick = [this] {
        if (onTimeMode)
            onTimeMode(decktime::Mode::elapsed);
    };
    for (auto* field : {&warning, &blink})
    {
        field->setInputRestrictions(3, "0123456789");
        field->setSelectAllWhenFocused(true);
        field->onReturnKey = [this, field] { commit(*field); };
        field->onFocusLost = [this, field] { commit(*field); };
    }
    for (auto* child : std::initializer_list<juce::Component*>{&heading, &lockCaption, &loadLock, &timeCaption, &remain, &elapsed,
                                                               &warningCaption, &warning, &warningNote, &blinkCaption, &blink,
                                                               &blinkNote})
        addAndMakeVisible(child);
    show({});
}

void DecksChapter::show(const Shown& now)
{
    shown = now;
    loadLock.setToggleState(now.loadLock, juce::dontSendNotification);
    (now.timeMode == decktime::Mode::elapsed ? elapsed : remain).setToggleState(true, juce::dontSendNotification);
    showLimits();
}

void DecksChapter::showLimits()
{
    if (!warning.hasKeyboardFocus(false))
        warning.setText(juce::String(shown.limits.warningSeconds), juce::dontSendNotification);
    if (!blink.hasKeyboardFocus(false))
        blink.setText(juce::String(shown.limits.blinkSeconds), juce::dontSendNotification);
}

void DecksChapter::enterSeconds(juce::TextEditor& field, const juce::String& text)
{
    field.setText(text, juce::dontSendNotification);
    commit(field);
}

void DecksChapter::commit(juce::TextEditor& field)
{
    auto limits = shown.limits;
    auto& seconds = &field == &warning ? limits.warningSeconds : limits.blinkSeconds;
    if (field.getText().isNotEmpty())
        seconds = std::min(field.getText().getIntValue(), decktime::mostWarningSeconds);
    field.setText(juce::String(seconds), juce::dontSendNotification);
    if (limits != shown.limits && onLimits)
        onLimits(limits);
}

void DecksChapter::resized()
{
    auto area = getLocalBounds();
    const auto row = area.getHeight() / rows;
    const auto inset = (int)((float)row * fieldInsetPerRow);
    const auto rowAfter = [&](juce::Label& caption) {
        auto line = area.removeFromTop(row);
        caption.setBounds(line.removeFromLeft(juce::roundToInt((float)line.getWidth() * captionShare)));
        return line;
    };
    heading.setBounds(area.removeFromTop(row));
    loadLock.setBounds(rowAfter(lockCaption));
    auto keys = rowAfter(timeCaption);
    remain.setBounds(keys.removeFromLeft(juce::roundToInt((float)row * keyRows)));
    keys.removeFromLeft(row / 4);
    elapsed.setBounds(keys.removeFromLeft(juce::roundToInt((float)row * keyRows)));
    const auto secondsRow = [&](juce::Label& caption, juce::TextEditor& field, juce::Label& note) {
        auto line = rowAfter(caption);
        field.setBounds(line.removeFromLeft(juce::roundToInt((float)row * fieldRows)).reduced(0, inset));
        note.setBounds(line);
    };
    secondsRow(warningCaption, warning, warningNote);
    secondsRow(blinkCaption, blink, blinkNote);
}
