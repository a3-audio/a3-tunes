// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The TAGS model (mockup tunes-tags-2026-12-17, approved 2026-12-17). Pure (a3t's model and juce_core), so the
// CLI's runner tests it.
//
// A track's tags are its a3t.json `track.myTags`, plain names: a vocabulary tag is set when myTags holds it (any
// case). Everything else in myTags is the free text (the MY TAGS field), and the filter offers it as the derived
// group "My tags". So the file format, the search and the STEM page's MY TAGS keep working unchanged, and a value
// typed there before the vocabulary existed lights its chip as soon as the vocabulary has it. The cost: a tag name
// is unique across groups, and has no comma (the free text is comma separated).
//
// The vocabulary (groups, their tags, the order) is the app's own (tags.json beside the library index), never the
// files'. The filter: any of within a group, all of between the groups that have a chip on.
#pragma once

#include <a3t/Model.h>

#include <juce_core/juce_core.h>

#include <functional>
#include <optional>
#include <vector>

namespace tags
{
constexpr int vocabularyVersion = 1;
constexpr int maxGroups = 32, maxTagsPerGroup = 128, maxNameLength = 64, maxHiddenTags = 2048;
constexpr juce::int64 maxVocabularyBytes = 256 << 10;
// The filter's group of the free-text tags found in the library; no vocabulary group may take its name.
inline const juce::String freeGroupName = "My tags";

// How a group's tags are listed (the tag editor's ORDER): as arranged by hand, A–Z, or the most used first.
enum class Order
{
    manual,
    az,
    mostUsed
};

// A group's colour: an index into palette::tagGroup, noColour, or byPosition (no choice made: the group's place,
// as before the editor existed). The colour is only ever a small dot beside the group's name.
constexpr int noColour = -1, byPosition = -2;

struct Group
{
    juce::String name;
    juce::StringArray tags; // the manual order
    int colour = byPosition;
    Order order = Order::manual;
};

// The colour index a group's dot is painted in, the group standing at `position`; noColour: no dot.
inline int shownColour(const Group& group, int position)
{
    return group.colour == byPosition ? position : group.colour;
}

class Vocabulary
{
public:
    // The defaults.
    Vocabulary();
    explicit Vocabulary(std::vector<Group>);
    static Vocabulary defaults();

    const std::vector<Group>& groups() const { return all; }
    // The group holding `tag` (any case); -1 for none.
    int groupOf(const juce::String& tag) const;
    // The group called `name` (any case); -1 for none.
    int groupNamed(const juce::String& name) const;
    // The vocabulary's own spelling of `tag`; `tag` itself when it has none.
    juce::String spelling(const juce::String& tag) const;

    // Empty: added (trimmed); else why not.
    juce::String addGroup(const juce::String& name);
    juce::String addTag(int group, const juce::String& name);

    // The tag editor's changes. A refusal says why (empty: done); a move says whether it moved.
    juce::String renameGroup(int group, const juce::String& name);
    bool removeGroup(int group);
    bool moveGroup(int group, int delta);
    // A new name for `tag` (any case) within its group; a name held by any other tag is refused (a merge is
    // tagedit's, asked first).
    juce::String renameTag(const juce::String& tag, const juce::String& name);
    bool removeTag(const juce::String& tag);
    // One place earlier (-1) or later (+1) in its group's manual order.
    bool moveTag(const juce::String& tag, int delta);
    // To the end of `group`.
    juce::String moveTagTo(const juce::String& tag, int group);
    void setColour(int group, int colour);
    // The colour index to paint (noColour: no dot).
    int colourOf(int group) const;
    void setOrder(int group, Order);

    // The library's free tags put away from the editor's suggestions (HIDE), any case.
    void hide(const juce::String& tag);
    bool isHidden(const juce::String& tag) const;
    const juce::StringArray& hiddenTags() const { return hidden; }

    juce::var toJson() const;
    static std::optional<Vocabulary> fromJson(const juce::var&, juce::String& error);
    // A missing file is the defaults (true). A file that cannot be read leaves the defaults and says why (false).
    bool load(const juce::File&, juce::String& error);
    // A temporary beside it, renamed over it.
    bool save(const juce::File&, juce::String& error) const;

private:
    juce::String refusalForName(const juce::String& name) const;

    void pinColours();
    bool validGroup(int group) const { return group >= 0 && group < (int)all.size(); }

    std::vector<Group> all;
    juce::StringArray hidden;
};

// <index folder>/tags.json
juce::File vocabularyFileBeside(const juce::File& indexJson);

bool hasTag(const juce::StringArray& myTags, const juce::String& tag);
// `tag` set (in the vocabulary's spelling, at the end) or cleared (every case of it).
juce::StringArray toggled(const juce::StringArray& myTags, const Vocabulary&, const juce::String& tag);
// The vocabulary tags of myTags, in the vocabulary's order (THIS TRACK).
juce::StringArray setTags(const juce::StringArray& myTags, const Vocabulary&);
// The free text: myTags that are no vocabulary tag, in their order.
juce::StringArray freeTags(const juce::StringArray& myTags, const Vocabulary&);
juce::StringArray withoutVocabularyTags(const juce::StringArray& myTags, const Vocabulary&);
// myTags with its free text replaced by the comma separated `text` (the vocabulary tags stay, first).
juce::StringArray withFreeText(const juce::StringArray& myTags, const Vocabulary&, const juce::String& text);

// How many of `library`'s tracks (each its myTags) have `tag`, any case.
int usage(const std::vector<juce::StringArray>& library, const juce::String& tag);
// The group's tags in its order; most used: by usage, ties in the manual order.
juce::StringArray ordered(const Group&, const std::vector<juce::StringArray>& library);

// The filter's groups (each in its order): the vocabulary's, then "My tags" with the free tags of `library` (each track's myTags),
// sorted, once each, when there are any.
std::vector<Group> filterGroups(const Vocabulary&, const std::vector<juce::StringArray>& library);

class Filter
{
public:
    void toggle(const juce::String& tag);
    void clear() { on.clear(); }
    bool isOn(const juce::String& tag) const { return on.contains(tag.toLowerCase()); }
    bool active() const { return !on.isEmpty(); }

    bool matches(const juce::StringArray& myTags, const std::vector<Group>&) const;
    int count(const std::vector<juce::StringArray>& library, const std::vector<Group>&) const;
    // What `count` would be after a tap on `tag`.
    int countIfToggled(const juce::String& tag, const std::vector<juce::StringArray>& library,
                       const std::vector<Group>&) const;
    // "Deep House or Melodic and Peak": the groups' spelling and order; empty when nothing is on.
    juce::String describe(const std::vector<Group>&) const;

private:
    juce::StringArray on; // lower case
};

// A tag offered for a track, never set by itself: tapping it adds it (to the vocabulary when it is new there) and
// sets it. `group` is where it is offered (-1 from a source: where the vocabulary has it, else Genre).
struct Suggestion
{
    juce::String tag;
    int group = -1;
    juce::String source; // what suggests it, for the chip's tip: "Discogs style", ...
};
using SuggestionSource = std::function<std::vector<Suggestion>(const a3t::TrackInfo&)>;

// The genre field's comma separated styles (what `a3tunes enrich` writes there from Discogs), as Genre suggestions.
std::vector<Suggestion> genreStyles(const a3t::TrackInfo&);

// Every source's suggestions for `track` in their order, once each, without the tags it has; each in the
// vocabulary's spelling and group, a new one in Genre (else the first group).
std::vector<Suggestion> suggestionsFor(const a3t::TrackInfo&, const Vocabulary&, const std::vector<SuggestionSource>&);

// Tapping a suggestion: the tag joins its group when new there, then is set in myTags. Empty: done; else why not.
juce::String take(const Suggestion&, Vocabulary&, juce::StringArray& myTags);
} // namespace tags
