// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <limits>

// What a meter remembers of a level that is gone again. Pure: whoever feeds them gives the clock, in seconds.

// The highest peak, held for a moment.
class PeakHold
{
public:
    static constexpr double seconds = 1.5;

    void take(float peak, double now)
    {
        if (peak < at(now))
            return;
        held = peak;
        since = now;
    }
    float at(double now) const { return now - since <= seconds ? held : 0.0f; }

private:
    float held = 0.0f;
    double since = 0.0;
};

// On from a peak at 0 dBFS until two seconds after the last one.
class ClipLamp
{
public:
    static constexpr double seconds = 2.0;

    void take(float peak, double now)
    {
        if (peak >= 1.0f)
            last = now;
    }
    bool isOn(double now) const { return now - last <= seconds; }

private:
    double last = -std::numeric_limits<double>::infinity();
};
