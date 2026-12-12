// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Mixer.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace desk
{
class KnobLook;
}

// One deck's stem controls at the left of its stem lanes (mockup play-deck-columns, 2026-12-08): per
// stem its gain pot (G), its width pot (W), a mute key (M) and a solo key (S), each row beside its lane. They write the
// desk's own values (Mixer::stemFader, stemMute, stemSolo), the ones the desk's stem faders wrote
// before; a double click returns a pot to unity. The stem's name stays in the strip's name column
// right of these (it chooses the editor's stem there). WIDTH is the stem's 3D width in degrees, as EDIT's:
// a turn is a gesture for the window (recorded while REC is armed). A tall lane stacks the two pots over M
// and S; a short one (SPLIT, the EDIT page) puts all four in one row. Sizes are shares of the row.
namespace stemlanes
{
struct RowParts
{
    juce::Rectangle<int> pot, width, mute, solo;
    bool stacked = false;
};
// The pots, M and S in one lane's row: stacked when the row is about as tall as it is wide, else
// side by side.
RowParts partsOf(juce::Rectangle<int> row);
// The rows the controls stand in: the lanes' own when there are any (a track of two stems: two rows),
// else the area split into `stems` rows alike (no track, an original).
std::vector<juce::Rectangle<int>> rowsFor(juce::Rectangle<int> area, const std::vector<juce::Rectangle<int>>& lanes,
                                          int stems);
} // namespace stemlanes

class StemLanes : public juce::Component
{
public:
    StemLanes(Mixer&, int deck);
    ~StemLanes() override;

    juce::Slider& pot(int stem);
    juce::Slider& widthPot(int stem);
    juce::Button& muteKey(int stem);
    juce::Button& soloKey(int stem);

    // The lanes' rows, in this component's coordinates (stemlanes::rowsFor fills in the rest); the
    // controls of stems without a lane are not shown.
    void setLaneRows(std::vector<juce::Rectangle<int>>);
    // The keys and pots from the desk, where something else changed it.
    void refresh();

    // WIDTH: a press, the moves and the release of a stem's pot; a value set without a drag is one whole
    // gesture. showWidth: what the stem has (not reported, and not while the pot is being turned).
    enum class Drag
    {
        begin,
        move,
        end
    };
    void showWidth(int stem, double degrees);
    std::function<void(int stem, Drag, double degrees)> onWidth;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct Row;
    Mixer& mixer;
    int deck;
    std::unique_ptr<desk::KnobLook> knobLook; // before the pots that use it: it goes last
    std::array<std::unique_ptr<Row>, Mixer::stems> rows;
    std::vector<juce::Rectangle<int>> laneRows;
    void widthMoved(int stem);

    JUCE_DECLARE_NON_COPYABLE(StemLanes)
};
