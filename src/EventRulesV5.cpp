// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EventRulesV5.h"

#include "AnalyzeOnGrid.h"

#include "A3tAdapter.h"
#include "EventRules/Brightness.h"
#include "EventRules/Directions.h"
#include "EventRules/Drops.h"
#include "EventRules/Heights.h"
#include "EventRules/Percussion.h"
#include "EventRules/Phrases.h"
#include "EventRules/Places.h"
#include "EventRules/Rolls.h"
#include "EventRules/RuleConstants.h"
#include "EventRules/Rules.h"
#include "EventRules/StemRoles.h"
#include "EventRules/Sweeps.h"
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
        {
            // Round 2: the drop enters on the music at the note value its audio plays, never on the drums.
            static const eventrules::Bars noBars;
            const auto entry = eventrules::dropEntry(context.bars != nullptr ? *context.bars : noBars, event.startBar, drops++);
            const auto shape = (a3t::Shape) entry.shape;
            return {{entry.stem, shape, entry.bars, entry.speed.value_or(speedFor(event.kind, shape)), entry.height, beat}};
        }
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
        for (auto phrase : stem == eventrules::vocalsStem ? std::vector<eventrules::Shot>{}
                                                          : eventrules::phraseShots(eventrules::findPhrases(*context.bars, stem), stem))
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

// A hand event of `stem` meets [from, to): a shot's span, a position's beat. A stem with any hand position takes no
// place at all: a prepared position would move the home the hand shots were made around.
bool meetsHand(const Context& context, int stem, double from, double to)
{
    return std::any_of(context.hand.begin(), context.hand.end(), [&](const a3t::Event& e) {
        if (e.stem != stem)
            return false;
        if (e.type != a3t::EventType::shot)
            return e.type == a3t::EventType::setpos || e.type == a3t::EventType::resetpos;
        return e.beat < to && e.beat + e.bars * beatsPerBar > from;
    });
}

// A place goes where its stem is free: inside the track, clear of the hand events and of every prepared shot of its stem,
// and where its stem carries sound over its span. Its first beat may be quiet: a voice's place starts a beat ahead of it.
bool freeFor(const eventrules::Place& place, const std::vector<a3t::Event>& prepared, const Context& context)
{
    const auto end = place.beat + place.bars * beatsPerBar;
    const auto taken = std::any_of(prepared.begin(), prepared.end(), [&](const a3t::Event& e) {
        return e.type == a3t::EventType::shot && overlaps(e, place.stem, place.beat, end);
    });
    return place.beat >= 0.0 && place.beat < context.lengthBeats && !taken && !nearHandShot(context.handSlots, place.stem, place.beat)
           && !meetsHand(context, place.stem, place.beat, end)
           && !eventrules::silentOver(*context.bars, place.stem, place.beat, place.bars * beatsPerBar);
}

std::vector<eventrules::Place> freePlaces(std::vector<eventrules::Place> places, const std::vector<a3t::Event>& prepared,
                                          const Context& context)
{
    places.erase(std::remove_if(places.begin(), places.end(),
                                [&](const eventrules::Place& p) { return !freeFor(p, prepared, context); }),
                 places.end());
    return places;
}

a3t::Event positionEvent(a3t::EventType type, int stem, double beat)
{
    a3t::Event e;
    e.type = type;
    e.origin = a3t::Origin::prepared;
    e.stem = stem;
    e.beat = beat;
    return e;
}

// Each place as the file holds it: its position and its shot from its beat, and its stem's home back where it ends
// (unless the stem's next place starts there, or the track ends).
void writePlaces(std::vector<a3t::Event>& prepared, std::vector<eventrules::Place> places, const Context& context)
{
    std::stable_sort(places.begin(), places.end(), [](const eventrules::Place& a, const eventrules::Place& b) { return a.beat < b.beat; });
    for (size_t i = 0; i < places.size(); ++i)
    {
        const auto& place = places[i];
        auto position = positionEvent(a3t::EventType::setpos, place.stem, place.beat);
        position.azimuth = place.azimuth;
        position.elevation = place.elevation;
        prepared.push_back(position);
        auto held = eventrules::heldShot(place);
        auto shot = preparedShot(place.stem, place.beat, (a3t::Shape)held.shape, held.bars, context);
        held.seed = shot.seed;
        writeShot(shot, held);
        prepared.push_back(shot);
        const auto end = place.beat + place.bars * beatsPerBar;
        const auto handsOver = std::any_of(places.begin() + (long)i + 1, places.end(),
                                           [&](const eventrules::Place& next) { return next.stem == place.stem && next.beat <= end; });
        if (!handsOver && end < context.lengthBeats)
            prepared.push_back(positionEvent(a3t::EventType::resetpos, place.stem, end));
    }
}

// Round 2: the places (a3-analysis EventRules/Places.h). The vocals' per phrase, the drums' sparse hits in a breakdown,
// their directions spread; then the tops' lead-in into a voice that enters on a dropped hit, at the voice's direction.
void placeThePlaces(std::vector<a3t::Event>& prepared, const Context& context, const eventrules::BarSpans& breakdowns)
{
    const auto& bars = *context.bars;
    auto voices = freePlaces(eventrules::voicePlaces(bars), prepared, context);
    auto places = voices;
    for (const auto& hit : freePlaces(eventrules::sparseHitPlaces(bars, breakdowns), prepared, context))
        places.push_back(hit);
    const auto seed = [&](const eventrules::Place& p) { return seedOf(context.seedName, p.stem, p.beat); };
    eventrules::spreadPlaces(places, seed, &bars);
    const auto gaps = eventrules::findGaps(bars);
    double voiceEnd = 0.0;
    std::vector<eventrules::Place> leadIns;
    for (const auto& voice : places)
    {
        if (voice.stem != eventrules::vocalsStem)
            continue;
        const auto lead = eventrules::leadInOrbit(bars, voice, voiceEnd, gaps);
        voiceEnd = voice.beat + voice.bars * beatsPerBar;
        if (!lead || !freeFor(*lead, prepared, context))
            continue;
        const auto clash = std::any_of(places.begin(), places.end(), [&](const eventrules::Place& p) {
            return p.stem == lead->stem && p.beat < voice.beat && p.beat + p.bars * beatsPerBar > lead->beat;
        });
        if (!clash)
            leadIns.push_back(*lead);
    }
    places.insert(places.end(), leadIns.begin(), leadIns.end());
    writePlaces(prepared, std::move(places), context);
}

bool handPositionOn(const Context& context, int stem)
{
    return std::any_of(context.hand.begin(), context.hand.end(), [&](const a3t::Event& e) {
        return e.stem == stem && (e.type == a3t::EventType::setpos || e.type == a3t::EventType::resetpos);
    });
}

using BeatSpans = std::vector<std::pair<int, int>>;

// `spans` without the beats [from, to) of every obstacle, in order.
BeatSpans without(const BeatSpans& spans, std::vector<std::pair<double, double>> obstacles)
{
    std::sort(obstacles.begin(), obstacles.end());
    BeatSpans result;
    for (auto [from, to] : spans)
    {
        for (const auto& [start, end] : obstacles)
        {
            const auto cutFrom = (int)std::floor(start), cutTo = (int)std::ceil(end);
            if (cutTo <= from || cutFrom >= to)
                continue;
            if (cutFrom > from)
                result.push_back({from, cutFrom});
            from = std::max(from, cutTo);
        }
        if (to > from)
            result.push_back({from, to});
    }
    return result;
}

// Round 3: the music's sustained passages panned in one piece (a3-analysis EventRules/Sweeps.h). Inside the track and
// around what must stay -- an analysed event's shot (a build-up's RISE, a drop's entry: the deliberate change of place)
// and a hand shot with the rules' gap -- every other prepared shot of the stem over a passage, or starting inside a hand
// shot (it would cut the hand shot short), gives way; over a passage to its sweep: a
// position and an ORBIT per piece, chained, and where a chain ends a position where it stopped, so what plays next on the
// stem starts from there. A stem with a hand position keeps its home: no sweep.
void placeSweeps(std::vector<a3t::Event>& prepared, const Anchors& anchors, const Context& context, const std::vector<int>& dropBeats)
{
    for (const int stem : eventrules::sweepStems)
    {
        if (handPositionOn(context, stem))
            continue;
        std::vector<std::pair<double, double>> keep{{context.lengthBeats, std::max(context.lengthBeats, 1e9)}};
        for (const auto& e : prepared)
            if (e.type == a3t::EventType::shot && e.stem == stem && anchored(anchors, e))
                keep.push_back({e.beat, e.beat + e.bars * beatsPerBar});
        for (const auto& e : context.hand)
            if (e.type == a3t::EventType::shot && e.stem == stem)
                keep.push_back({e.beat - eventrules::minGapBeats, e.beat + e.bars * beatsPerBar});
        const auto spans = without(eventrules::sustainedSpans(*context.bars, stem), keep);
        const auto insideHand = [&](const a3t::Event& e) {
            return std::any_of(context.hand.begin(), context.hand.end(), [&](const a3t::Event& h) {
                return h.type == a3t::EventType::shot && h.stem == stem && e.beat >= h.beat && e.beat < h.beat + h.bars * beatsPerBar;
            });
        };
        prepared.erase(std::remove_if(prepared.begin(), prepared.end(),
                                      [&](const a3t::Event& e) {
                                          return e.type == a3t::EventType::shot && e.stem == stem && !anchored(anchors, e)
                                                 && (insideHand(e)
                                                     || std::any_of(spans.begin(), spans.end(), [&](const std::pair<int, int>& span) {
                                                            return overlaps(e, stem, span.first, span.second);
                                                        }));
                                      }),
                       prepared.end());
        if (spans.empty())
            continue;
        const auto seed = [&](int s, double beat) { return seedOf(context.seedName, s, beat); };
        const auto chain = eventrules::sweepsOver(spans, stem, context.grid.bpm, seed, eventrules::sweepHeights(*context.bars, stem, dropBeats));
        for (size_t i = 0; i < chain.size(); ++i)
        {
            const auto& piece = chain[i];
            auto position = positionEvent(a3t::EventType::setpos, stem, piece.beat);
            position.azimuth = piece.azimuth;
            position.elevation = piece.elevation;
            prepared.push_back(position);
            auto orbit = eventrules::sweepShot(piece);
            auto shot = preparedShot(stem, piece.beat, a3t::Shape::orbit, piece.bars, context);
            orbit.seed = shot.seed;
            writeShot(shot, orbit);
            prepared.push_back(shot);
            const auto end = piece.beat + piece.bars * beatsPerBar;
            const auto chained = i + 1 < chain.size() && chain[i + 1].beat == end;
            if (chained || end >= context.lengthBeats)
                continue;
            const auto nextSweep = i + 1 < chain.size() ? chain[i + 1].beat : context.lengthBeats;
            const auto handNext = std::any_of(context.hand.begin(), context.hand.end(), [&](const a3t::Event& e) {
                return e.type == a3t::EventType::shot && e.stem == stem && e.beat >= end && e.beat < nextSweep;
            });
            if (handNext)
            {
                prepared.push_back(positionEvent(a3t::EventType::resetpos, stem, end)); // the hand shot's own home
                continue;
            }
            auto rest = positionEvent(a3t::EventType::setpos, stem, end);
            rest.azimuth = eventrules::sweepEndAzimuth(piece);
            rest.elevation = eventrules::sweepEndElevation(piece);
            prepared.push_back(rest);
        }
    }
}

} // namespace

namespace
{
// The bars with the analysis' centroids on the set's beats (plan v6, Brightness.h), into `withCurves`; the bars as they
// are where the analysis has no curves the rules can read.
const eventrules::Bars* barsWithCurves(const eventrules::Bars* bars, const analyze::Result& analysis, const BeatGrid& grid,
                                       eventrules::Bars& withCurves)
{
    if (bars == nullptr)
        return nullptr;
    int beats = bars->count() * beatsPerBar;
    for (const auto& levels : bars->beatLevel)
        beats = std::max(beats, (int) levels.size());
    auto centroids = analyze::centroidsOnSetGrid(analysis, grid, beats);
    if (centroids[0].empty())
        return bars;
    withCurves = *bars;
    for (size_t stem = 0; stem < centroids.size(); ++stem)
        withCurves.centroidPerBeat[stem] = std::move(centroids[stem]);
    return &withCurves;
}
} // namespace

std::vector<a3t::Event> apply(std::vector<a3t::Event> prepared, const analyze::Result& analysis, const Context& given)
{
    if (!given.grid.isValid())
        return prepared;
    eventrules::Bars withCurves;
    auto context = given;
    context.bars = barsWithCurves(given.bars, analysis, given.grid, withCurves);
    std::vector<int> dropBeats;
    int drops = 0;
    eventrules::BarSpans rollSpans, breakdownSpans;
    Anchors anchors;
    const auto onGrid = analyze::onSetGrid(analysis, context.grid, beatsPerBar, context.lengthBeats);
    for (const auto& event : onGrid.events)
    {
        if (event.confidence < minConfidence)
            continue;
        if (event.kind == analyze::EventKind::breakdown)
        {
            breakdownSpans.push_back({event.startBar, event.endBar});
            sinkTheFloor(prepared, event, context, anchors);
            continue;
        }
        if (event.kind == analyze::EventKind::drop)
            dropBeats.push_back(event.startBar * beatsPerBar);
        if (event.kind == analyze::EventKind::roll)
            rollSpans.push_back({event.startBar, event.startBar + (int) barsOf(event, 1, longestRollBars)});
        for (const auto& wish : wishesFor(event, drops, context))
            place(prepared, wish, context, anchors);
    }
    if (context.bars != nullptr)
        prepared = throughStep(prepared, [&](std::vector<eventrules::Shot> shots) {
            return eventrules::holdTheGroove(std::move(shots), *context.bars, context.grid.bpm, rollSpans);
        });
    if (context.bars != nullptr)
        placePhrases(prepared, anchors, context);
    prepared = throughStep(prepared, [](std::vector<eventrules::Shot> shots) { return eventrules::varyRuns(std::move(shots)); });
    prepared = throughStep(prepared, [](std::vector<eventrules::Shot> shots) {
        eventrules::turnEachHit(shots, hitAzimuth);
        eventrules::movePhrasesAround(shots, hitAzimuth);
        return shots;
    });
    if (context.bars != nullptr)
    {
        prepared = throughStep(prepared, [](std::vector<eventrules::Shot> shots) { return eventrules::keepVocalsInPlace(std::move(shots)); });
        placeThePlaces(prepared, context, breakdownSpans);
        placeSweeps(prepared, anchors, context, dropBeats);
    }
    a3t::sortEvents(prepared);
    return prepared;
}
} // namespace rulesv5
