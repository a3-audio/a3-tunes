// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "OnScreenKeyboard.h"

#include "Palette.h"

namespace
{
constexpr float gapLines = 0.3f;    // between keys, a share of the window's line
constexpr float letterShare = 0.36f; // a key's letters, a share of its height

juce::StringArray chars(const char* text)
{
    const juce::String all(text);
    juce::StringArray out;
    for (int i = 0; i < all.length(); ++i)
        out.add(all.substring(i, i + 1));
    return out;
}
} // namespace

namespace keyboard
{
std::vector<juce::StringArray> rows(bool symbolLayer)
{
    std::vector<juce::StringArray> out;
    if (symbolLayer)
    {
        out = {chars("1234567890"), chars("!?'\"()/+=."), chars("#@*%_:;~$")};
        auto fourth = chars("<>[]{}^");
        fourth.insert(0, letters);
        fourth.add(del);
        out.push_back(fourth);
        out.push_back({letters, "-", space, "&", cancel, ok});
        return out;
    }
    out = {chars("1234567890"), chars("QWERTYUIOP"), chars("ASDFGHJKL")};
    auto fourth = chars("ZXCVBNM");
    fourth.insert(0, shift);
    fourth.add(del);
    out.push_back(fourth);
    out.push_back({symbols, "-", space, "&", cancel, ok});
    return out;
}

float widthOf(const juce::String& key)
{
    if (key == space)
        return 6.0f;
    if (key == ok)
        return 2.4f;
    if (key == shift || key == del || key == cancel || key == symbols || key == letters)
        return 1.6f;
    if (key == "-" || key == "&")
        return 0.9f;
    return 1.0f;
}
} // namespace keyboard

OnScreenKeyboard::OnScreenKeyboard()
{
    rebuild();
}

OnScreenKeyboard::~OnScreenKeyboard()
{
    for (auto& k : keys)
        k->setLookAndFeel(nullptr);
}

void OnScreenKeyboard::setTarget(juce::TextEditor* editor)
{
    target = editor;
}

void OnScreenKeyboard::setLineHeight(int newLine)
{
    if (newLine <= 0 || newLine == line)
        return;
    line = newLine;
    resized();
}

void OnScreenKeyboard::press(const juce::String& name)
{
    if (name == keyboard::ok)
    {
        if (onOk)
            onOk();
        return;
    }
    if (name == keyboard::cancel)
    {
        if (onCancel)
            onCancel();
        return;
    }
    if (name == keyboard::shift)
    {
        shifted = !shifted;
        rebuild();
        return;
    }
    if (name == keyboard::symbols || name == keyboard::letters)
    {
        showingSymbols = name == keyboard::symbols;
        rebuild();
        return;
    }
    if (target == nullptr)
        return;
    if (name == keyboard::del)
    {
        target->deleteBackwards(false);
        return;
    }
    auto text = name == keyboard::space ? juce::String(" ") : name;
    const auto capital = shifted || target->getText().isEmpty();
    target->insertTextAtCaret(capital ? text.toUpperCase() : text.toLowerCase());
    if (shifted)
    {
        shifted = false;
        rebuild();
    }
}

juce::TextButton* OnScreenKeyboard::key(const juce::String& name)
{
    for (auto& k : keys)
        if (k->getName() == name)
            return k.get();
    return nullptr;
}

void OnScreenKeyboard::rebuild()
{
    for (auto& k : keys)
        k->setLookAndFeel(nullptr);
    keys.clear();
    for (const auto& row : keyboard::rows(showingSymbols))
        for (const auto& name : row)
        {
            auto k = std::make_unique<juce::TextButton>(name == keyboard::shift ? juce::String(juce::CharPointer_UTF8("\xe2\x87\xa7"))
                                                        : name == keyboard::del ? juce::String(juce::CharPointer_UTF8("\xe2\x8c\xab DEL"))
                                                                                : name);
            k->setName(name);
            k->setWantsKeyboardFocus(false);
            k->setLookAndFeel(&look);
            const auto isOk = name == keyboard::ok;
            k->setColour(juce::TextButton::buttonColourId, isOk ? palette::selected : palette::key);
            k->setColour(juce::TextButton::textColourOffId, isOk ? palette::background : palette::text);
            k->setToggleState(name == keyboard::shift && shifted, juce::dontSendNotification);
            k->onClick = [this, name] { press(name); };
            addAndMakeVisible(*k);
            keys.push_back(std::move(k));
        }
    resized();
}

// Rows of equal height; each row's keys by their widths, centred (the mockup's ASDF row sits half a key in).
void OnScreenKeyboard::resized()
{
    const auto layout = keyboard::rows(showingSymbols);
    const auto gap = juce::roundToInt((float)line * gapLines);
    const auto rowCount = (int)layout.size();
    const auto rowHeight = (getHeight() - gap * (rowCount - 1)) / juce::jmax(1, rowCount);
    // The unit: the widest row fills the width.
    float widest = 0.0f;
    size_t widestKeys = 1;
    for (const auto& row : layout)
    {
        float units = 0.0f;
        for (const auto& name : row)
            units += keyboard::widthOf(name);
        if (units > widest)
        {
            widest = units;
            widestKeys = (size_t)row.size();
        }
    }
    const auto unit = ((float)getWidth() - (float)(gap * ((int)widestKeys - 1))) / juce::jmax(1.0f, widest);
    look.letterHeight = (float)rowHeight * letterShare;
    size_t index = 0;
    int y = 0;
    for (const auto& row : layout)
    {
        float rowWidth = 0.0f;
        for (const auto& name : row)
            rowWidth += keyboard::widthOf(name) * unit;
        rowWidth += (float)(gap * (row.size() - 1));
        auto x = ((float)getWidth() - rowWidth) / 2.0f;
        for (const auto& name : row)
        {
            const auto w = keyboard::widthOf(name) * unit;
            if (index < keys.size())
                keys[index++]->setBounds(juce::roundToInt(x), y, juce::roundToInt(w), rowHeight);
            x += w + (float)gap;
        }
        y += rowHeight + gap;
    }
}
