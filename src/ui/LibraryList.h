// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeckLoads.h"
#include "LibraryIndex.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <vector>

// The library as rekordbox and Traktor show one: a tree of sources on the left (All tracks, the
// folders, the playlists), a search field, and a table with sortable columns. Tracks dragged from
// the table onto a playlist are added to it; a playlist shows its own order until a column is
// clicked. Double click or Return opens a track (into the selected deck); LOAD A and LOAD B load the
// highlighted one into that deck. A track on a deck carries that deck's badge (A orange, B light grey)
// and is drawn dimmed. One list serves the library page and the PLAY page's browser: there
// (setPlayBrowser) LOAD A and LOAD B become small A and B keys at each row's right, and BROWSE makes
// the rows taller (setRowScale); selection, search and sort are the list's own, so they stay.
// Over sources and table a strip (mockup play-mirrored, 2026-12-09): BROWSE | PLAYLIST | TAGS, the search,
// and a line saying how a row gets onto a deck. BROWSE lists every source, PLAYLIST the playlists alone
// (the first one's tracks shown); TAGS has no page yet, its key dimmed.
class LibraryList : public juce::Component,
                    public juce::DragAndDropContainer,
                    private juce::TableListBoxModel
{
public:
    enum Column
    {
        title = 1,
        artist,
        length,
        status,
        load // the PLAY browser's A and B keys
    };

    LibraryList();
    ~LibraryList() override;

    void setTracks(const std::vector<IndexedTrack>&);
    void setRoots(const juce::Array<juce::File>&);
    void setPlaylists(const std::vector<Playlist>&);

    void showAll();
    void showFolder(int root);
    void showPlaylist(int playlist);
    void setSearchText(const juce::String&);
    // Column 0 restores the source's own order (a playlist's, or by path).
    void sortBy(int column, bool forwards);

    std::function<void(const juce::File&)> onOpen;
    std::function<void(int deck, const juce::File&)> onLoad;
    std::function<void(int playlist, std::vector<int> trackIndices)> onAddToPlaylist;
    std::function<void()> onNewPlaylist;

    int rowCount() const { return (int)rows.size(); }
    juce::String textAt(int row, int column) const;
    juce::Rectangle<int> rowBounds(int row) const;
    void selectRow(int row);
    int selectedRow() const;
    void openSelected();
    void openRow(int row);
    // LOAD A (0) / LOAD B (1): the highlighted track into that deck; nothing without one.
    void pressLoad(int deck);
    juce::Rectangle<int> loadArea(int deck) const { return loadButtons[(size_t)deck].getBounds(); }
    const juce::TextButton& loadKey(int deck) const { return loadButtons[(size_t)deck]; }

    // Which track is on which deck: their rows get the badge and are drawn dimmed.
    void setDeckLoads(const DeckLoads&);
    const DeckLoads& deckLoads() const { return loads; }
    // "A", "B", "AB" or empty: the badge of a row.
    juce::String badgeAt(int row) const;
    // Where a row's badge is drawn, at the left of its title's cell, in the list's coordinates.
    juce::Rectangle<int> badgeArea(int row) const;
    bool rowIsOnADeck(int row) const;

    enum class View
    {
        browse,
        playlist,
        tags
    };
    // A view without a page (TAGS) changes nothing.
    void setView(View);
    View view() const { return shownView; }
    juce::TextButton& viewKey(View);
    const juce::TextEditor& searchBox() const { return searchField; }
    // The strip across the top; the sources under it at the left; the table at the right.
    juce::Rectangle<int> stripArea() const { return strip; }
    juce::Rectangle<int> sourcesArea() const { return sources; }
    juce::Rectangle<int> tableArea() const { return table.getBounds(); }
    // The sources the tree lists that can be chosen, top to bottom (headers left out).
    juce::StringArray sourcesShown() const;

    // The PLAY page's browser: the row's own A and B keys instead of LOAD A and LOAD B over the table.
    void setPlayBrowser(bool);
    bool isPlayBrowser() const { return playBrowser; }
    // A row's A (0) or B (1) key, in the list's coordinates; empty outside the PLAY browser.
    juce::Rectangle<int> rowLoadArea(int row, int deck) const;
    // A row's key pressed: the row is highlighted and its track loaded into that deck.
    void pressRowLoad(int row, int deck);
    // Rows `scale` times the usual height (BROWSE: for the finger); the text keeps its size.
    void setRowScale(float scale);
    int rowHeight() const;
    // A cell in the list's coordinates.
    juce::Rectangle<int> cellBounds(int row, int column) const;
    // The first track a drag of these rows carries (none: a missing one, or not a drag of tracks).
    juce::File fileOfDrag(const juce::var& description) const;

    // What a drag of these table rows carries, and what a drop of it on a playlist does.
    juce::var dragDescription(const juce::SparseSet<int>& rows) const;
    void dropTracks(int playlist, const juce::var& description);
    static bool isTrackDrag(const juce::var& description);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    enum class Source
    {
        all,
        folder,
        playlist
    };

    struct Row
    {
        int track = -1; // index into tracks; -1 for a playlist entry no track matches
        int entry = -1; // index into the shown playlist's entries, else -1
    };

    class SourceItem;

    void show(Source, int index);
    void refreshRows();
    void rebuildTree();
    bool rowIsMissing(const Row&) const;
    juce::String textOf(const Row&, int column) const;
    int lineHeight() const;
    const IndexedTrack* trackOfRow(int row) const;
    std::vector<int> trackIndicesOf(const juce::var& description) const;
    static juce::Rectangle<int> badgeSlot(int height, int line);
    static void paintBadge(juce::Graphics&, juce::Rectangle<int> slot, const juce::String& badge);
    void paintLoadKeys(juce::Graphics&, int row, int width, int height, int line);

    // TableListBoxModel
    int getNumRows() override;
    void paintRowBackground(juce::Graphics&, int row, int width, int height, bool selected) override;
    void paintCell(juce::Graphics&, int row, int column, int width, int height, bool selected) override;
    void sortOrderChanged(int column, bool forwards) override;
    void cellClicked(int row, int column, const juce::MouseEvent&) override;
    void cellDoubleClicked(int row, int column, const juce::MouseEvent&) override;
    void returnKeyPressed(int lastRowSelected) override;
    juce::var getDragSourceDescription(const juce::SparseSet<int>& rows) override;

    std::vector<IndexedTrack> tracks;
    juce::Array<juce::File> roots;
    std::vector<Playlist> playlists;
    Source source = Source::all;
    int sourceIndex = -1;
    juce::String search;
    int sortColumn = 0;
    bool sortForwards = true;
    std::vector<Row> rows;
    DeckLoads loads;
    bool playBrowser = false;
    float rowScale = 1.0f;
    View shownView = View::browse;
    juce::Rectangle<int> strip, sources;

    juce::TreeView tree;
    std::unique_ptr<juce::TreeViewItem> treeRoot;
    juce::TextEditor searchField;
    juce::TextButton newPlaylistButton{"New playlist"};
    std::array<juce::TextButton, 2> loadButtons{juce::TextButton{"LOAD A"}, juce::TextButton{"LOAD B"}};
    juce::TableListBox table;
    std::array<juce::TextButton, 3> viewKeys{juce::TextButton{"BROWSE"}, juce::TextButton{"PLAYLIST"},
                                             juce::TextButton{"TAGS"}};
    juce::Label hint;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LibraryList)
};
