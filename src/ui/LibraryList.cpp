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
constexpr float rowHeightPerFont = 1.7f;    // of the default font's height
constexpr float textShare = 0.6f;           // of a line
constexpr float cellPaddingShare = 0.35f;   // of a line
constexpr float badgeShare = 0.62f;         // a badge's height, of a line
constexpr float badgeWidthPerSide = 1.25f;  // its width, of its height (two letters share it for AB)
constexpr float badgeCornerShare = 0.2f;    // of its height
constexpr float badgeTextShare = 0.75f;     // of its height
// The TAGS view (mockup 2b): the chips' share of the width, the count's row over the table, in rows.
constexpr float tagPanelShare = 0.57f;
constexpr float countLines = 2.6f;
constexpr float countNumberLines = 1.7f;   // the big number's height
constexpr float countWordLines = 0.62f;    // "of N" and "tracks"
constexpr float filterTextLines = 0.75f;   // the active filter
constexpr float clearKeyLines = 3.6f;      // CLEAR's width
constexpr float analyzeKeyLines = 4.2f;    // ANALYZE's width, as a view key's
const juce::String defaultHint = "double-click a row, drag it onto a deck, or press LOAD under a deck";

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

    const std::array<const char*, 3> viewTips{"Every source: all tracks, the folders, the playlists",
                                              "The playlists alone, the chosen one's tracks beside them",
                                              "Filter the library by its tags"};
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
    viewKeys[(size_t)View::browse].setToggleState(true, juce::dontSendNotification);
    hint.setText(defaultHint, juce::dontSendNotification);
    hint.setColour(juce::Label::textColourId, palette::textDim);
    hint.setJustificationType(juce::Justification::centredRight);
    hint.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(hint);

    tagChips.onToggle = [this](const juce::String& tag) { toggleTag(tag); };
    tagScroller.setScrollBarsShown(true, false);
    tagScroller.setViewedComponent(&tagChips, false);
    addChildComponent(tagScroller);
    clearButton.setWantsKeyboardFocus(false);
    clearButton.setColour(juce::TextButton::buttonColourId, palette::key);
    clearButton.setTooltip("Every tag off: the whole library again");
    clearButton.onClick = [this] { clearTags(); };
    addChildComponent(clearButton);
    analyzeButton.setWantsKeyboardFocus(false);
    analyzeButton.setColour(juce::TextButton::buttonColourId, palette::key);
    analyzeButton.setTooltip("Analyse the selected tracks on the separation server: beats, tempo and events, then "
                             "their 3D events and hot cues on free pads; SHIFT analyses analysed ones again");
    analyzeButton.setEnabled(false);
    analyzeButton.onClick = [this] { pressAnalyze(); };
    addAndMakeVisible(analyzeButton);

    table.setModel(this);
    table.setColour(juce::ListBox::backgroundColourId, palette::background);
    table.setMultipleSelectionEnabled(true);
    auto& header = table.getHeader();
    const auto flags = juce::TableHeaderComponent::defaultFlags;
    header.addColumn("Title", title, 400, 40, -1, flags);
    header.addColumn("Artist", artist, 300, 40, -1, flags);
    header.addColumn("Length", length, 100, 40, -1, flags);
    header.addColumn("Status", status, 140, 40, -1, flags);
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
    trackTags.clear();
    for (const auto& track : tracks)
        trackTags.push_back(track.myTags);
    refreshTags();
    refreshRows();
}

void LibraryList::setVocabulary(const tags::Vocabulary& newVocabulary)
{
    vocabulary = newVocabulary;
    refreshTags();
    refreshRows();
}

// The groups the chips stand in (the free tags change with the tracks).
void LibraryList::refreshTags()
{
    auto groups = tags::filterGroups(vocabulary, trackTags);
    const auto same = groups.size() == filterGroups.size()
                      && std::equal(groups.begin(), groups.end(), filterGroups.begin(),
                                    [](const tags::Group& a, const tags::Group& b) {
                                        return a.name == b.name && a.tags == b.tags && a.colour == b.colour;
                                    });
    if (same)
        return;
    filterGroups = std::move(groups);
    tagChips.setGroups(filterGroups);
    fitTagPanel();
}

// The panel as wide as the scroller (less its bar when the chips need more than its height), as tall as its chips.
void LibraryList::fitTagPanel()
{
    const auto view = tagScroller.getHeight();
    const auto full = tagScroller.getWidth();
    const auto natural = tagChips.naturalHeight(full);
    const auto width = std::max(0, full - (natural > view ? tagScroller.getScrollBarThickness() : 0));
    tagChips.setSize(width, std::max(view, tagChips.naturalHeight(width)));
}

void LibraryList::toggleTag(const juce::String& tag)
{
    filter.toggle(tag);
    refreshRows();
}

void LibraryList::clearTags()
{
    if (!filter.active())
        return;
    filter.clear();
    refreshRows();
}

juce::String LibraryList::countText() const
{
    return juce::String(filter.count(trackTags, filterGroups)) + " of " + juce::String((int)tracks.size()) + " tracks";
}

juce::String LibraryList::filterText() const
{
    return filter.describe(filterGroups);
}

bool LibraryList::passesTags(const Row& row) const
{
    if (!filter.active())
        return true;
    return row.track >= 0 && filter.matches(trackTags[(size_t)row.track], filterGroups);
}

// BROWSE and PLAYLIST under a filter say so; else the PLAY browser's line about loading.
void LibraryList::showHint()
{
    const auto filtered = filter.active() && shownView != View::tags;
    hint.setText(filtered ? "Tags: " + filterText() + "  (" + countText() + ")" : defaultHint, juce::dontSendNotification);
    hint.setColour(juce::Label::textColourId, filtered ? palette::selected : palette::textDim);
    hint.setVisible(playBrowser || filtered);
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
    showHint();
    resized();
    repaint();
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
            const Row row{track, (int)e};
            if (matchesSearch(track >= 0 ? tracks[(size_t)track] : shown, search) && passesTags(row))
                rows.push_back(row);
        }
    }
    else
    {
        const auto folder = source == Source::folder && sourceIndex >= 0 && sourceIndex < roots.size()
                                ? roots[sourceIndex]
                                : juce::File();
        for (size_t t = 0; t < tracks.size(); ++t)
            if ((folder == juce::File() || tracks[t].file.isAChildOf(folder)) && matchesSearch(tracks[t], search)
                && passesTags({(int)t, -1}))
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
    tagChips.show(filter, trackTags);
    fitTagPanel();
    showHint();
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
        case status: return statusColumnText(track);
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

juce::Array<juce::File> LibraryList::selectedFiles() const
{
    juce::Array<juce::File> files;
    const auto selected = table.getSelectedRows();
    for (int i = 0; i < selected.size(); ++i)
    {
        const auto row = selected[i];
        if (row >= 0 && row < (int)rows.size() && !rowIsMissing(rows[(size_t)row]))
            files.addIfNotAlreadyThere(tracks[(size_t)rows[(size_t)row].track].file);
    }
    return files;
}

void LibraryList::pressAnalyze()
{
    const auto files = selectedFiles();
    if (!files.isEmpty() && onAnalyze)
        onAnalyze(files);
}

void LibraryList::selectedRowsChanged(int)
{
    analyzeButton.setEnabled(!selectedFiles().isEmpty());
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
    resized();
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

void LibraryList::paint(juce::Graphics& g)
{
    g.fillAll(palette::background);
    if (shownView == View::tags)
        paintCount(g);
}

// "14 of 212 tracks | Deep House or Melodic and Peak" (mockup 2b), CLEAR at its right end.
void LibraryList::paintCount(juce::Graphics& g) const
{
    const auto line = (float)lineHeight();
    auto area = countBox.reduced(juce::roundToInt(line * stripGapShare * 2.0f), 0);
    area.removeFromRight(clearButton.getWidth() + juce::roundToInt(line * stripGapShare));
    const juce::Font big(juce::FontOptions(line * countNumberLines, juce::Font::bold));
    const auto number = juce::String(filter.count(trackTags, filterGroups));
    g.setFont(big);
    g.setColour(palette::selected);
    // A little more than the text: drawText leaves out a glyph that does not fit whole.
    const auto numberWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(big, number) + line * 0.5f);
    g.drawText(number, area.removeFromLeft(numberWidth), juce::Justification::centredLeft, false);
    area.removeFromLeft(juce::roundToInt(line * 0.4f));
    const juce::Font small(juce::FontOptions(line * countWordLines));
    const auto words = area.removeFromLeft(juce::roundToInt(line * 3.2f));
    g.setFont(small);
    g.setColour(palette::textDim);
    g.drawText("of " + juce::String((int)tracks.size()), words.withTrimmedBottom(words.getHeight() / 2),
               juce::Justification::bottomLeft, false);
    g.drawText("tracks", words.withTrimmedTop(words.getHeight() / 2), juce::Justification::topLeft, false);
    g.setColour(palette::outline);
    g.fillRect(area.removeFromLeft(1).reduced(0, juce::roundToInt(line * 0.4f)));
    area.removeFromLeft(juce::roundToInt(line * 0.8f));
    g.setFont(juce::FontOptions(line * filterTextLines, juce::Font::bold));
    g.setColour(palette::text);
    g.drawFittedText(filter.active() ? filterText() : juce::String("every track: tap a tag to narrow"), area,
                     juce::Justification::centredLeft, 1, 0.8f);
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
    analyzeButton.setVisible(!playBrowser); // the library page's, not the PLAY browser's
    if (!playBrowser)
    {
        analyzeButton.setBounds(row.removeFromRight(juce::roundToInt((float)lineHeight * analyzeKeyLines)));
        row.removeFromRight(gap);
    }
    showHint();
    hint.setFont(juce::FontOptions((float)lineHeight * textShare));
    hint.setBounds(row);

    const auto tagsView = shownView == View::tags;
    tree.setVisible(!tagsView);
    newPlaylistButton.setVisible(!tagsView);
    tagScroller.setVisible(tagsView);
    clearButton.setVisible(tagsView);
    tagChips.setLineHeight(lineHeight);
    if (tagsView)
    {
        sources = {};
        tagScroller.setBounds(area.removeFromLeft(juce::roundToInt((float)getWidth() * tagPanelShare)));
        tagScroller.setScrollBarThickness(std::max(1, juce::roundToInt((float)lineHeight * 0.35f)));
        fitTagPanel();
        area.removeFromLeft(gap);
        countBox = area.removeFromTop(juce::roundToInt((float)lineHeight * countLines));
        clearButton.setBounds(countBox.withLeft(countBox.getRight() - juce::roundToInt((float)lineHeight * clearKeyLines))
                                  .reduced(gap));
    }
    else
    {
        countBox = {};
        sources = area.removeFromLeft(juce::roundToInt((float)getWidth() * treeShare));
    }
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
