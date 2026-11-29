// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EventDocument.h"
#include "PathRecorder.h"

#include <optional>

// What one 3D REC gesture does to the document: the blob in the sphere (a direction) or the width
// slider (a width), from press to release, which is one undo step.
// - Playing: the value is recorded into the selected Pos set (Width set) as its path, at the
//   playhead beat, relative to the event; the path is replaced from where the gesture began
//   (PathRecorder). A blob held still keeps recording its place (tick).
// - Paused: the value becomes the selected event's start value.
// - Nothing of that kind selected: a new Pos set (Width set) is put on the selected event's stem,
//   else the shown stem, on the playhead's beat (paused: the nearest, playing: the one it is in),
//   starting at the value, and selected; while playing its path is recorded at once.
// Playing or paused is fixed at the press.
class SphereRec
{
public:
    enum class Target
    {
        position,
        width
    };

    struct Value
    {
        double azimuth = 0.0, elevation = 0.0, width = a3t::defaultWidthDegrees;
    };

    explicit SphereRec(EventDocument&);
    ~SphereRec();

    void setSnap(std::optional<double> divisionBeats) { recorder.setSnap(divisionBeats); }

    // False when nothing could be edited; notice() says why.
    bool press(Target, Value, double playheadBeat, bool playing, int shownStem);
    void move(Value, double playheadBeat);
    void tick(double playheadBeat);
    void release();

    bool pressed() const { return isPressed; }
    // Why the last press was refused or the recording stopped; empty when all went in.
    juce::String notice() const { return why; }

private:
    int targetEvent(const Value&, double playheadBeat, bool playing, int shownStem);
    void setStart(const Value&);
    void record(const Value&, double beat);
    a3t::EventType kind() const;

    EventDocument& document;
    PathRecorder recorder;
    Target target = Target::position;
    bool isPressed = false, isPlaying = false;
    int index = -1;
    Value last;
    juce::String why;
};
