// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "HandoverLevels.h"

#include "DeckSets.h"

#include <LevelEnvelopes.h>
#include <StemLevelsFile.h>

#include <utility>

std::shared_ptr<const HandoverLevels> handoverLevelsOf(const LoadedTrack& track)
{
    if (!track.hasStems() || track.originalOnly())
        return nullptr;
    const auto windows = stemlevels::read(stemSetFor(track, StripMode::stems));
    auto envelopes = windows ? levelenvelopes::from(*windows) : std::nullopt;
    if (!envelopes)
        return nullptr;
    const auto audible = StemHandover::audibleSpan(*envelopes);
    return std::make_shared<const HandoverLevels>(HandoverLevels{std::move(*envelopes), audible});
}
