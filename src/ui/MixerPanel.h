// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Mixer.h"
#include "StripModel.h"
#include "VolumeTile.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

// The desk on screen (Mixer.h): a channel per deck -- GAIN, HI / MID / LO, the DJ filter (one
// knob: left low-pass, centre off, right high-pass), VOLUME and a meter. The stems' faders and mutes are in the decks' lanes
// (StemLanes). MAIN, BOOTH
// and PHONES are not here: they are pots in the header row (OutputLevels). Laid out after StemDeck's
// mixer (knobs over faders, meters beside the fader), in Tunes' palette. Every control is 0..1 as on
// the wire and writes straight into the Mixer; a double click returns it to its start (EQ flat, the
// rest at unity). The meters show the peaks a timer takes from the Mixer, with a fall.
// On the PLAY page (setTiles, mockup play-mirrored 2026-12-09) a channel stands in its deck's tiles, inner to
// outer: VOLUME (the fader, then the dB numbers, the segment meter and its clip lamp: VolumeTile); GAIN, HI,
// MID, LOW; the S|O switch and FILTER. Between the tiles the frame shows.
namespace desk
{
class KnobLook;
}
class ModeSwitch;

class MixerPanel : public juce::Component, private juce::Timer
{
public:
    enum class Control
    {
        gain,
        eqHigh,
        eqMid,
        eqLow,
        filter,
        volume
    };

    struct Levels
    {
        std::array<Mixer::Level, Mixer::channels> channels{};
    };

    explicit MixerPanel(Mixer&);
    ~MixerPanel() override;

    juce::Slider& slider(Control, int deck);
    // A knob's caption (GAIN, HI, MID, LOW, FILTER); null for VOLUME, which is a fader.
    const juce::Label* caption(Control, int deck) const;

    // The bars as shown now (peaks, linear), painted at once; the timer feeds them from the Mixer.
    void showLevels(const Levels&);
    // The same at a time given, in seconds: the held peak and the clip lamp go by it.
    void showLevels(const Levels&, double now);

    juce::Rectangle<int> meterArea(int deck) const;
    // Where a tiled channel's fader, meter, numbers and lamp are painted.
    VolumeTile volumeParts(int deck) const;
    // The tiled meter's segments (the desk's meter, deskdraw::paintBar).
    static constexpr int meterSegments = 50;

    // A deck's tiles on the PLAY page, in the panel's coordinates; clearTiles: the EDIT page's columns.
    struct Tiles
    {
        juce::Rectangle<int> volume, eq, modes, filter;
        int keyHeight = 0; // the layout's one key height; no key stands in these tiles at present
    };
    void setTiles(int deck, const Tiles&);
    void clearTiles();

    // S|O: STEMS (off) or ORIGINAL (on). A click asks for the other mode; showMode shows what the deck plays.
    juce::Button& modeSwitch(int deck);

    void showMode(int deck, bool loaded, bool stemsAvailable, StripMode);
    std::function<void(int deck, StripMode)> onMode;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct Strip;
    void timerCallback() override;
    void paintMeter(juce::Graphics&, juce::Rectangle<int> area, Mixer::Level) const;
    class FaderLook;
    void layTiles(Strip&, const Tiles&);
    void paintTiles(juce::Graphics&) const;

    Mixer& mixer;
    std::unique_ptr<desk::KnobLook> knobLook; // before the sliders that use it: it goes last
    std::unique_ptr<FaderLook> faderLook;     // the tiled VOLUME's, likewise
    std::vector<std::unique_ptr<Strip>> strips;
    Levels shown;
    double shownAt = 0.0; // seconds, the clock of the held peaks and the clip lamps
    std::array<std::optional<Tiles>, Mixer::channels> tiles;

    JUCE_DECLARE_NON_COPYABLE(MixerPanel)
};
