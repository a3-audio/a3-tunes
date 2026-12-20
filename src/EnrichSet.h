// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// The ANALYZE chain's last step (AnalyzeFinish.h): a set's metadata looked up the way LOOK UP and `a3tunes enrich`
// look it up (enrichment::lookupAll: MusicBrainz, then Discogs), the fields it leaves empty filled, and the Discogs
// styles that are tags of the TAGS vocabulary set as its MY TAGS.
//
// Never a replacement: a field with a value keeps it (as the deck plays the set, its sidecar laid over it), a tag the
// set has stays, and none is cleared. The tag rule: a Discogs style becomes a tag when it is one of the TAGS page's
// suggestions for the set (tags::suggestionsFor: not set yet, any case) and the vocabulary has it as a tag already,
// in whichever group; it is set in the vocabulary's spelling. A style the vocabulary lacks is not set and the
// vocabulary is not changed (it is the GUI's, saved from its own copy): the style stays in the genre field when this
// step filled it, so the TAGS page offers it there as a dashed suggestion, one tap from a new tag.
//
// The step never fails the chain. Without a Discogs token set at all it is skipped silently (noToken; the run says
// noTokenHint once). With one, no match, a refused or unreadable token or a network error leave the set with all
// the chain did before and the result carries "not enriched: <reason>" (never the token).
#pragma once

#include "Enrichment.h"
#include "HttpTransport.h"
#include "ui/Tags.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <memory>

namespace enrichset
{
using TransportFactory = std::function<std::unique_ptr<HttpTransport>()>;

// MusicBrainz asks for one request a second; Discogs allows about one a second with a token.
constexpr int millisecondsBetweenRequests = 1100;
// A candidate below this is no match (`a3tunes enrich`'s default --min-score).
constexpr double minScore = 0.85;

// Where the step finds the token, the vocabulary and the web. Off unless a caller turns it on: a test of the chain
// that is not about this step never reaches a network.
struct Place
{
    bool enabled = false;
    juce::StringPairArray environment; // DISCOGS_TOKEN
    juce::File home;                   // the token file (discogs::tokenFile)
    juce::File vocabularyFile;         // tags.json; empty or missing: the default vocabulary
    TransportFactory makeTransport;    // empty: libcurl
    enrichment::Waiter wait;           // empty: enrichment::sleepingWaiter()
};

// What a run says once when the step found no Discogs token set (no DISCOGS_TOKEN, no token file).
inline const juce::String noTokenHint = "no Discogs token: metadata not looked up";

// <home>/.local/share/a3-tunes/tags.json: beside the library index's default place (defaultIndexFile), where the
// CLI finds the vocabulary the GUI keeps.
juce::File defaultVocabularyFile(const juce::File& home);

struct Enriched
{
    bool ran = false;           // the step was on and looked
    bool noToken = false;       // no Discogs token is set at all: skipped, no note (the run says noTokenHint once)
    bool enriched = false;      // the services answered and the set is as they leave it
    juce::StringArray filled;   // field names: "genre", "label", "album", "year", "isrc"
    juce::StringArray tagsAdded; // in the vocabulary's spelling
    juce::String reason;        // !enriched: why, without the "not enriched: " in front
    juce::String warning;       // enriched: what one service said while the other matched ("MusicBrainz is busy ...")

    // "not enriched: <reason>"; empty when enriched or the step did not run.
    juce::String note() const;
    // The CLI's line for the set (after "<name>: "): "metadata: genre, label filled; tags Techno, Acid set", or
    // "metadata: nothing new", the warning in brackets after either; or note().
    juce::String line() const;
};

// The Discogs styles of `found` that become tags of `track` by the rule above, in their order.
juce::StringArray tagsFromStyles(const a3t::TrackInfo& track, const std::vector<std::string>& styles,
                                 const tags::Vocabulary&);

// The step on one set. Waits millisecondsBetweenRequests before its first request (a set before it may just have
// asked the same service), then as lookupAll waits between its own.
Enriched enrichSet(const juce::File& a3mkv, const Place&, const std::function<bool()>& cancelled);
} // namespace enrichset
