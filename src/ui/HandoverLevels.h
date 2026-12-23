// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <StemHandover.h>

#include <memory>
#include <optional>

struct LoadedTrack;

// How loud each stem of a track is, and from where to where it is heard: what the Auto-DJ hands over by. From the
// levels the track's analysis stored (stemlevels; nothing is decoded).
struct HandoverLevels
{
    StemHandover::Envelopes envelopes;
    std::optional<StemHandover::Span> audible; // none: silent throughout
};

// Reads the file; for a worker thread. Null without stems or stored levels.
std::shared_ptr<const HandoverLevels> handoverLevelsOf(const LoadedTrack&);
