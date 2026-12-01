// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "PreparedEvents.h"

#include "PrepareEvents.h"

namespace
{
// The set and seed names StemDeck's tool saw when Tunes ran it as a child (the stems linked in as
// `track - N - <label>.flac`): the seeds come from that name, so the events stay what they were.
const juce::String setName = "track";

EventsResult failure(const juce::String& error)
{
    EventsResult result;
    result.error = error;
    return result;
}

StemSet stemSetOf(const EventsJob& job)
{
    StemSet set;
    set.name = setName;
    for (size_t s = 0; s < job.stems.size(); ++s)
    {
        set.files[s] = job.stems[s];
        set.stemNames[s] = job.labels[s];
    }
    return set;
}

prepareevents::Progress progressOf(const EventsProgress& progress)
{
    prepareevents::Progress forwarded;
    forwarded.shouldAbort = progress.shouldAbort;
    if (progress.onStage)
        forwarded.onStage = [onStage = progress.onStage](prepareevents::Stage stage) {
            onStage(prepareevents::stageName(stage));
        };
    return forwarded;
}
} // namespace

EventsResult prepareEvents(const EventsJob& job, const EventsProgress& progress)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    prepareevents::Options options;
    options.rules = eventrules::RuleSet::v3;
    // The stems sit in the work dir: a levels cache beside them would only be thrown away.
    options.storeLevels = false;

    const auto seedName = (setName + " - 1 - " + job.labels[0]).toStdString();
    const auto prepared = prepareevents::prepareShots(stemSetOf(job), job.grid, seedName, {}, options, formats,
                                                      progressOf(progress));
    if (prepared.verdict == prepareevents::Verdict::aborted)
        return failure("preparing events: interrupted");
    if (prepared.verdict != prepareevents::Verdict::ready)
        return failure("preparing events: " + prepared.message);

    EventsResult result;
    for (const auto& shot : prepared.shots)
        result.events.push_back(prepareevents::toA3tEvent(shot));
    a3t::sortEvents(result.events);
    result.ok = true;
    return result;
}
