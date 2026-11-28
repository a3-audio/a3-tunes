// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "PreparedEvents.h"

#include <unistd.h>

namespace
{
constexpr int eventsTimeoutMs = 15 * 60 * 1000;
const juce::String setName = "track";
const juce::String toolName = "stemdeck-prepare-events";

EventsResult failure(const juce::String& error)
{
    EventsResult result;
    result.error = error;
    return result;
}

// A hard link where the file system allows it (the stems are large), else a copy.
bool linkOrCopy(const juce::File& from, const juce::File& to)
{
    if (::link(from.getFullPathName().toRawUTF8(), to.getFullPathName().toRawUTF8()) == 0)
        return true;
    return from.copyFileTo(to);
}

// The stems as one set the way StemDeck groups files: `track - N - <label>.flac`.
std::optional<StemSet> linkSet(const EventsJob& job, const juce::File& library, juce::String& problem)
{
    StemSet set;
    set.name = setName;
    for (size_t s = 0; s < job.stems.size(); ++s)
    {
        auto target = library.getChildFile(setName + " - " + juce::String((int)s + 1) + " - " + job.labels[s] + ".flac");
        if (!linkOrCopy(job.stems[s], target))
        {
            problem = "cannot place stem " + juce::String((int)s + 1) + " at " + target.getFullPathName();
            return std::nullopt;
        }
        set.files[s] = target;
        set.stemNames[s] = job.labels[s];
    }
    return set;
}

// The rules report a set they could not do on stdout, as "skipped <set>: <why>".
juce::String skippedLine(const juce::String& out)
{
    for (const auto& line : juce::StringArray::fromLines(out))
        if (line.startsWith("skipped "))
            return line;
    return {};
}

// stemevents' file, version 1: {"version": 1, "events": [...]}.
bool readEventsFile(const juce::File& file, std::vector<a3t::Event>& events, juce::String& problem)
{
    const auto root = juce::JSON::parse(file.loadFileAsString());
    const auto* list = root.getProperty("events", {}).getArray();
    if (list == nullptr)
    {
        problem = toolName + " wrote an events file without an event list: " + file.getFullPathName();
        return false;
    }
    for (int i = 0; i < list->size(); ++i)
    {
        auto event = a3t::eventFromVar(list->getReference(i));
        if (!event)
        {
            problem = toolName + " wrote event " + juce::String(i + 1) + " in a form the format does not take";
            return false;
        }
        events.push_back(*event);
    }
    a3t::sortEvents(events);
    return true;
}
} // namespace

EventsResult prepareEvents(const EventsJob& job, ToolRunner& runner)
{
    auto library = job.workDir.getNonexistentChildFile("events-library", "");
    if (!library.createDirectory())
        return failure("cannot create " + library.getFullPathName());

    juce::String problem;
    auto set = linkSet(job, library, problem);
    if (!set)
        return failure(problem);

    // The grid the rules lay their bars on: StemDeck's cache entry for exactly these files.
    auto cacheFile = job.workDir.getNonexistentChildFile("analysis", ".xml");
    AnalysisCache(cacheFile).store(*set, job.grid);

    auto ran = runner.run(job.tool,
                          {library.getFullPathName(), "--cache", cacheFile.getFullPathName(), "--ffmpeg",
                           job.ffmpeg.getFullPathName()},
                          {}, eventsTimeoutMs);
    if (ran.exitCode != 0 || ran.timedOut)
    {
        auto message = toolName + (ran.timedOut ? " timed out" : " failed with exit code " + juce::String(ran.exitCode));
        auto said = lastLines(ran.err.isNotEmpty() ? ran.err : ran.out, 10);
        return failure(said.isEmpty() ? message : message + ":\n" + said);
    }
    if (auto skipped = skippedLine(ran.out); skipped.isNotEmpty())
        return failure(toolName + ": " + skipped);

    EventsResult result;
    auto eventsFile = set->files[0].withFileExtension("a3events.json");
    if (eventsFile.existsAsFile() && !readEventsFile(eventsFile, result.events, problem))
        return failure(problem);
    result.ok = true;
    return result;
}
