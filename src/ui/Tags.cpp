// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Tags.h"

#include <algorithm>

namespace tags
{
namespace
{
juce::StringArray listOf(std::initializer_list<const char*> items)
{
    juce::StringArray out;
    for (const auto* item : items)
        out.add(item);
    return out;
}

int indexIgnoringCase(const juce::StringArray& strings, const juce::String& text)
{
    for (int i = 0; i < strings.size(); ++i)
        if (strings[i].equalsIgnoreCase(text))
            return i;
    return -1;
}

juce::StringArray splitTrimmed(const juce::String& text)
{
    juce::StringArray out;
    out.addTokens(text, ",", {});
    out.trim();
    out.removeEmptyStrings();
    return out;
}

// The groups with a chip on, each with its chips on.
std::vector<juce::StringArray> onPerGroup(const juce::StringArray& on, const std::vector<Group>& groups)
{
    std::vector<juce::StringArray> out;
    for (const auto& group : groups)
    {
        juce::StringArray chosen;
        for (const auto& tag : group.tags)
            if (on.contains(tag.toLowerCase()))
                chosen.add(tag);
        if (!chosen.isEmpty())
            out.push_back(chosen);
    }
    return out;
}

bool matchesOn(const juce::StringArray& on, const juce::StringArray& myTags, const std::vector<Group>& groups)
{
    for (const auto& chosen : onPerGroup(on, groups))
    {
        const auto any = std::any_of(chosen.begin(), chosen.end(),
                                     [&myTags](const juce::String& tag) { return hasTag(myTags, tag); });
        if (!any)
            return false;
    }
    return true;
}

int countOn(const juce::StringArray& on, const std::vector<juce::StringArray>& library, const std::vector<Group>& groups)
{
    return (int)std::count_if(library.begin(), library.end(),
                              [&](const juce::StringArray& myTags) { return matchesOn(on, myTags, groups); });
}

juce::StringArray toggledIn(juce::StringArray on, const juce::String& tag)
{
    const auto key = tag.toLowerCase();
    if (on.contains(key))
        on.removeString(key);
    else
        on.add(key);
    return on;
}
juce::String orderName(Order order)
{
    switch (order)
    {
        case Order::az: return "az";
        case Order::mostUsed: return "mostUsed";
        case Order::manual: break;
    }
    return "manual";
}

Order orderNamed(const juce::String& name)
{
    if (name == "az")
        return Order::az;
    if (name == "mostUsed")
        return Order::mostUsed;
    return Order::manual;
}
} // namespace

Vocabulary::Vocabulary() : all(defaults().all) {}

Vocabulary::Vocabulary(std::vector<Group> groups) : all(std::move(groups)) {}

Vocabulary Vocabulary::defaults()
{
    return Vocabulary(std::vector<Group>{
        {"Genre", listOf({"House", "Deep House", "Tech House", "Techno", "Melodic", "Afro", "Disco", "Breaks", "Electro",
                          "Ambient", "Downtempo", "Acid", "Tribal", "Minimal", "Dub", "Latin"})},
        {"Components", listOf({"Vocal", "Bassline", "Piano", "Percussion", "Acid line", "Strings", "Pads", "Arp",
                               "Big drop", "Clap roll"})},
        {"Situation", listOf({"Warm-up", "Build", "Peak", "Closing", "Sunrise", "Sunset", "Peak hour", "Chill", "Lounge",
                              "Bridge"})},
    });
}

int Vocabulary::groupOf(const juce::String& tag) const
{
    for (size_t g = 0; g < all.size(); ++g)
        if (indexIgnoringCase(all[g].tags, tag) >= 0)
            return (int)g;
    return -1;
}

int Vocabulary::groupNamed(const juce::String& name) const
{
    for (size_t g = 0; g < all.size(); ++g)
        if (all[g].name.equalsIgnoreCase(name.trim()))
            return (int)g;
    return -1;
}

juce::String Vocabulary::spelling(const juce::String& tag) const
{
    const auto group = groupOf(tag);
    if (group < 0)
        return tag;
    const auto& names = all[(size_t)group].tags;
    return names[indexIgnoringCase(names, tag)];
}

juce::String Vocabulary::refusalForName(const juce::String& name) const
{
    if (name.isEmpty())
        return "a name is needed";
    if (name.length() > maxNameLength)
        return "at most " + juce::String(maxNameLength) + " characters";
    if (name.containsChar(','))
        return "no commas (they separate the free text)";
    return {};
}

juce::String Vocabulary::addGroup(const juce::String& raw)
{
    const auto name = raw.trim();
    if (const auto why = refusalForName(name); why.isNotEmpty())
        return why;
    if (name.equalsIgnoreCase(freeGroupName))
        return "\"" + freeGroupName + "\" is the free text's group";
    if (groupNamed(name) >= 0)
        return "there is a group " + name + " already";
    if ((int)all.size() >= maxGroups)
        return "at most " + juce::String(maxGroups) + " groups";
    all.push_back({name, {}});
    return {};
}

juce::String Vocabulary::addTag(int group, const juce::String& raw)
{
    if (group < 0 || group >= (int)all.size())
        return "no such group";
    const auto name = raw.trim();
    if (const auto why = refusalForName(name); why.isNotEmpty())
        return why;
    if (const auto holder = groupOf(name); holder >= 0)
        return spelling(name) + " is a tag of " + all[(size_t)holder].name + " already";
    auto& tags = all[(size_t)group].tags;
    if (tags.size() >= maxTagsPerGroup)
        return "at most " + juce::String(maxTagsPerGroup) + " tags a group";
    tags.add(name);
    hidden.removeString(name, true);
    return {};
}

juce::var Vocabulary::toJson() const
{
    juce::Array<juce::var> groups;
    for (const auto& group : all)
    {
        auto* object = new juce::DynamicObject();
        object->setProperty("name", group.name);
        juce::Array<juce::var> names;
        for (const auto& tag : group.tags)
            names.add(tag);
        object->setProperty("tags", names);
        if (group.colour != byPosition)
            object->setProperty("colour", group.colour);
        if (group.order != Order::manual)
            object->setProperty("order", orderName(group.order));
        groups.add(juce::var(object));
    }
    auto* root = new juce::DynamicObject();
    root->setProperty("version", vocabularyVersion);
    root->setProperty("groups", groups);
    if (!hidden.isEmpty())
    {
        juce::Array<juce::var> put;
        for (const auto& tag : hidden)
            put.add(tag);
        root->setProperty("hidden", put);
    }
    return juce::var(root);
}

std::optional<Vocabulary> Vocabulary::fromJson(const juce::var& root, juce::String& error)
{
    if (!root.isObject() || (int)root["version"] != vocabularyVersion)
    {
        error = "not a tag vocabulary of version " + juce::String(vocabularyVersion);
        return std::nullopt;
    }
    const auto* groups = root["groups"].getArray();
    if (groups == nullptr)
    {
        error = "no groups";
        return std::nullopt;
    }
    // Built through addGroup and addTag, so a hand-edited file keeps their rules; what breaks them is left out.
    Vocabulary out(std::vector<Group>{});
    for (const auto& group : *groups)
    {
        if (out.addGroup(group["name"].toString()).isNotEmpty())
            continue;
        const auto index = (int)out.all.size() - 1;
        if (const auto* names = group["tags"].getArray())
            for (const auto& name : *names)
                if (name.isString())
                    out.addTag(index, name.toString());
        if (group.hasProperty("colour") && group["colour"].isInt())
            out.setColour(index, juce::jlimit(noColour, 255, (int)group["colour"]));
        out.setOrder(index, orderNamed(group["order"].toString()));
    }
    if (const auto* put = root["hidden"].getArray())
        for (const auto& tag : *put)
            if (tag.isString() && out.hidden.size() < maxHiddenTags)
                out.hide(tag.toString());
    return out;
}

bool Vocabulary::load(const juce::File& file, juce::String& error)
{
    if (!file.existsAsFile())
        return true;
    if (file.getSize() > maxVocabularyBytes)
    {
        error = file.getFullPathName() + " is too large";
        return false;
    }
    auto read = fromJson(juce::JSON::parse(file.loadFileAsString()), error);
    if (!read)
    {
        error = file.getFullPathName() + ": " + error;
        return false;
    }
    *this = std::move(*read);
    return true;
}

bool Vocabulary::save(const juce::File& file, juce::String& error) const
{
    if (!file.getParentDirectory().createDirectory())
    {
        error = "cannot create " + file.getParentDirectory().getFullPathName();
        return false;
    }
    juce::TemporaryFile temp(file);
    if (!temp.getFile().replaceWithText(juce::JSON::toString(toJson()), false, false, "\n")
        || !temp.overwriteTargetFileWithTemporary())
    {
        error = "cannot write " + file.getFullPathName();
        return false;
    }
    return true;
}

juce::File vocabularyFileBeside(const juce::File& indexJson)
{
    return indexJson.getSiblingFile("tags.json");
}

bool hasTag(const juce::StringArray& myTags, const juce::String& tag)
{
    return indexIgnoringCase(myTags, tag) >= 0;
}

juce::StringArray toggled(const juce::StringArray& myTags, const Vocabulary& vocabulary, const juce::String& tag)
{
    auto out = myTags;
    if (!hasTag(out, tag))
    {
        out.add(vocabulary.spelling(tag));
        return out;
    }
    for (int i = out.size(); --i >= 0;)
        if (out[i].equalsIgnoreCase(tag))
            out.remove(i);
    return out;
}

juce::StringArray setTags(const juce::StringArray& myTags, const Vocabulary& vocabulary)
{
    juce::StringArray out;
    for (const auto& group : vocabulary.groups())
        for (const auto& tag : group.tags)
            if (hasTag(myTags, tag))
                out.add(tag);
    return out;
}

juce::StringArray freeTags(const juce::StringArray& myTags, const Vocabulary& vocabulary)
{
    juce::StringArray out;
    for (const auto& tag : myTags)
        if (vocabulary.groupOf(tag) < 0)
            out.add(tag);
    return out;
}

juce::StringArray withoutVocabularyTags(const juce::StringArray& myTags, const Vocabulary& vocabulary)
{
    return freeTags(myTags, vocabulary);
}

juce::StringArray withFreeText(const juce::StringArray& myTags, const Vocabulary& vocabulary, const juce::String& text)
{
    juce::StringArray out;
    for (const auto& tag : myTags)
        if (vocabulary.groupOf(tag) >= 0)
            out.add(tag);
    out.addArray(splitTrimmed(text));
    return out;
}

std::vector<Group> filterGroups(const Vocabulary& vocabulary, const std::vector<juce::StringArray>& library)
{
    auto groups = vocabulary.groups();
    for (auto& group : groups)
        group.tags = ordered(group, library);
    juce::StringArray found;
    for (const auto& myTags : library)
        for (const auto& tag : freeTags(myTags, vocabulary))
            if (!hasTag(found, tag))
                found.add(tag);
    if (found.isEmpty())
        return groups;
    found.sortNatural();
    groups.push_back({freeGroupName, found});
    return groups;
}

void Filter::toggle(const juce::String& tag)
{
    on = toggledIn(on, tag);
}

bool Filter::matches(const juce::StringArray& myTags, const std::vector<Group>& groups) const
{
    return matchesOn(on, myTags, groups);
}

int Filter::count(const std::vector<juce::StringArray>& library, const std::vector<Group>& groups) const
{
    return countOn(on, library, groups);
}

int Filter::countIfToggled(const juce::String& tag, const std::vector<juce::StringArray>& library,
                           const std::vector<Group>& groups) const
{
    return countOn(toggledIn(on, tag), library, groups);
}

juce::String Filter::describe(const std::vector<Group>& groups) const
{
    juce::StringArray parts;
    for (const auto& chosen : onPerGroup(on, groups))
        parts.add(chosen.joinIntoString(" or "));
    return parts.joinIntoString(" and ");
}

std::vector<Suggestion> genreStyles(const a3t::TrackInfo& track)
{
    std::vector<Suggestion> out;
    for (const auto& style : splitTrimmed(track.genre))
        out.push_back({style, -1, "Discogs style"});
    return out;
}

std::vector<Suggestion> suggestionsFor(const a3t::TrackInfo& track, const Vocabulary& vocabulary,
                                       const std::vector<SuggestionSource>& sources)
{
    const auto genre = vocabulary.groupNamed("Genre");
    const auto fallback = genre >= 0 ? genre : (vocabulary.groups().empty() ? -1 : 0);
    std::vector<Suggestion> out;
    juce::StringArray seen;
    for (const auto& source : sources)
        for (auto suggestion : source(track))
        {
            if (suggestion.tag.isEmpty() || hasTag(seen, suggestion.tag) || hasTag(track.myTags, suggestion.tag))
                continue;
            seen.add(suggestion.tag);
            const auto holder = vocabulary.groupOf(suggestion.tag);
            suggestion.tag = vocabulary.spelling(suggestion.tag);
            suggestion.group = holder >= 0 ? holder : (suggestion.group >= 0 ? suggestion.group : fallback);
            out.push_back(suggestion);
        }
    return out;
}

juce::String take(const Suggestion& suggestion, Vocabulary& vocabulary, juce::StringArray& myTags)
{
    if (vocabulary.groupOf(suggestion.tag) < 0)
        if (const auto why = vocabulary.addTag(suggestion.group, suggestion.tag); why.isNotEmpty())
            return why;
    if (!hasTag(myTags, suggestion.tag))
        myTags = toggled(myTags, vocabulary, suggestion.tag);
    return {};
}
} // namespace tags


namespace tags
{
juce::String Vocabulary::renameGroup(int group, const juce::String& raw)
{
    if (!validGroup(group))
        return "no such group";
    const auto name = raw.trim();
    if (const auto why = refusalForName(name); why.isNotEmpty())
        return why;
    if (name.equalsIgnoreCase(freeGroupName))
        return "\"" + freeGroupName + "\" is the free text's group";
    if (const auto holder = groupNamed(name); holder >= 0 && holder != group)
        return "there is a group " + all[(size_t)holder].name + " already";
    all[(size_t)group].name = name;
    return {};
}

// A group whose colour is its position keeps the colour it shows: the positions change.
void Vocabulary::pinColours()
{
    for (size_t g = 0; g < all.size(); ++g)
        if (all[g].colour == byPosition)
            all[g].colour = (int)g;
}

bool Vocabulary::removeGroup(int group)
{
    if (!validGroup(group))
        return false;
    pinColours();
    all.erase(all.begin() + group);
    return true;
}

bool Vocabulary::moveGroup(int group, int delta)
{
    const auto to = group + delta;
    if (!validGroup(group) || !validGroup(to) || delta == 0)
        return false;
    pinColours();
    std::swap(all[(size_t)group], all[(size_t)to]);
    return true;
}

juce::String Vocabulary::renameTag(const juce::String& tag, const juce::String& raw)
{
    const auto group = groupOf(tag);
    if (group < 0)
        return tag + " is no tag";
    const auto name = raw.trim();
    if (const auto why = refusalForName(name); why.isNotEmpty())
        return why;
    if (const auto holder = groupOf(name); holder >= 0 && !name.equalsIgnoreCase(tag))
        return spelling(name) + " is a tag of " + all[(size_t)holder].name + " already";
    auto& names = all[(size_t)group].tags;
    names.set(indexIgnoringCase(names, tag), name);
    return {};
}

bool Vocabulary::removeTag(const juce::String& tag)
{
    const auto group = groupOf(tag);
    if (group < 0)
        return false;
    auto& names = all[(size_t)group].tags;
    names.remove(indexIgnoringCase(names, tag));
    return true;
}

bool Vocabulary::moveTag(const juce::String& tag, int delta)
{
    const auto group = groupOf(tag);
    if (group < 0 || delta == 0)
        return false;
    auto& names = all[(size_t)group].tags;
    const auto from = indexIgnoringCase(names, tag);
    const auto to = from + delta;
    if (to < 0 || to >= names.size())
        return false;
    names.move(from, to);
    return true;
}

juce::String Vocabulary::moveTagTo(const juce::String& tag, int group)
{
    const auto holder = groupOf(tag);
    if (holder < 0)
        return tag + " is no tag";
    if (!validGroup(group))
        return "no such group";
    if (holder == group)
        return spelling(tag) + " is in " + all[(size_t)group].name + " already";
    auto& target = all[(size_t)group].tags;
    if (target.size() >= maxTagsPerGroup)
        return "at most " + juce::String(maxTagsPerGroup) + " tags a group";
    const auto name = spelling(tag);
    removeTag(tag);
    target.add(name);
    return {};
}

void Vocabulary::setColour(int group, int colour)
{
    if (validGroup(group))
        all[(size_t)group].colour = colour < 0 ? noColour : colour;
}

int Vocabulary::colourOf(int group) const
{
    if (!validGroup(group))
        return noColour;
    const auto colour = all[(size_t)group].colour;
    return colour == byPosition ? group : colour;
}

void Vocabulary::setOrder(int group, Order order)
{
    if (validGroup(group))
        all[(size_t)group].order = order;
}

void Vocabulary::hide(const juce::String& raw)
{
    const auto tag = raw.trim();
    if (tag.isNotEmpty() && indexIgnoringCase(hidden, tag) < 0)
        hidden.add(tag);
}

bool Vocabulary::isHidden(const juce::String& tag) const
{
    return indexIgnoringCase(hidden, tag.trim()) >= 0;
}

int usage(const std::vector<juce::StringArray>& library, const juce::String& tag)
{
    return (int)std::count_if(library.begin(), library.end(),
                              [&tag](const juce::StringArray& myTags) { return hasTag(myTags, tag); });
}

juce::StringArray ordered(const Group& group, const std::vector<juce::StringArray>& library)
{
    auto out = group.tags;
    if (group.order == Order::az)
    {
        out.sortNatural();
        return out;
    }
    if (group.order == Order::mostUsed)
    {
        std::vector<std::pair<int, juce::String>> counted;
        for (const auto& tag : group.tags)
            counted.emplace_back(usage(library, tag), tag);
        std::stable_sort(counted.begin(), counted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        out.clear();
        for (const auto& [count, tag] : counted)
            out.add(tag);
    }
    return out;
}
} // namespace tags
