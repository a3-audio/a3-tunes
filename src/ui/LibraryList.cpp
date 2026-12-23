// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "LibraryList.h"

#include "ListRow.h"
#include "Palette.h"
#include "TunesLook.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <map>
#include <utility>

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
constexpr float refreshKeyLines = 4.2f;     // REFRESH's width, as ANALYZE's
constexpr float autoDjKeyLines = 4.6f;      // AUTO-DJ's
constexpr float autoDjModeLines = 6.0f;     // its mode's: REPEAT ALL
constexpr float mixNowKeyLines = 4.6f;      // MIX NOW's, as AUTO-DJ's
constexpr float nextBadgePerSide = 3.0f;    // the NEXT badge's width, of its height
constexpr float leastSearchLines = 5.0f;    // the search in a narrow strip
constexpr float keyboardLines = 7.5f;       // the rename's keyboard, over the table's foot
constexpr float groupDotShare = 0.3f;       // a tag group's dot, of a line
const juce::String defaultHint = "double-click a row, drag it onto a deck, or press LOAD under a deck";
const juce::String renameHint = "Enter or OK keeps the name, Esc or CANCEL leaves it";

// The keys the settings keep: a folder's and a tag group's openness.
bool isRememberedKey(const juce::String& key)
{
    return key.startsWith("folder:") || key.startsWith("tags:");
}
} // namespace

// One item of the tree on the left: a source (All tracks, a folder, a playlist), a tag of the TAGS branch, or a
// header that groups them (a tag group is one too).
class LibraryList::SourceItem : public juce::TreeViewItem
{
public:
    SourceItem(LibraryList& owner, Source source, int index, juce::String text, juce::String key, juce::File folder,
               bool heading)
        : owner(owner), source(source), index(index), text(std::move(text)), key(std::move(key)), folder(std::move(folder)),
          heading(heading)
    {
        setDrawsInLeftMargin(true); // a row's ground covers its indent too
    }

    bool mightContainSubItems() override { return source == Source::header || getNumSubItems() > 0; }
    bool canBeSelected() const override
    {
        return source == Source::all || source == Source::folder || source == Source::playlist;
    }
    juce::String getUniqueName() const override { return key; }
    int getItemHeight() const override { return owner.lineHeight(); }

    void paintItem(juce::Graphics& g, int width, int height) override
    {
        const auto tagOn = source == Source::tag && owner.filter.isOn(text);
        const auto face = listrow::faceOf(isSelected() || tagOn, owner.hoveredSource.isOn(getRowNumberInTree()));
        g.fillAll(face.ground);
        auto area = juce::Rectangle<int>(0, 0, width, height);
        if (source == Source::header && !heading)
        {
            const auto dot = juce::roundToInt((float)height * groupDotShare);
            g.setColour(palette::tagGroup(index));
            g.fillEllipse(area.removeFromLeft(dot * 2).withSizeKeepingCentre(dot, dot).toFloat());
        }
        g.setColour(heading ? face.sideInk : face.ink);
        g.setFont(juce::FontOptions((float)height * textShare));
        g.drawFittedText(heading ? text.toUpperCase() : text, area, juce::Justification::centredLeft, 1);
    }

    void itemSelectionChanged(bool isNowSelected) override
    {
        if (isNowSelected && canBeSelected())
            owner.show(source, index, folder);
    }

    void itemOpennessChanged(bool isNowOpen) override { owner.opennessChanged(key, isNowOpen); }
    void itemClicked(const juce::MouseEvent&) override { owner.itemClicked(*this); }
    void itemDoubleClicked(const juce::MouseEvent&) override { owner.itemDoubleClicked(*this); }

    bool isInterestedInDragSource(const juce::DragAndDropTarget::SourceDetails& details) override
    {
        return source == Source::playlist && isTrackDrag(details.description);
    }

    void itemDropped(const juce::DragAndDropTarget::SourceDetails& details, int) override
    {
        owner.dropTracks(index, details.description);
    }

    Source sourceKind() const { return source; }
    const juce::String& label() const { return text; }
    int sourceIndex() const { return index; }
    const juce::File& folderShown() const { return folder; }

private:
    LibraryList& owner;
    Source source;
    int index;
    juce::String text, key;
    juce::File folder;
    bool heading;
};

// The tree's invisible root: the headings hang from it.
class LibraryList::HiddenRoot : public juce::TreeViewItem
{
public:
    bool mightContainSubItems() override { return true; }
    bool canBeSelected() const override { return false; }
};

// The table's header: its right-click menu is every column (LibraryColumns.h), a tick shows or hides one.
class LibraryList::Header : public juce::TableHeaderComponent
{
public:
    explicit Header(LibraryList& owner) : owner(owner) {}

    void addMenuItems(juce::PopupMenu& menu, int) override
    {
        const auto columns = owner.headerMenu();
        for (juce::PopupMenu::MenuItemIterator it(columns); it.next();)
            menu.addItem(it.getItem());
    }

    void reactToMenuItem(int id, int) override { owner.chooseColumn(id); }

private:
    LibraryList& owner;
};

LibraryList::LibraryList()
{
    tree.setRootItemVisible(false);
    tree.setColour(juce::TreeView::backgroundColourId, palette::well);
    tree.setDefaultOpenness(false);
    addAndMakeVisible(tree);

    searchField.setTextToShowWhenEmpty("Search title, artist, tags", palette::textDim);
    searchField.onTextChange = [this] {
        search = searchField.getText();
        refreshRows();
    };
    addAndMakeVisible(searchField);

    // A new playlist is named "Playlist N": its name is edited at once.
    newPlaylistButton.onClick = [this] {
        const auto before = playlists.size();
        if (onNewPlaylist)
            onNewPlaylist();
        if (playlists.size() > before)
            startRename((int)playlists.size() - 1);
    };
    newPlaylistButton.setWantsKeyboardFocus(false);
    newPlaylistButton.setColour(juce::TextButton::buttonColourId, palette::key);
    newPlaylistButton.setTooltip("A new playlist; type its name");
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
    refreshButton.setWantsKeyboardFocus(false);
    refreshButton.setColour(juce::TextButton::buttonColourId, palette::key);
    refreshButton.setTooltip("Look through every library folder again: new files appear, deleted ones go");
    refreshButton.onClick = [this] {
        if (onRefresh)
            onRefresh();
    };
    addAndMakeVisible(refreshButton);
    autoDjButton.setWantsKeyboardFocus(false);
    autoDjButton.setColour(juce::TextButton::buttonColourId, palette::key);
    autoDjButton.setColour(juce::TextButton::buttonOnColourId, palette::section);
    autoDjButton.setColour(juce::TextButton::textColourOnId, palette::background);
    autoDjButton.setTooltip("Auto-DJ: mixes from track to track down the list as it is shown, stem by stem; "
                            "a row you click plays next");
    autoDjButton.onClick = [this] {
        if (onAutoDj)
            onAutoDj();
    };
    addAndMakeVisible(autoDjButton);
    autoDjModeButton.setWantsKeyboardFocus(false);
    autoDjModeButton.setColour(juce::TextButton::buttonColourId, palette::key);
    autoDjModeButton.setTooltip("How the Auto-DJ goes on: REPEAT ALL, the list and again from the top; REPEAT ONE, the "
                                "same track again; SHUFFLE, every track once in an order of its own");
    autoDjModeButton.onClick = [this] {
        if (onAutoDjMode)
            onAutoDjMode();
    };
    addAndMakeVisible(autoDjModeButton);
    mixNowButton.setWantsKeyboardFocus(false);
    mixNowButton.setColour(juce::TextButton::buttonColourId, palette::key);
    mixNowButton.setColour(juce::TextButton::buttonOnColourId, palette::section);
    mixNowButton.setColour(juce::TextButton::textColourOnId, palette::background);
    mixNowButton.setTooltip("Auto-DJ: mix the next track in now, from the next downbeat, not at this one's end (M)");
    mixNowButton.setEnabled(false);
    mixNowButton.onClick = [this] {
        if (onMixNow)
            onMixNow();
    };
    addAndMakeVisible(mixNowButton);

    nameField.getProperties().set(TunesLook::inList, true);
    nameField.onReturnKey = [this] { confirmRename(); };
    nameField.onEscapeKey = [this] { cancelRename(); };
    addChildComponent(nameField);
    keyboardPanel.setTarget(&nameField);
    keyboardPanel.onOk = [this] { confirmRename(); };
    keyboardPanel.onCancel = [this] { cancelRename(); };
    addChildComponent(keyboardPanel);

    table.setModel(this);
    table.setColour(juce::ListBox::backgroundColourId, palette::well);
    table.setMultipleSelectionEnabled(true);
    table.setHeader(std::make_unique<Header>(*this));
    auto& header = table.getHeader();
    const auto line = (float)lineHeight();
    for (const auto& column : librarycolumns::all())
    {
        int flags = juce::TableHeaderComponent::defaultFlags;
        if (!column.shownAtFirst)
            flags &= ~juce::TableHeaderComponent::visible;
        header.addColumn(column.heading, column.id, juce::roundToInt(column.widthLines * line), 40, -1, flags);
    }
    header.setStretchToFitActive(true);
    header.setPopupMenuActive(true);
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
    rebuildTree(); // the folders come from the tracks
    refreshRows();
}

void LibraryList::setVocabulary(const tags::Vocabulary& newVocabulary)
{
    vocabulary = newVocabulary;
    if (refreshTags())
        rebuildTree();
    refreshRows();
}

// The groups the chips and the TAGS branch stand in (the free tags change with the tracks).
bool LibraryList::refreshTags()
{
    auto groups = tags::filterGroups(vocabulary, trackTags);
    const auto same = groups.size() == filterGroups.size()
                      && std::equal(groups.begin(), groups.end(), filterGroups.begin(),
                                    [](const tags::Group& a, const tags::Group& b) {
                                        return a.name == b.name && a.tags == b.tags && a.colour == b.colour;
                                    });
    if (same)
        return false;
    filterGroups = std::move(groups);
    tagChips.setGroups(filterGroups);
    fitTagPanel();
    return true;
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
// A rename says what it needs or why a name was refused.
void LibraryList::showHint()
{
    if (isRenaming())
    {
        const auto refused = renameProblem.isNotEmpty();
        hint.setText(refused ? renameProblem : renameHint, juce::dontSendNotification);
        hint.setColour(juce::Label::textColourId, refused ? palette::rec : palette::textDim);
        hint.setVisible(true);
        return;
    }
    const auto filtered = filter.active() && shownView != View::tags;
    const auto tagsText = "Tags: " + filterText() + "  (" + countText() + ")";
    if (autoDj.on)
    {
        hint.setText(autoDjHint() + (filtered ? "  |  " + tagsText : juce::String()), juce::dontSendNotification);
        hint.setColour(juce::Label::textColourId, autoDj.notice.isNotEmpty() ? palette::selected : palette::section);
        hint.setVisible(true);
        return;
    }
    hint.setText(filtered ? tagsText : defaultHint, juce::dontSendNotification);
    hint.setColour(juce::Label::textColourId, filtered ? palette::selected : palette::textDim);
    hint.setVisible(playBrowser || filtered);
}

// ---- the Auto-DJ ------------------------------------------------------------------------------------------------

// Why it waits, else what comes next; a track outside the shown rows (the DJ loaded it) by its file's name.
juce::String LibraryList::autoDjHint() const
{
    if (autoDj.notice.isNotEmpty())
        return autoDj.notice;
    if (autoDj.next == juce::File())
        return "Next: no track in the list";
    if (nextRow < 0)
        return "Next: " + autoDj.next.getFileNameWithoutExtension();
    const auto artistText = textAt(nextRow, artist);
    return "Next: " + (artistText.isNotEmpty() ? artistText + " - " : juce::String()) + textAt(nextRow, title);
}

void LibraryList::showAutoDj(const AutoDjState& now)
{
    autoDj = now;
    autoDjButton.setButtonText(now.keyText);
    autoDjButton.setToggleState(now.on, juce::dontSendNotification);
    autoDjModeButton.setButtonText(now.modeText);
    mixNowButton.setEnabled(now.canMixNow);
    mixNowButton.setToggleState(now.mixNowArmed, juce::dontSendNotification);
    findNextRow();
    showHint();
    table.repaint();
}

void LibraryList::showMixNowBeat(bool beatOn)
{
    if (mixNowButton.getProperties().set(TunesLook::blinkDark, autoDj.mixNowArmed && !beatOn))
        mixNowButton.repaint();
}

void LibraryList::findNextRow()
{
    nextRow = -1;
    if (!autoDj.on || autoDj.next == juce::File())
        return;
    int before = 0;
    for (size_t row = 0; row < rows.size() && nextRow < 0; ++row)
        if (rows[row].file == autoDj.next && before++ == autoDj.nextOccurrence)
            nextRow = (int)row;
}

bool LibraryList::isNextRow(int row) const
{
    return row >= 0 && row == nextRow;
}

juce::Array<juce::File> LibraryList::shownStemSets() const
{
    juce::Array<juce::File> files;
    for (const auto& row : rows)
        if (const auto& info = tracks[(size_t)row.track].info; !rowIsMissing(row) && info.fiveTrack && info.status == a3t::Status::ok)
            files.add(row.file);
    return files;
}

std::optional<LibraryList::PickedRow> LibraryList::pickedRow() const
{
    const auto chosen = selectedRows();
    if (chosen.size() != 1)
        return std::nullopt;
    PickedRow picked{chosen.front().file, 0};
    for (int row = 0; row < table.getSelectedRow(); ++row)
        picked.occurrence += rows[(size_t)row].file == picked.file;
    return picked;
}

void LibraryList::tellPick()
{
    if (selectingItself || !onPick)
        return;
    if (const auto picked = pickedRow())
        onPick(*picked);
}

// A click on the row that is selected already is a pick too.
void LibraryList::cellClicked(int, int, const juce::MouseEvent& event)
{
    if (!event.mods.isPopupMenu())
        tellPick();
}

void LibraryList::setRoots(const juce::Array<juce::File>& newRoots)
{
    roots = newRoots;
    if (source == Source::folder && !sourceFolders().contains(shownFolder))
        source = Source::all;
    rebuildTree();
    refreshRows();
}

void LibraryList::setPlaylists(const std::vector<Playlist>& newPlaylists)
{
    playlists = newPlaylists;
    if (source == Source::playlist && sourceIndex >= (int)playlists.size())
        source = Source::all;
    if (renaming >= (int)playlists.size())
        endRename();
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
    endRename();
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

LibraryList::SourceItem* LibraryList::addItem(juce::TreeViewItem& parent, Source kind, int index, const juce::String& text,
                                               const juce::String& key, const juce::File& folder)
{
    auto* item = new SourceItem(*this, kind, index, text, key, folder, false);
    parent.addSubItem(item);
    return item;
}

// Every folder that holds a track, below a root or a root itself.
juce::Array<juce::File> LibraryList::sourceFolders() const
{
    juce::Array<juce::File> folders;
    for (const auto& root : roots)
        folders.addIfNotAlreadyThere(root);
    for (const auto& track : tracks)
        for (const auto& root : roots)
            for (auto folder = track.file.getParentDirectory(); folder.isAChildOf(root); folder = folder.getParentDirectory())
                if (folders.addIfNotAlreadyThere(folder) == false)
                    break; // its parents are in already
    return folders;
}

// Each root, and under it the folders below it that hold tracks (or folders that do), by name.
void LibraryList::addFolderItems(juce::TreeViewItem& parent)
{
    const auto folders = sourceFolders();
    std::function<void(juce::TreeViewItem&, const juce::File&)> addChildren = [&](juce::TreeViewItem& item,
                                                                                const juce::File& folder) {
        juce::Array<juce::File> children;
        for (const auto& candidate : folders)
            if (candidate.getParentDirectory() == folder && !roots.contains(candidate))
                children.add(candidate);
        std::sort(children.begin(), children.end(), [](const juce::File& a, const juce::File& b) {
            return a.getFileName().compareNatural(b.getFileName()) < 0;
        });
        for (const auto& child : children)
            addChildren(*addItem(item, Source::folder, -1, child.getFileName(), "folder:" + child.getFullPathName(), child), child);
    };
    for (int i = 0; i < roots.size(); ++i)
        addChildren(*addItem(parent, Source::folder, i, roots[i].getFileName(), "folder:" + roots[i].getFullPathName(), roots[i]),
                    roots[i]);
}

// The TAGS branch: the groups as the TAGS view has them, each tag under its group.
void LibraryList::addTagItems(juce::TreeViewItem& parent)
{
    for (size_t g = 0; g < filterGroups.size(); ++g)
    {
        const auto& group = filterGroups[g];
        auto* groupItem = addItem(parent, Source::header, (int)g, group.name, "tags:" + group.name);
        for (const auto& tag : group.tags)
            addItem(*groupItem, Source::tag, -1, tag, "tag:" + tag);
    }
}

void LibraryList::addPlaylistItems(juce::TreeViewItem& parent)
{
    for (int i = 0; i < (int)playlists.size(); ++i)
        addItem(parent, Source::playlist, i, playlists[(size_t)i].name, "playlist:" + juce::String(i));
}

// The tree made again (the sources changed): what was open is open again, the shown source marked, the scroll kept.
void LibraryList::rebuildTree()
{
    const auto scrolled = tree.getViewport()->getViewPosition();
    const juce::ScopedValueSetter<bool> quiet(rebuilding, true);
    tree.setRootItem(nullptr);
    treeRoot = std::make_unique<HiddenRoot>();
    const auto addHeading = [this](const juce::String& text, const juce::String& key) -> juce::TreeViewItem& {
        auto* item = new SourceItem(*this, Source::header, -1, text, key, juce::File(), true);
        treeRoot->addSubItem(item);
        return *item;
    };
    if (shownView == View::playlist)
        addPlaylistItems(addHeading("Playlists", "playlists"));
    else
    {
        addItem(addHeading("Library", "library"), Source::all, -1, "All tracks", "all");
        addFolderItems(addHeading("Folders", "folders"));
        addPlaylistItems(addHeading("Playlists", "playlists"));
        addTagItems(addHeading("Tags", "tags"));
    }
    // Opened before the tree takes them: it lays them out at once (an opening later is laid out asynchronously).
    std::function<void(juce::TreeViewItem*)> open = [&](juce::TreeViewItem* item) {
        const auto key = item->getUniqueName();
        if (item->mightContainSubItems() && (!isRememberedKey(key) || openKeys.contains(key)))
            item->setOpen(true);
        for (int i = 0; i < item->getNumSubItems(); ++i)
            open(item->getSubItem(i));
    };
    open(treeRoot.get());
    tree.setRootItem(treeRoot.get());
    markShownSource();
    tree.getViewport()->setViewPosition(scrolled);
    if (isRenaming())
        placeRename();
}

// Mark the shown source without showing it again.
void LibraryList::markShownSource()
{
    std::function<bool(juce::TreeViewItem*)> mark = [&](juce::TreeViewItem* item) {
        const auto* sourceItem = dynamic_cast<SourceItem*>(item);
        if (sourceItem != nullptr && item->canBeSelected() && sourceItem->sourceKind() == source
            && (source == Source::all || (source == Source::folder && sourceItem->folderShown() == shownFolder)
                || (source == Source::playlist && sourceItem->sourceIndex() == sourceIndex)))
        {
            item->setSelected(true, true, juce::dontSendNotification);
            return true;
        }
        for (int i = 0; i < item->getNumSubItems(); ++i)
            if (mark(item->getSubItem(i)))
                return true;
        return false;
    };
    mark(treeRoot.get());
}

juce::TreeViewItem* LibraryList::treeItem(const juce::String& key) const
{
    std::function<juce::TreeViewItem*(juce::TreeViewItem*)> find = [&](juce::TreeViewItem* item) -> juce::TreeViewItem* {
        if (item == nullptr)
            return nullptr;
        if (item->getUniqueName() == key)
            return item;
        for (int i = 0; i < item->getNumSubItems(); ++i)
            if (auto* found = find(item->getSubItem(i)))
                return found;
        return nullptr;
    };
    return find(treeRoot.get());
}

void LibraryList::clickTreeItem(const juce::String& key)
{
    auto* item = dynamic_cast<SourceItem*>(treeItem(key));
    if (item == nullptr)
        return;
    if (item->canBeSelected())
        item->setSelected(true, true);
    itemClicked(*item);
}

void LibraryList::doubleClickTreeItem(const juce::String& key)
{
    if (auto* item = dynamic_cast<SourceItem*>(treeItem(key)))
        itemDoubleClicked(*item);
}

// A tag is a tap on its chip; a header or tag group opens or closes (its name is the whole target, for the finger).
void LibraryList::itemClicked(SourceItem& item)
{
    if (item.sourceKind() == Source::tag)
        return toggleTag(item.label());
    if (item.sourceKind() == Source::header)
        item.setOpen(!item.isOpen());
}

// A playlist's name is edited; anything else that holds items opens or closes, as a tree does.
void LibraryList::itemDoubleClicked(SourceItem& item)
{
    if (item.sourceKind() == Source::playlist && item.sourceIndex() >= 0)
        return startRename(item.sourceIndex());
    if (item.canBeSelected() && item.getNumSubItems() > 0)
        item.setOpen(!item.isOpen());
}

void LibraryList::opennessChanged(const juce::String& key, bool open)
{
    if (rebuilding || !isRememberedKey(key) || open == openKeys.contains(key))
        return;
    if (open)
        openKeys.add(key);
    else
        openKeys.removeString(key);
    if (onOpenNodesChanged)
        onOpenNodesChanged(openKeys);
}

void LibraryList::setOpenNodes(const juce::StringArray& keys)
{
    openKeys = keys;
    rebuildTree();
}

void LibraryList::showAll()
{
    show(Source::all, -1);
}

void LibraryList::showFolder(int root)
{
    if (root >= 0 && root < roots.size())
        show(Source::folder, root, roots[root]);
}

void LibraryList::showFolder(const juce::File& folder)
{
    if (sourceFolders().contains(folder))
        show(Source::folder, roots.indexOf(folder), folder);
}

void LibraryList::showPlaylist(int playlist)
{
    if (playlist >= 0 && playlist < (int)playlists.size())
        show(Source::playlist, playlist);
}

void LibraryList::show(Source newSource, int index, const juce::File& folder)
{
    if (newSource == source && index == sourceIndex && folder == shownFolder)
        return;
    source = newSource;
    sourceIndex = index;
    shownFolder = folder;
    {
        const juce::ScopedValueSetter<bool> notTheDj(selectingItself, true);
        table.deselectAllRows();
    }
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
    const auto wereSelected = selectedRows();
    rows.clear();
    if (source == Source::playlist && sourceIndex >= 0 && sourceIndex < (int)playlists.size())
    {
        const auto& entries = playlists[(size_t)sourceIndex].entries;
        for (size_t e = 0; e < entries.size(); ++e)
        {
            // An entry whose file is not there is not shown; the playlist keeps it (2026-12-20).
            const auto track = resolveEntry(tracks, entries[e]);
            if (track < 0 || tracks[(size_t)track].missing)
                continue;
            const Row row{track, (int)e};
            if (matchesSearch(tracks[(size_t)track], search) && passesTags(row))
                rows.push_back(row);
        }
    }
    else
    {
        // A folder lists its own files; its sub-folders are its items in the tree.
        const auto folder = source == Source::folder ? shownFolder : juce::File();
        for (size_t t = 0; t < tracks.size(); ++t)
            if ((folder == juce::File() || tracks[t].file.getParentDirectory() == folder) && matchesSearch(tracks[t], search)
                && passesTags({(int)t, -1}))
                rows.push_back({(int)t, -1});
    }

    if (sortColumn != 0)
        std::stable_sort(rows.begin(), rows.end(), [this](const Row& a, const Row& b) {
            const auto order = librarycolumns::compare(tracks[(size_t)a.track], tracks[(size_t)b.track], sortColumn);
            return sortForwards ? order < 0 : order > 0;
        });
    for (auto& row : rows)
        row.file = tracks[(size_t)row.track].file;
    findNextRow();
    {
        const juce::ScopedValueSetter<bool> notTheDj(selectingItself, true);
        table.updateContent();
        selectAgain(wereSelected);
    }
    tree.repaint(); // a tag's mark in the TAGS branch
    tagChips.show(filter, trackTags);
    fitTagPanel();
    showHint();
    repaint();
    if (onRowsChanged)
        onRowsChanged();
}

std::vector<LibraryList::Row> LibraryList::selectedRows() const
{
    std::vector<Row> found;
    const auto selected = table.getSelectedRows();
    for (int i = 0; i < selected.size(); ++i)
        if (selected[i] < (int)rows.size())
            found.push_back(rows[(size_t)selected[i]]);
    return found;
}

// The table keeps row numbers; the selection is the DJ's tracks: their rows now, none for one no longer shown. Of a
// track twice in a playlist it is the same entry, or (the playlist changed) the first row not taken yet.
void LibraryList::selectAgain(const std::vector<Row>& wereSelected)
{
    if (wereSelected.empty())
        return;
    std::map<juce::File, std::vector<int>> rowsOfFile;
    for (const auto& row : wereSelected)
        rowsOfFile[row.file] = {};
    for (size_t row = 0; row < rows.size(); ++row)
        if (const auto found = rowsOfFile.find(rows[row].file); found != rowsOfFile.end())
            found->second.push_back((int)row);

    std::vector<int> found;
    for (const auto& was : wereSelected)
    {
        auto& candidates = rowsOfFile[was.file];
        if (candidates.empty())
            continue;
        auto chosen = std::find_if(candidates.begin(), candidates.end(),
                                   [&](int row) { return rows[(size_t)row].entry == was.entry; });
        if (chosen == candidates.end())
            chosen = candidates.begin();
        found.push_back(*chosen);
        candidates.erase(chosen);
    }
    std::sort(found.begin(), found.end()); // neighbours join to one range: a set of thousands of ranges is slow
    juce::SparseSet<int> selection;
    for (const auto row : found)
        selection.addRange({row, row + 1});
    table.setSelectedRows(selection, juce::sendNotification);
}

juce::String LibraryList::textAt(int rowIndex, int column) const
{
    if (rowIndex < 0 || rowIndex >= (int)rows.size())
        return {};
    return textOf(rows[(size_t)rowIndex], column);
}

juce::String LibraryList::textOf(const Row& row, int column) const
{
    return librarycolumns::text(tracks[(size_t)row.track], column);
}

// ---- the header's columns ----------------------------------------------------------------------------------------

juce::PopupMenu LibraryList::headerMenu() const
{
    juce::PopupMenu menu;
    for (const auto& column : librarycolumns::all())
    {
        const auto shown = columnsShown.contains(column.id);
        menu.addItem(column.id, column.heading, !(shown && columnsShown.size() == 1), shown);
    }
    return menu;
}

void LibraryList::chooseColumn(int id)
{
    const auto next = librarycolumns::toggled(columnsShown, id);
    if (next == columnsShown)
        return;
    columnsShown = next;
    showColumns();
    if (onColumnsChanged)
        onColumnsChanged(columnsShown);
}

void LibraryList::setShownColumns(const juce::Array<int>& ids)
{
    juce::Array<int> known;
    for (const auto id : ids)
        if (librarycolumns::find(id) != nullptr)
            known.addIfNotAlreadyThere(id);
    columnsShown = known.isEmpty() ? librarycolumns::shownAtFirst() : known;
    showColumns();
}

juce::Array<int> LibraryList::shownColumns() const
{
    return columnsShown;
}

void LibraryList::showColumns()
{
    auto& header = table.getHeader();
    for (const auto& column : librarycolumns::all())
        header.setColumnVisible(column.id, columnsShown.contains(column.id));
    table.updateContent();
    table.repaint();
}

// ---- a playlist's rename -------------------------------------------------------------------------------------------

void LibraryList::startRename(int playlist)
{
    if (playlist < 0 || playlist >= (int)playlists.size() || shownView == View::tags)
        return;
    renaming = playlist;
    renameProblem.clear();
    nameField.setText(playlists[(size_t)playlist].name, juce::dontSendNotification);
    nameField.selectAll();
    nameField.setVisible(true);
    keyboardPanel.setVisible(true);
    resized();
    if (nameField.isShowing())
        nameField.grabKeyboardFocus();
}

void LibraryList::confirmRename()
{
    if (!isRenaming())
        return;
    const auto name = nameField.getText().trim();
    if (name == playlists[(size_t)renaming].name)
        return endRename();
    if (const auto problem = playlistNameProblem(playlists, renaming, name); problem.isNotEmpty())
        return showRenameProblem(problem);
    const auto answer = onRenamePlaylist ? onRenamePlaylist(renaming, name) : juce::String("nothing renames playlists here");
    if (answer.isNotEmpty())
        return showRenameProblem(answer);
    endRename();
}

void LibraryList::cancelRename()
{
    endRename();
}

void LibraryList::showRenameProblem(const juce::String& problem)
{
    renameProblem = problem;
    showHint();
}

void LibraryList::endRename()
{
    if (!isRenaming())
        return;
    renaming = -1;
    renameProblem.clear();
    nameField.setVisible(false);
    keyboardPanel.setVisible(false);
    resized();
}

// The field over the playlist's name in the tree (the tree scrolled to it); the keyboard is laid out by resized().
void LibraryList::placeRename()
{
    auto* item = treeItem("playlist:" + juce::String(renaming));
    if (item == nullptr)
    {
        nameField.setBounds(sources.withHeight(lineHeight()));
        return;
    }
    for (auto* parent = item->getParentItem(); parent != nullptr; parent = parent->getParentItem())
        parent->setOpen(true);
    tree.scrollToKeepItemVisible(item);
    const auto row = item->getItemPosition(true).translated(tree.getX(), tree.getY());
    const auto field = row.withLeft(tree.getX()).withRight(tree.getRight()).getIntersection(tree.getBounds());
    // Not laid out yet (a parent just opened): at the tree's top, where it is seen.
    nameField.setBounds(field.getHeight() > 0 ? field : tree.getBounds().withHeight(lineHeight()));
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

bool LibraryList::selectFile(const juce::File& file)
{
    for (size_t row = 0; row < rows.size(); ++row)
        if (rows[row].track >= 0 && tracks[(size_t)rows[row].track].file == file)
        {
            const juce::ScopedValueSetter<bool> notTheDj(selectingItself, true);
            table.selectRow((int)row);
            return true;
        }
    return false;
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

juce::Array<juce::File> LibraryList::shownFiles() const
{
    juce::Array<juce::File> files;
    for (const auto& row : rows)
        if (!rowIsMissing(row))
            files.add(tracks[(size_t)row.track].file);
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
    tellPick();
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

// NEXT stands right of the decks' badge, which the track may have too (it waits on the other deck).
juce::Rectangle<int> LibraryList::nextBadgeSlot(int height, int line)
{
    const auto deckBadge = badgeSlot(height, line);
    return deckBadge.withX(deckBadge.getRight() + deckBadge.getX())
        .withWidth(juce::roundToInt((float)deckBadge.getHeight() * nextBadgePerSide));
}

juce::Rectangle<int> LibraryList::nextBadgeArea(int row) const
{
    const auto cell = cellBounds(row, title);
    if (cell.isEmpty() || !isNextRow(row))
        return {};
    return nextBadgeSlot(cell.getHeight(), lineHeight()).translated(cell.getX(), cell.getY());
}

void LibraryList::paintNextBadge(juce::Graphics& g, juce::Rectangle<int> slot)
{
    const auto box = slot.toFloat();
    g.setColour(palette::section);
    g.fillRoundedRectangle(box, box.getHeight() * badgeCornerShare);
    g.setColour(palette::background);
    g.setFont(juce::FontOptions(box.getHeight() * badgeTextShare, juce::Font::bold));
    g.drawText("NEXT", box, juce::Justification::centred);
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
    // ANALYZE wherever the list is: the PLAY browser is where the library is used (2026-12-20). The keys take their
    // width before the search and the hint: a narrow window shortens those, down to the least search; from there on
    // the keys too.
    const std::initializer_list<std::pair<juce::TextButton*, float>> rightKeys{
        {&analyzeButton, analyzeKeyLines}, {&refreshButton, refreshKeyLines}, {&autoDjModeButton, autoDjModeLines},
        {&autoDjButton, autoDjKeyLines}, {&mixNowButton, mixNowKeyLines}};
    auto keyLines = viewKeyLines * (float)viewKeys.size();
    for (const auto& key : rightKeys)
        keyLines += key.second;
    const auto gaps = gap * (int)(viewKeys.size() + rightKeys.size() + 2);
    const auto forKeys = (float)(row.getWidth() - gaps) - (float)lineHeight * leastSearchLines;
    const auto keyLine = std::min((float)lineHeight, forKeys / keyLines);
    for (auto& key : viewKeys)
    {
        key.setBounds(row.removeFromLeft(juce::roundToInt(keyLine * viewKeyLines)));
        row.removeFromLeft(gap);
    }
    row.removeFromLeft(gap);
    for (const auto& [key, lines] : rightKeys)
    {
        key->setBounds(row.removeFromRight(juce::roundToInt(keyLine * lines)));
        row.removeFromRight(gap);
    }
    const auto searchWidth = juce::jlimit(juce::roundToInt((float)lineHeight * leastSearchLines),
                                          juce::roundToInt((float)lineHeight * searchLines), row.getWidth() / 2);
    searchField.setBounds(row.removeFromLeft(std::min(row.getWidth(), searchWidth)));
    row.removeFromLeft(gap);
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
    keyboardPanel.setLineHeight(lineHeight);
    if (isRenaming())
    {
        keyboardPanel.setBounds(area.removeFromBottom(std::min(area.getHeight() / 2, juce::roundToInt((float)lineHeight * keyboardLines))));
        placeRename();
    }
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
    g.fillAll(faceOfRow(row, selected).ground);
}

listrow::Face LibraryList::faceOfRow(int row, bool selected) const
{
    const auto present = juce::isPositiveAndBelow(row, (int)rows.size()) && !rowIsMissing(rows[(size_t)row]);
    return listrow::faceOf(selected, hoveredTrack.isOn(row), present, row % 2 == 1);
}

void LibraryList::paintCell(juce::Graphics& g, int row, int column, int width, int height, bool selected)
{
    if (row < 0 || row >= (int)rows.size())
        return;
    // Sizes follow the font's line, not the row: taller rows (BROWSE) keep the text as it is.
    const auto line = lineHeight();
    const auto face = faceOfRow(row, selected);
    const auto text = textAt(row, column);
    // A missing track's row is faint already: its "missing" is not dimmed a second time.
    const auto dim = !rowIsMissing(rows[(size_t)row]) && (rowIsOnADeck(row) || (column == status && text != "ok"));
    auto left = juce::roundToInt((float)line * cellPaddingShare);
    const auto right = left;
    if (column == title)
    {
        const auto slot = badgeSlot(height, line);
        paintBadge(g, slot, badgeAt(row));
        left = slot.getRight() + right;
        if (isNextRow(row))
        {
            const auto next = nextBadgeSlot(height, line);
            paintNextBadge(g, next);
            left = next.getRight() + right;
        }
    }
    g.setColour(dim && !selected ? face.sideInk : face.ink);
    g.setFont(juce::FontOptions((float)line * textShare));
    const auto* shown = librarycolumns::find(column);
    const auto numeric = shown != nullptr && shown->numeric;
    g.drawFittedText(text, left, 0, width - left - right, height,
                     numeric ? juce::Justification::centredRight : juce::Justification::centredLeft, 1);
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

