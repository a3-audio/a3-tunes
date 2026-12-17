// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "CuePage.h"
#include "GridPage.h"
#include "LoadedTrack.h"
#include "SaveEvents.h"
#include "StemPage.h"
#include "TagEditor.h"
#include "TagsPage.h"
#include "TrackEdit.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>

// The editor's STEM, GRID and CUE pages in one place for the window: each deck's TrackEdit (the fields, stems and grid
// of the track it holds, kept while the other deck is shown) and the page shown for the selected deck. A new track
// in a deck starts a new edit; an original-only or damaged file has none (shown read-only). The pages' SAVE asks
// the window (onSave: it saves every unsaved edit of the track, the 3D events included), which calls save() with
// its SaveBase; REVERT goes back to what the file holds. A grid edit tells the window (onGridEdited) so the deck
// plays to the new grid at once. TAGS (TagsPage) writes at once instead: a tap asks the window (onTagsChanged), which
// writes myTags alone (saveMyTags) and then calls tagsSaved; the deck's edit takes them as saved.
class TrackPages : public juce::Component
{
public:
    enum class Page
    {
        stem,
        grid,
        cue,
        tags
    };
    static constexpr int decks = 2;

    TrackPages();

    void showPage(Page);
    Page page() const { return shown; }
    void setLineHeight(int);

    // A new track in `deck` (null: none): its edit starts from the file's values.
    void setTrack(int deck, std::shared_ptr<const LoadedTrack>);
    // The same track as the file now holds it, after a save: the edit stays (it is the saved state).
    void trackSaved(int deck, std::shared_ptr<const LoadedTrack>);
    void selectDeck(int deck);
    int selectedDeck() const { return selected; }
    void setPlayheadSeconds(double);
    // The CUE page's: each deck's pads and loops (the window's, they outlive the pages) and QUANTIZE.
    void setPads(int deck, HotCues*, LoopModel*);
    void setQuantize(bool);
    // A pad was pressed or saved elsewhere: the CUE page shows it.
    void padsChanged();

    // What is typed in a field and not yet taken goes into the edit (before a save).
    void commitTyping();
    bool dirty(int deck) const;
    bool dirty() const { return dirty(selected); }
    // The selected deck's edit; null without one.
    TrackEdit* edit();
    const TrackEdit* editOf(int deck) const;
    // The selected deck's edits into its file (saveTrackEdit); on success they are the saved state.
    SaveResult save(const SaveBase&);
    void revert();

    StemPage& stemPage() { return stems; }
    GridPage& gridPage() { return grids; }
    CuePage& cuePage() { return cuesPage; }
    TagsPage& tagsPage() { return tagPage; }
    // EDIT TAGS: the editor in the TAGS page's place, opened by the window (it holds the library); closed by its own
    // DONE or ◀ TAGS, or by leaving the TAGS page.
    TagEditor& tagEditor() { return editor; }
    void showTagEditor();
    void closeTagEditor();
    // The tags the window wrote into the selected deck's file: its edit holds them as saved.
    void tagsSaved(const juce::StringArray& myTags);
    // The tag editor rewrote `deck`'s file: its edit holds these myTags as saved.
    void tagsSaved(int deck, const juce::StringArray& myTags);

    std::function<void()> onSave;
    std::function<void(const juce::String&)> onStatus;
    std::function<void(double seconds)> onSeek;
    std::function<void(int deck)> onGridEdited;
    // The CUE page edited `deck`'s pads.
    std::function<void(int deck)> onPadsEdited;
    // The TAGS page asks for the selected deck's file to hold these myTags.
    std::function<void(juce::StringArray myTags)> onTagsChanged;
    // The TAGS page's EDIT TAGS.
    std::function<void()> onEditTags;

    void resized() override;

private:
    void showDeck();
    void showEditedTags();
    void edited();

    std::array<std::shared_ptr<const LoadedTrack>, decks> tracks;
    std::array<std::optional<TrackEdit>, decks> edits;
    std::array<HotCues*, decks> padCues{};
    std::array<LoopModel*, decks> padLoops{};
    int selected = 0;
    Page shown = Page::stem;
    StemPage stems;
    GridPage grids;
    CuePage cuesPage;
    TagsPage tagPage;
    TagEditor editor;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TrackPages)
};
