// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <array>

// The bend keys: a deck runs a little slower or faster while one is held, to push its beat into place. Pure: the size
// and which key counts; DeckSync gives it to the player.
namespace pitchbend
{
constexpr std::array<int, 3> percents{2, 4, 8};
constexpr int defaultPercent = 4;

inline bool isSize(int percent)
{
    return std::find(percents.begin(), percents.end(), percent) != percents.end();
}

enum class Direction { slower = -1, faster = 1 };

// A deck's two keys, whoever holds them (the screen, the keyboard). Both held: the last one pressed counts, and the
// other again once that one is let go of. A second press of a held key or a release without a press changes nothing.
class Hold
{
public:
    void press(Direction direction)
    {
        if (now == (int)direction)
            return;
        under = now;
        now = (int)direction;
    }
    void release(Direction direction)
    {
        if (now == (int)direction)
            now = under;
        else if (under != (int)direction)
            return;
        under = 0;
    }
    void clear() { now = under = 0; }
    bool held() const { return now != 0; }
    // What the tempo is multiplied by.
    double factor(int percent) const { return 1.0 + now * percent / 100.0; }

private:
    int now = 0, under = 0; // -1, 0, 1
};
} // namespace pitchbend
