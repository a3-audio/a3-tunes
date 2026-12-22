// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DropPlan.h"

#include <AnalyzeFinish.h>
#include <AnalyzeStore.h>
#include <OneUpload.h>
#include <Prepare.h>

#include <a3t/Reader.h>

#include <juce_audio_formats/juce_audio_formats.h>

#include <map>
#include <memory>
#include <set>

namespace
{
const juce::StringArray audioExtensions{".wav", ".aif", ".aiff", ".flac"};
constexpr double separatorRate = 44100.0;

bool isAudioName(const juce::File& file)
{
    return audioExtensions.contains(file.getFileExtension().toLowerCase());
}

bool hiddenBelow(const juce::File& file, const juce::File& top)
{
    for (auto f = file; f != top && f.isAChildOf(top); f = f.getParentDirectory())
        if (f.getFileName().startsWithChar('.'))
            return true;
    return false;
}

void collectFolder(const juce::File& folder, std::vector<DroppedAudio>& found)
{
    auto files = folder.findChildFiles(juce::File::findFiles, true, "*", juce::File::FollowSymlinks::no);
    files.sort();
    const auto base = folder.getParentDirectory();
    for (const auto& file : files)
        if (isAudioName(file) && !hiddenBelow(file, folder))
            found.push_back({file, file.getParentDirectory().getRelativePathFrom(base)});
}

juce::String plural(int count, const juce::String& one, const juce::String& many)
{
    return juce::String(count) + " " + (count == 1 ? one : many);
}

// What the separator refuses before any upload (prepare's own checks), from the header alone.
juce::String headerRefusal(const std::optional<AudioHeader>& header)
{
    if (!header || header->seconds <= 0)
        return "does not read as audio";
    if (header->sampleRate != separatorRate)
        return juce::String(juce::roundToInt(header->sampleRate)) + " Hz: the separator takes 44.1 kHz only";
    if (header->channels < 1 || header->channels > 2)
        return juce::String(header->channels) + " channels: give mono or stereo";
    if (header->seconds > longestTrackSeconds)
        return "longer than 20 min: the separator takes 20 min at most";
    return {};
}
} // namespace

std::vector<DroppedAudio> collectDroppedAudio(const juce::StringArray& paths)
{
    std::vector<DroppedAudio> found;
    for (const auto& path : paths)
    {
        const juce::File file(path);
        if (file.isDirectory())
            collectFolder(file, found);
        else if (file.existsAsFile() && isAudioName(file))
            found.push_back({file, {}});
    }
    return found;
}

juce::File dropTargetFor(const juce::File& root, const DroppedAudio& dropped)
{
    const auto folder = dropped.subfolder.isEmpty() ? root : root.getChildFile(dropped.subfolder);
    return folder.getChildFile(dropped.file.getFileNameWithoutExtension() + ".a3mkv");
}

DropFacts libraryFacts(const juce::Array<juce::File>& roots)
{
    auto byName = std::make_shared<std::map<juce::String, juce::File>>();
    for (const auto& root : roots)
    {
        auto sets = root.findChildFiles(juce::File::findFiles, true, "*.a3mkv", juce::File::FollowSymlinks::no);
        sets.sort();
        for (const auto& set : sets)
            byName->emplace(set.getFileName(), set);
    }
    DropFacts facts;
    facts.existingSet = [byName](const juce::String& name) -> std::optional<juce::File> {
        const auto found = byName->find(name);
        if (found == byName->end())
            return std::nullopt;
        return found->second;
    };
    facts.analysed = [](const juce::File& set) {
        const auto opened = a3t::openTrack(set);
        return opened.status == a3t::Status::ok && analyzestore::read(opened.data).has_value();
    };
    facts.hasStems = [](const juce::File& set) { return !oneupload::holdsOriginalOnly(set); };
    facts.unfinished = [](const juce::File& set) {
        return analyzefinish::missingOf(set) != analyzefinish::Missing::nothing;
    };
    facts.header = [](const juce::File& file) -> std::optional<AudioHeader> {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
        if (reader == nullptr || reader->sampleRate <= 0)
            return std::nullopt;
        return AudioHeader{reader->sampleRate, (int)reader->numChannels,
                           (double)reader->lengthInSamples / reader->sampleRate};
    };
    return facts;
}

DropPlan planDrop(const std::vector<DroppedAudio>& dropped, const juce::File& root, const DropFacts& facts)
{
    DropPlan plan;
    std::set<juce::String> planned; // set names this drop makes or analyses already
    for (const auto& source : dropped)
    {
        PlannedTrack track;
        track.source = source;
        track.set = dropTargetFor(root, source);
        const auto name = track.set.getFileName();
        if (!planned.insert(name).second)
        {
            track.why = "a dropped track of the same name makes " + name + " already";
            ++plan.notSeparable;
        }
        else if (const auto existing = facts.existingSet(name))
        {
            track.set = *existing;
            if (facts.hasStems && !facts.hasStems(*existing))
            {
                if (const auto header = facts.header(source.file); headerRefusal(header).isNotEmpty())
                {
                    track.why = source.file.getFileName() + ": " + headerRefusal(header);
                    ++plan.notSeparable;
                }
                else
                {
                    track.work = DropWork::addStems;
                    ++plan.toAddStems;
                    plan.separateSeconds += header->seconds;
                }
            }
            else if (facts.analysed(*existing) && facts.unfinished && facts.unfinished(*existing))
            {
                track.work = DropWork::analyseOnly;
                ++plan.toFinish;
            }
            else if (facts.analysed(*existing))
            {
                track.why = name + " is in the library and analysed";
                ++plan.alreadyDone;
            }
            else
            {
                track.work = DropWork::analyseOnly;
                ++plan.toAnalyse;
            }
        }
        else if (const auto header = facts.header(source.file); headerRefusal(header).isNotEmpty())
        {
            track.why = source.file.getFileName() + ": " + headerRefusal(header);
            ++plan.notSeparable;
        }
        else
        {
            track.work = DropWork::separate;
            ++plan.toSeparate;
            plan.separateSeconds += header->seconds;
        }
        plan.tracks.push_back(std::move(track));
    }
    return plan;
}

juce::String DropPlan::question(const juce::File& root, const juce::String& costHint) const
{
    juce::StringArray parts;
    if (toSeparate > 0)
        parts.add("Separate and analyse " + plural(toSeparate, "track", "tracks") + " into " + root.getFullPathName()
                  + " (sub-folders as dropped).");
    if (toAddStems > 0)
        parts.add("Add the stems to " + plural(toAddStems, "set", "sets") + " already in the library without them.");
    if (toAnalyse > 0)
        parts.add("Analyse " + plural(toAnalyse, "set", "sets") + " already in the library without an analysis.");
    if (toFinish > 0)
        parts.add("Finish " + plural(toFinish, "set", "sets") + " already in the library without "
                  + (toFinish == 1 ? "its" : "their") + " 3D events (analysed again where only the grid came).");
    if (skipped() > 0)
        parts.add(juce::String(skipped()) + " skipped (" + juce::String(alreadyDone) + " already in the library and analysed, "
                  + juce::String(notSeparable) + " not separable).");
    if (toSeparate + toAddStems > 0)
        parts.add(costHint + " for the separation; the grid and hot cues come from the same job, one upload a track, "
                             "and add a little that is not estimated.");
    parts.add("Everything then runs on its own, one track after another; failures are listed at the end.");
    return parts.joinIntoString("\n");
}

juce::String DropPlan::nothingText() const
{
    return "Nothing to do: " + plural((int)tracks.size(), "track", "tracks") + " dropped, " + juce::String(alreadyDone)
           + " already in the library and analysed, " + juce::String(notSeparable) + " not separable";
}
