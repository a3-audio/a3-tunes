// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "EnrichSet.h"

#include "CurlHttpTransport.h"
#include "DiscogsToken.h"
#include "EnrichLibrary.h"

#include <a3t/Reader.h>
#include <a3t/Writer.h>

namespace enrichset
{
namespace
{
juce::String withoutToken(const juce::String& text, const std::string& token)
{
    return token.empty() ? text : text.replace(juce::String(token), "<token>");
}

juce::String textOf(const std::string& text)
{
    return juce::String::fromUTF8(text.c_str(), (int)text.size());
}

// The best candidate of `source` that is a match; candidates come best first.
const enrichment::Candidate* bestOf(const enrichment::LookupResult& found, const std::string& source)
{
    for (const auto& candidate : found.candidates)
        if (candidate.source == source && candidate.score >= minScore)
            return &candidate;
    return nullptr;
}

std::unique_ptr<HttpTransport> transportFor(const Place& place)
{
    if (place.makeTransport)
        return place.makeTransport();
    return std::make_unique<CurlHttpTransport>(discogs::transportSettings());
}

// The vocabulary the GUI keeps. One that cannot be read sets no tags: its defaults are not the DJ's.
tags::Vocabulary vocabularyOf(const Place& place)
{
    tags::Vocabulary words;
    juce::String error;
    if (place.vocabularyFile != juce::File() && !words.load(place.vocabularyFile, error))
        return tags::Vocabulary(std::vector<tags::Group>{});
    return words;
}

// What a candidate offers the fields: Discogs's genre is "Electronic" for nearly everything, so its styles fill the
// genre field (as `a3tunes enrich` writes it).
enrichment::Fields offeredBy(const enrichment::Candidate& candidate)
{
    auto fields = candidate.fields;
    if (candidate.source == "Discogs")
        fields.genres.clear();
    return fields;
}

// Neither DISCOGS_TOKEN nor the token file: the DJ has not set one up, which is a choice, not the set's fault.
bool noTokenSet(const Place& place)
{
    return place.environment["DISCOGS_TOKEN"].trim().isEmpty() && !discogs::tokenFile(place.home).exists();
}

Enriched notEnriched(Enriched result, const juce::String& why)
{
    result.enriched = false;
    result.filled.clear();
    result.tagsAdded.clear();
    result.reason = why;
    return result;
}
} // namespace

juce::File defaultVocabularyFile(const juce::File& home)
{
    return home.getChildFile(".local/share/a3-tunes/tags.json");
}

juce::String Enriched::note() const
{
    return ran && !enriched && !noToken ? "not enriched: " + reason : juce::String();
}

juce::String Enriched::line() const
{
    if (!ran || noToken)
        return {};
    if (!enriched)
        return note();
    juce::StringArray parts;
    if (!filled.isEmpty())
        parts.add(filled.joinIntoString(", ") + " filled");
    if (!tagsAdded.isEmpty())
        parts.add("tags " + tagsAdded.joinIntoString(", ") + " set");
    auto text = "metadata: " + (parts.isEmpty() ? juce::String("nothing new") : parts.joinIntoString("; "));
    return warning.isEmpty() ? text : text + " (" + warning + ")";
}

juce::StringArray tagsFromStyles(const a3t::TrackInfo& track, const std::vector<std::string>& styles,
                                 const tags::Vocabulary& words)
{
    std::vector<tags::Suggestion> fromStyles;
    for (const auto& style : styles)
        fromStyles.push_back({textOf(style).trim(), -1, "Discogs style"});
    const tags::SuggestionSource source = [&fromStyles](const a3t::TrackInfo&) { return fromStyles; };
    juce::StringArray out;
    for (const auto& suggestion : tags::suggestionsFor(track, words, {source}))
        if (words.groupOf(suggestion.tag) >= 0)
            out.add(suggestion.tag);
    return out;
}

Enriched enrichSet(const juce::File& a3mkv, const Place& place, const std::function<bool()>& cancelled)
{
    Enriched result;
    if (!place.enabled)
        return result;
    result.ran = true;

    juce::String problem;
    const auto token = discogs::readToken(place.environment, place.home, problem);
    if (!token && noTokenSet(place))
    {
        result.noToken = true;
        return result;
    }
    if (!token)
        return notEnriched(result, problem);
    const auto own = a3t::openTrack(a3mkv);
    if (own.status != a3t::Status::ok)
        return notEnriched(result, "the file does not read");
    // What the deck shows decides what is empty: a value the rig's sidecar gives a field is a value.
    const auto played = a3t::openTrackWithSidecar(a3mkv);
    auto shown = played.status == a3t::Status::ok ? played.data.track : own.data.track;
    const auto identity = enrichtrack::identityOf(shown);
    if (identity.artist.empty() || identity.title.empty())
        return notEnriched(result, "no artist and title to look up");
    if (cancelled && cancelled())
        return notEnriched(result, "interrupted");

    const auto wait = place.wait ? place.wait : enrichment::sleepingWaiter();
    wait(millisecondsBetweenRequests);
    const auto web = transportFor(place);
    const auto found = enrichment::lookupAll(identity, *token, *web, wait);
    const auto* discogs = bestOf(found, "Discogs");
    const auto* brainz = bestOf(found, "MusicBrainz");
    if (discogs == nullptr && brainz == nullptr)
        return notEnriched(result, found.error.empty() ? juce::String("no match") : withoutToken(textOf(found.error), *token));
    result.enriched = true;
    result.warning = withoutToken(textOf(found.error), *token);

    auto data = own.data;
    for (const auto* candidate : {discogs, brainz})
        if (candidate != nullptr)
            for (const auto& change : enrichment::offeredChanges(enrichtrack::currentOf(shown), offeredBy(*candidate)))
                if (enrichtrack::apply(shown, change) && enrichtrack::apply(data.track, change))
                    result.filled.add(textOf(change.field));

    if (discogs != nullptr)
        result.tagsAdded = tagsFromStyles(shown, discogs->fields.styles, vocabularyOf(place));
    for (const auto& tag : result.tagsAdded)
        if (!tags::hasTag(data.track.myTags, tag))
            data.track.myTags.add(tag);

    if (result.filled.isEmpty() && result.tagsAdded.isEmpty())
        return result;
    data.revision = own.data.revision + 1;
    if (const auto written = a3t::rewriteMetadata(a3mkv, data); !written.ok)
        return notEnriched(result, "cannot write: " + written.error);
    return result;
}
} // namespace enrichset
