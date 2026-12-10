// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LibraryList.h"

#include "Palette.h"

#include <algorithm>
#include <cmath>

namespace
{
const juce::String dragPrefix = "a3tunes-tracks:";

// Shares of the list's own size.
constexpr float treeShare = 0.13f;          // of the width (the mockup's 250 of 1904)
constexpr float stripLines = 1.7f;          // the strip's height, in rows
constexpr float viewKeyLines = 4.2f;        // a view key's width, in rows
constexpr float searchLines = 14.0f;        // the search's width, in rows
constexpr float stripGapShare = 0.3f;       // the gap between the strip's parts, of a row
constexpr int loadKeyLines = 5;               // a LOAD key's width, in rows
constexpr float rowHeightPerFont = 1.7f;    // of the default font's height
constexpr float textShare = 0.6f;           // of a line
constexpr float cellPaddingShare = 0.35f;   // of a line
constexpr float badgeShare = 0.62f;         // a badge's height, of a line
constexpr float badgeWidthPerSide = 1.25f;  // its width, of its height (two letters share it for AB)
constexpr float badgeCornerShare = 0.2f;    // of its height
constexpr float badgeTextShare = 0.75f;     // of its height
constexpr float loadKeyShare = 0.78f;       // a row's A or B key: its height, of a line
constexpr float loadKeyWidthPerSide = 1.3f; // its width, of its height

juce::String minutesSeconds(double seconds)
{
    if (!(seconds > 0.0))
        return "-";
    const auto whole = (int)std::lround(seconds);
    return juce::String(whole / 60) + ":" + juce::String(whole % 60).paddedLeft('0', 2);
}
} // namespace

// One source in the tree on the left; a header groups the folders or the playlists.
class LibraryList::SourceItem : public juce::TreeViewItem
{
public:
    SourceItem(LibraryList& owner, Source source, int index, juce::String text, bool header = false)
        : owner(owner), source(source), index(index), text(std::move(text)), header(header)
    {
        setDrawsInLeftMargin(false);
    }

    bool mightContainSubItems() override { return header; }
    bool canBeSelected() const override { return !header; }
    juce::String getUniqueName() const override { return text + juce::String((int)source) + juce::String(index); }

    void paintItem(juce::Graphics& g, int width, int height) override
    {
        if (isSelected())
            g.fillAll(palette::outline);
        g.setColour(header ? palette::textDim : palette::text);
        g.setFont(juce::FontOptions((float)height * textShare));
        g.drawFittedText(header ? text.toUpperCase() : text, 0, 0, width, height, juce::Justification::centredLeft, 1);
    }

    void itemSelectionChanged(bool isNowSelected) override
    {
        if (isNowSelected && !header)
            owner.show(source, index);
    }

    bool isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails& details) override
    {
        return source == Source::playlist && !header && isTrackDrag(details.description);
    }

    void itemDropped(const juce::DragAndDropTarget::SourceDetails& details, int) override
    {
        owner.dropTracks(index, details.description);
    }

    Source sourceKind() const { return source; }
    const juce::String& label() const { return text; }
    int sourceIndex() const { return index; }

private:
    LibraryList& owner;
    Source source;
    int index;
    juce::String text;
    bool header;
};

LibraryList::LibraryList()
{
    tree.setRootItemVisible(false);
    tree.setColour(juce::TreeView::backgroundColourId, palette::panel);
    tree.setDefaultOpenness(true);
    addAndMakeVisible(tree);

    searchField.setTextToShowWhenEmpty("Search title, artist, tags", palette::textDim);
    searchField.setColour(juce::TextEditor::backgroundColourId, palette::panel);
    searchField.setColour(juce::TextEditor::textColourId, palette::text);
    searchField.setColour(juce::TextEditor::outlineColourId, palette::outline);
    searchField.onTextChange = [this] {
        search = searchField.getText();
        refreshRows();
    };
    addAndMakeVisible(searchField);

    newPlaylistButton.onClick = [this] {
        if (onNewPlaylist)
            onNewPlaylist();
    };
    addAndMakeVisible(newPlaylistButton);

    for (int deck = 0; deck < (int)loadButtons.size(); ++deck)
    {
        auto& button = loadButtons[(size_t)deck];
        button.setTooltip("Load the highlighted track into deck " + juce::String::charToString((juce::juce_wchar)('A' + deck)));
        button.onClick = [this, deck] { pressLoad(deck); };
        addAndMakeVisible(button);
    }

    const std::array<const char*, 3> viewTips{"Every source: all tracks, the folders, the playlists",
                                              "The playlists alone, the chosen one's tracks beside them",
                                              "Tags: no page yet"};
    for (size_t v = 0; v < viewKeys.size(); ++v)
    {
        auto& key = viewKeys[v];
        key.setWantsKeyboardFocus(false);
        key.setColour(juce::TextButton::buttonColourId, palette::panel);
        key.setColour(juce::TextButton::buttonOnColourId, palette::outline);
        key.setTooltip(viewTips[v]);
        key.onClick = [this, v] { setView((View)v); };
        addAndMakeVisible(key);
    }
    viewKeys[(size_t)View::tags].setEnabled(false);
    viewKeys[(size_t)View::browse].setToggleState(true, juce::dontSendNotification);
    hint.setText("double-click or drag a row onto a deck loads it", juce::dontSendNotification);
    hint.setColour(juce::Label::textColourId, palette::textDim);
    hint.setJustificationType(juce::Justification::centredRight);
    hint.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(hint);

    table.setModel(this);
    table.setColour(juce::ListBox::backgroundColourId, palette::background);
    table.setMultipleSelectionEnabled(true);
    auto& header = table.getHeader();
    const auto flags = juce::TableHeaderComponent::defaultFlags;
    header.addColumn("Title", title, 400, 40, -1, flags);
    header.addColumn("Artist", artist, 300, 40, -1, flags);
    header.addColumn("Length", length, 100, 40, -1, flags);
    header.addColumn("Status", status, 140, 40, -1, flags);
    // The PLAY browser's A and B keys; hidden on the library page (setPlayBrowser).
    header.addColumn("Load", load, 120, 40, -1, flags & ~juce::TableHeaderComponent::sortable);
    header.setColumnVisible(load, false);
    header.setStretchToFitActive(true);
    addAndMakeVisible(table);

    rebuildTree();
}

LibraryList::~LibraryList()
{
    tree.setRootItem(nullptr);
}

void LibraryList::setTracks(const std::vector<IndexedTrack>& newTracks)
{
    tracks = newTracks;
    refreshRows();
}

void LibraryList::setRoots(const juce::Array<juce::File>& newRoots)
{
    roots = newRoots;
    if (source == Source::folder && sourceIndex >= roots.size())
        source = Source::all;
    rebuildTree();
    refreshRows();
}

void LibraryList::setPlaylists(const std::vector<Playlist>& newPlaylists)
{
    playlists = newPlaylists;
    if (source == Source::playlist && sourceIndex >= (int)playlists.size())
        source = Source::all;
    rebuildTree();
    refreshRows();
}

juce::TextButton& LibraryList::viewKey(View v)
{
    return viewKeys[(size_t)v];
}

void LibraryList::setView(View v)
{
    if (v == shownView || !viewKey(v).isEnabled())
        return;
    shownView = v;
    for (size_t k = 0; k < viewKeys.size(); ++k)
        viewKeys[k].setToggleState((View)k == v, juce::dontSendNotification);
    if (v == View::playlist)
        show(playlists.empty() ? Source::all : Source::playlist, playlists.empty() ? -1 : 0);
    else
        show(Source::all, -1);
    rebuildTree();
}

juce::StringArray LibraryList::sourcesShown() const
{
    juce::StringArray out;
    std::function<void(juce::TreeViewItem*)> collect = [&](juce::TreeViewItem* item) {
        if (item == nullptr)
            return;
        if (item->canBeSelected())
            out.add(static_cast<SourceItem*>(item)->label());
        for (int i = 0; i < item->getNumSubItems(); ++i)
            collect(item->getSubItem(i));
    };
    collect(treeRoot.get());
    return out;
}

void LibraryList::rebuildTree()
{
    tree.setRootItem(nullptr);
    if (shownView == View::playlist)
    {
        treeRoot = std::make_unique<SourceItem>(*this, Source::playlist, -1, "Playlists", true);
        for (int i = 0; i < (int)playlists.size(); ++i)
            treeRoot->addSubItem(new SourceItem(*this, Source::playlist, i, playlists[(size_t)i].name));
        tree.setRootItem(treeRoot.get());
        treeRoot->setOpen(true);
        for (int i = 0; i < treeRoot->getNumSubItems(); ++i)
            if (source == Source::playlist && i == sourceIndex)
                treeRoot->getSubItem(i)->setSelected(true, true, juce::dontSendNotification);
        return;
    }
    treeRoot = std::make_unique<SourceItem>(*this, Source::all, -1, "Library", true);
    treeRoot->addSubItem(new SourceItem(*this, Source::all, -1, "All tracks"));
    auto* folders = new SourceItem(*this, Source::folder, -1, "Folders", true);
    for (int i = 0; i < roots.size(); ++i)
        folders->addSubItem(new SourceItem(*this, Source::folder, i, roots[i].getFileName()));
    treeRoot->addSubItem(folders);
    auto* lists = new SourceItem(*this, Source::playlist, -1, "Playlists", true);
    for (int i = 0; i < (int)playlists.size(); ++i)
        lists->addSubItem(new SourceItem(*this, Source::playlist, i, playlists[(size_t)i].name));
    treeRoot->addSubItem(lists);
    tree.setRootItem(treeRoot.get());
    treeRoot->setOpen(true);

    // Mark the shown source without showing it again.
    for (int g = 0; g < treeRoot->getNumSubItems(); ++g)
    {
        auto* group = treeRoot->getSubItem(g);
        auto check = [this](juce::TreeViewItem* item) {
            const auto* sourceItem = dynamic_cast<SourceItem*>(item);
            if (sourceItem != nullptr && item->canBeSelected() && sourceItem->sourceKind() == source
                && (source == Source::all || sourceItem->sourceIndex() == sourceIndex))
                item->setSelected(true, true, juce::dontSendNotification);
        };
        check(group);
        for (int i = 0; i < group->getNumSubItems(); ++i)
            check(group->getSubItem(i));
    }
}

void LibraryList::showAll()
{
    show(Source::all, -1);
}

void LibraryList::showFolder(int root)
{
    if (root >= 0 && root < roots.size())
        show(Source::folder, root);
}

void LibraryList::showPlaylist(int playlist)
{
    if (playlist >= 0 && playlist < (int)playlists.size())
        show(Source::playlist, playlist);
}

void LibraryList::show(Source newSource, int index)
{
    if (newSource == source && index == sourceIndex)
        return;
    source = newSource;
    sourceIndex = index;
    table.deselectAllRows();
    refreshRows();
}

void LibraryList::setSearchText(const juce::String& text)
{
    searchField.setText(text, juce::dontSendNotification);
    search = text;
    refreshRows();
}

void LibraryList::sortBy(int column, bool forwards)
{
    sortColumn = column;
    sortForwards = forwards;
    refreshRows();
    if (column != 0 && table.getHeader().getSortColumnId() != column)
        table.getHeader().setSortColumnId(column, forwards);
}

void LibraryList::refreshRows()
{
    rows.clear();
    if (source == Source::playlist && sourceIndex >= 0 && sourceIndex < (int)playlists.size())
    {
        const auto& entries = playlists[(size_t)sourceIndex].entries;
        for (size_t e = 0; e < entries.size(); ++e)
        {
            const auto track = resolveEntry(tracks, entries[e]);
            IndexedTrack shown;
            if (track < 0)
            {
                shown.info.title = entries[e].title.isNotEmpty() ? entries[e].title
                                                                 : juce::File(entries[e].path).getFileNameWithoutExtension();
                shown.info.artist = entries[e].artist;
            }
            if (matchesSearch(track >= 0 ? tracks[(size_t)track] : shown, search))
                rows.push_back({track, (int)e});
        }
    }
    else
    {
        const auto folder = source == Source::folder && sourceIndex >= 0 && sourceIndex < roots.size()
                                ? roots[sourceIndex]
                                : juce::File();
        for (size_t t = 0; t < tracks.size(); ++t)
            if ((folder == juce::File() || tracks[t].file.isAChildOf(folder)) && matchesSearch(tracks[t], search))
                rows.push_back({(int)t, -1});
    }

    if (sortColumn != 0)
        std::stable_sort(rows.begin(), rows.end(), [this](const Row& a, const Row& b) {
            int order = 0;
            if (sortColumn == length)
            {
                const auto la = a.track >= 0 ? tracks[(size_t)a.track].info.lengthSeconds : 0.0;
                const auto lb = b.track >= 0 ? tracks[(size_t)b.track].info.lengthSeconds : 0.0;
                order = la < lb ? -1 : (lb < la ? 1 : 0);
            }
            else
                order = textOf(a, sortColumn).compareNatural(textOf(b, sortColumn));
            return sortForwards ? order < 0 : order > 0;
        });
    table.updateContent();
    repaint();
}

juce::String LibraryList::textAt(int rowIndex, int column) const
{
    if (rowIndex < 0 || rowIndex >= (int)rows.size())
        return {};
    return textOf(rows[(size_t)rowIndex], column);
}

juce::String LibraryList::textOf(const Row& row, int column) const
{
    if (row.track < 0)
    {
        const auto& entry = playlists[(size_t)sourceIndex].entries[(size_t)row.entry];
        switch (column)
        {
            case title: return entry.title.isNotEmpty() ? entry.title : juce::File(entry.path).getFileNameWithoutExtension();
            case artist: return entry.artist;
            case length: return minutesSeconds(entry.seconds);
            case status: return "missing";
            default: return {};
        }
    }
    const auto& track = tracks[(size_t)row.track];
    switch (column)
    {
        case title: return track.info.title;
        case artist: return track.info.artist;
        case length: return minutesSeconds(track.info.lengthSeconds);
        case status: return statusText(track);
        default: return {};
    }
}

bool LibraryList::rowIsMissing(const Row& row) const
{
    return row.track < 0 || tracks[(size_t)row.track].missing;
}

juce::Rectangle<int> LibraryList::rowBounds(int row) const
{
    if (row < 0 || row >= (int)rows.size())
        return {};
    return table.getRowPosition(row, true).translated(table.getX(), table.getY()).getIntersection(table.getBounds());
}

void LibraryList::selectRow(int row)
{
    table.selectRow(row);
}

int LibraryList::selectedRow() const
{
    return table.getSelectedRow();
}

void LibraryList::openSelected()
{
    openRow(table.getSelectedRow());
}

void LibraryList::openRow(int row)
{
    if (row < 0 || row >= (int)rows.size() || rowIsMissing(rows[(size_t)row]))
        return;
    if (onOpen)
        onOpen(tracks[(size_t)rows[(size_t)row].track].file);
}

void LibraryList::pressLoad(int deck)
{
    const auto row = table.getSelectedRow();
    if (row < 0 || row >= (int)rows.size() || rowIsMissing(rows[(size_t)row]))
        return;
    if (onLoad)
        onLoad(deck, tracks[(size_t)rows[(size_t)row].track].file);
}

juce::var LibraryList::dragDescription(const juce::SparseSet<int>& selected) const
{
    juce::StringArray indices;
    for (int i = 0; i < selected.size(); ++i)
    {
        const auto row = selected[i];
        if (row >= 0 && row < (int)rows.size() && rows[(size_t)row].track >= 0)
            indices.add(juce::String(rows[(size_t)row].track));
    }
    if (indices.isEmpty())
        return {};
    return dragPrefix + indices.joinIntoString(",");
}

bool LibraryList::isTrackDrag(const juce::var& description)
{
    return description.isString() && description.toString().startsWith(dragPrefix);
}

void LibraryList::dropTracks(int playlist, const juce::var& description)
{
    if (playlist < 0 || playlist >= (int)playlists.size())
        return;
    auto indices = trackIndicesOf(description);
    if (!indices.empty() && onAddToPlaylist)
        onAddToPlaylist(playlist, std::move(indices));
}

int LibraryList::lineHeight() const
{
    return juce::roundToInt(juce::FontOptions().getHeight() * rowHeightPerFont);
}

int LibraryList::rowHeight() const
{
    return juce::roundToInt((float)lineHeight() * rowScale);
}

void LibraryList::setDeckLoads(const DeckLoads& newLoads)
{
    if (newLoads == loads)
        return;
    loads = newLoads;
    table.repaint();
}

const IndexedTrack* LibraryList::trackOfRow(int row) const
{
    if (row < 0 || row >= (int)rows.size() || rows[(size_t)row].track < 0)
        return nullptr;
    return &tracks[(size_t)rows[(size_t)row].track];
}

juce::String LibraryList::badgeAt(int row) const
{
    const auto* track = trackOfRow(row);
    return track != nullptr ? loads.badge(track->file) : juce::String();
}

bool LibraryList::rowIsOnADeck(int row) const
{
    return badgeAt(row).isNotEmpty();
}

juce::Rectangle<int> LibraryList::badgeArea(int row) const
{
    const auto cell = cellBounds(row, title);
    if (cell.isEmpty())
        return {};
    const auto line = lineHeight();
    return badgeSlot(cell.getHeight(), line).translated(cell.getX(), cell.getY());
}

// The badge's place in a title cell `height` tall: a square of the text's size, after the padding.
juce::Rectangle<int> LibraryList::badgeSlot(int height, int line)
{
    const auto padding = juce::roundToInt((float)line * cellPaddingShare);
    const auto side = juce::roundToInt((float)line * badgeShare);
    return {padding, (height - side) / 2, juce::roundToInt((float)side * badgeWidthPerSide), side};
}

void LibraryList::setPlayBrowser(bool on)
{
    if (on == playBrowser)
        return;
    playBrowser = on;
    for (auto& button : loadButtons)
        button.setVisible(!on);
    table.getHeader().setColumnVisible(load, on);
    resized();
}

juce::Rectangle<int> LibraryList::rowLoadArea(int row, int deck) const
{
    if (!playBrowser || deck < 0 || deck >= DeckLoads::decks)
        return {};
    const auto cell = cellBounds(row, load);
    if (cell.isEmpty())
        return {};
    const auto line = lineHeight();
    const auto side = juce::roundToInt((float)line * loadKeyShare);
    const auto width = juce::roundToInt((float)side * loadKeyWidthPerSide);
    const auto gap = juce::roundToInt((float)line * cellPaddingShare);
    // B at the cell's right end, A left of it.
    const auto right = cell.getRight() - gap - (DeckLoads::decks - 1 - deck) * (width + gap);
    return {right - width, cell.getCentreY() - side / 2, width, side};
}

void LibraryList::pressRowLoad(int row, int deck)
{
    const auto* track = trackOfRow(row);
    if (track == nullptr || track->missing)
        return;
    table.selectRow(row);
    if (onLoad)
        onLoad(deck, track->file);
}

void LibraryList::setRowScale(float scale)
{
    if (scale == rowScale)
        return;
    rowScale = scale;
    resized();
}

juce::Rectangle<int> LibraryList::cellBounds(int row, int column) const
{
    const auto index = table.getHeader().getIndexOfColumnId(column, true);
    if (row < 0 || row >= (int)rows.size() || index < 0)
        return {};
    return table.getCellPosition(column, row, true).translated(table.getX(), table.getY());
}

std::vector<int> LibraryList::trackIndicesOf(const juce::var& description) const
{
    std::vector<int> indices;
    if (!isTrackDrag(description))
        return indices;
    for (const auto& token : juce::StringArray::fromTokens(description.toString().substring(dragPrefix.length()), ",", ""))
    {
        const auto index = token.getIntValue();
        if (token.containsOnly("0123456789") && index >= 0 && index < (int)tracks.size())
            indices.push_back(index);
    }
    return indices;
}

juce::File LibraryList::fileOfDrag(const juce::var& description) const
{
    const auto indices = trackIndicesOf(description);
    if (indices.empty() || tracks[(size_t)indices.front()].missing)
        return {};
    return tracks[(size_t)indices.front()].file;
}

void LibraryList::cellClicked(int row, int column, const juce::MouseEvent& event)
{
    if (!playBrowser || column != load)
        return;
    const auto at = event.getEventRelativeTo(this).getPosition();
    for (int deck = 0; deck < DeckLoads::decks; ++deck)
        if (rowLoadArea(row, deck).contains(at))
            return pressRowLoad(row, deck);
}

void LibraryList::paint(juce::Graphics& g)
{
    g.fillAll(palette::background);
}

void LibraryList::resized()
{
    auto area = getLocalBounds();
    const auto lineHeight = this->lineHeight();
    const auto gap = juce::roundToInt((float)lineHeight * stripGapShare);
    strip = area.removeFromTop(juce::roundToInt((float)lineHeight * stripLines));
    auto row = strip.reduced(gap / 2);
    for (auto& key : viewKeys)
    {
        key.setBounds(row.removeFromLeft(juce::roundToInt((float)lineHeight * viewKeyLines)));
        row.removeFromLeft(gap);
    }
    row.removeFromLeft(gap);
    searchField.setBounds(row.removeFromLeft(std::min(row.getWidth(), juce::roundToInt((float)lineHeight * searchLines))));
    row.removeFromLeft(gap);
    for (auto it = loadButtons.rbegin(); it != loadButtons.rend(); ++it)
        if (it->isVisible())
            it->setBounds(row.removeFromRight(lineHeight * loadKeyLines).reduced(0, 0));
    hint.setVisible(playBrowser);
    hint.setFont(juce::FontOptions((float)lineHeight * textShare));
    hint.setBounds(row);

    sources = area.removeFromLeft(juce::roundToInt((float)getWidth() * treeShare));
    auto left = sources;
    newPlaylistButton.setBounds(left.removeFromBottom(lineHeight + lineHeight / 2).reduced(lineHeight / 6));
    tree.setBounds(left);
    tree.setIndentSize(lineHeight);
    table.setRowHeight(rowHeight());
    table.getHeader().setSize(area.getWidth(), lineHeight);
    table.setHeaderHeight(lineHeight);
    table.setBounds(area);
}

int LibraryList::getNumRows()
{
    return (int)rows.size();
}

void LibraryList::paintRowBackground(juce::Graphics& g, int row, int, int, bool selected)
{
    if (selected)
        g.fillAll(palette::outline);
    else if (row % 2 == 1)
        g.fillAll(palette::panel);
}

void LibraryList::paintCell(juce::Graphics& g, int row, int column, int width, int height, bool)
{
    if (row < 0 || row >= (int)rows.size())
        return;
    // Sizes follow the font's line, not the row: taller rows (BROWSE) keep the text as it is.
    const auto line = lineHeight();
    if (column == load)
        return paintLoadKeys(g, row, width, height, line);
    const auto missing = rowIsMissing(rows[(size_t)row]);
    const auto text = textAt(row, column);
    const auto dim = missing || rowIsOnADeck(row) || (column == status && text != "ok");
    auto left = juce::roundToInt((float)line * cellPaddingShare);
    const auto right = left;
    if (column == title)
    {
        const auto slot = badgeSlot(height, line);
        paintBadge(g, slot, badgeAt(row));
        left = slot.getRight() + right;
    }
    g.setColour(dim ? palette::textDim : palette::text);
    g.setFont(juce::FontOptions((float)line * textShare));
    g.drawFittedText(text, left, 0, width - left - right, height,
                     column == length ? juce::Justification::centredRight : juce::Justification::centredLeft, 1);
}

// "A" in the selected deck's orange, "B" in light grey; "AB" as the two side by side.
void LibraryList::paintBadge(juce::Graphics& g, juce::Rectangle<int> slot, const juce::String& badge)
{
    if (badge.isEmpty())
        return;
    const auto letters = badge.length();
    auto area = slot.toFloat();
    const auto each = area.getWidth() / (float)letters;
    for (int i = 0; i < letters; ++i)
    {
        const auto letter = badge.substring(i, i + 1);
        const auto box = area.removeFromLeft(each).reduced(letters > 1 ? 1.0f : 0.0f, 0.0f);
        g.setColour(letter == "A" ? palette::deckA : palette::deckB);
        g.fillRoundedRectangle(box, box.getHeight() * badgeCornerShare);
        g.setColour(palette::background);
        g.setFont(juce::FontOptions(box.getHeight() * badgeTextShare, juce::Font::bold));
        g.drawText(letter, box, juce::Justification::centred);
    }
}

void LibraryList::paintLoadKeys(juce::Graphics& g, int row, int width, int height, int line)
{
    if (!playBrowser || rowIsMissing(rows[(size_t)row]))
        return;
    const auto cell = cellBounds(row, load);
    for (int deck = 0; deck < DeckLoads::decks; ++deck)
    {
        // The key's place in the cell's own coordinates.
        const auto key = rowLoadArea(row, deck).translated(-cell.getX(), -cell.getY()).toFloat();
        if (key.isEmpty() || key.getRight() > (float)width || key.getBottom() > (float)height)
            continue;
        g.setColour(palette::panel);
        g.fillRoundedRectangle(key, key.getHeight() * badgeCornerShare);
        g.setColour(palette::outline);
        g.drawRoundedRectangle(key, key.getHeight() * badgeCornerShare, 1.0f);
        g.setColour(palette::text);
        g.setFont(juce::FontOptions((float)line * textShare, juce::Font::bold));
        g.drawText(juce::String::charToString((juce::juce_wchar)('A' + deck)), key, juce::Justification::centred);
    }
}

void LibraryList::sortOrderChanged(int column, bool forwards)
{
    if (column == sortColumn && forwards == sortForwards)
        return;
    sortColumn = column;
    sortForwards = forwards;
    refreshRows();
}

void LibraryList::cellDoubleClicked(int row, int, const juce::MouseEvent&)
{
    openRow(row);
}

void LibraryList::returnKeyPressed(int lastRowSelected)
{
    openRow(lastRowSelected);
}

juce::var LibraryList::getDragSourceDescription(const juce::SparseSet<int>& selected)
{
    return dragDescription(selected);
}
