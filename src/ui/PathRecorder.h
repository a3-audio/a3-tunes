// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EventDocument.h"

#include <optional>

// One 3D REC gesture into the path of a Pos set (directions) or a Width set (widths). Points are
// stored relative to the event's beat, strictly increasing. Free (snap off, the default) they are
// thinned: a point needs 1/16 beat and 1 degree of change after the last one, and a held position
// is kept as a point when the move starts again, so the stem does not drift through the hold. With
// snap on, a point sits on the grid (a whole multiple of the division in beats, counted from beat
// 0), the newest value of a grid step wins. The gesture replaces the event's path from where it
// began: the old tail is removed with the first new point, never mixed. It stops at the format's
// limits (maxPathPoints, maxPathBeats, the file's point cap) and says why. One gesture is one undo
// step (an EventDocument group from begin to end).
class PathRecorder
{
public:
    static constexpr double minBeatStep = 1.0 / 16.0;
    static constexpr double minDegrees = 1.0;

    explicit PathRecorder(EventDocument&);
    ~PathRecorder();

    // The grid step in beats (1/4 note = 1 beat, 1/8 = 0.5, 1/16 = 0.25); nullopt: free.
    void setSnap(std::optional<double> divisionBeats);
    std::optional<double> snap() const { return division; }

    // False, with problem(), when the event is no Pos set or Width set or `startBeat` lies before it.
    bool begin(int eventIndex, double startBeat);
    // False once the gesture stopped (a limit, a refusal) or for the wrong kind of event; a point that
    // is thinned away or lies at or before the last one is no failure.
    bool add(double beat, double azimuth, double elevation);
    bool addWidth(double beat, double width);
    void end();

    bool recording() const { return index >= 0; }
    int eventIndex() const { return index; }
    // Why the last begin was refused or the gesture stopped; empty otherwise.
    juce::String problem() const { return why; }

private:
    struct Sample
    {
        double offset, a, b; // a, b: azimuth and elevation, or the width in a
    };

    bool addSample(double beat, double a, double b);
    bool append(const Sample&, bool replaceLast);
    bool stop(const juce::String&);
    double distance(const Sample&, const Sample&) const;
    bool widthEvent() const;

    EventDocument& document;
    std::optional<double> division;
    int index = -1;
    double cutOffset = 0.0;
    bool cut = false;
    bool stopped = false;
    std::optional<Sample> last, held;
    juce::String why;
};
