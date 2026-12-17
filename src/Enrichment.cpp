// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Enrichment.h"

#include <juce_core/juce_core.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <thread>

namespace enrichment
{
namespace
{
const char* const clientName = "A3Tunes/0.1 (metadata lookup)"; // no contact: the user's address stays his own
constexpr int musicBrainzGapMs = 1100;                          // the service allows one request a second
constexpr int discogsPerPage = 5;

std::string urlEncode(const std::string& text)
{
    std::string out;
    for (const unsigned char c : text)
    {
        if (std::isalnum(c) != 0 || c == '-' || c == '_' || c == '.' || c == '~')
            out.push_back((char)c);
        else
        {
            static const char* hex = "0123456789ABCDEF";
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 15]);
        }
    }
    return out;
}

// A phrase for a Lucene query: its quotes would end it.
std::string withoutQuotes(std::string text)
{
    text.erase(std::remove(text.begin(), text.end(), '"'), text.end());
    return text;
}

std::string lowered(const std::string& text)
{
    std::string out;
    for (const unsigned char c : text)
        if (std::isalnum(c) != 0)
            out.push_back((char)std::tolower(c));
    return out;
}

HttpRequest get(const std::string& url, HttpHeaders extra = {})
{
    HttpRequest request;
    request.url = url;
    request.headers = {{"User-Agent", clientName}, {"Accept", "application/json"}};
    request.headers.insert(request.headers.end(), extra.begin(), extra.end());
    return request;
}

juce::var parse(const std::string& body)
{
    juce::var out;
    if (juce::JSON::parse(juce::String::fromUTF8(body.c_str(), (int)body.size()), out).failed())
        return {};
    return out;
}

std::string text(const juce::var& value) { return value.toString().toStdString(); }

int yearOf(const std::string& date)
{
    if (date.size() < 4)
        return 0;
    for (size_t i = 0; i < 4; ++i)
        if (std::isdigit((unsigned char)date[i]) == 0)
            return 0;
    const int year = std::stoi(date.substr(0, 4));
    return year >= 1900 && year <= 2100 ? year : 0;
}

std::vector<std::string> stringsOf(const juce::var& list)
{
    std::vector<std::string> out;
    if (const auto* array = list.getArray())
        for (const auto& item : *array)
            if (text(item).size() > 0)
                out.push_back(text(item));
    return out;
}

// A service's refusal in words; the secret is not part of any of them.
std::string refusal(const char* service, const HttpResponse& response)
{
    if (response.error != TransportError::none)
        return std::string(service) + ": " + (response.errorText.empty() ? "no answer" : response.errorText);
    if (response.status == 503 || response.status == 429)
        return std::string(service) + " is busy, try again in a moment";
    return std::string(service) + " answered " + std::to_string(response.status);
}

bool answered(const HttpResponse& response) { return response.error == TransportError::none && response.status >= 200 && response.status < 300; }

// ---- MusicBrainz ----------------------------------------------------------------------------------------------

struct RecordingRef
{
    std::string id;
    double score = 0.0;
};

bool hasIdentity(const TrackIdentity& track) { return !track.artist.empty() && !track.title.empty(); }

Candidate candidateFrom(const juce::var& recording, const TrackIdentity& track, double score)
{
    Candidate candidate;
    candidate.source = "MusicBrainz";
    candidate.reference = text(recording["id"]);
    candidate.score = score;
    auto& fields = candidate.fields;

    std::vector<std::pair<int, std::string>> voted;
    if (const auto* genres = recording["genres"].getArray())
        for (const auto& genre : *genres)
            voted.push_back({(int)genre["count"], text(genre["name"])});
    std::stable_sort(voted.begin(), voted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& [count, name] : voted)
        fields.genres.push_back(name);

    const auto isrcs = stringsOf(recording["isrcs"]);
    if (!isrcs.empty())
        fields.isrc = isrcs.front();
    fields.year = yearOf(text(recording["first-release-date"]));
    if (const auto* releases = recording["releases"].getArray(); releases != nullptr && !releases->isEmpty())
    {
        fields.album = text((*releases)[0]["title"]);
        if (fields.year == 0)
            fields.year = yearOf(text((*releases)[0]["date"]));
    }
    candidate.summary = track.artist + " - " + (fields.album.empty() ? text(recording["title"]) : fields.album)
                        + (fields.year != 0 ? " (" + std::to_string(fields.year) + ")" : "");
    return candidate;
}
} // namespace

Waiter sleepingWaiter()
{
    return [](int milliseconds) { std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds)); };
}

LookupResult lookupMusicBrainz(const TrackIdentity& track, HttpTransport& web, const Waiter& wait)
{
    LookupResult result;
    if (!hasIdentity(track) && track.isrc.empty())
    {
        result.error = "MusicBrainz: no artist and title to look up";
        return result;
    }
    const std::string base = "https://musicbrainz.org/ws/2/";

    std::vector<RecordingRef> found;
    if (!track.isrc.empty())
    {
        const auto response = web.send(get(base + "isrc/" + urlEncode(track.isrc) + "?fmt=json"));
        if (!answered(response) && response.status != 404)
        {
            result.error = refusal("MusicBrainz", response);
            return result;
        }
        const auto answer = parse(response.body); // kept alive: getArray points into it
        if (const auto* recordings = answer["recordings"].getArray())
            for (const auto& recording : *recordings)
                found.push_back({text(recording["id"]), 1.0});
    }
    if (found.empty() && hasIdentity(track))
    {
        if (!track.isrc.empty())
            wait(musicBrainzGapMs);
        const auto query = "artist:\"" + withoutQuotes(track.artist) + "\" AND recording:\"" + withoutQuotes(track.title) + "\"";
        const auto response = web.send(get(base + "recording?query=" + urlEncode(query) + "&fmt=json&limit=5"));
        if (!answered(response))
        {
            result.error = refusal("MusicBrainz", response);
            return result;
        }
        const auto answer = parse(response.body);
        if (const auto* recordings = answer["recordings"].getArray())
            for (const auto& recording : *recordings)
                found.push_back({text(recording["id"]), (double)recording["score"] / 100.0});
    }
    if (found.empty())
        return result;

    // The best match only: one more request is a second more of the DJ's waiting.
    const auto& best = found.front();
    wait(musicBrainzGapMs);
    const auto response = web.send(get(base + "recording/" + urlEncode(best.id) + "?inc=genres+isrcs+releases&fmt=json"));
    if (!answered(response))
    {
        result.error = refusal("MusicBrainz", response);
        return result;
    }
    const auto recording = parse(response.body);
    if (!recording.isObject())
    {
        result.error = "MusicBrainz: the answer could not be read";
        return result;
    }
    result.candidates.push_back(candidateFrom(recording, track, best.score));
    return result;
}

// ---- Discogs --------------------------------------------------------------------------------------------------

LookupResult lookupDiscogs(const TrackIdentity& track, const std::string& token, HttpTransport& web)
{
    LookupResult result;
    if (token.empty())
    {
        result.error = "Discogs needs a personal access token (no token set)";
        return result;
    }
    if (!hasIdentity(track))
    {
        result.error = "Discogs: no artist and title to look up";
        return result;
    }
    const auto url = "https://api.discogs.com/database/search?type=release&artist=" + urlEncode(track.artist)
                     + "&track=" + urlEncode(track.title) + "&per_page=" + std::to_string(discogsPerPage);
    const auto response = web.send(get(url, {{"Authorization", "Discogs token=" + token}}));
    if (response.status == 401 || response.status == 403)
    {
        result.error = "Discogs refused the token";
        return result;
    }
    if (!answered(response))
    {
        result.error = refusal("Discogs", response);
        return result;
    }
    const auto answer = parse(response.body); // kept alive: getArray points into it
    const auto* results = answer["results"].getArray();
    if (results == nullptr)
        return result;

    int rank = 0;
    for (const auto& item : *results)
    {
        Candidate candidate;
        candidate.source = "Discogs";
        candidate.reference = text(item["id"]);
        const auto title = text(item["title"]);
        const auto dash = title.find(" - ");
        const auto artist = dash == std::string::npos ? std::string() : title.substr(0, dash);
        auto& fields = candidate.fields;
        fields.album = dash == std::string::npos ? title : title.substr(dash + 3);
        fields.albumArtist = artist;
        fields.genres = stringsOf(item["genre"]);
        fields.styles = stringsOf(item["style"]);
        const auto labels = stringsOf(item["label"]);
        if (!labels.empty())
            fields.label = labels.front();
        fields.catalogNumber = text(item["catno"]);
        fields.year = yearOf(text(item["year"]));
        candidate.score = (lowered(artist) == lowered(track.artist) ? 0.9 : 0.4) - 0.01 * rank++;
        candidate.summary = title + (fields.year != 0 ? " (" + std::to_string(fields.year) + ")" : "");
        result.candidates.push_back(candidate);
    }
    std::stable_sort(result.candidates.begin(), result.candidates.end(),
                     [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
    return result;
}

TokenCheck checkDiscogsToken(const std::string& token, HttpTransport& web)
{
    if (token.empty())
        return {TokenCheck::Outcome::refused, "no token set"};
    const auto response = web.send(get("https://api.discogs.com/oauth/identity", {{"Authorization", "Discogs token=" + token}}));
    if (answered(response))
        return {TokenCheck::Outcome::works, {}};
    if (response.error != TransportError::none || response.status == 429 || response.status >= 500)
        return {TokenCheck::Outcome::notReached, refusal("Discogs", response)};
    return {TokenCheck::Outcome::refused, refusal("Discogs", response)};
}

LookupResult lookupAll(const TrackIdentity& track, const std::string& discogsToken, HttpTransport& web, const Waiter& wait)
{
    LookupResult all;
    const auto add = [&all](LookupResult one) {
        all.candidates.insert(all.candidates.end(), one.candidates.begin(), one.candidates.end());
        if (!one.error.empty())
            all.error += (all.error.empty() ? "" : "; ") + one.error;
    };
    add(lookupMusicBrainz(track, web, wait));
    add(lookupDiscogs(track, discogsToken, web));
    std::stable_sort(all.candidates.begin(), all.candidates.end(),
                     [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
    return all;
}

// ---- What to take over ----------------------------------------------------------------------------------------

std::vector<Change> offeredChanges(const CurrentFields& have, const Fields& found)
{
    std::vector<Change> changes;
    if (have.genre.empty())
    {
        std::vector<std::string> words;
        for (const auto* list : {&found.genres, &found.styles})
            for (const auto& word : *list)
                if (std::find(words.begin(), words.end(), word) == words.end())
                    words.push_back(word);
        std::string joined;
        for (const auto& word : words)
            joined += (joined.empty() ? "" : ", ") + word;
        if (!joined.empty())
            changes.push_back({"genre", joined});
    }
    if (have.label.empty() && !found.label.empty())
        changes.push_back({"label", found.label});
    if (have.album.empty() && !found.album.empty())
        changes.push_back({"album", found.album});
    if (have.year == 0 && found.year != 0)
        changes.push_back({"year", std::to_string(found.year)});
    if (have.isrc.empty() && !found.isrc.empty())
        changes.push_back({"isrc", found.isrc});
    return changes;
}
} // namespace enrichment
