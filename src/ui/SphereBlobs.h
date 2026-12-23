// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DualView.h"

#include <juce_gui_basics/juce_gui_basics.h>

class SphereView;

// Laid over a SphereView in the dual view (one a deck): what the sphere cannot say about its blobs.
// The sphere draws the dots (their stem colour, depth ordering); this draws on top of them, in the
// sphere's own geometry (SphereView::pointOf), a ring in the deck's colour round each (A and B
// apart; only on a sphere both decks share, a deck's own sphere has its rim instead), the stem's stereo pair as a line with its two ends (the panning), a ring in the selection
// colour round the stem the editor and the shot keys act on, and a legend of the two decks. Over a deck's
// own dome only the letter is left: the dome draws its stems itself (DeckDome feeds it) and the deck's frame
// has its colour. It takes no mouse: the sphere under it keeps it.
class SphereBlobs : public juce::Component
{
public:
    // `deck`: the one deck whose sphere this is (its rim in the deck's colour, its letter alone in the
    // legend); -1: both decks on one sphere.
    explicit SphereBlobs(const SphereView&, int deck = -1);
    int deck() const { return ownDeck; }

    void setBlobs(std::vector<dualview::Blob>);
    int blobCount() const { return (int)blobs.size(); }
    const dualview::Blob& blob(int index) const { return blobs[(size_t)index]; }
    // Deck `deck`'s stem `stem` is the selected one; a stem with no blob: none.
    void setSelected(int deck, int stem);
    // The index of the selected blob; -1 when none.
    int selectedBlob() const { return selected; }

    // Where blob `index` is drawn, in this component.
    juce::Point<float> blobPoint(int index) const;
    // The deck ring's radius.
    float ringRadius() const;
    // The legend's letter of a deck, in this component; empty for the other deck on a deck's own sphere.
    juce::Rectangle<int> legendArea(int deck) const;
    static juce::Colour deckColour(int deck);

    bool hitTest(int, int) override { return false; }
    void paint(juce::Graphics&) override;

private:
    float sphereRadius() const;
    void paintBlobs(juce::Graphics&) const;
    void paintLegend(juce::Graphics&) const;

    const SphereView& sphere;
    std::vector<dualview::Blob> blobs;
    int selected = -1;
    const int ownDeck;
};
