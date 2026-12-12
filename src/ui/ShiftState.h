// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <functional>

// SHIFT as a touch screen has it (decided 2026-12-12): a finger cannot hold SHIFT and tap another key, so a tap on
// the SHIFT key arms it for the next press (a latch); a second tap clears it. The keyboard's Shift counts as
// well. A deck has its own: the SHIFT key under its mixer's filter acts on that deck's hot cues and 3D keys.
class ShiftState
{
public:
    bool latched() const { return armed; }
    void toggle() { set(!armed); }

    // Whether the press now is a SHIFT press: the latch or `keyboardShift`. One press uses the latch up.
    bool take(bool keyboardShift)
    {
        const auto shifted = armed || keyboardShift;
        set(false);
        return shifted;
    }

    // The key's lit state follows: called with the latch whenever it changes.
    std::function<void(bool latched)> onChange;

private:
    void set(bool on)
    {
        if (on == armed)
            return;
        armed = on;
        if (onChange)
            onChange(armed);
    }

    bool armed = false;
};
