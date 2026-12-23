// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "DeckLoads.h"
#include "LibraryColumns.h"
#include "LibraryIndex.h"
#include "ListRow.h"
#include "OnScreenKeyboard.h"
#include "RowHover.h"
#include "TagFilterPanel.h"
#include "Tags.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

// The library as rekordbox and Traktor show one: a tree of sources on the left (All tracks, the
// folders, the playlists), a search field, and a table with sortable columns. Tracks dragged from
// the table onto a playlist are added to it; a playlist shows its own order until a column is
// clicked. Double click or Return opens a track (into the selected deck); a deck's LOAD key loads the
// highlighted one into that deck, and a row dragged onto a deck loads it there. A track on a deck carries that deck's badge (A orange, B light grey)
// and is drawn dimmed. One list serves the library page and the PLAY page's browser: there
// (setPlayBrowser) BROWSE makes the rows taller (setRowScale); selection, search and sort are the list's own, so they stay.
// Over sources and table a strip (mockup play-mirrored, 2026-12-09): BROWSE | PLAYLIST | TAGS, the search,
// and a line saying how a row gets onto a deck. BROWSE lists every source, PLAYLIST the playlists alone
// (the first one's tracks shown); TAGS (mockup tunes-tags-2026-12-17, 2b) is the tag filter: the chips on the left
// (TagFilterPanel), over the table the big count "n of N tracks", the active filter and CLEAR. The filter is one
// state of the list (the one library the window has), so it holds on every view: BROWSE and PLAYLIST show its rows
// narrowed and the strip's hint line says by what.
// 2026-12-20: BROWSE's tree shows the folders' sub-folders as a tree (a folder lists its own files; All tracks is
// everything) and a TAGS branch (each group's tags; a click on one is a tap on its chip). A right click on the
// table's header offers every column (LibraryColumns.h). REFRESH asks for a rescan. A double click on a playlist's
// name renames it in place, with the tag editor's on-screen keyboard; NEW PLAYLIST starts its playlist that way.
class LibraryList : public juce::Component,
                    public juce::DragAndDropContainer,
                    private juce::TableListBoxModel
{
public:
    // The columns the window and the tests name most; every column is a librarycolumns::Id.
    enum Column
    {
        title = librarycolumns::title,
        artist = librarycolumns::artist,
        length = librarycolumns::length,
        status = librarycolumns::status
    };

    LibraryList();
    ~LibraryList() override;

    void setTracks(const std::vector<IndexedTrack>&);
    void setRoots(const juce::Array<juce::File>&);
    void setPlaylists(const std::vector<Playlist>&);

    void showAll();
    void showFolder(int root);
    // Any folder: its own files.
    void showFolder(const juce::File& folder);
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
    // The row of `file`, selected and scrolled to; false when the shown rows (source, search, filter) hold none.
    bool selectFile(const juce::File&);
    int selectedRow() const;
    void openSelected();
    void openRow(int row);
    // A deck's LOAD key (0 = A, 1 = B): the highlighted track into that deck; nothing without one. The list has
    // no load keys of its own (2026-12-12): a deck's tile has its LOAD.
    void pressLoad(int deck);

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

    // The tree's items by key: "all", "folders", "folder:<path>", "playlists", "playlist:<n>", "tags",
    // "tags:<group>", "tag:<tag>". Null when the view does not show it.
    juce::TreeViewItem* treeItem(const juce::String& key) const;
    // What a click and a double click on an item do (a tap on a touch screen is a click).
    void clickTreeItem(const juce::String& key);
    void doubleClickTreeItem(const juce::String& key);
    // The keys of the open folders and tag groups: given at start, told on every change (the settings keep them).
    void setOpenNodes(const juce::StringArray& keys);
    const juce::StringArray& openNodes() const { return openKeys; }
    std::function<void(juce::StringArray)> onOpenNodesChanged;

    // The table's columns: those shown, in the menu's order; given at start, told on every change.
    void setShownColumns(const juce::Array<int>& ids);
    juce::Array<int> shownColumns() const;
    std::function<void(juce::Array<int>)> onColumnsChanged;
    // The header's right-click menu: every column, ticked when shown.
    juce::PopupMenu headerMenu() const;
    // A pick in that menu: the column shown or hidden (never the last one).
    void chooseColumn(int id);

    // REFRESH, in the strip: every folder looked through again.
    juce::TextButton& refreshKey() { return refreshButton; }
    std::function<void()> onRefresh;

    // A playlist's rename, in place over its name in the tree, with the on-screen keyboard over the table.
    juce::TextButton& newPlaylistKey() { return newPlaylistButton; }
    void startRename(int playlist);
    bool isRenaming() const { return renaming >= 0; }
    // Refused here when playlistNameProblem says so, else asked of the window: its answer is empty when it renamed,
    // else why not; editing goes on until a name is taken or the rename is cancelled.
    void confirmRename();
    void cancelRename();
    juce::TextEditor& renameField() { return nameField; }
    OnScreenKeyboard& renameKeyboard() { return keyboardPanel; }
    std::function<juce::String(int playlist, const juce::String& name)> onRenamePlaylist;

    // The tag filter: the vocabulary's groups (and "My tags" of the tracks' free tags), one chip a tag.
    void setVocabulary(const tags::Vocabulary&);
    void toggleTag(const juce::String& tag);
    void clearTags();
    const tags::Filter& tagFilter() const { return filter; }
    TagFilterPanel& tagPanel() { return tagChips; }
    juce::Viewport& tagPanelScroller() { return tagScroller; }
    juce::TextButton& clearKey() { return clearButton; }
    // "n of N tracks": the tracks the filter leaves of the library's.
    juce::String countText() const;
    // "Deep House or Melodic and Peak"; empty without a filter.
    juce::String filterText() const;
    // The TAGS view's count over the table.
    juce::Rectangle<int> countArea() const { return countBox; }
    juce::String hintText() const { return hint.getText(); }

    // ANALYZE, at the strip's right end (on the library page and in the PLAY browser): the selected tracks to the
    // analyze job; greyed without a selection.
    juce::TextButton& analyzeKey() { return analyzeButton; }
    std::function<void(juce::Array<juce::File>)> onAnalyze;
    void pressAnalyze();
    // The selected rows' files, in row order, missing ones left out.
    juce::Array<juce::File> selectedFiles() const;
    // The shown rows' files, in row order (source, search, filter and sort applied), missing ones left out; a track
    // twice in a playlist is there twice.
    juce::Array<juce::File> shownFiles() const;

    // The shown rows' files a deck can mix by stems (a readable set with all of them), in row order: what the Auto-DJ
    // plays. A row the DJ picked is counted among the rows of its file.
    juce::Array<juce::File> shownStemSets() const;
    struct PickedRow
    {
        juce::File file;
        int occurrence = 0; // which of the shown rows with this file, from the top
    };
    // The one selected row; none without one, or with several.
    std::optional<PickedRow> pickedRow() const;
    // The DJ chose one row (a click, the arrow keys); never told of a selection the list or the window makes itself.
    std::function<void(const PickedRow&)> onPick;
    // The shown rows are new ones, or in another order.
    std::function<void()> onRowsChanged;

    // MIX NOW, AUTO-DJ and its play mode, in the strip left of REFRESH; what they do is the window's.
    juce::TextButton& autoDjKey() { return autoDjButton; }
    juce::TextButton& autoDjModeKey() { return autoDjModeButton; }
    juce::TextButton& mixNowKey() { return mixNowButton; }
    std::function<void()> onAutoDj, onAutoDjMode, onMixNow;
    struct AutoDjState
    {
        bool on = false;
        juce::String keyText{"AUTO-DJ"}; // or how far the mix is
        juce::String modeText;
        juce::String notice; // why it does not go on: in the hint line, before the next track
        juce::File next;     // none: no file
        int nextOccurrence = 0;
        bool canMixNow = false, mixNowArmed = false;
    };
    void showAutoDj(const AutoDjState&);
    // The lit half of the beat an armed MIX NOW blinks on; asked for at every refresh.
    void showMixNowBeat(bool beatOn);
    // The next track's row, with the NEXT badge in its title's cell.
    bool isNextRow(int row) const;
    juce::Rectangle<int> nextBadgeArea(int row) const;

    // The PLAY page's browser: the hint line (and taller rows with setRowScale).
    void setPlayBrowser(bool);
    bool isPlayBrowser() const { return playBrowser; }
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

    // The rows under the mouse.
    RowHover& tableHover() { return hoveredTrack; }
    RowHover& treeHover() { return hoveredSource; }

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    enum class Source
    {
        all,
        folder,
        playlist,
        tag,   // a TAGS branch's tag: never shown, a click toggles it in the filter
        header // a header or a tag group: opens and closes
    };

    struct Row
    {
        int track = -1; // index into tracks (a playlist entry no present track matches is not a row)
        int entry = -1; // index into the shown playlist's entries, else -1
        juce::File file = {}; // the track's: `tracks` may be new ones when the rows are made again
    };

    class SourceItem;
    class HiddenRoot;
    class Header;

    void show(Source, int index, const juce::File& folder = {});
    void refreshRows();
    std::vector<Row> selectedRows() const;
    void selectAgain(const std::vector<Row>& wereSelected);
    void rebuildTree();
    void addFolderItems(juce::TreeViewItem& parent);
    void addTagItems(juce::TreeViewItem& parent);
    void addPlaylistItems(juce::TreeViewItem& parent);
    SourceItem* addItem(juce::TreeViewItem& parent, Source, int index, const juce::String& text, const juce::String& key,
                        const juce::File& folder = {});
    void markShownSource();
    juce::Array<juce::File> sourceFolders() const;
    void opennessChanged(const juce::String& key, bool open);
    void itemClicked(SourceItem&);
    void itemDoubleClicked(SourceItem&);
    void showColumns();
    void showRenameProblem(const juce::String&);
    void endRename();
    void placeRename();
    bool rowIsMissing(const Row&) const;
    listrow::Face faceOfRow(int row, bool selected) const;
    juce::String textOf(const Row&, int column) const;
    int lineHeight() const;
    const IndexedTrack* trackOfRow(int row) const;
    std::vector<int> trackIndicesOf(const juce::var& description) const;
    static juce::Rectangle<int> badgeSlot(int height, int line);
    static juce::Rectangle<int> nextBadgeSlot(int height, int line);
    static void paintNextBadge(juce::Graphics&, juce::Rectangle<int> slot);
    juce::String autoDjHint() const;
    void tellPick();
    static void paintBadge(juce::Graphics&, juce::Rectangle<int> slot, const juce::String& badge);
    bool passesTags(const Row&) const;
    // True when the groups changed (the TAGS branch is made again).
    bool refreshTags();
    void fitTagPanel();
    void showHint();
    void paintCount(juce::Graphics&) const;

    // TableListBoxModel
    int getNumRows() override;
    void paintRowBackground(juce::Graphics&, int row, int width, int height, bool selected) override;
    void paintCell(juce::Graphics&, int row, int column, int width, int height, bool selected) override;
    void sortOrderChanged(int column, bool forwards) override;
    void cellDoubleClicked(int row, int column, const juce::MouseEvent&) override;
    void cellClicked(int row, int column, const juce::MouseEvent&) override;
    void selectedRowsChanged(int lastRowSelected) override;
    void returnKeyPressed(int lastRowSelected) override;
    juce::var getDragSourceDescription(const juce::SparseSet<int>& rows) override;

    std::vector<IndexedTrack> tracks;
    juce::Array<juce::File> roots;
    std::vector<Playlist> playlists;
    Source source = Source::all;
    int sourceIndex = -1;
    juce::File shownFolder; // Source::folder's
    juce::StringArray openKeys;
    bool rebuilding = false; // the tree's items are being made: their openness is the stored one, not news
    juce::Array<int> columnsShown = librarycolumns::shownAtFirst();
    int renaming = -1;          // the playlist whose name is edited
    juce::String renameProblem; // why the last name was refused
    juce::String search;
    int sortColumn = 0;
    bool sortForwards = true;
    std::vector<Row> rows;
    DeckLoads loads;
    bool playBrowser = false;
    float rowScale = 1.0f;
    View shownView = View::browse;
    juce::Rectangle<int> strip, sources, countBox;
    tags::Vocabulary vocabulary;
    tags::Filter filter;
    std::vector<tags::Group> filterGroups;    // the vocabulary's and My tags
    std::vector<juce::StringArray> trackTags; // each track's myTags, in `tracks` order

    juce::TreeView tree;
    std::unique_ptr<juce::TreeViewItem> treeRoot;
    juce::TextEditor searchField;
    juce::TextButton newPlaylistButton{"New playlist"};
    juce::TableListBox table;
    RowHover hoveredSource{tree}, hoveredTrack{table};
    std::array<juce::TextButton, 3> viewKeys{juce::TextButton{"BROWSE"}, juce::TextButton{"PLAYLIST"},
                                             juce::TextButton{"TAGS"}};
    juce::Label hint;
    TagFilterPanel tagChips;
    juce::Viewport tagScroller; // review M5: the panel as tall as its chips, scrolled
    juce::TextButton clearButton{"CLEAR"};
    juce::TextButton analyzeButton{"ANALYZE"};
    juce::TextButton refreshButton{"REFRESH"};
    juce::TextButton autoDjButton{"AUTO-DJ"}, autoDjModeButton, mixNowButton{"MIX NOW"};
    AutoDjState autoDj;
    int nextRow = -1;          // autoDj.next's row now
    bool selectingItself = false; // the selection moves without the DJ
    void findNextRow();
    juce::TextEditor nameField;
    OnScreenKeyboard keyboardPanel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LibraryList)
};
