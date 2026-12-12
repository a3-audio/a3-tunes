// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ShiftState.h"

#include <juce_gui_basics/juce_gui_basics.h>

// The window's one SHIFT key, in the header (mockup tunes-edit-3d, 2026-12-12): a tap arms the ShiftState (a
// latch) for the next press on either deck or page; the key is lit while it is armed.
class ShiftKey : public juce::TextButton
{
public:
    ShiftKey();

    ShiftState& state() { return latch; }

private:
    ShiftState latch;
};
