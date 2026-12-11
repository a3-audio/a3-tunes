// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Mixer.h"
#include "StripModel.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

// The desk on screen (Mixer.h): a channel per deck -- GAIN, HI / MID / LO, the DJ filter (its
// frequency, ON and HP/LP), VOLUME and a meter. The stems' faders and mutes are in the decks' lanes
// (StemLanes). MAIN, BOOTH
// and PHONES are not here: they are pots in the header row (OutputLevels). Laid out after StemDeck's
// mixer (knobs over faders, meters beside the fader), in Tunes' palette. Every control is 0..1 as on
// the wire and writes straight into the Mixer; a double click returns it to its start (EQ flat, the
// rest at unity). The meters show the peaks a timer takes from the Mixer, with a fall.
// On the PLAY page (setTiles, mockup play-mirrored 2026-12-09) a channel stands in its deck's tiles, inner to
// outer: VOLUME as the a3-desk draws it (one wide segment meter, the slot and the cap over it); GAIN, HI,
// MID, LOW; WIDTH, the S|O switch and FILTER with FX and HP at its bottom. Between the tiles the frame shows.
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
    juce::Button& filterKey(int deck);
    juce::Button& filterModeKey(int deck);
    // A knob's caption (GAIN, HI, MID, LOW, FILTER); null for VOLUME, which is a fader.
    const juce::Label* caption(Control, int deck) const;

    // The bars as shown now (peaks, linear), painted at once; the timer feeds them from the Mixer.
    void showLevels(const Levels&);

    juce::Rectangle<int> meterArea(int deck) const;
    // The tiled meter's segments (the desk's meter, deskdraw::paintBar).
    static constexpr int meterSegments = 50;

    // A deck's tiles on the PLAY page, in the panel's coordinates; clearTiles: the EDIT page's columns.
    struct Tiles
    {
        juce::Rectangle<int> volume, eq, width, modes, filter;
    };
    void setTiles(int deck, const Tiles&);
    void clearTiles();

    // WIDTH: the 3D width of the deck's selected stem (EDIT's WIDTH, in degrees). A turn is a gesture for the
    // window; a value set without a drag is one whole gesture. showWidth: what the stem has, not reported.
    enum class Drag
    {
        begin,
        move,
        end
    };
    juce::Slider& widthPot(int deck);
    void showWidth(int deck, double width);
    std::function<void(int deck, Drag, double width)> onWidth;

    // S|O: STEMS (off) or ORIGINAL (on). A click asks for the other mode; showMode shows what the deck plays.
    juce::Button& modeSwitch(int deck);

    // LOAD: at the foot of the deck's volume tile, under the fader. A click asks for the library's highlighted
    // track on this deck (the window does what the library's LOAD A / B do).
    juce::TextButton& loadKey(int deck);
    std::function<void(int deck)> onLoad;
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
    void widthMoved(int deck);

    Mixer& mixer;
    std::unique_ptr<desk::KnobLook> knobLook; // before the sliders that use it: it goes last
    std::unique_ptr<FaderLook> faderLook;     // the tiled VOLUME's, likewise
    std::vector<std::unique_ptr<Strip>> strips;
    Levels shown;
    std::array<std::optional<Tiles>, Mixer::channels> tiles;

    JUCE_DECLARE_NON_COPYABLE(MixerPanel)
};
