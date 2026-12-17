// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EditPage.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

namespace keyboard
{
// The special keys' names (what press() takes besides a character).
inline const juce::String shift = "SHIFT", del = "DEL", space = "SPACE", symbols = "123 / #", letters = "ABC",
                          cancel = "CANCEL", ok = "OK";
// The rows top to bottom (mockup tunes-tag-editor 2): digits, QWERTY with SHIFT and DEL, then 123 / #, -, SPACE, &,
// CANCEL, OK. The symbol layer has punctuation where the letters were; never a comma (a tag cannot hold one).
std::vector<juce::StringArray> rows(bool symbolLayer);
// How wide a key is, in letter keys.
float widthOf(const juce::String& key);
} // namespace keyboard

// The tag editor's keyboard for the touch screen: types into one TextEditor (the name field above it). A letter is
// lower case unless SHIFT is lit (once) or the field is empty (a name starts with a capital); DEL deletes back, OK
// and CANCEL ask the owner. A hardware keyboard still types into the field as usual.
class OnScreenKeyboard : public juce::Component
{
public:
    OnScreenKeyboard();
    ~OnScreenKeyboard() override;

    void setTarget(juce::TextEditor*);
    void setLineHeight(int);
    // A key by its name: a character, or one of keyboard::shift ... ok.
    void press(const juce::String& key);
    bool shiftLit() const { return shifted; }
    bool symbolLayer() const { return showingSymbols; }
    juce::TextButton* key(const juce::String& name);

    std::function<void()> onOk, onCancel;

    void resized() override;

private:
    void rebuild();

    juce::TextEditor* target = nullptr;
    std::vector<std::unique_ptr<juce::TextButton>> keys;
    editpage::KeyLook look;
    bool shifted = false, showingSymbols = false;
    int line = 24;
};
