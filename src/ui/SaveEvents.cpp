// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "SaveEvents.h"

#include <a3t/Writer.h>

SaveBase saveBaseOf(const LoadedTrack& track)
{
    return {track.file, track.stamp, track.open.data.uuid, track.open.appliedSidecar != juce::File()};
}

namespace
{
// Each event as the file will hold it: fields its type does not store (a Pos set's seed, say) are
// dropped, so the read-back compares what was meant to be written.
std::vector<a3t::Event> asStored(const std::vector<a3t::Event>& events)
{
    std::vector<a3t::Event> stored;
    for (const auto& event : events)
        if (auto back = a3t::eventFromVar(a3t::toVar(event)))
            stored.push_back(std::move(*back));
        else
            stored.push_back(event);
    return stored;
}

juce::String refusalFor(const SaveBase& base, const a3t::OpenResult& opened)
{
    if (opened.status != a3t::Status::ok)
        return "its a3t.json cannot be read as it was (" + opened.error + ")";
    if (opened.data.uuid != base.uuid)
        return "it is no longer the track that was opened (another uuid)";
    if (!opened.overLimit.isEmpty())
        return "it holds more than this reader keeps (" + opened.overLimit.joinIntoString(", ")
               + "); saving would drop the rest";
    return {};
}
} // namespace

SaveResult saveEvents(const SaveBase& base, std::vector<a3t::Event> events)
{
    const auto refuse = [&base](const juce::String& why) {
        return SaveResult{"Not saved: " + base.file.getFileName() + " " + why, {}};
    };
    if (base.sidecarApplied)
        return refuse("is shown with the rig's sidecar; merge it first (a3t merge), then open it again");
    if (stampOf(base.file) != base.stamp)
        return refuse("changed on disk since it was opened; open it again to edit that version");

    const auto opened = a3t::openTrack(base.file);
    if (const auto why = refusalFor(base, opened); why.isNotEmpty())
        return refuse(why);

    auto data = opened.data;
    a3t::sortEvents(events);
    data.events = std::move(events);
    data.revision = opened.data.revision + 1;
    // Checked as given, before the reader's view could quietly mend anything.
    if (const auto problem = a3t::checkValues(data); problem.isNotEmpty())
        return refuse("because the events break the format: " + problem);
    data.events = asStored(data.events);

    const auto written = a3t::rewriteMetadata(base.file, data);
    if (!written.ok)
        return refuse("(the file is unchanged): " + written.error);

    const auto readBack = a3t::openTrack(base.file);
    if (readBack.status != a3t::Status::ok || readBack.data.events != data.events)
        return {"Saved " + base.file.getFileName() + ", but reading it back gives other events: check it", {}};
    return {{}, stampOf(base.file)};
}
