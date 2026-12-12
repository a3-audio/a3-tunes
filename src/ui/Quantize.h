// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <optional>
#include <vector>

// QUANTIZE and SNAP as one switch with one resolution (decided 2026-12-12), for the whole window: on, a shot
// (a key press, an added event, a hot cue) lands on the beat and a recorded path's points on the step (1/4,
// 1/8 or 1/16, in beats: 1, 0.5, 0.25); off, everything lands where the playhead is. The header's QUANTIZE key
// and its resolution set it; ShotKeys, the hot cues, the path recorder and the editor's add keys read it.
class Quantize
{
public:
    bool on() const { return isOn; }
    void setOn(bool);
    void toggle() { setOn(!isOn); }

    // The resolution in beats; false (unchanged) for a step not offered.
    double step() const { return stepBeats; }
    bool setStep(double beats);
    // The offered steps, coarsest first, and a step's name ("1/16").
    static std::vector<double> steps();
    static juce::String stepName(double beats);

    // What the readers get: shots and hot cues on the beat or free; a path's points on the step or free.
    bool shotsOnBeat() const { return isOn; }
    std::optional<double> pathSnap() const;
    // An event placed at `playheadBeat`: the nearest beat while on, the playhead itself while off; never
    // before the first beat.
    double placeBeat(double playheadBeat) const;

    // Hears every change (the switch or the step); the listener outlives its registration.
    struct Listener
    {
        virtual ~Listener() = default;
        virtual void quantizeChanged() = 0;
    };
    void addListener(Listener*);
    void removeListener(Listener*);

private:
    void changed();

    juce::ListenerList<Listener> listeners;

    bool isOn = true;          // the deck's default
    double stepBeats = 0.25;   // 1/16
};
