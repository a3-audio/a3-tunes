// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "DropDecision.h"

namespace
{
bool canOpen(const DroppedFile& dropped)
{
    return dropped.kind == DroppedKind::a3mkv || dropped.kind == DroppedKind::plainAudio;
}

juce::String filesText(int count)
{
    return juce::String(count) + (count == 1 ? " more file" : " more files");
}
} // namespace

juce::String DropDecision::note() const
{
    juce::StringArray parts;
    if (open && alreadyOpen)
        parts.add(open->file.getFileName() + " is already open");
    if (more > 0)
        parts.add(filesText(more) + " dropped");
    if (!refusals.empty())
    {
        // One reason in full keeps the line readable; the count says the rest were refused too.
        auto refused = refusals.front().text;
        if (refusals.size() > 1)
            refused << " (" << juce::String((int)refusals.size() - 1) << " more refused)";
        parts.add(refused);
    }
    return parts.joinIntoString("; ");
}

DropDecision decideDrop(const std::vector<DroppedFile>& classified, const juce::File& shown)
{
    DropDecision decision;
    for (const auto& dropped : classified)
    {
        if (dropped.kind == DroppedKind::plainAudio && dropped.separable)
            decision.separable.push_back(dropped.file);
        if (!canOpen(dropped))
            decision.refusals.push_back({dropped.file, dropped.refusal});
        else if (!decision.open)
            decision.open = dropped;
        else
            ++decision.more;
    }
    decision.alreadyOpen = decision.open && shown != juce::File() && decision.open->file == shown;
    return decision;
}

DropDecision decideDrop(const juce::StringArray& paths, const juce::File& shown)
{
    return decideDrop(classifyDropped(paths), shown);
}
