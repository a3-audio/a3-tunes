// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventRulesV5.h"

#include "EventRules/RuleConstants.h"

#include <juce_cryptography/juce_cryptography.h>

#include <algorithm>
#include <cmath>

namespace rulesv5
{
namespace
{
constexpr int beatsPerBar = 4;
constexpr int topsStem = 1;  // eventrules' TOPS: hats, snares, rolls
constexpr int musicStem = eventrules::musicStem;
constexpr double doubleSpeed = 2.0;
constexpr int longestRollBars = 4;
constexpr int dropScatBars = eventrules::breakScatBars;

struct Wish
{
    int stem = 0;
    a3t::Shape shape = a3t::Shape::orbit;
    double bars = 1;
    double speed = 1;
};

double barsOf(const analyze::Event& event, int shortest, int longest)
{
    return (double) std::clamp(event.endBar - event.startBar, shortest, longest);
}

// The event's start on the set's own grid, on the nearest bar line of it.
double anchorBeat(const analyze::Event& event, const BeatGrid& grid)
{
    return std::round(grid.beatsAt(event.start) / beatsPerBar) * beatsPerBar;
}

// The seed of a v5 shot: the first 8 bytes of SHA-256("<name>|v5|<stem>|<beat>"), never 0.
std::uint64_t seedOf(const std::string& seedName, int stem, double beat)
{
    const auto text = seedName + "|v5|" + std::to_string(stem) + "|" + std::to_string((long long) beat);
    const auto digest = juce::SHA256(text.data(), text.size()).getRawData();
    std::uint64_t seed = 0;
    for (size_t i = 0; i < 8; ++i)
        seed = (seed << 8) | (std::uint8_t) digest[i];
    return seed == 0 ? 1 : seed;
}

bool overlaps(const a3t::Event& shot, int stem, double from, double to)
{
    return shot.stem == stem && shot.beat < to && shot.beat + shot.bars * beatsPerBar > from;
}

bool nearHandShot(const std::vector<eventrules::KeptSlot>& hand, int stem, double beat)
{
    return std::any_of(hand.begin(), hand.end(), [&](const eventrules::KeptSlot& slot) {
        return slot.stem == stem && std::abs(slot.beat - beat) < eventrules::minGapBeats;
    });
}
} // namespace

std::vector<a3t::Event> apply(std::vector<a3t::Event> prepared, const analyze::Result& analysis, const Context& context)
{
    if (!context.grid.isValid())
        return prepared;
    int drops = 0;
    for (const auto& event : analysis.events)
    {
        if (event.kind == analyze::EventKind::breakdown || event.confidence < minConfidence)
            continue;
        Wish wish;
        switch (event.kind)
        {
            case analyze::EventKind::buildUp:
                wish = {musicStem, a3t::Shape::rise, barsOf(event, 1, eventrules::riseMaxBars), 1.0};
                break;
            case analyze::EventKind::roll:
                wish = {topsStem, a3t::Shape::orbit, barsOf(event, 1, longestRollBars), doubleSpeed};
                break;
            case analyze::EventKind::drop:
                wish = drops++ % 2 == 0 ? Wish{topsStem, a3t::Shape::ping, (double) eventrules::pingBars, 1.0}
                                        : Wish{topsStem, a3t::Shape::scat, (double) dropScatBars, 1.0};
                break;
            case analyze::EventKind::breakdown: continue;
        }

        const auto beat = anchorBeat(event, context.grid);
        if (beat < 0.0 || beat >= context.lengthBeats || nearHandShot(context.handSlots, wish.stem, beat))
            continue;
        const auto end = beat + wish.bars * beatsPerBar;
        prepared.erase(std::remove_if(prepared.begin(), prepared.end(),
                                      [&](const a3t::Event& shot) { return overlaps(shot, wish.stem, beat, end); }),
                       prepared.end());

        a3t::Event shot;
        shot.type = a3t::EventType::shot;
        shot.origin = a3t::Origin::prepared;
        shot.stem = wish.stem;
        shot.beat = beat;
        shot.shape = wish.shape;
        shot.bars = wish.bars;
        shot.speed = wish.speed;
        shot.seed = seedOf(context.seedName, wish.stem, beat);
        prepared.push_back(shot);
    }
    a3t::sortEvents(prepared);
    return prepared;
}
} // namespace rulesv5
