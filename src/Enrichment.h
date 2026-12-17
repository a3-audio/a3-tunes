// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "HttpTransport.h"

#include <functional>
#include <string>
#include <vector>

// Looks a track up in MusicBrainz and Discogs for what a DJ wants to know of it (genre, style, label, album, year,
// catalogue number), and says which of it the track does not have yet. Private use (2026-12-15): MusicBrainz's genres
// are CC BY-NC-SA, so this is not for a commercial product without a licence from MetaBrainz.
//
// Nothing here runs by itself: a call is one lookup the user asked for. Every request names the client ("A3Tunes") and
// carries no address of the user's; the Discogs token is sent as a header and never appears in a result or a message.
// The lookups return what they found as candidates; the caller decides what to write (offeredChanges: empty fields only).
namespace enrichment
{
// What identifies a track. An empty artist or title is not looked up (an ISRC alone is enough for MusicBrainz).
struct TrackIdentity
{
    std::string artist, title, album, label, isrc;
    int year = 0;
};

// What a service knows of a track.
struct Fields
{
    std::vector<std::string> genres, styles;
    std::string label, album, albumArtist, catalogNumber, isrc;
    int year = 0; // 0: unknown
};

struct Candidate
{
    std::string source;    // "MusicBrainz" or "Discogs"
    std::string reference; // the service's id, to show or open
    std::string summary;   // one line to pick by: "Artist - Album (2019)"
    double score = 0.0;    // 0..1: how sure the match is
    Fields fields;
};

struct LookupResult
{
    std::vector<Candidate> candidates; // best first
    std::string error;                 // empty: the service answered (maybe with nothing)
};

// How a lookup waits (MusicBrainz allows one request a second); injected so a test waits no real time.
using Waiter = std::function<void(int milliseconds)>;
Waiter sleepingWaiter();

LookupResult lookupMusicBrainz(const TrackIdentity&, HttpTransport&, const Waiter&);
// `token`: a Discogs personal access token; empty gives an error and no request.
LookupResult lookupDiscogs(const TrackIdentity&, const std::string& token, HttpTransport&);

// Whether Discogs takes a personal access token: one request to its identity endpoint, the token as a header only.
struct TokenCheck
{
    enum class Outcome
    {
        works,
        refused,   // Discogs answered and did not take it (also: no token given, then nothing is asked)
        notReached // no answer, or Discogs busy: the token is neither good nor bad yet
    };
    Outcome outcome = Outcome::notReached;
    std::string reason; // empty when it works; never the token
};
TokenCheck checkDiscogsToken(const std::string& token, HttpTransport&);

// Both services: MusicBrainz always, Discogs when `discogsToken` is not empty. Candidates of both, best first. `error`
// joins what a service said (also a missing token), so one failing service does not hide the other's answer.
LookupResult lookupAll(const TrackIdentity&, const std::string& discogsToken, HttpTransport&, const Waiter&);

// What the track holds now, for the fields offered.
struct CurrentFields
{
    std::string genre, label, album, albumArtist, isrc;
    int year = 0;
};

struct Change
{
    std::string field; // "genre", "label", "album", "year", "isrc"
    std::string value;
};

// Only fields the track has no value in; never a replacement. Genre text is the genres then the styles, each once,
// joined by ", ".
std::vector<Change> offeredChanges(const CurrentFields& have, const Fields& found);
} // namespace enrichment
