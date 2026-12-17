// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventTile.h"

#include "Palette.h"

namespace
{
const std::array<a3t::EventType, 3> types{a3t::EventType::shot, a3t::EventType::setpos, a3t::EventType::setwidth};
const std::array<const char*, 3> typeWords{"SHOT", "POS", "WIDTH"};
const std::array<const char*, 3> typeTips{"+ NEW adds a shot: the stem moves in a shape",
                                          "+ NEW adds a position: where the stem sits; a double-tap adds a position reset (back home)",
                                          "+ NEW adds a width: how wide the stem's pair opens; a double-tap adds a width reset"};
// In the body's key rows: the type row, + NEW, DUPLICATE, DELETE (the mockup's 28, 52, 38, 38 against a 40 key).
constexpr float typeRowKeys = 0.75f, newKeys = 1.35f;
constexpr float newLetterShare = 1.25f; // + NEW's letters against the others'
} // namespace

EventTile::EventTile()
{
    for (size_t i = 0; i < typeButtons.size(); ++i)
    {
        auto& key = typeButtons[i];
        key.setButtonText(typeWords[i]);
        key.setTooltip(typeTips[i]);
        key.setClickingTogglesState(false);
        key.setConnectedEdges(i == 0 ? juce::Button::ConnectedOnRight
                              : i + 1 == typeButtons.size() ? juce::Button::ConnectedOnLeft
                                                            : juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
        key.onClick = [this, i] { choose(types[i]); };
    }
    const auto resetOn = [this](a3t::EventType reset) {
        return [this, reset] {
            if (onReset)
                onReset(reset);
        };
    };
    typeKey(a3t::EventType::setpos).onDoubleTap = resetOn(a3t::EventType::resetpos);
    typeKey(a3t::EventType::setwidth).onDoubleTap = resetOn(a3t::EventType::resetwidth);
    newButton.setTooltip("Add an event of the chosen type at the playhead, on the selected stem");
    duplicateButton.setTooltip("A copy of the selected event, starting where it ends");
    deleteButton.setTooltip("Delete the selected event (SHIFT and a tap on an event block does too)");
    newButton.onClick = [this] {
        if (onNew)
            onNew(chosen);
    };
    duplicateButton.onClick = [this] {
        if (onDuplicate)
            onDuplicate();
    };
    deleteButton.onClick = [this] {
        if (onDelete)
            onDelete();
    };
    for (auto* key : allKeys())
    {
        key->setWantsKeyboardFocus(false);
        key->setColour(juce::TextButton::buttonColourId, palette::key);
        key->setColour(juce::TextButton::textColourOffId, palette::text);
        key->setColour(juce::TextButton::textColourOnId, palette::background);
        key->setLookAndFeel(&keyLook);
        addAndMakeVisible(key);
    }
    newButton.setLookAndFeel(&newLook);
    newButton.setToggleState(true, juce::dontSendNotification); // always lit: the tile's call to act
    deleteButton.setColour(juce::TextButton::textColourOffId, palette::rec);
    show({});
}

EventTile::~EventTile()
{
    for (auto* key : allKeys())
        key->setLookAndFeel(nullptr);
}

std::vector<juce::TextButton*> EventTile::allKeys()
{
    std::vector<juce::TextButton*> out;
    for (auto& key : typeButtons)
        out.push_back(&key);
    out.insert(out.end(), {&newButton, &duplicateButton, &deleteButton});
    return out;
}

DoubleTapKey& EventTile::typeKey(a3t::EventType type)
{
    for (size_t i = 0; i < types.size(); ++i)
        if (types[i] == type)
            return typeButtons[i];
    return typeButtons[0];
}

void EventTile::choose(a3t::EventType type)
{
    chosen = type;
    show(last);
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
    for (size_t i = 0; i < typeButtons.size(); ++i)
    {
        typeButtons[i].setColour(juce::TextButton::buttonOnColourId, shown.accent);
        typeButtons[i].setToggleState(types[i] == chosen, juce::dontSendNotification);
        typeButtons[i].setEnabled(shown.canAdd);
    }
    newButton.setColour(juce::TextButton::buttonOnColourId, shown.accent);
    newButton.setEnabled(shown.canAdd);
    duplicateButton.setEnabled(shown.canEdit);
    deleteButton.setEnabled(shown.canEdit);
    repaint();
}

void EventTile::paint(juce::Graphics& g)
{
    editpage::paintTile(g, getLocalBounds(), keys, "1", "EVENT");
    editpage::paintFoot(g, getLocalBounds(), keys, last.foot.isNotEmpty() ? last.foot : juce::String("No event selected"));
}

// Top to bottom in the body: the type row, + NEW, DUPLICATE, DELETE; the foot line stays free.
void EventTile::resized()
{
    if (keys.height <= 0)
        return;
    auto body = editpage::tileBody(getLocalBounds(), keys).withTrimmedBottom(keys.foot);
    auto typeRow = body.removeFromTop(juce::roundToInt(typeRowKeys * (float)keys.height));
    body.removeFromTop(keys.gap);
    const auto typeWidth = typeRow.getWidth() / (int)typeButtons.size();
    for (size_t i = 0; i < typeButtons.size(); ++i)
        typeButtons[i].setBounds(i + 1 == typeButtons.size() ? typeRow : typeRow.removeFromLeft(typeWidth));
    newButton.setBounds(body.removeFromTop(juce::roundToInt(newKeys * (float)keys.height)));
    body.removeFromTop(keys.gap);
    duplicateButton.setBounds(body.removeFromTop(keys.height));
    body.removeFromTop(keys.gap);
    deleteButton.setBounds(body.removeFromTop(keys.height));
    keyLook.letterHeight = editpage::keyFont(keys, "DUPLICATE", duplicateButton.getWidth()).getHeight();
    auto big = keys; // + NEW's letters as a taller key's, still fitting its width
    big.height = juce::roundToInt((float)keys.height * newLetterShare);
    newLook.letterHeight = editpage::keyFont(big, newButton.getButtonText(), newButton.getWidth()).getHeight();
    for (auto* key : allKeys())
        key->repaint();
}
