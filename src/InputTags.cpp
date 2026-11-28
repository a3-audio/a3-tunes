// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "InputTags.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <cctype>
#include <map>
#include <memory>
#include <optional>

extern "C"
{
#include <libavformat/avformat.h>
#include <libavutil/dict.h>
}

namespace
{
constexpr int longestValueBytes = 512;
constexpr size_t longestRawValueBytes = 4096; // what is read from a file, before cleaning
constexpr size_t mostEntries = 256;
constexpr int highestRating = 5;

std::string lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return text;
}

// At most `maxBytes`, cut so that no UTF-8 character is split.
void cutOnBoundary(std::string& text, size_t maxBytes)
{
    if (text.size() <= maxBytes)
        return;
    auto end = maxBytes;
    while (end > 0 && ((unsigned char)text[end] & 0xC0) == 0x80)
        --end;
    text.resize(end);
}

bool isRemoved(juce::juce_wchar c)
{
    return c < 0x20 || (c >= 0x7f && c <= 0x9f)     // C0, DEL, C1
        || c == 0x2028 || c == 0x2029 || c == 0xFEFF // line and paragraph separators, BOM
        || c == 0x200E || c == 0x200F                // direction marks
        || (c >= 0x202A && c <= 0x202E)              // bidi embeddings and overrides
        || (c >= 0x2066 && c <= 0x2069);             // bidi isolates
}

// One pass over at most longestRawValueBytes. A NUL ends the value; empty when the bytes are not
// valid UTF-8 or nothing is left after cleaning.
juce::String sanitise(std::string raw)
{
    raw.resize(std::strlen(raw.c_str()));
    cutOnBoundary(raw, longestRawValueBytes);
    if (!juce::CharPointer_UTF8::isValidString(raw.c_str(), (int)raw.size()))
        return {};

    std::string clean;
    clean.reserve(std::min(raw.size(), (size_t)longestValueBytes + 4));
    for (juce::CharPointer_UTF8 p(raw.c_str()); !p.isEmpty();)
    {
        const auto start = p;
        const auto c = p.getAndAdvance();
        if (isRemoved(c))
            continue;
        const auto length = (size_t)(p.getAddress() - start.getAddress());
        if (clean.size() + length > (size_t)longestValueBytes)
            break;
        clean.append(start.getAddress(), length);
    }
    return juce::String::fromUTF8(clean.c_str(), (int)clean.size()).trim();
}

// Every non-empty value once cleaned, under its lower-case name, in file order per name.
using Cleaned = std::multimap<std::string, juce::String>;

Cleaned cleaned(const InputTags& tags)
{
    Cleaned result;
    for (const auto& [key, value] : tags)
        if (auto clean = sanitise(value); clean.isNotEmpty())
            result.emplace(lower(key), std::move(clean));
    return result;
}

// Visits the values of the names in the order given; stops at the first one `accept` takes.
template <typename Accept>
void firstWhere(const Cleaned& values, std::initializer_list<const char*> names, Accept accept)
{
    for (const auto* name : names)
    {
        const auto range = values.equal_range(name);
        for (auto it = range.first; it != range.second; ++it)
            if (accept(it->second))
                return;
    }
}

juce::String valueOf(const Cleaned& values, std::initializer_list<const char*> names)
{
    juce::String found;
    firstWhere(values, names, [&](const juce::String& v) { found = v; return true; });
    return found;
}

// The first value of the names that `parse` understands.
template <typename Parse>
std::optional<int> parsedValueOf(const Cleaned& values, std::initializer_list<const char*> names, Parse parse)
{
    std::optional<int> found;
    firstWhere(values, names, [&](const juce::String& v) { found = parse(v); return found.has_value(); });
    return found;
}

bool onlyDigits(const juce::String& text, int longest)
{
    return text.isNotEmpty() && text.length() <= longest && text.containsOnly("0123456789");
}

// "3/12" is 3; nothing else than a positive plain number parses.
std::optional<int> numberBeforeSlash(const juce::String& text)
{
    const auto part = text.upToFirstOccurrenceOf("/", false, false).trim();
    if (!onlyDigits(part, 4) || part.getIntValue() == 0)
        return std::nullopt;
    return part.getIntValue();
}

// The first four characters when they are digits ("2025-06-06" is 2025), 1..9999.
std::optional<int> yearOf(const juce::String& text)
{
    const auto head = text.substring(0, 4);
    if (head.length() != 4 || !head.containsOnly("0123456789") || head.getIntValue() == 0)
        return std::nullopt;
    return head.getIntValue();
}

std::optional<int> ratingOf(const juce::String& text)
{
    if (!onlyDigits(text, 3) || text.getIntValue() > highestRating)
        return std::nullopt;
    return text.getIntValue();
}

void setIfPresent(juce::String& field, const juce::String& value)
{
    if (value.isNotEmpty())
        field = value;
}

void setIfParsed(int& field, const std::optional<int>& value)
{
    if (value.has_value())
        field = *value;
}

struct FormatCloser
{
    void operator()(AVFormatContext* c) const { avformat_close_input(&c); }
};

// What the container itself adds and the tags of the track do not say.
bool isContainerArtefact(const std::string& key)
{
    const auto name = lower(key);
    return name == "major_brand" || name == "minor_version" || name == "compatible_brands" || name == "encoder";
}

// At most `maxBytes` of a C string, cut on a character boundary.
std::string boundedValue(const char* value)
{
    std::string text(value);
    cutOnBoundary(text, longestRawValueBytes);
    return text;
}
} // namespace

void applyInputTags(const InputTags& tags, a3t::TrackInfo& track)
{
    const auto values = cleaned(tags);
    setIfPresent(track.title, valueOf(values, {"title"}));
    setIfPresent(track.artist, valueOf(values, {"artist"}));
    setIfPresent(track.album, valueOf(values, {"album"}));
    setIfPresent(track.albumArtist, valueOf(values, {"album_artist", "albumartist", "album artist"}));
    setIfPresent(track.genre, valueOf(values, {"genre"}));
    setIfPresent(track.label, valueOf(values, {"label", "publisher", "organization"}));
    setIfPresent(track.composer, valueOf(values, {"composer"}));
    setIfPresent(track.lyricist, valueOf(values, {"lyricist", "lyrics-writer"}));
    setIfPresent(track.remixer, valueOf(values, {"remixer", "remixed by"}));
    setIfPresent(track.comment, valueOf(values, {"comment", "description"}));
    setIfPresent(track.isrc, valueOf(values, {"isrc"}));

    setIfParsed(track.year, parsedValueOf(values, {"date", "year", "originaldate"}, yearOf));
    setIfParsed(track.trackNo, parsedValueOf(values, {"track", "tracknumber"}, numberBeforeSlash));
    setIfParsed(track.discNo, parsedValueOf(values, {"disc", "discnumber"}, numberBeforeSlash));
    setIfParsed(track.rating, parsedValueOf(values, {"rating"}, ratingOf));
}

InputTags readInputTags(const juce::File& file)
{
    InputTags tags;
    try
    {
        // Local files only: a path that names a protocol is not followed.
        AVDictionary* options = nullptr;
        av_dict_set(&options, "protocol_whitelist", "file", 0);
        AVFormatContext* opened = nullptr;
        const auto result = avformat_open_input(&opened, file.getFullPathName().toRawUTF8(), nullptr, &options);
        av_dict_free(&options);
        if (result < 0)
            return tags;
        std::unique_ptr<AVFormatContext, FormatCloser> format(opened);
        const AVDictionaryEntry* entry = nullptr;
        while (tags.size() < mostEntries
               && (entry = av_dict_get(format->metadata, "", entry, AV_DICT_IGNORE_SUFFIX)) != nullptr)
            if (!isContainerArtefact(entry->key))
                tags.emplace_back(entry->key, boundedValue(entry->value));
    }
    catch (...)
    {
        tags.clear();
    }
    return tags;
}
