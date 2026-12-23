// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "EditPage.h"
#include "HoldKey.h"
#include "KeyFace.h"
#include "OnScreenKeyboard.h"
#include "RowHover.h"
#include "TagEdits.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

// EDIT TAGS (mockup tunes-tag-editor-2026-12-17, approved 2026-12-17), reached from the TAGS page:
// - a head: ◀ TAGS, EDIT TAGS, "1,284 tracks · 5 groups · 42 tags · changes save at once", UNDO, DONE;
// - 1 GROUPS: each group a row (its colour dot, its name, "n tags", ▲ ▼: the order on the deck); under them the
//   group's colour (six swatches and none; only ever a small dot, it tints no chip), RENAME, DELETE GROUP, + NEW GROUP;
// - 2 TAGS IN the selected group: ORDER MANUAL | A–Z | MOST USED, a tile a tag ("37 tracks"), + NEW TAG; under them
//   the selected tag ("used by 37 tracks · group Components"), RENAME, ◀ EARLIER, LATER ▶, MOVE TO GROUP,
//   MERGE INTO … (only tags of the same group), DELETE TAG;
// - 3 FOUND IN YOUR LIBRARY, NOT YET A TAG: the free tags of the tracks, the most used first, + ADD and HIDE each,
//   ADD GOES TO GROUP, ADD ALL n.
// RENAME and the NEW keys open the name strip (mockup 2): the lists shrink, a field and the on-screen keyboard take
// the bottom; a name equal to another tag of the group asks before merging. DELETE of a tag in use opens the dialog
// (mockup 3): "Used by N tracks", SHOW THE N TRACKS, MERGE INTO … INSTEAD, HOLD TO DELETE · 1 s; a tag on no track
// goes with one tap. A choice from a list (merge into, move to, add goes to) is a panel of keys over the page, never
// a popup menu.
// Every step is one step of a tagedit::EditSession: the vocabulary changes, the owner's writer rewrites the tracks;
// UNDO takes back the last step, files included, until the editor closes. Every size is a share of the window's line.
class TagEditor : public juce::Component
{
public:
    enum class Mode
    {
        overview,
        naming,       // the name strip and the keyboard
        confirmMerge, // a rename onto another tag of the group: merge?
        deleting,     // the delete dialog
        picking       // a list of choices over the page
    };
    enum class Naming
    {
        newGroup,
        renameGroup,
        newTag,
        renameTag
    };
    enum class Picking
    {
        mergeInto,
        moveTo,
        addTo
    };

    TagEditor();
    ~TagEditor() override;

    void setLineHeight(int);
    // A new session on `vocabulary`: undo starts empty; the first group and its first tag are selected.
    void open(const tags::Vocabulary&, tagedit::TrackWriter, tagedit::TrackRestorer);
    bool isOpen() const { return session.has_value(); }
    // The library's tracks (each one's myTags), for the counts and the suggestions; the owner sets it again after
    // every write.
    void setLibrary(std::vector<juce::StringArray> myTags);
    const tags::Vocabulary& vocabulary() const;

    Mode mode() const { return shownMode; }
    int selectedGroup() const { return group; }
    juce::String selectedTag() const { return tag; }
    void selectGroup(int);
    void selectTag(const juce::String&);

    // What the keys do.
    void startNaming(Naming);
    void confirmName();
    void cancel(); // closes the strip, the dialog or the list: back to the overview
    void confirmMerge();
    void moveGroup(int group, int delta);
    void moveTag(int delta);
    void setOrder(tags::Order);
    void setColour(int colour);
    void askDeleteTag();
    void askDeleteGroup();
    void deleteNow(); // the dialog's hold, or the tap on an unused one
    void pick(Picking);
    void choose(const juce::String& choice); // a key of the list
    void addSuggestion(const juce::String&);
    void hideSuggestion(const juce::String&);
    void addAll();
    void undo();
    bool canUndo() const;
    // ◀ TAGS and DONE: the session ends (no undo after this) and the owner shows the TAGS page.
    void done();

    std::function<void(const tags::Vocabulary&)> onVocabularyChanged;
    std::function<void()> onClose;
    std::function<void(const juce::String& tag)> onShowTracks;
    std::function<void(const juce::String&)> onStatus;

    // For the tests and the pictures.
    juce::TextEditor& nameField() { return field; }
    OnScreenKeyboard& keys() { return keyboardPanel; }
    HoldKey& holdKey() { return holdToDelete; }
    juce::TextButton& showTracksKey() { return showTracks; }
    juce::TextButton& mergeInsteadKey() { return mergeInstead; }
    juce::TextButton& undoKey() { return undoButton; }
    juce::TextButton& earlierKey() { return earlier; }
    juce::TextButton& laterKey() { return later; }
    juce::TextButton& addAllKey() { return addAllButton; }
    // The tag tiles in their shown order; the tile of `tag`'s count ("37 tracks"); -1 when none.
    juce::StringArray shownTags() const;
    juce::Button& groupRow(int);
    RowHover& groupHover() { return hoveredGroup; }
    int countShown(const juce::String& tag) const;
    // The list's choices (picking).
    juce::StringArray choices() const;
    // The suggestions shown, in order.
    juce::StringArray suggestionsShown() const;
    juce::String headText() const;
    juce::String dialogText() const; // the delete dialog's lines, or the merge question, joined by newlines
    int addGroup() const { return addTarget; }

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    class Tile;
    class Painted;
    struct Row
    {
        juce::String name;
        std::unique_ptr<juce::TextButton> add, hide;
    };

    void rebuild();
    void act(const std::function<void()>&);
    void report(const tagedit::WriteReport&, const juce::String& done);
    void changed();
    void say(const juce::String&) const;
    int usage(const juce::String& name) const;
    int groupUsage(int group) const;
    int groupAt(juce::Point<int>) const;
    juce::TextButton& makeKey(juce::TextButton&, const juce::String& text, std::function<void()> action);
    std::unique_ptr<juce::TextButton> newKey(const juce::String& text, std::function<void()> action);
    void post(std::function<void()> action);
    void layoutOverview(juce::Rectangle<int> area);
    void layoutNaming(juce::Rectangle<int> area);
    void layoutDialog();
    void layoutGroups(juce::Rectangle<int> area);
    void layoutTiles(juce::Rectangle<int> area, int columns);
    void layoutRows(juce::Rectangle<int> area);
    void showKeys();
    void paintOverlay(juce::Graphics&);
    void paintRows(juce::Graphics&);
    std::unique_ptr<Tile> makeTile(std::function<void(juce::Graphics&, juce::Rectangle<int>, keyface::Condition)> draw,
                                   std::function<void()> action, juce::Component& parent);
    juce::StringArray shownSuggestions() const;
    juce::String nameCaptionText() const;

    std::optional<tagedit::EditSession> session;
    std::vector<juce::StringArray> library;
    int group = 0, addTarget = 0;
    juce::String tag;
    Mode shownMode = Mode::overview;
    Naming naming = Naming::newTag;
    Picking picking = Picking::mergeInto;
    juce::String mergeFrom, mergeTo; // the asked merge
    bool deletingGroup = false;
    bool acting = false;
    int line = 24;

    editpage::KeyLook look;
    juce::TextButton back{"TAGS"}, undoButton{"UNDO"}, doneButton{"DONE"};
    juce::TextButton manual{"MANUAL"}, az{"A-Z"}, mostUsed{"MOST USED"};
    juce::TextButton renameGroupKey{"RENAME"}, deleteGroupKey{"DELETE GROUP"}, newGroupKey{"+ NEW GROUP"};
    juce::TextButton renameTagKey{"RENAME"}, earlier{"EARLIER"}, later{"LATER"}, moveTo{"MOVE TO GROUP"};
    juce::TextButton mergeKey{"MERGE INTO ..."}, deleteTagKey{"DELETE TAG"};
    juce::TextButton addToKey{"Genre"}, addAllButton{"ADD ALL"};
    juce::TextButton showTracks{"SHOW THE TRACKS"}, mergeInstead{"MERGE INTO ... INSTEAD"}, cancelKey{"CANCEL"};
    juce::TextButton mergeYes{"MERGE"};
    HoldKey holdToDelete{"HOLD TO DELETE"};
    juce::TextEditor field;
    OnScreenKeyboard keyboardPanel;

    std::vector<std::unique_ptr<juce::TextButton>> upKeys, downKeys, choiceKeys;
    std::vector<std::unique_ptr<Tile>> groupRows, swatches, tiles;
    std::unique_ptr<Tile> newTagTile;
    std::vector<Row> rows;
    juce::Viewport tileView, groupView, rowView;
    juce::Component tileContent, groupContent;
    RowHover hoveredGroup;
    std::unique_ptr<Painted> rowContent, overlay;

    // Painted areas.
    juce::Rectangle<int> head, groupsBox, tagsBox, foundBox, groupCaption, tagCaption, foundCaption, foundNote,
        colourCaption, selectedLine, addCaption, nameCaption, nameNote, dialog, orderCaption;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TagEditor)
};
