// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "Enrichment.h"
#include "LoadedTrack.h"
#include "NewA3mkvDialog.h"
#include "RowHover.h"
#include "TrackEdit.h"
#include "TrackPageBar.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>

// The editor's STEM page (mockup tunes-pages-stem-grid-cue, approved 2026-12-12) for the selected deck's file, in
// three columns over the page's toolbar:
// - the file's four stems, a row each: number and label in the stem's colour, the stored waveform of that stem,
//   the audio line; a press selects the row;
// - TRACK: every field of the track (TrackEdit) in an aligned grid of two columns, in the blocks main, CREDITS
//   and DJ; a field takes what is typed at Return or when it loses the focus, refused values go back and say
//   why on the status line;
// - ORIGINAL TAGS: track.tags as the file holds them, in order, nothing hidden, read-only.
// Toolbar: the selected stem's name; STEM: RENAME (the label, typed in its row), COLOUR (a menu of the palette's
// colours, or the default); TRACK: SAVE (lit while there is something to save), REVERT; SET: NEW a3mkv, a new set
// from four finished stems (NewA3mkvDialog, over the page), live with no track loaded too: it makes a file, it edits
// none. REPLACE and RE-SEPARATE are not on it: they need the separator service. Without an edit (an original-only or
// damaged file) everything is shown and nothing can be changed.
class StemPage : public juce::Component, private juce::ListBoxModel
{
public:
    StemPage();
    ~StemPage() override;

    // The window's line, the unit of the page's rows.
    void setLineHeight(int);
    // The file and its edit (null: read-only); the fields show the edit's values.
    void setTrack(std::shared_ptr<const LoadedTrack>, TrackEdit*);
    // The values again from the edit (after a revert, an undo, a save).
    void refresh();

    int selectedStem() const { return selected; }
    void selectStem(int);
    // RENAME: the selected stem's label opens for typing; what is typed goes into the edit.
    void startRename();
    void renameStem(int stem, const juce::String&);
    // COLOUR's choice for the selected stem; an empty colour: the stem's default.
    void colourStem(int stem, const juce::String& hex);
    // The colour a stem is drawn in: its own (stems[i].colour) or the palette's.
    juce::Colour stemColour(int stem) const;

    juce::TextEditor& field(trackedit::Field);
    // What typing `text` into a field and pressing Return does.
    void typeInto(trackedit::Field, const juce::String& text);
    // Whatever is typed and not yet taken (Ctrl+S while a field has the focus) goes into the edit.
    void commitTyping();

    int tagRows() const;
    juce::ListBox& tagList() { return tags; }
    TrackPageBar& bar() { return toolbar; }
    juce::TextButton& renameKey() { return *rename; }
    juce::TextButton& colourKey() { return *colour; }
    juce::TextButton& saveKey() { return *save; }
    juce::TextButton& revertKey() { return *revert; }
    juce::TextButton& lookUpKey() { return *lookUp; }
    juce::TextButton& newSetKey() { return *newSet; }
    NewA3mkvDialog& newSetDialog() { return newSetPanel; }

    // LOOK UP: asks `onLookup` with what the page shows; the host answers through `done` (any thread is its
    // business, the call must come back on the message thread). The answer is offered as a menu; taking one
    // fills the empty fields into the edit, unsaved. Nothing runs by itself.
    void setLookupResult(const enrichment::LookupResult&);
    const std::vector<enrichment::Candidate>& lookupCandidates() const { return candidates; }
    void takeCandidate(size_t index);
    juce::Rectangle<int> stemRowArea(int stem) const;
    juce::Label& stemLabel(int stem);
    RowHover& stemHover() { return hoveredStem; }
    RowHover& tagHover() { return hoveredTag; }

    std::function<void()> onEdited, onSave, onRevert;
    std::function<void(const enrichment::TrackIdentity&, std::function<void(enrichment::LookupResult)> done)> onLookup;
    std::function<void(const juce::String&)> onStatus;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;

private:
    struct Cell
    {
        trackedit::Field field;
        juce::Rectangle<int> caption;
        std::unique_ptr<juce::TextEditor> editor;
    };

    // ListBoxModel: the original's tags.
    int getNumRows() override;
    void paintListBoxItem(int row, juce::Graphics&, int width, int height, bool selected) override;

    void layoutStems(juce::Rectangle<int> column);
    void layoutFields(juce::Rectangle<int> column);
    void paintStemRow(juce::Graphics&, int stem) const;
    void paintColumn(juce::Graphics&, juce::Rectangle<int> box, const juce::String& title) const;
    void commit(Cell&);
    void showValues();
    void showKeys();
    void showLabelInks();
    void chooseColour();
    void startLookup();
    void showCandidateMenu();
    bool editable() const { return edit != nullptr; }

    std::shared_ptr<const LoadedTrack> track;
    TrackEdit* edit = nullptr;
    int line = 24;
    int selected = 0;

    std::array<juce::Rectangle<int>, a3t::numStems> rows;
    std::array<juce::Label, a3t::numStems> labels;
    juce::Rectangle<int> stemBox, trackBox, tagBox;
    std::vector<juce::Rectangle<int>> groupHeads; // CREDITS, DJ
    std::vector<Cell> cells;
    juce::ListBox tags;
    RowHover hoveredStem, hoveredTag{tags};
    TrackPageBar toolbar;
    juce::TextButton *rename = nullptr, *colour = nullptr, *save = nullptr, *revert = nullptr, *lookUp = nullptr,
                     *newSet = nullptr;
    NewA3mkvDialog newSetPanel; // last: over everything else of the page
    std::vector<enrichment::Candidate> candidates;
    bool lookingUp = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StemPage)
};
