// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventRulesV5.h"

#include "AnalyzeOnGrid.h"

#include "EventRules/Heights.h"
#include "EventRules/RuleConstants.h"
#include "EventRules/Rules.h"
#include "EventRules/StemRoles.h"

#include <juce_cryptography/juce_cryptography.h>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace rulesv5
{
namespace
{
constexpr int beatsPerBar = 4;
constexpr int topsStem = 1;  // eventrules' TOPS: hats, snares, rolls
constexpr int musicStem = eventrules::musicStem;
constexpr a3t::NoteValue rollHop = a3t::NoteValue::eighth; // a roll's SCAT hops twice a beat, as v4's roll steps up
constexpr int longestRollBars = 4;
constexpr int dropScatBars = eventrules::breakScatBars;

struct Wish
{
    int stem = 0;
    a3t::Shape shape = a3t::Shape::orbit;
    double bars = 1;
    a3t::NoteValue speed = a3t::defaultHopRate;
    eventrules::Height height; // nothing set: the shape's own
};

// The one place where a rule asks which note value a shot plays at: a roll's SCAT hops in eighths, the rest at the
// shape's own (a lap a bar, a hop a beat).
a3t::NoteValue speedFor(analyze::EventKind kind, a3t::Shape shape)
{
    return kind == analyze::EventKind::roll ? rollHop : a3t::defaultRate(shape);
}

// The stem is silent where the shot would land (a3-analysis StemRoles.h): nothing goes there.
bool silentAt(const Context& context, int stem, double beat)
{
    return context.bars != nullptr && eventrules::silentOn(*context.bars, stem, beat);
}

void setHeight(a3t::Event& shot, const eventrules::Height& height)
{
    shot.elevBase = height.base ? std::optional<double>(*height.base) : std::nullopt;
    shot.elevDepth = height.depth ? std::optional<double>(*height.depth) : std::nullopt;
    shot.elevRate = height.rate;
    shot.elevInvert = height.invert;
}

// `event` is on the set's grid (analyze::onSetGrid): its bars are the set's, not the server's.
double barsOf(const analyze::Event& event, int shortest, int longest)
{
    return (double) std::clamp(event.endBar - event.startBar, shortest, longest);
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

a3t::Event preparedShot(int stem, double beat, a3t::Shape shape, double bars, const Context& context)
{
    a3t::Event shot;
    shot.type = a3t::EventType::shot;
    shot.origin = a3t::Origin::prepared;
    shot.stem = stem;
    shot.beat = beat;
    shot.shape = shape;
    shot.bars = bars;
    shot.speed = a3t::defaultRate(shape);
    shot.seed = seedOf(context.seedName, stem, beat);
    return shot;
}

// A breakdown makes room: the bass sinks (RISE, so the azimuth holds; the drums never RISE, they hold still), only
// where nothing prepared already runs, no hand shot is near and the bass sounds.
void sinkTheFloor(std::vector<a3t::Event>& prepared, const analyze::Event& breakdown, const Context& context)
{
    const auto beat = (double) breakdown.startBar * beatsPerBar;
    const auto bars = barsOf(breakdown, 1, eventrules::riseMaxBars);
    const auto end = beat + bars * beatsPerBar;
    if (beat < 0.0)
        return;
    for (const int stem : eventrules::breakdownSinkStems)
    {
        const auto taken = std::any_of(prepared.begin(), prepared.end(),
                                       [&](const a3t::Event& shot) { return overlaps(shot, stem, beat, end); });
        if (taken || nearHandShot(context.handSlots, stem, beat) || silentAt(context, stem, beat))
            continue;
        auto shot = preparedShot(stem, beat, a3t::Shape::rise, bars, context);
        setHeight(shot, eventrules::breakdownSink(bars));
        prepared.push_back(shot);
    }
}

// Every prepared CROSS on the tops that starts inside a drop swells, v4's and the drop's own alike.
void swellTheDropsCross(std::vector<a3t::Event>& prepared, const std::vector<std::pair<double, double>>& dropSpans)
{
    for (auto& shot : prepared)
    {
        if (shot.stem != topsStem || shot.shape != a3t::Shape::ping || shot.origin != a3t::Origin::prepared)
            continue;
        const auto inDrop = std::any_of(dropSpans.begin(), dropSpans.end(),
                                        [&](const auto& span) { return shot.beat >= span.first && shot.beat < span.second; });
        if (inDrop)
            setHeight(shot, eventrules::dropSwell(shot.bars));
    }
}
} // namespace

std::vector<a3t::Event> apply(std::vector<a3t::Event> prepared, const analyze::Result& analysis, const Context& context)
{
    if (!context.grid.isValid())
        return prepared;
    int drops = 0;
    std::vector<std::pair<double, double>> dropSpans;
    const auto onGrid = analyze::onSetGrid(analysis, context.grid, beatsPerBar, context.lengthBeats);
    for (const auto& event : onGrid.events)
    {
        if (event.confidence < minConfidence)
            continue;
        if (event.kind == analyze::EventKind::breakdown)
        {
            sinkTheFloor(prepared, event, context);
            continue;
        }
        if (event.kind == analyze::EventKind::drop)
            dropSpans.push_back({(double) event.startBar * beatsPerBar, (double) event.endBar * beatsPerBar});
        Wish wish;
        switch (event.kind)
        {
            case analyze::EventKind::buildUp:
            {
                const auto bars = barsOf(event, 1, eventrules::riseMaxBars);
                wish = {musicStem, a3t::Shape::rise, bars, speedFor(event.kind, a3t::Shape::rise), eventrules::buildUpRise(bars)};
                break;
            }
            case analyze::EventKind::roll:
            {
                const auto bars = barsOf(event, 1, longestRollBars);
                wish = {topsStem, a3t::Shape::scat, bars, speedFor(event.kind, a3t::Shape::scat), eventrules::rollLift(bars)};
                break;
            }
            case analyze::EventKind::drop:
                // The CROSS swells with the drop's other tops CROSS shots (swellTheDropsCross), after all are placed.
                wish = drops++ % 2 == 0 ? Wish{topsStem, a3t::Shape::ping, (double) eventrules::pingBars,
                                               speedFor(event.kind, a3t::Shape::ping)}
                                        : Wish{topsStem, a3t::Shape::scat, (double) dropScatBars,
                                               speedFor(event.kind, a3t::Shape::scat)};
                break;
            case analyze::EventKind::breakdown: continue;
        }

        const auto beat = (double) event.startBar * beatsPerBar;
        if (beat < 0.0 || nearHandShot(context.handSlots, wish.stem, beat) || silentAt(context, wish.stem, beat))
            continue;
        const auto end = beat + wish.bars * beatsPerBar;
        prepared.erase(std::remove_if(prepared.begin(), prepared.end(),
                                      [&](const a3t::Event& shot) { return overlaps(shot, wish.stem, beat, end); }),
                       prepared.end());

        auto shot = preparedShot(wish.stem, beat, wish.shape, wish.bars, context);
        shot.speed = wish.speed;
        setHeight(shot, wish.height);
        prepared.push_back(shot);
    }
    swellTheDropsCross(prepared, dropSpans);
    a3t::sortEvents(prepared);
    return prepared;
}
} // namespace rulesv5
