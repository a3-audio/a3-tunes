// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// A deck's tempo fader (plan tunes-tempo-sync-master, step 1): its range, the fader's position and the
// tempo it gives, and the readout. Pure. The tempo is a ratio of the track's own (1: 0 %), what
// StemDeckPlayer::setSpeed takes. The fader runs from -1 (the range's slow edge) over 0 (0 %, the middle)
// to 1 (the fast edge): right is faster.
#pragma once

#include <juce_core/juce_core.h>

#include <optional>

namespace tempo
{
// ±8, ±16, ±50 % (decided 2026-12-09; a CDJ's 6/10/16/WIDE in our own numbers), ±8 at first.
enum class Range
{
    narrow,
    middle,
    wide
};
constexpr Range defaultRange = Range::narrow;

int percent(Range);
// The range key: ±8 -> ±16 -> ±50 -> ±8.
Range next(Range);
// The range of `percent` (as settings.json keeps it); none for any other number.
std::optional<Range> rangeOf(int percent);
// The range key's face: "±8%".
juce::String rangeWord(Range);

// The readout: the grid's BPM times the tempo, one decimal; "--" without a grid (or one without a tempo).
juce::String bpmText(std::optional<double> gridBpm, double ratio);
// The tempo as a percentage with its sign, one decimal: "+2.5%", "0.0%" (never "-0.0%"), "-8.0%".
juce::String percentText(double ratio);
} // namespace tempo

class TempoModel
{
public:
    tempo::Range range() const { return chosen; }
    // Keeps the tempo (no jump mid-set); the fader moves to where it is in the new range.
    void setRange(tempo::Range);

    double ratio() const { return tempoRatio; }
    // Kept as it is, even outside the range (what SYNC left): the fader then stands at its end.
    void setRatio(double);
    // The fader, -1 .. 1, clamped.
    double position() const;
    void setPosition(double);
    // RESET and the fader's double click: 0 %.
    void reset();

private:
    tempo::Range chosen = tempo::defaultRange;
    double tempoRatio = 1.0;
};
