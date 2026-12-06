// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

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
// highlighted one into that deck.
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
        status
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
    void openSelected();
    void openRow(int row);
    // LOAD A (0) / LOAD B (1): the highlighted track into that deck; nothing without one.
    void pressLoad(int deck);
    juce::Rectangle<int> loadArea(int deck) const { return loadButtons[(size_t)deck].getBounds(); }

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
    int rowHeight() const;

    // TableListBoxModel
    int getNumRows() override;
    void paintRowBackground(juce::Graphics&, int row, int width, int height, bool selected) override;
    void paintCell(juce::Graphics&, int row, int column, int width, int height, bool selected) override;
    void sortOrderChanged(int column, bool forwards) override;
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

    juce::TreeView tree;
    std::unique_ptr<juce::TreeViewItem> treeRoot;
    juce::TextEditor searchField;
    juce::TextButton newPlaylistButton{"New playlist"};
    std::array<juce::TextButton, 2> loadButtons{juce::TextButton{"LOAD A"}, juce::TextButton{"LOAD B"}};
    juce::TableListBox table;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LibraryList)
};
