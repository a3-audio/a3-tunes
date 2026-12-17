// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

// A control a double-tap acts on (decided 2026-12-17): a pot goes back to its default, an EVENT type key adds that
// type's reset. The control's own press and drag stay as they are; the double-tap only adds onDoubleTap.
template <class Control>
class DoubleTap : public Control
{
public:
    using Control::Control;
    std::function<void()> onDoubleTap;

    void mouseDoubleClick(const juce::MouseEvent&) override
    {
        if (onDoubleTap && this->isEnabled())
            onDoubleTap();
    }
};

using ResetPot = DoubleTap<juce::Slider>;
using DoubleTapKey = DoubleTap<juce::TextButton>;
