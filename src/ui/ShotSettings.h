// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeskLook.h"
#include "DoubleTap.h"
#include "EditPage.h"
#include "ShotFields.h"

#include <a3t/Model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

// The shot's two full-high tiles of the EDIT page's workflow row, one per axis (decided 2026-12-18; 3 LENGTH is its own
// tile, LengthTile, 5 SPEED's pot is in 4), left to right:
// 4 AZIMUTH: the four patterns CIRCLE right, CIRCLE left, CROSS, SCATTER two by two with the SPEED pot beside them;
//   under a line STEADY and NEW SEED; the foot naming the pattern.
// 6 ELEVATION: the four height presets LIFT, SWELL, HIGH, DIVE two by two with the RATE pot beside them; under a line
//   STEADY, at the same place as AZIMUTH's; the foot giving the height values in force.
// Every key and pot writes existing fields of the shot (no format change): see azimuthFields and elevationFields.
// A pot shows its value; a double-tap gives its default back (x1). It shows the selected shot's values, or (`isNew`)
// the defaults the next new shot gets, the tiles' names then saying (NEW). It shows what it is told; the window
// decides what a press changes.
class ShotSettings : public juce::Component
{
public:
    // CIRCLE right turns clockwise seen from above (the azimuth falls: +90 is left), CIRCLE left the other way.
    enum class Azimuth
    {
        circleRight,
        circleLeft,
        cross,
        scatter,
        steady
    };
    enum class Elevation
    {
        lift,
        swell,
        high,
        dive,
        steady
    };

    struct Shown
    {
        a3t::Shape shape = a3t::Shape::orbit;
        double bars = 4.0;
        a3t::NoteValue speed = a3t::defaultRate(a3t::Shape::orbit);
        bool reversed = false;
        std::optional<double> elevBase, elevDepth; // none: the shape's own
        std::optional<a3t::NoteValue> elevRate;    // a wave per note value; none: one across the shot
        bool elevInvert = false;
        std::optional<std::uint64_t> seed; // none: a random one for each new shot
        juce::String lengthFoot;           // "ends bar 42.1"
        juce::Colour accent;               // the editor's stem: lit keys, the pots' arcs
        bool isNew = false;   // the defaults for the next new shot, not an event's values
        bool enabled = false; // the keys take presses
    };

    ShotSettings();
    ~ShotSettings() override;

    void setKeys(const editpage::Keys&);
    // AZIMUTH and ELEVATION in the parent's coordinates: the component takes the area they span.
    void setTiles(const std::array<juce::Rectangle<int>, 2>&);
    void show(const Shown&);
    const Shown& shown() const { return last; }
    // A tile's area in the component, left to right.
    juce::Rectangle<int> tileArea(size_t tile) const { return tiles[tile]; }

    // The lengths 3 LENGTH's pot steps through, shortest first (1/4 to 8 bars): LengthTile's.
    static std::vector<double> lengthPresets();
    // The SPEED pot's steps: every note value, shortest first (1/32T to 8 bars).
    static std::vector<a3t::NoteValue> speedSteps();
    // The RATE pot's: SHOT first (unset: one wave across the shot), then every note value.
    static std::vector<std::optional<a3t::NoteValue>> rateSteps();

    // What a key writes. AZIMUTH STEADY needs the shot's depth: unset, it writes 0 so the height stays as it was.
    static ShotFields azimuthFields(Azimuth, std::optional<double> elevDepth);
    static ShotFields elevationFields(Elevation);
    // The key the fields match, if one does.
    static std::optional<Azimuth> azimuthLit(a3t::Shape, bool reversed);
    static std::optional<Elevation> elevationLit(a3t::Shape, std::optional<double> base, std::optional<double> depth, bool invert);
    // A key that would change nothing under the shape is greyed out: SCATTER keeps its own random height.
    static bool elevationUsable(Elevation, a3t::Shape);

    juce::TextButton& azimuthKey(Azimuth key) { return azimuthButtons[(size_t)key]; }
    juce::TextButton& elevationKey(Elevation key) { return elevationButtons[(size_t)key]; }
    juce::TextButton& newSeedKey() { return newSeedButton; }
    ResetPot& speedPot() { return speedSlider; }
    ResetPot& ratePot() { return rateSlider; }
    juce::String speedText() const { return speedLabel.getText(); }
    juce::String rateText() const { return rateLabel.getText(); }
    juce::String azimuthFoot() const;   // "CIRCLE · seed 4821"
    juce::String elevationFoot() const; // "from start · up 30° · 1 bar"
    // The two tiles' names, left to right ("AZIMUTH (NEW)" for the defaults).
    juce::StringArray captions() const;

    std::function<void(const ShotFields&)> onFields; // a key: its fields, one edit
    std::function<void(a3t::NoteValue speed)> onSpeedChoice;
    std::function<void(std::optional<a3t::NoteValue> rate)> onRate;
    std::function<void()> onNewSeed;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    std::vector<juce::TextButton*> allKeys();
    void setUpPot(ResetPot&, const juce::String& tip, size_t steps);
    void press(const ShotFields&);
    // A tile's four keys two by two with a pot column at their right, under a line the bottom row's two halves.
    void layTile(juce::Rectangle<int> body, const std::array<juce::TextButton*, 4>& grid, ResetPot& pot, juce::Label& name,
                 juce::Label& value, juce::TextButton& bottomLeft, juce::TextButton* bottomRight, juce::Rectangle<int>& line);

    editpage::Keys keys;
    editpage::KeyLook keyLook; // before the keys that use it: it goes last
    Shown last;
    desk::KnobLook knobLook; // before the pots that use it: it goes last
    std::array<juce::Rectangle<int>, 2> tiles; // local: AZIMUTH, ELEVATION
    ResetPot speedSlider, rateSlider;
    std::array<juce::TextButton, 5> azimuthButtons, elevationButtons;
    juce::TextButton newSeedButton{"NEW SEED"};
    juce::Label speedName, speedLabel, rateName, rateLabel;
    std::array<juce::Rectangle<int>, 2> lines;

    JUCE_DECLARE_NON_COPYABLE(ShotSettings)
};
