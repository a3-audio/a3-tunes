// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "LoadedTrack.h"
#include "TagChip.h"
#include "Tags.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <vector>

// The editor's TAGS page (mockup tunes-tags-2026-12-17, 1, approved 2026-12-17) for the selected deck's track:
// - each vocabulary group as a tile (its colour dot, its name, "n set"), its tags as chips, lit when the track has
//   them; a tap sets or clears one; "+ tag" at the end adds a tag to the group (and sets it); the genre field's
//   styles the track has not as tags are offered there as dashed suggestions (tags::suggestionsFor), never set by
//   themselves; a last tile holds "+ GROUP";
// - THIS TRACK on the right: how many tags, the lit ones (a tap clears), MY TAGS as free text (the tags of myTags
//   that are no vocabulary tag, comma separated; Return or leaving the field takes it), EDIT TAGS... (the tag
//   editor, TagEditor: onEditTags) and CLEAR ALL TAGS (the vocabulary tags; the free text stays).
// The page writes nothing itself: every change asks the owner (onTagsChanged with the whole new myTags), which
// writes the file and shows the saved tags (setMyTags). A vocabulary change goes to onVocabularyChanged. A chip's
// tap is posted, so the chips may be rebuilt by what it causes. A name for "+ tag" or "+ GROUP" is typed in a field
// over the chip (no dialog). Every size is a share of the window's line.
class TagsPage : public juce::Component
{
public:
    TagsPage();
    ~TagsPage() override;

    void setLineHeight(int);
    void setVocabulary(const tags::Vocabulary&);
    const tags::Vocabulary& vocabulary() const { return words; }
    // The track (null: none) and whether its file may be written (an .a3mkv that read as ok, no rig sidecar).
    void setTrack(std::shared_ptr<const LoadedTrack>, bool writable);
    // What the file now holds, after the owner wrote it.
    void setMyTags(const juce::StringArray&);
    const juce::StringArray& myTags() const { return mine; }

    void tap(const juce::String& tag);
    void typeFreeText(const juce::String&);
    void clearAll();
    void takeSuggestion(const juce::String& tag);
    // "+ tag" of `group` (opens the name field there), "+ GROUP"; typeName is what Return in the field does.
    void startAdding(int group);
    void startAddingGroup();
    void typeName(const juce::String&);

    std::function<void(juce::StringArray myTags)> onTagsChanged;
    std::function<void(const tags::Vocabulary&)> onVocabularyChanged;
    std::function<void(const juce::String&)> onStatus;
    // EDIT TAGS: the owner opens the tag editor.
    std::function<void()> onEditTags;

    TagChip* chip(const juce::String& tag);
    TagChip* suggestionChip(const juce::String& tag);
    TagChip& addTagChip(int group);
    TagChip& addGroupChip() { return *addGroup; }
    juce::TextButton& editTagsKey() { return editTags; }
    juce::TextButton& clearAllKey() { return clearAllButton; }
    juce::TextEditor& freeText() { return freeField; }
    juce::TextEditor& nameField() { return nameEditor; }
    juce::StringArray thisTrackTags() const { return tags::setTags(mine, words); }
    juce::Rectangle<int> thisTrackArea() const { return side; }
    // Review M5: the group tiles scroll when they need more than the page's height.
    juce::Viewport& tileViewport() { return tileScroller; }
    juce::Component& tileContent();

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    class Tiles;
    struct Tile
    {
        int group = -1;
        std::vector<std::unique_ptr<TagChip>> chips;
        std::vector<std::unique_ptr<TagChip>> suggested;
        std::unique_ptr<TagChip> add;
        juce::Rectangle<int> bounds;
    };

    void rebuild();
    void showState();
    void ask(juce::StringArray myTags);
    void changeVocabulary(const tags::Vocabulary&);
    std::unique_ptr<TagChip> makeChip(const juce::String& name, TagChip::Kind, std::function<void()> action,
                                      juce::Component* parent = nullptr);
    int layoutTiles(juce::Rectangle<int> area);
    void fitTiles();
    void paintTiles(juce::Graphics&);
    void layoutSide(juce::Rectangle<int> area);
    bool editable() const { return track != nullptr && writable; }
    void say(const juce::String&) const;

    std::unique_ptr<Tiles> tilesContent; // first: the chips on it go before it
    juce::Viewport tileScroller;
    tags::Vocabulary words;
    std::shared_ptr<const LoadedTrack> track;
    bool writable = false;
    juce::StringArray mine;
    std::vector<tags::Suggestion> suggestions;
    std::vector<Tile> tiles;
    std::unique_ptr<TagChip> addGroup;
    juce::Rectangle<int> addGroupTile;
    std::vector<std::unique_ptr<TagChip>> trackChips; // THIS TRACK's
    juce::Rectangle<int> side, sideChips, countRow, freeCaption, freeNote;
    juce::TextEditor freeField, nameEditor;
    juce::TextButton editTags{"EDIT TAGS..."}, clearAllButton{"CLEAR ALL TAGS"};
    int addingGroup = -2; // the group the name field adds a tag to; -1: a new group; -2: closed
    int line = 24;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(TagsPage)
};
