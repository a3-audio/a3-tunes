// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventTile.h"

#include "Palette.h"

namespace
{
// The body's five key rows: + NEW GOOD DELETE; DUPLICATE INVERTED; MOVE by a bar; MOVE by a beat; UNDO REDO.
constexpr int keyRows = 5;
constexpr float stemMarkShare = 0.16f;  // of the head's height
constexpr float stemMarkHeight = 0.8f;  // of the head's height
constexpr float titleFontShare = 0.5f;  // of the head's height (paintTile's name)

// Two keys side by side in `row`, a key gap between them.
void layPair(juce::Rectangle<int> row, int gap, juce::Component& left, juce::Component& right)
{
    const auto width = (row.getWidth() - gap) / 2;
    left.setBounds(row.removeFromLeft(width));
    right.setBounds(row.withTrimmedLeft(gap));
}

// Three keys side by side in `row`, a key gap between them.
void layTriple(juce::Rectangle<int> row, int gap, juce::Component& left, juce::Component& middle, juce::Component& right)
{
    const auto width = (row.getWidth() - 2 * gap) / 3;
    left.setBounds(row.removeFromLeft(width));
    row.removeFromLeft(gap);
    middle.setBounds(row.removeFromLeft(width));
    right.setBounds(row.withTrimmedLeft(gap));
}
} // namespace

const juce::String EventTile::nothingSelected = "No event selected";

juce::String EventTile::kindWord(a3t::EventType type)
{
    switch (type)
    {
    case a3t::EventType::shot: return "Shot";
    case a3t::EventType::setpos: return "Position";
    case a3t::EventType::resetpos: return "Position reset";
    case a3t::EventType::setwidth: return "Width";
    case a3t::EventType::resetwidth: return "Width reset";
    case a3t::EventType::unknown: break;
    }
    return "Event";
}

EventTile::EventTile()
{
    const std::array<juce::String, 4> moveWords{juce::String::fromUTF8("\xe2\x97\x80 BAR"), juce::String::fromUTF8("BAR \xe2\x96\xb6"),
                                                juce::String::fromUTF8("\xe2\x97\x80 BEAT"), juce::String::fromUTF8("BEAT \xe2\x96\xb6")};
    const std::array<const char*, 4> moveTips{"Move the selected event one bar earlier", "Move the selected event one bar later",
                                              "Move the selected event one beat earlier", "Move the selected event one beat later"};
    for (size_t i = 0; i < moveButtons.size(); ++i)
    {
        moveButtons[i].setButtonText(moveWords[i]);
        moveButtons[i].setTooltip(moveTips[i]);
        moveButtons[i].onClick = [this, i] {
            if (onMove)
                onMove((Move)i);
        };
    }
    newButton.setTooltip("Add a shot at the playhead, on the selected stem");
    duplicateButton.setTooltip("A copy of the selected event, starting where it ends");
    invertedButton.setTooltip("A copy of the selected shot where it ends that runs it back to where it began");
    goodButton.setTooltip("Thumbs-up: mark the selected event as good, or take the mark off (T). Unrated is not bad");
    deleteButton.setTooltip("Delete the selected event (SHIFT and a tap on an event block does too)");
    undoButton.setTooltip("Undo the last edit (Ctrl+Z)");
    redoButton.setTooltip("Redo the edit undone last (Ctrl+Shift+Z)");
    const auto call = [](std::function<void()>& handler) {
        return [&handler] {
            if (handler)
                handler();
        };
    };
    newButton.onClick = call(onNew);
    duplicateButton.onClick = call(onDuplicate);
    invertedButton.onClick = call(onDuplicateInverted);
    deleteButton.onClick = call(onDelete);
    goodButton.onClick = call(onGood);
    undoButton.onClick = call(onUndo);
    redoButton.onClick = call(onRedo);
    for (auto* key : allKeys())
    {
        key->setWantsKeyboardFocus(false);
        key->setColour(juce::TextButton::buttonColourId, palette::key);
        key->setColour(juce::TextButton::textColourOffId, palette::text);
        key->setColour(juce::TextButton::textColourOnId, palette::background);
        key->setLookAndFeel(&keyLook);
        addAndMakeVisible(key);
    }
    newButton.setToggleState(true, juce::dontSendNotification); // always lit: the tile's call to act
    deleteButton.setColour(juce::TextButton::textColourOffId, palette::deleteInk);
    show({});
}

EventTile::~EventTile()
{
    for (auto* key : allKeys())
        key->setLookAndFeel(nullptr);
}

std::vector<juce::TextButton*> EventTile::allKeys()
{
    std::vector<juce::TextButton*> out{&newButton, &duplicateButton, &invertedButton, &deleteButton, &goodButton};
    for (auto& key : moveButtons)
        out.push_back(&key);
    out.insert(out.end(), {&undoButton, &redoButton});
    return out;
}

juce::TextButton& EventTile::moveKey(Move move)
{
    return moveButtons[(size_t)move];
}

juce::String EventTile::statusText() const
{
    return last.status.isNotEmpty() ? last.status : nothingSelected;
}

void EventTile::setKeys(const editpage::Keys& newKeys)
{
    keys = newKeys;
    resized();
    repaint();
}

void EventTile::show(const Shown& shown)
{
    last = shown;
    newButton.setColour(juce::TextButton::buttonOnColourId, shown.accent);
    newButton.setEnabled(shown.canAdd);
    duplicateButton.setEnabled(shown.canEdit);
    invertedButton.setEnabled(shown.canEdit && shown.canInvert);
    deleteButton.setEnabled(shown.canEdit);
    goodButton.setEnabled(shown.canEdit);
    goodButton.setToggleState(shown.good, juce::dontSendNotification);
    goodButton.setColour(juce::TextButton::buttonOnColourId, palette::good);
    for (auto& key : moveButtons)
        key.setEnabled(shown.canEdit);
    undoButton.setEnabled(shown.canUndo);
    redoButton.setEnabled(shown.canRedo);
    repaint();
}

// The head: the number's badge, then the selected event's stem mark and title where the other tiles carry their name.
void EventTile::paint(juce::Graphics& g)
{
    editpage::paintTile(g, getLocalBounds(), keys, "1", {});
    g.setColour(last.stem.value_or(palette::outline));
    g.fillRect(stemMark);
    const auto title = statusLine.withTrimmedLeft(stemMark.getWidth() + keys.gap);
    g.setColour(last.status.isNotEmpty() ? palette::text : palette::textDim);
    g.setFont(juce::FontOptions((float)keys.head * titleFontShare, juce::Font::bold));
    g.drawFittedText(statusText(), title, juce::Justification::centredLeft, 1, 0.6f);
}

// Top to bottom in the body: + NEW GOOD DELETE; DUPLICATE INVERTED; ◀ BAR BAR ▶; ◀ BEAT BEAT ▶; UNDO REDO. The foot line
// stays free.
void EventTile::resized()
{
    if (keys.height <= 0)
        return;
    auto head = getLocalBounds().reduced(keys.padding).removeFromTop(keys.head);
    head.removeFromLeft(keys.head + keys.gap); // paintTile's badge
    statusLine = head;
    const auto markWidth = std::max(2, juce::roundToInt((float)keys.head * stemMarkShare));
    stemMark = head.withWidth(markWidth).withSizeKeepingCentre(markWidth, juce::roundToInt((float)keys.head * stemMarkHeight));

    auto body = editpage::tileBody(getLocalBounds(), keys).withTrimmedBottom(keys.foot);
    const auto rowHeight = (body.getHeight() - (keyRows - 1) * keys.gap) / keyRows;
    const auto row = [&body, rowHeight, this] {
        auto out = body.removeFromTop(rowHeight);
        body.removeFromTop(keys.gap);
        return out;
    };
    layTriple(row(), keys.gap, newButton, goodButton, deleteButton);
    layPair(row(), keys.gap, duplicateButton, invertedButton);
    layPair(row(), keys.gap, moveButtons[(size_t)Move::barBack], moveButtons[(size_t)Move::barForward]);
    layPair(row(), keys.gap, moveButtons[(size_t)Move::beatBack], moveButtons[(size_t)Move::beatForward]);
    layPair(row(), keys.gap, undoButton, redoButton);
    // One letter size for every key: the widest word in its key.
    keyLook.letterHeight = editpage::keyFont(keys, duplicateButton.getButtonText(), duplicateButton.getWidth()).getHeight();
    for (auto* key : allKeys())
        key->repaint();
}
