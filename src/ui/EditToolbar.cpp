// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EditToolbar.h"

#include "Palette.h"

namespace
{
constexpr float stemMarkShare = 0.16f; // of a key's height
constexpr float stemMarkHeight = 0.8f; // of a key's height
constexpr float titleFontShare = 0.42f;
constexpr float separatorShare = 1.4f; // a separator's slot, of the key gap
} // namespace

const juce::String EditToolbar::nothingSelected = "No event selected";

EditToolbar::EditToolbar()
{
    title.setJustificationType(juce::Justification::centredLeft);
    title.setMinimumHorizontalScale(0.6f);
    title.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(title);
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
    undoButton.setTooltip("Undo the last edit (Ctrl+Z)");
    redoButton.setTooltip("Redo the edit undone last (Ctrl+Shift+Z)");
    undoButton.onClick = [this] {
        if (onUndo)
            onUndo();
    };
    redoButton.onClick = [this] {
        if (onRedo)
            onRedo();
    };
    for (auto* key : allKeys())
    {
        key->setWantsKeyboardFocus(false);
        key->setColour(juce::TextButton::buttonColourId, palette::key);
        key->setColour(juce::TextButton::textColourOffId, palette::text);
        key->setLookAndFeel(&keyLook);
        addAndMakeVisible(key);
    }
    show({});
}

EditToolbar::~EditToolbar()
{
    for (auto* key : allKeys())
        key->setLookAndFeel(nullptr);
}

std::vector<juce::TextButton*> EditToolbar::allKeys()
{
    std::vector<juce::TextButton*> out;
    for (auto& key : moveButtons)
        out.push_back(&key);
    out.insert(out.end(), {&undoButton, &redoButton});
    return out;
}

juce::TextButton& EditToolbar::moveKey(Move move)
{
    return moveButtons[(size_t)move];
}

void EditToolbar::setKeys(const editpage::Keys& newKeys)
{
    keys = newKeys;
    resized();
    repaint();
}

void EditToolbar::show(const Shown& shown)
{
    const auto selected = shown.title.isNotEmpty();
    title.setText(selected ? shown.title : nothingSelected, juce::dontSendNotification);
    title.setColour(juce::Label::textColourId, selected ? palette::text : palette::textDim);
    stemColour = shown.stem;
    for (auto& key : moveButtons)
        key.setEnabled(shown.canEdit);
    undoButton.setEnabled(shown.canUndo);
    redoButton.setEnabled(shown.canRedo);
    repaint();
}

void EditToolbar::paint(juce::Graphics& g)
{
    editpage::paintBox(g, getLocalBounds(), keys, palette::outline);
    g.setColour(stemColour.value_or(palette::outline));
    g.fillRect(stemMark);
    editpage::paintCaption(g, moveCaption, "MOVE", keys);
    for (const auto& slot : separators)
        editpage::paintSeparator(g, slot, keys);
}

// Right to left: the keys keep their widths, the title takes what they leave.
void EditToolbar::resized()
{
    if (keys.height <= 0)
        return;
    auto row = getLocalBounds().reduced(keys.padding, 0).withSizeKeepingCentre(getWidth() - 2 * keys.padding, keys.height);
    const auto separatorWidth = juce::roundToInt((float)keys.gap * separatorShare) * 2;
    const auto take = [&row, this](int width) {
        auto key = row.removeFromRight(width);
        row.removeFromRight(keys.gap);
        return key;
    };
    for (auto* key : {&redoButton, &undoButton})
        key->setBounds(take(keys.width));
    separators[1] = take(separatorWidth);
    for (auto i = (int)moveButtons.size() - 1; i >= 0; --i)
        moveButtons[(size_t)i].setBounds(take(keys.width));
    moveCaption = take(keys.caption);
    separators[0] = take(separatorWidth);
    const auto markWidth = std::max(2, juce::roundToInt((float)keys.height * stemMarkShare));
    stemMark = row.removeFromLeft(markWidth).withSizeKeepingCentre(markWidth, juce::roundToInt((float)keys.height * stemMarkHeight));
    row.removeFromLeft(keys.gap);
    title.setBounds(row);
    title.setFont(juce::FontOptions((float)keys.height * titleFontShare, juce::Font::bold));
    // One letter size for every key: the widest word in its key.
    keyLook.letterHeight = editpage::keyFont(keys, moveButtons[1].getButtonText(), keys.width).getHeight();
    for (auto* key : allKeys())
        key->repaint();
}
