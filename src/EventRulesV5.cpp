// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventRulesV5.h"

#include "AnalyzeOnGrid.h"

#include "A3tAdapter.h"
#include "EventRules/Directions.h"
#include "EventRules/Heights.h"
#include "EventRules/Percussion.h"
#include "EventRules/Phrases.h"
#include "EventRules/Rolls.h"
#include "EventRules/RuleConstants.h"
#include "EventRules/Rules.h"
#include "EventRules/StemRoles.h"
#include "EventRules/Variety.h"
#include "MotionLite.h"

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

using Anchors = std::vector<std::pair<int, double>>; // (stem, beat) of the shots laid on an analysed event

struct Wish
{
    int stem = 0;
    a3t::Shape shape = a3t::Shape::orbit;
    double bars = 1;
    a3t::NoteValue speed = a3t::defaultHopRate;
    eventrules::Height height; // nothing set: the shape's own
    double beat = 0;
};

// The one place where a rule asks which note value a shot plays at: a roll's SCAT hops in eighths, the rest at the
// shape's own (a lap a bar, a hop a beat). Where the bars carry attacks a roll is a chain instead, each stage at the
// note value its hits play (rollChain), and the drums' other shots hop at theirs (eventrules::holdTheGroove).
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
void sinkTheFloor(std::vector<a3t::Event>& prepared, const analyze::Event& breakdown, const Context& context,
                  Anchors& anchors)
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
        anchors.push_back({stem, beat});
    }
}

// A roll over bars that carry attacks: the tops follow it stage by stage, each at its hits' note value (Rolls.h).
std::vector<Wish> rollChain(const analyze::Event& roll, const Context& context)
{
    std::vector<Wish> chain;
    if (context.bars == nullptr || !context.bars->hasOnsets())
        return chain;
    const auto end = roll.startBar + (int) barsOf(roll, 1, longestRollBars);
    for (const auto& stage : eventrules::rollShots(eventrules::rollOver(*context.bars, roll.startBar, end)))
        chain.push_back({stage.stem, (a3t::Shape) stage.shape, stage.bars, eventrules::speedOf(stage), stage.height, stage.beat});
    return chain;
}

// What an analysed event (not a breakdown) asks for, from its first downbeat unless a chain says otherwise.
std::vector<Wish> wishesFor(const analyze::Event& event, int& drops, const Context& context)
{
    const auto beat = (double) event.startBar * beatsPerBar;
    switch (event.kind)
    {
        case analyze::EventKind::buildUp:
        {
            const auto bars = barsOf(event, 1, eventrules::riseMaxBars);
            return {{musicStem, a3t::Shape::rise, bars, speedFor(event.kind, a3t::Shape::rise), eventrules::buildUpRise(bars), beat}};
        }
        case analyze::EventKind::roll:
        {
            if (auto chain = rollChain(event, context); !chain.empty())
                return chain;
            const auto bars = barsOf(event, 1, longestRollBars);
            return {{topsStem, a3t::Shape::scat, bars, speedFor(event.kind, a3t::Shape::scat), eventrules::rollLift(bars), beat}};
        }
        case analyze::EventKind::drop:
            // The CROSS swells with the drop's other tops CROSS shots (swellTheDropsCross), after all are placed.
            if (drops++ % 2 == 0)
                return {{topsStem, a3t::Shape::ping, (double) eventrules::pingBars, speedFor(event.kind, a3t::Shape::ping), {}, beat}};
            return {{topsStem, a3t::Shape::scat, (double) dropScatBars, speedFor(event.kind, a3t::Shape::scat), {}, beat}};
        case analyze::EventKind::breakdown: break;
    }
    return {};
}

// A wish goes in unless it starts before the track, near a hand shot or where its stem is silent; the prepared shots
// of its stem it meets give way.
void place(std::vector<a3t::Event>& prepared, const Wish& wish, const Context& context, Anchors& anchors)
{
    if (wish.beat < 0.0 || nearHandShot(context.handSlots, wish.stem, wish.beat) || silentAt(context, wish.stem, wish.beat))
        return;
    const auto end = wish.beat + wish.bars * beatsPerBar;
    prepared.erase(std::remove_if(prepared.begin(), prepared.end(),
                                  [&](const a3t::Event& shot) { return overlaps(shot, wish.stem, wish.beat, end); }),
                   prepared.end());
    auto shot = preparedShot(wish.stem, wish.beat, wish.shape, wish.bars, context);
    shot.speed = wish.speed;
    setHeight(shot, wish.height);
    prepared.push_back(shot);
    anchors.push_back({wish.stem, wish.beat});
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

eventrules::Shot shotOf(const a3t::Event& e)
{
    eventrules::Shot s{e.stem, e.beat, (eventrules::Shape)e.shape, e.bars, e.reversed};
    s.seed = e.seed;
    s.speed = e.speed;
    s.height.base = e.elevBase ? std::optional<float>((float)*e.elevBase) : std::nullopt;
    s.height.depth = e.elevDepth ? std::optional<float>((float)*e.elevDepth) : std::nullopt;
    s.height.rate = e.elevRate;
    s.height.invert = e.elevInvert;
    return s;
}

// `shot` written onto `e`, whose type and origin stay.
void writeShot(a3t::Event& e, const eventrules::Shot& shot)
{
    e.stem = shot.stem;
    e.beat = shot.beat;
    e.shape = (a3t::Shape)shot.shape;
    e.bars = shot.bars;
    e.reversed = shot.reversed;
    e.seed = shot.seed;
    e.speed = eventrules::speedOf(shot);
    setHeight(e, shot.height);
}

// The players' answer to where a shot stands t beats in, around a home at 0 (Directions.h).
double hitAzimuth(const eventrules::Shot& shot, double t)
{
    const auto pose = motionlite::shapePose(a3tadapter::shapeOf((a3t::Shape)shot.shape), spatial::Pose{}, t,
                                            shot.bars * beatsPerBar, shot.seed, shot.reversed, eventrules::speedOf(shot));
    return pose.azimuth;
}

// The prepared shots through a pure step on eventrules' shots; a shot the step keeps keeps its event's other fields.
template <class Step>
std::vector<a3t::Event> throughStep(const std::vector<a3t::Event>& prepared, Step step)
{
    std::vector<eventrules::Shot> shots;
    for (const auto& e : prepared)
        shots.push_back(shotOf(e));
    std::vector<a3t::Event> result;
    for (const auto& shot : step(std::move(shots)))
    {
        a3t::Event e;
        e.type = a3t::EventType::shot;
        e.origin = a3t::Origin::prepared;
        writeShot(e, shot);
        result.push_back(e);
    }
    return result;
}

bool anchored(const Anchors& anchors, const a3t::Event& shot)
{
    return std::find(anchors.begin(), anchors.end(), std::make_pair(shot.stem, shot.beat)) != anchors.end();
}

// Step 4: each melodic stem's phrases, as places (Phrases.h). A phrase's shot does not go where an analysed event's
// shot of its stem runs, near a hand shot, past the end or where its stem is silent; a prepared shot it meets (or that
// starts within the rules' gap of it) gives way.
void placePhrases(std::vector<a3t::Event>& prepared, const Anchors& anchors, const Context& context)
{
    for (const int stem : eventrules::phraseStems)
        for (auto phrase : eventrules::phraseShots(eventrules::findPhrases(*context.bars, stem), stem))
        {
            const auto from = phrase.beat, to = phrase.beat + phrase.bars * beatsPerBar;
            const auto meets = [&](const a3t::Event& shot) {
                return overlaps(shot, stem, from, to) || (shot.stem == stem && std::abs(shot.beat - from) < eventrules::minGapBeats);
            };
            const auto blocked = std::any_of(prepared.begin(), prepared.end(),
                                             [&](const a3t::Event& shot) { return anchored(anchors, shot) && meets(shot); });
            if (blocked || from >= context.lengthBeats || nearHandShot(context.handSlots, stem, from) || silentAt(context, stem, from))
                continue;
            prepared.erase(std::remove_if(prepared.begin(), prepared.end(), meets), prepared.end());
            auto shot = preparedShot(stem, from, (a3t::Shape)phrase.shape, phrase.bars, context);
            phrase.seed = shot.seed;
            writeShot(shot, phrase);
            prepared.push_back(shot);
        }
}

} // namespace

std::vector<a3t::Event> apply(std::vector<a3t::Event> prepared, const analyze::Result& analysis, const Context& context)
{
    if (!context.grid.isValid())
        return prepared;
    int drops = 0;
    std::vector<std::pair<double, double>> dropSpans;
    eventrules::BarSpans rollSpans;
    Anchors anchors;
    const auto onGrid = analyze::onSetGrid(analysis, context.grid, beatsPerBar, context.lengthBeats);
    for (const auto& event : onGrid.events)
    {
        if (event.confidence < minConfidence)
            continue;
        if (event.kind == analyze::EventKind::breakdown)
        {
            sinkTheFloor(prepared, event, context, anchors);
            continue;
        }
        if (event.kind == analyze::EventKind::drop)
            dropSpans.push_back({(double) event.startBar * beatsPerBar, (double) event.endBar * beatsPerBar});
        if (event.kind == analyze::EventKind::roll)
            rollSpans.push_back({event.startBar, event.startBar + (int) barsOf(event, 1, longestRollBars)});
        for (const auto& wish : wishesFor(event, drops, context))
            place(prepared, wish, context, anchors);
    }
    if (context.bars != nullptr)
        prepared = throughStep(prepared, [&](std::vector<eventrules::Shot> shots) {
            return eventrules::holdTheGroove(std::move(shots), *context.bars, context.grid.bpm, rollSpans);
        });
    swellTheDropsCross(prepared, dropSpans);
    if (context.bars != nullptr)
        placePhrases(prepared, anchors, context);
    prepared = throughStep(prepared, [](std::vector<eventrules::Shot> shots) { return eventrules::varyRuns(std::move(shots)); });
    prepared = throughStep(prepared, [](std::vector<eventrules::Shot> shots) {
        eventrules::turnEachHit(shots, hitAzimuth);
        eventrules::movePhrasesAround(shots, hitAzimuth);
        return shots;
    });
    a3t::sortEvents(prepared);
    return prepared;
}
} // namespace rulesv5
