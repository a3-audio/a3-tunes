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
constexpr float bendKeyRows = 2.5f;         // 2 %, 4 %, 8 %
constexpr float jumpKeyRows = 1.5f;         // 1 to 32
constexpr int timeGroup = 1, bendGroup = 2, jumpGroup = 3;
} // namespace

DecksChapter::DecksChapter(float share) : captionShare(share)
{
    heading.setColour(juce::Label::textColourId, palette::text);
    heading.setFont(juce::FontOptions().withStyle("Bold"));
    for (auto* dim : {&lockCaption, &timeCaption, &warningCaption, &blinkCaption, &warningNote, &blinkNote, &bendCaption,
                      &jumpCaption})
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
    for (size_t size = 0; size < bends.size(); ++size)
    {
        const auto percent = pitchbend::percents[size];
        auto& key = bends[size];
        key.setButtonText(juce::String(percent) + " %");
        key.setRadioGroupId(bendGroup);
        key.setTooltip("How much slower or faster a deck plays while a bend key is held");
        key.onClick = [this, percent] {
            if (onBendPercent)
                onBendPercent(percent);
        };
        addAndMakeVisible(key);
    }
    for (size_t size = 0; size < jumps.size(); ++size)
    {
        const auto beats = beatjump::sizes[size];
        auto& key = jumps[size];
        key.setButtonText(juce::String(beats));
        key.setRadioGroupId(jumpGroup);
        key.setTooltip("How many beats BEAT JUMP goes, on both decks; a tap on the size under the hot cue pads steps it too");
        key.onClick = [this, beats] {
            if (onJumpBeats)
                onJumpBeats(beats);
        };
        addAndMakeVisible(key);
    }
    for (auto* child : std::initializer_list<juce::Component*>{&heading, &lockCaption, &loadLock, &timeCaption, &remain, &elapsed,
                                                               &warningCaption, &warning, &warningNote, &blinkCaption, &blink,
                                                               &blinkNote, &bendCaption, &jumpCaption})
        addAndMakeVisible(child);
    show({});
}

void DecksChapter::show(const Shown& now)
{
    shown = now;
    loadLock.setToggleState(now.loadLock, juce::dontSendNotification);
    (now.timeMode == decktime::Mode::elapsed ? elapsed : remain).setToggleState(true, juce::dontSendNotification);
    for (size_t size = 0; size < bends.size(); ++size)
        if (pitchbend::percents[size] == now.bendPercent)
            bends[size].setToggleState(true, juce::dontSendNotification); // the group's others go out
    for (size_t size = 0; size < jumps.size(); ++size)
        if (beatjump::sizes[size] == now.jumpBeats)
            jumps[size].setToggleState(true, juce::dontSendNotification);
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
    const auto keyRow = [&](juce::Label& caption, auto& keysOfRow, float widthRows) {
        auto line = rowAfter(caption);
        for (auto& key : keysOfRow)
        {
            key.setBounds(line.removeFromLeft(juce::roundToInt((float)row * widthRows)));
            line.removeFromLeft(row / 4);
        }
    };
    keyRow(bendCaption, bends, bendKeyRows);
    keyRow(jumpCaption, jumps, jumpKeyRows);
}
