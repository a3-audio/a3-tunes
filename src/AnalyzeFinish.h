// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// What ANALYZE does to a set after its analysis was stored (AnalyzeStore.h), so the set comes back newly
// analysed with its 3D events and hot cues:
//   1. its 3D events made again by rules v5: `a3tunes events --rules v5 --replace --only <set>`'s own code
//      (eventsbatch::prepareA3mkvFile), so hand events stay and only prepared shots are redone;
//   2. hot cues from the analysis on the pads it leaves free (analyzecues::suggest, which decides where).
// Both go into the set's sidecar beside it, as the rig's changes do; the file itself is not touched. A
// damaged, newer or foreign sidecar is left alone and the set gets neither.
#pragma once

#include <juce_core/juce_core.h>

#include <functional>

namespace analyzefinish
{
struct Finished
{
    bool eventsRenewed = false; // rules v5 ran (wrote, or found the events already so)
    int cuesSet = 0;
    juce::String eventsLine; // the events command's line for the set
    juce::String cuesLine;   // "hot cues: 2 set (INTRO, DROP)", or why none
};

Finished finishSet(const juce::File& a3mkv, const std::function<bool()>& cancelled);
} // namespace analyzefinish
