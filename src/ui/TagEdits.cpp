// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "TagEdits.h"

#include <algorithm>

namespace tagedit
{
juce::StringArray apply(const Change& change, const juce::StringArray& myTags)
{
    if (!affects(change, myTags))
        return myTags;
    const auto replacing = change.kind != Change::Kind::remove;
    // The new name stands once, where the first of the old or the new one stood.
    juce::StringArray out;
    bool placed = false;
    for (const auto& tag : myTags)
    {
        const auto isOld = tag.equalsIgnoreCase(change.tag);
        const auto isNew = replacing && tag.equalsIgnoreCase(change.target);
        if (!isOld && !isNew)
        {
            out.add(tag);
            continue;
        }
        if (replacing && !placed)
        {
            out.add(change.target);
            placed = true;
        }
    }
    return out;
}

bool affects(const Change& change, const juce::StringArray& myTags)
{
    return tags::hasTag(myTags, change.tag);
}

std::vector<int> affected(const Change& change, const std::vector<juce::StringArray>& library)
{
    std::vector<int> out;
    for (size_t i = 0; i < library.size(); ++i)
        if (affects(change, library[i]))
            out.push_back((int)i);
    return out;
}

juce::String applyTo(tags::Vocabulary& vocabulary, const Change& change)
{
    const auto group = vocabulary.groupOf(change.tag);
    if (group < 0)
        return change.tag + " is no tag";
    switch (change.kind)
    {
        case Change::Kind::rename:
            return vocabulary.renameTag(change.tag, change.target);
        case Change::Kind::merge:
            if (vocabulary.groupOf(change.target) != group || change.target.equalsIgnoreCase(change.tag))
                return "a tag merges only into another tag of its group";
            vocabulary.removeTag(change.tag);
            return {};
        case Change::Kind::remove:
            vocabulary.removeTag(change.tag);
            return {};
    }
    return {};
}

RenamePlan planRename(const tags::Vocabulary& vocabulary, const juce::String& tag, const juce::String& newName)
{
    const auto name = newName.trim();
    const auto group = vocabulary.groupOf(tag);
    if (group < 0)
        return {RenamePlan::Kind::refused, name, tag + " is no tag"};
    if (name == vocabulary.spelling(tag))
        return {RenamePlan::Kind::unchanged, name, {}};
    const auto holder = vocabulary.groupOf(name);
    if (holder == group && !name.equalsIgnoreCase(tag))
        return {RenamePlan::Kind::merge, vocabulary.spelling(name), {}};
    auto trial = vocabulary;
    if (const auto why = trial.renameTag(tag, name); why.isNotEmpty())
        return {RenamePlan::Kind::refused, name, why};
    return {RenamePlan::Kind::rename, name, {}};
}

juce::StringArray mergeTargets(const tags::Vocabulary& vocabulary, const juce::String& tag)
{
    const auto group = vocabulary.groupOf(tag);
    if (group < 0)
        return {};
    juce::StringArray out;
    for (const auto& other : vocabulary.groups()[(size_t)group].tags)
        if (!other.equalsIgnoreCase(tag))
            out.add(other);
    return out;
}

std::vector<Change> groupRemoval(const tags::Vocabulary& vocabulary, int group)
{
    if (group < 0 || group >= (int)vocabulary.groups().size())
        return {};
    std::vector<Change> out;
    for (const auto& tag : vocabulary.groups()[(size_t)group].tags)
        out.push_back({Change::Kind::remove, tag, {}});
    return out;
}

std::vector<Found> librarySuggestions(const tags::Vocabulary& vocabulary, const std::vector<juce::StringArray>& library)
{
    std::vector<Found> out;
    for (const auto& myTags : library)
    {
        juce::StringArray counted; // a track counts once, whatever case it repeats a tag in
        for (const auto& tag : tags::freeTags(myTags, vocabulary))
        {
            if (vocabulary.isHidden(tag) || tags::hasTag(counted, tag))
                continue;
            counted.add(tag);
            const auto known = std::find_if(out.begin(), out.end(), [&tag](const Found& f) { return f.tag.equalsIgnoreCase(tag); });
            if (known != out.end())
                ++known->tracks;
            else
                out.push_back({tag, 1});
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Found& a, const Found& b) { return a.tracks > b.tracks; });
    return out;
}
} // namespace tagedit

namespace tagedit
{
EditSession::EditSession(tags::Vocabulary vocabulary, TrackWriter writer, TrackRestorer restorer)
    : words(std::move(vocabulary)), write(std::move(writer)), restore(std::move(restorer))
{
}

juce::String EditSession::edit(const std::function<juce::String(tags::Vocabulary&)>& step)
{
    auto changed = words;
    if (const auto why = step(changed); why.isNotEmpty())
        return why;
    steps.push_back({words, {}});
    words = std::move(changed);
    return {};
}

WriteReport EditSession::carryOut(const std::vector<Change>& changes,
                                  const std::function<juce::String(tags::Vocabulary&)>& vocabularyStep)
{
    auto changed = words;
    for (const auto& c : changes)
        if (const auto why = applyTo(changed, c); why.isNotEmpty())
            return {{}, {}, why};
    if (vocabularyStep)
        if (const auto why = vocabularyStep(changed); why.isNotEmpty())
            return {{}, {}, why};
    auto report = write ? write(changes) : WriteReport{};
    steps.push_back({words, report.before});
    words = std::move(changed);
    return report;
}

WriteReport EditSession::change(const std::vector<Change>& changes)
{
    return carryOut(changes, {});
}

WriteReport EditSession::removeGroup(int group)
{
    if (group < 0 || group >= (int)words.groups().size())
        return {{}, {}, "no such group"};
    return carryOut(groupRemoval(words, group),
                    [group](tags::Vocabulary& v) { return v.removeGroup(group) ? juce::String() : juce::String("no such group"); });
}

bool EditSession::undo()
{
    if (steps.empty())
        return false;
    auto step = std::move(steps.back());
    steps.pop_back();
    if (!step.tracks.empty() && restore)
        restore(step.tracks);
    words = std::move(step.vocabulary);
    return true;
}
} // namespace tagedit
