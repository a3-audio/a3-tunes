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
        || c == 0x200E || c == 0x200F || c == 0x061C // direction marks
        || c == 0x00AD || c == 0x200B                // soft hyphen, zero-width space
        || (c >= 0x2060 && c <= 0x2064)              // word joiner and invisible operators
        || (c >= 0xE0000 && c <= 0xE007F)            // Unicode tag block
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

// 1..5; 0 is "not rated" and does not count as parsed.
std::optional<int> ratingOf(const juce::String& text)
{
    if (!onlyDigits(text, 3) || text.getIntValue() == 0 || text.getIntValue() > highestRating)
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

// Owns the options dictionary of avformat_open_input, freed on every path (avformat leaves what it
// did not use in it).
class OpenOptions
{
public:
    OpenOptions() { av_dict_set(&dictionary, "protocol_whitelist", "file", 0); }
    ~OpenOptions() { av_dict_free(&dictionary); }
    OpenOptions(const OpenOptions&) = delete;
    OpenOptions& operator=(const OpenOptions&) = delete;
    AVDictionary** address() { return &dictionary; }

private:
    AVDictionary* dictionary = nullptr;
};

// What the container itself adds and the tags of the track do not say.
bool isContainerArtefact(const std::string& key)
{
    const auto name = lower(key);
    return name == "major_brand" || name == "minor_version" || name == "compatible_brands" || name == "encoder";
}

// A name is cut one byte past the longest valid one: an over-long name must stay refusable, not
// be shortened into a valid one.
std::string boundedName(const char* key)
{
    std::string name(key);
    name.resize(std::min(name.size(), (size_t)257));
    return name;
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

namespace
{
void takeIfEmpty(juce::String& field, const juce::String& tagged)
{
    if (field.isEmpty())
        field = tagged;
}

void takeIfEmpty(int& field, int tagged)
{
    if (field == 0)
        field = tagged;
}
} // namespace

void fillEmptyFromSourceTags(a3t::TrackInfo& track)
{
    if (track.tags.empty())
        return;
    InputTags tags;
    for (const auto& tag : track.tags)
        tags.emplace_back(tag.name.toStdString(), tag.value.toStdString());
    a3t::TrackInfo fromTags;
    applyInputTags(tags, fromTags);
    takeIfEmpty(track.title, fromTags.title);
    takeIfEmpty(track.artist, fromTags.artist);
    takeIfEmpty(track.album, fromTags.album);
    takeIfEmpty(track.albumArtist, fromTags.albumArtist);
    takeIfEmpty(track.genre, fromTags.genre);
    takeIfEmpty(track.label, fromTags.label);
    takeIfEmpty(track.composer, fromTags.composer);
    takeIfEmpty(track.lyricist, fromTags.lyricist);
    takeIfEmpty(track.remixer, fromTags.remixer);
    takeIfEmpty(track.comment, fromTags.comment);
    takeIfEmpty(track.isrc, fromTags.isrc);
    takeIfEmpty(track.year, fromTags.year);
    takeIfEmpty(track.trackNo, fromTags.trackNo);
    takeIfEmpty(track.discNo, fromTags.discNo);
    takeIfEmpty(track.rating, fromTags.rating);
}

namespace
{
void appendBounded(const AVDictionary* dictionary, InputTags& tags)
{
    const AVDictionaryEntry* entry = nullptr;
    while (tags.size() < mostEntries && (entry = av_dict_get(dictionary, "", entry, AV_DICT_IGNORE_SUFFIX)) != nullptr)
        if (!isContainerArtefact(entry->key))
            tags.emplace_back(boundedName(entry->key), boundedValue(entry->value));
}

// Some containers (MP4, Ogg) keep their tags on the stream.
const AVDictionary* firstAudioStreamMetadata(const AVFormatContext& format)
{
    for (unsigned i = 0; i < format.nb_streams; ++i)
        if (format.streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
            return format.streams[i]->metadata;
    return nullptr;
}
} // namespace

InputTags readInputTags(const juce::File& file)
{
    InputTags tags;
    try
    {
        // Local files only: a path that names a protocol is not followed.
        OpenOptions options;
        AVFormatContext* opened = nullptr;
        if (avformat_open_input(&opened, file.getFullPathName().toRawUTF8(), nullptr, options.address()) < 0)
            return tags;
        std::unique_ptr<AVFormatContext, FormatCloser> format(opened);
        appendBounded(format->metadata, tags);
        if (tags.empty())
            appendBounded(firstAudioStreamMetadata(*format), tags);
    }
    catch (...)
    {
        tags.clear();
    }
    return tags;
}

namespace
{
constexpr size_t longestNameBytes = 256;
constexpr size_t longestTagValueBytes = 4096;

bool isUsableName(const std::string& name)
{
    if (name.empty() || name.size() > longestNameBytes || name.find('\0') != std::string::npos
        || name.find('=') != std::string::npos
        || !juce::CharPointer_UTF8::isValidString(name.c_str(), (int)name.size()))
        return false;
    for (juce::CharPointer_UTF8 p(name.c_str()); !p.isEmpty();)
    {
        const auto c = p.getAndAdvance();
        if (c < 0x20 || (c >= 0x7f && c <= 0x9f))
            return false;
    }
    return true;
}

// A NUL ends the value; each run of removable characters becomes one space, trimmed at both ends.
// nullopt for invalid UTF-8.
std::optional<juce::String> tagValue(std::string raw)
{
    raw.resize(std::strlen(raw.c_str()));
    cutOnBoundary(raw, longestRawValueBytes);
    if (!juce::CharPointer_UTF8::isValidString(raw.c_str(), (int)raw.size()))
        return std::nullopt;

    std::string text;
    text.reserve(raw.size());
    bool inRun = false;
    for (juce::CharPointer_UTF8 p(raw.c_str()); !p.isEmpty();)
    {
        const auto start = p;
        const auto c = p.getAndAdvance();
        if (isRemoved(c) || (inRun && c == ' '))
        {
            inRun = true;
            continue;
        }
        if (inRun && !text.empty())
            text.push_back(' ');
        inRun = false;
        text.append(start.getAddress(), (size_t)(p.getAddress() - start.getAddress()));
    }
    cutOnBoundary(text, longestTagValueBytes);
    return juce::String::fromUTF8(text.c_str(), (int)text.size()).trim();
}
} // namespace

SourceTags sourceTagsOf(const InputTags& tags)
{
    SourceTags result;
    for (const auto& [name, rawValue] : tags)
    {
        const auto value = tagValue(rawValue);
        if (result.tags.size() >= mostEntries || !value.has_value() || !isUsableName(name))
        {
            ++result.skipped;
            continue;
        }
        result.tags.push_back({juce::String::fromUTF8(name.c_str(), (int)name.size()), *value, {}});
    }
    return result;
}
